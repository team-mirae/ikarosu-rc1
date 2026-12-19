//! `ikarosu-rc1 build`: build one version of ikarosu-rc1.
//!
//! `firmware/build.sh` builds in the ikarosu-toolchain Docker image (as ikarosu's does) and leaves
//! `firmware/build/ikarosu-rc1-<version>-c1hj.rfb`. The version is a commit, a tag or a version number (`v<number>`
//! tag); none means the working tree as it is. Another version is checked out into a temporary clone under
//! `build/worktrees/` (objects hardlinked, the pinned submodules from the local stores, `vendor/` linked) and built by
//! that version's own script. Every result is checked like `ikarosu-rc1 check` and must be an ikarosu-rc1 build
//! (A0.0n), then copied to `build/ikarosu-rc1-<A0.0n>-<commit>[-dirty]-c1hj.rfb`.
//!
//! Adapted from ikarosu's `cli/src/build.rs` (MIT).

use crate::rfb;
use anyhow::{bail, Context, Result};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::SystemTime;

const BUILD_SCRIPT: &str = "firmware/build.sh";

fn git(dir: &Path, args: &[&str]) -> Result<String> {
    let out = Command::new("git").arg("-C").arg(dir).args(args).output().context("running git")?;
    if !out.status.success() {
        bail!("git {}: {}", args.join(" "), String::from_utf8_lossy(&out.stderr).trim());
    }
    Ok(String::from_utf8_lossy(&out.stdout).trim().to_string())
}

/// A commit, a tag, or a version number (tried as given, then as `v<number>`).
fn resolve(root: &Path, version: &str) -> Result<String> {
    for cand in [version.to_string(), format!("v{version}")] {
        if let Ok(sha) = git(root, &["rev-parse", "--verify", "--quiet", &format!("{cand}^{{commit}}")]) {
            return Ok(sha);
        }
    }
    bail!("{version:?} is not a commit, tag or version (v{version}) in this repository")
}

/// The `.rfb` files `firmware/build.sh` wrote since `since` (newest first).
fn outputs(dir: &Path, since: SystemTime) -> Vec<PathBuf> {
    let mut found: Vec<(SystemTime, PathBuf)> = std::fs::read_dir(dir.join("firmware/build"))
        .into_iter()
        .flatten()
        .filter_map(|e| e.ok())
        .map(|e| e.path())
        .filter(|p| is_output_name(p))
        .filter_map(|p| Some((p.metadata().ok()?.modified().ok()?, p)))
        .filter(|(t, _)| *t >= since)
        .collect();
    found.sort_by_key(|(t, _)| std::cmp::Reverse(*t));
    found.into_iter().map(|(_, p)| p).collect()
}

/// `ikarosu-rc1-<version>-c1hj.rfb`.
fn is_output_name(p: &Path) -> bool {
    p.file_name().and_then(|n| n.to_str()).is_some_and(|n| {
        n.starts_with("ikarosu-rc1-") && n.ends_with("-c1hj.rfb") && n.len() > "ikarosu-rc1--c1hj.rfb".len()
    })
}

/// Runs `firmware/build.sh` in `dir` and returns the `.rfb` it produced.
/// `which`: "this checkout" or "that version", for the message when there is no build script.
fn run_build(dir: &Path, which: &str) -> Result<PathBuf> {
    if !dir.join(BUILD_SCRIPT).exists() {
        bail!("{BUILD_SCRIPT} doesn't exist in {which}: there is no ikarosu-rc1 firmware to build yet");
    }
    // A little slack for file systems with coarse timestamps.
    let since = SystemTime::now() - std::time::Duration::from_secs(2);
    let st = Command::new("bash")
        .arg(dir.join(BUILD_SCRIPT))
        .current_dir(dir)
        .status()
        .with_context(|| format!("running {BUILD_SCRIPT}"))?;
    if !st.success() {
        bail!("{BUILD_SCRIPT} failed ({st})");
    }
    match outputs(dir, since).into_iter().next() {
        Some(p) => Ok(p),
        None => bail!("{BUILD_SCRIPT} produced no firmware/build/ikarosu-rc1-<version>-c1hj.rfb"),
    }
}

/// A temporary checkout of `sha`, removed when dropped.
///
/// A local clone (objects hardlinked), not a `git worktree`: the build runs in Docker with only the checkout
/// mounted, and a worktree's `.git` points outside the mount.
struct Worktree {
    dir: PathBuf,
}

impl Drop for Worktree {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.dir);
    }
}

fn worktree(root: &Path, sha: &str) -> Result<Worktree> {
    let dir = root.join("build/worktrees").join(&sha[..12]);
    std::fs::remove_dir_all(&dir).ok();
    std::fs::create_dir_all(dir.parent().unwrap())?;
    git(root, &["clone", "--quiet", "--local", "--no-checkout", &root.to_string_lossy(), &dir.to_string_lossy()])?;
    let wt = Worktree { dir };
    if git(&wt.dir, &["checkout", "--quiet", "--detach", sha]).is_err() {
        git(&wt.dir, &["fetch", "--quiet", &root.to_string_lossy(), sha])?;
        git(&wt.dir, &["checkout", "--quiet", "--detach", sha])?;
    }
    let gitdir = PathBuf::from(git(root, &["rev-parse", "--absolute-git-dir"])?);
    nested(&wt.dir, &gitdir, root)?;
    let vendor = root.join("vendor");
    if vendor.is_dir() {
        let link = wt.dir.join("vendor");
        std::fs::remove_dir_all(&link).ok();
        std::os::unix::fs::symlink(&vendor, &link)?;
    }
    Ok(wt)
}

