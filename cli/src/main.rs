//! ikarosu-rc1: install firmware on the REALFORCE RC1 (JIS) without REALFORCE CONNECT: ikarosu-rc1 builds, or your
//! own copy of Topre's official A0.12 (`vendor/C1HJ_verA012.rfb`) to return to stock.
//!
//! The RC1 has no USB serial; a keyboard is named by the unit number in its ROM block 2, when there is one
//! (`ikarosu-rc1 list`). With one RC1 connected, `--target` may be left out.

mod build;
mod device;
mod flash;
mod proto;
mod rfb;
mod virt;

use anyhow::{bail, Context, Result};
use clap::{Parser, Subcommand};
use device::{Bus, HidBus};
use std::io::Write;
use std::path::{Path, PathBuf};

#[derive(Parser)]
#[command(name = "ikarosu-rc1", version, about = "Install ikarosu-rc1 or stock firmware on the REALFORCE RC1 (JIS)")]
struct Cli {
    #[command(subcommand)]
    cmd: Cmd,
}

#[derive(Subcommand)]
enum Cmd {
    /// List connected REALFORCE RC1s (read-only: sends only 0x01, 0x02 and 0xC1 to the JIS RC1)
    List,
    /// Battery level, current, temperature and charger state of an ikarosu-rc1 keyboard (0.7.0 on; read-only)
    Battery {
        /// Unit number of the keyboard (see `ikarosu-rc1 list`); needed when several RC1s are connected
        #[arg(long)]
        target: Option<String>,
    },
    /// Install a .rfb: Topre's official A0.12 (your own copy) or an ikarosu-rc1 build
    Flash {
        file: PathBuf,
        /// Unit number of the keyboard to write to (see `ikarosu-rc1 list`); needed when several RC1s are connected
        #[arg(long)]
        target: Option<String>,
        /// Accept the warnings without asking (for scripts). Errors can't be ignored.
        #[arg(long, visible_alias = "yes")]
        ignore_warnings: bool,
        /// Topre's official A0.12, to compare against (default: vendor/ in the repository)
        #[arg(long)]
        official: Option<PathBuf>,
    },
    /// Build a version of ikarosu-rc1 (no version: the working tree as it is)
    Build {
        /// Commit, tag or version number (v<number> tag). Omitted: the working tree as it is
        #[arg(long)]
        version: Option<String>,
    },
    /// Check a .rfb container without a keyboard: the container checks of `flash` (sends nothing)
    Check {
        file: PathBuf,
        /// Topre's official A0.12, to compare against (default: vendor/ in the repository)
        #[arg(long)]
        official: Option<PathBuf>,
    },
    // Later, once the firmware has Vial: `remap` and `reset-keymap`, as in ikarosu (docs/cli.md).
}

fn main() {
    if let Err(e) = run(Cli::parse()) {
        eprintln!("error: {e:#}");
        std::process::exit(1);
    }
}

/// The repository root (REENGINEER.md and cli/), searched upwards from the current directory, then from where
/// this binary was built.
fn repo_root() -> Option<PathBuf> {
    let is_root = |d: &Path| d.join("REENGINEER.md").exists() && d.join("cli/Cargo.toml").exists();
    let mut d = std::env::current_dir().ok()?;
    loop {
        if is_root(&d) {
            return Some(d);
        }
        if !d.pop() {
            break;
        }
    }
    let built = Path::new(env!("CARGO_MANIFEST_DIR")).parent()?.to_path_buf();
    is_root(&built).then_some(built)
}

/// The official file: given explicitly, it must be Topre's; the default (vendor/) is used only if it is.
fn official(arg: Option<PathBuf>) -> Result<Option<Vec<u8>>> {
    match arg {
        Some(p) => Ok(Some(read_official(&p)?)),
        None => Ok(repo_root().and_then(|r| read_official(&r.join(rfb::OFFICIAL_FILE)).ok())),
    }
}

fn read_official(p: &Path) -> Result<Vec<u8>> {
    let b = std::fs::read(p).with_context(|| format!("reading {}", p.display()))?;
    if rfb::sha256_hex(&b) != rfb::OFFICIAL_A012_SHA256 {
        bail!("{} is not Topre's official C1HJ_verA012.rfb (SHA-256 mismatch)", p.display());
    }
    Ok(b)
}

/// The USB bus, or the virtual one named by IKAROSU_RC1_VIRTUAL (then hidapi isn't touched).
fn bus() -> Result<Box<dyn Bus>> {
    match std::env::var("IKAROSU_RC1_VIRTUAL") {
        Ok(v) if v.starts_with("builtin") => {
            eprintln!("(virtual keyboard: {v}; simulated time)");
            Ok(Box::new(virt::FakeBus::builtin(&v)?))
        }
        Ok(v) => {
            eprintln!("(virtual keyboard: {v})");
            Ok(Box::new(virt::PipeBus::start(&v)?))
        }
        Err(_) => Ok(Box::new(HidBus::new()?)),
    }
}

fn print_checks(errors: &[String], warnings: &[String]) {
    for e in errors {
        eprintln!("  error:   {e}");
    }
    for w in warnings {
        eprintln!("  warning: {w}");
    }
}