fn checkout(repo: &Path, sha: &str, url: &str) -> Result<()> {
    if git(repo, &["checkout", "--quiet", sha]).is_err() {
        git(repo, &["fetch", "--quiet", url, sha])
            .and_then(|_| git(repo, &["checkout", "--quiet", sha]))
            .with_context(|| format!("{sha} from {url} isn't available"))?;
    }
    Ok(())
}

/// Every submodule this version pins that the main checkout has initialized, cloned from its local store (the
/// network only if a pin isn't there).
fn nested(repo: &Path, store: &Path, reference: &Path) -> Result<()> {
    let Ok(list) = git(repo, &["config", "-f", ".gitmodules", "--get-regexp", r"^submodule\..*\.path$"]) else {
        return Ok(()); // no .gitmodules
    };
    for line in list.lines() {
        let Some((key, path)) = line.split_once(' ') else { continue };
        let name = &key["submodule.".len()..key.len() - ".path".len()];
        if !reference.join(path).join(".git").exists() {
            continue;
        }
        let url = git(repo, &["config", "-f", ".gitmodules", &format!("submodule.{name}.url")])?;
        let sha = git(repo, &["ls-tree", "HEAD", path])?;
        let sha = sha.split_whitespace().nth(2).with_context(|| format!("no pin for {path}"))?.to_string();
        let sub_store = store.join("modules").join(name);
        let dir = repo.join(path);
        std::fs::remove_dir_all(&dir).ok();
        let src = if sub_store.is_dir() { sub_store.to_string_lossy().to_string() } else { url.clone() };
        git(repo, &["clone", "--quiet", "--shared", "--no-checkout", &src, &dir.to_string_lossy()])?;
        checkout(&dir, &sha, &url)?;
        nested(&dir, &sub_store, &reference.join(path))?;
    }
    Ok(())
}

/// Builds and returns the path of the checked `.rfb` in `<root>/build/`.
pub fn build(root: &Path, version: Option<&str>) -> Result<PathBuf> {
    let (built, commit, _wt) = match version {
        None => {
            if !root.join(BUILD_SCRIPT).exists() {
                run_build(root, "this checkout")?; // says so
            }
            let head = git(root, &["rev-parse", "HEAD"])?;
            let dirty = !git(root, &["status", "--porcelain", "--untracked-files=no"])?.is_empty();
            println!(
                "building the working tree ({}{})",
                &head[..12],
                if dirty { ", with uncommitted changes" } else { "" }
            );
            let out = run_build(root, "this checkout")?;
            (out, format!("{}{}", &head[..12], if dirty { "-dirty" } else { "" }), None)
        }
        Some(v) => {
            let sha = resolve(root, v)?;
            println!("building {v} ({})", &sha[..12]);
            let wt = worktree(root, &sha)?;
            let out = run_build(&wt.dir, "that version")?;
            (out, sha[..12].to_string(), Some(wt))
        }
    };
    let img = std::fs::read(&built).with_context(|| format!("reading {}", built.display()))?;
    let c = rfb::check(&img, None);
    for e in &c.errors {
        eprintln!("  error:   {e}");
    }
    if !c.errors.is_empty() {
        bail!("the built image failed its checks ({})", built.display());
    }
    let rfb::Kind::Ikarosu(_) = c.kind else {
        bail!("the built image reports {}, not an ikarosu-rc1 version (A0.0n)", c.version_str());
    };
    let used = rfb::app_used(&img);
    println!("application: {used} of {} bytes used, {} free", rfb::APP_SIZE, rfb::APP_SIZE - used);
    std::fs::create_dir_all(root.join("build"))?;
    let dest = root.join(format!("build/ikarosu-rc1-{}-{commit}-c1hj.rfb", c.version_str()));
    std::fs::copy(&built, &dest).with_context(|| format!("copying to {}", dest.display()))?;
    Ok(dest)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn output_names() {
        assert!(is_output_name(Path::new("firmware/build/ikarosu-rc1-0.1.0-abc1234-c1hj.rfb")));
        assert!(is_output_name(Path::new("ikarosu-rc1-A0.01-c1hj.rfb")));
        assert!(!is_output_name(Path::new("ikarosu-rc1--c1hj.rfb")));
        assert!(!is_output_name(Path::new("ikarosu-rc1-A0.01-c1hk.rfb")));
        assert!(!is_output_name(Path::new("C1HJ_verA012.rfb")));
    }

    #[test]
    fn missing_build_script_is_said_clearly() {
        let dir = std::env::temp_dir().join(format!("ikarosu-rc1-test-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let e = run_build(&dir, "this checkout").unwrap_err().to_string();
        assert!(e.contains("firmware/build.sh doesn't exist"), "{e}");
        std::fs::remove_dir_all(&dir).ok();
    }
}