/// `check`: the container checks `flash` makes before it talks to a keyboard (file only).
fn check_cmd(file: &Path, official_arg: Option<PathBuf>) -> Result<()> {
    let img = std::fs::read(file).with_context(|| format!("reading {}", file.display()))?;
    let off = official(official_arg)?;
    let c = rfb::check(&img, off.as_deref());
    println!("{}: {}, model tag {}, version {}", file.display(), c.label(), or_none(&c.tag), version(&c));
    if c.errors.is_empty() {
        let used = rfb::app_used(&img);
        println!("  application: {used} of {} bytes used ({} free)", rfb::APP_SIZE, rfb::APP_SIZE - used);
    }
    if off.is_none() && c.kind != rfb::Kind::OfficialA012 {
        println!("  (no official A0.12 to compare with: {} not found)", rfb::OFFICIAL_FILE);
    }
    print_checks(&c.errors, &c.warnings);
    if !c.errors.is_empty() {
        bail!("{} error(s)", c.errors.len());
    }
    println!("  container checks passed");
    Ok(())
}

fn version(c: &rfb::Checked) -> String {
    if c.tag.is_empty() {
        "(none)".into()
    } else {
        c.version_str()
    }
}

fn or_none(s: &str) -> &str {
    if s.is_empty() {
        "(none)"
    } else {
        s
    }
}

fn build_cmd(version: Option<&str>) -> Result<()> {
    let root = repo_root().context("run this inside the ikarosu-rc1 repository")?;
    let out = build::build(&root, version)?;
    let rel = out.strip_prefix(&root).unwrap_or(&out).display().to_string();
    let c = rfb::check(&std::fs::read(&out)?, None);
    println!("built: {rel} ({})", c.label());
    println!("check: ikarosu-rc1 check {rel}");
    println!("install: ikarosu-rc1 flash {rel}  (with several RC1s connected: --target <unit>)");
    Ok(())
}

fn battery_cmd(target: Option<&str>) -> Result<()> {
    let mut bus = bus()?;
    let all = device::discover(bus.as_mut())?;
    let t = device::select(&all, target)?;
    let ours = t.running == Some(device::Running::Application)
        && matches!(t.info.as_ref().map(|i| rfb::classify_version(i.version)), Some(rfb::Firmware::Ikarosu(_)));
    if !ours {
        bail!("this RC1 is not running ikarosu-rc1");
    }
    let p = proto::Proto::new(bus.open(&t.port)?, bus.clock());
    match p.power()? {
        Some(s) => println!("{}", s.describe()),
        None => bail!("this ikarosu-rc1 version doesn't report it (0.7.0 and later do)"),
    }
    Ok(())
}

fn flash_cmd(file: &Path, target: Option<&str>, ignore_warnings: bool, official_arg: Option<PathBuf>) -> Result<()> {
    let img = std::fs::read(file).with_context(|| format!("reading {}", file.display()))?;
    let off = official(official_arg)?;
    let c = rfb::check(&img, off.as_deref());
    println!("{}: {}, model tag {}, version {}", file.display(), c.label(), or_none(&c.tag), version(&c));

    let mut bus = bus()?;
    let all = device::discover(bus.as_mut())?;
    let t = device::select(&all, target)?;
    println!("target: {}", t.describe());
    let mut errors = c.errors.clone();
    errors.extend(flash::target_errors(&c, &t));
    print_checks(&errors, &c.warnings);
    if !errors.is_empty() {
        bail!("refusing to install ({} error(s))", errors.len());
    }
    if flash::needs_confirmation(&c.warnings, ignore_warnings) && !confirm(c.warnings.len())? {
        bail!("not installed");
    }
    println!("installing: {}", c.label());
    let back = flash::install(bus.as_mut(), &t, &img, &flash::WAITS)?;
    println!("now: {}", back.describe());
    let now = back.info.as_ref().map(|i| i.version);
    if now != Some(c.version) {
        bail!(
            "the keyboard came back reporting {}, not the file's {}: check it with `ikarosu-rc1 list`",
            now.map(|v| rfb::format_version(&v)).unwrap_or_else(|| "nothing".into()),
            c.version_str()
        );
    }
    Ok(())
}

/// Ask on a terminal; refuse when there's no one to ask (use --yes / --ignore-warnings there).
fn confirm(n: usize) -> Result<bool> {
    use std::io::IsTerminal;
    if !std::io::stdin().is_terminal() {
        bail!("{n} warning(s) and no terminal to ask; pass --yes (or --ignore-warnings) to accept them");
    }
    eprint!("{n} warning(s). Install anyway? Type 'yes' to continue: ");
    std::io::stderr().flush()?;
    let mut line = String::new();
    std::io::stdin().read_line(&mut line)?;
    Ok(line.trim() == "yes")
}

fn run(cli: Cli) -> Result<()> {
    match cli.cmd {
        Cmd::Check { file, official } => check_cmd(&file, official),
        Cmd::Battery { target } => battery_cmd(target.as_deref()),
        Cmd::Build { version } => build_cmd(version.as_deref()),
        Cmd::Flash { file, target, ignore_warnings, official } => {
            flash_cmd(&file, target.as_deref(), ignore_warnings, official)
        }
        Cmd::List => {
            let mut bus = bus()?;
            let all = device::discover(bus.as_mut())?;
            if all.is_empty() {
                println!("no REALFORCE RC1 found");
            }
            for r in &all {
                println!("{}", r.describe());
            }
            Ok(())
        }
    }
}
