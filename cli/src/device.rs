//! Finding REALFORCE RC1s and telling what runs on them.
//!
//! A keyboard is its vendor interface (interface 2, usage page 0xFF00, 64-byte reports): the one REALFORCE CONNECT
//! talks to, and the one Topre's updater keeps on this keyboard (0853:031A, seen on hardware 2026-12-20). The
//! transport is behind [`Bus`] and [`Link`], so the flash sequence runs the same against a real keyboard (hidapi),
//! the built-in virtual RC1 (`virt.rs`) or the tests' fake. A later Vial interface (remap, reset-keymap) would be
//! another kind of port on the same bus.
//!
//! Adapted from openrealforce (openhhkb `cli/src/realforce/device.rs`, CC0).

use crate::proto::{Info, Proto};
use crate::rfb::{classify_version, format_version, Firmware};
use anyhow::{bail, Result};
use std::ffi::CString;
use std::rc::Rc;
use std::time::{Duration, Instant};

pub const TOPRE_VID: u16 = 0x0853;
pub const PID_JIS: u16 = 0x031A;
pub const PID_US: u16 = 0x031B;
const VENDOR_USAGE_PAGE: u16 = 0xFF00;
const VENDOR_INTERFACE: i32 = 2;

/// Time, so that the tests' fake can run the 15 s, 30 s and 60 s waits instantly.
pub trait Clock {
    /// Time since some fixed start.
    fn now(&self) -> Duration;
    fn sleep(&self, d: Duration);
}

pub struct RealClock(Instant);

impl RealClock {
    pub fn new() -> RealClock {
        RealClock(Instant::now())
    }
}

impl Clock for RealClock {
    fn now(&self) -> Duration {
        self.0.elapsed()
    }
    fn sleep(&self, d: Duration) {
        std::thread::sleep(d)
    }
}

/// One open vendor interface.
pub trait Link {
    /// One request body (up to 64 bytes; zero-padded, report ID 0 added by the transport).
    fn write(&mut self, body: &[u8]) -> Result<()>;
    /// One 64-byte input report, or None when `timeout` passes without one.
    fn read(&mut self, timeout: Duration) -> Result<Option<[u8; 64]>>;
}

/// One vendor interface on the bus. A reset gives the keyboard a new path.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Port {
    pub vid: u16,
    pub pid: u16,
    pub product: String,
    pub path: String,
}

impl Port {
    pub fn id(&self) -> String {
        format!("{:04x}:{:04x}", self.vid, self.pid)
    }

    pub fn model(&self) -> PortModel {
        match (self.vid, self.pid) {
            (TOPRE_VID, PID_JIS) => PortModel::Rc1Jis,
            (TOPRE_VID, PID_US) => PortModel::Rc1Us,
            _ => PortModel::OtherTopre,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PortModel {
    /// REALFORCE RC1 JIS (C1HJ): its application, and Topre's updater, which keeps this PID.
    Rc1Jis,
    /// REALFORCE RC1 US (C1HK): not supported; nothing is sent to it.
    Rc1Us,
    /// Any other Topre PID: another model, or an updater on its own PID. Nothing is sent to it unasked.
    OtherTopre,
}

pub trait Bus {
    /// Every Topre vendor interface now on the bus.
    fn ports(&mut self) -> Result<Vec<Port>>;
    fn open(&mut self, p: &Port) -> Result<Box<dyn Link>>;
    fn clock(&self) -> Rc<dyn Clock>;
}

// ---- hidapi -------------------------------------------------------------------------------------------------

pub struct HidBus {
    api: hidapi::HidApi,
    clock: Rc<dyn Clock>,
}

impl HidBus {
    pub fn new() -> Result<HidBus> {
        Ok(HidBus { api: hidapi::HidApi::new()?, clock: Rc::new(RealClock::new()) })
    }
}

impl Bus for HidBus {
    fn ports(&mut self) -> Result<Vec<Port>> {
        self.api.refresh_devices()?;
        let mut out: Vec<Port> = Vec::new();
        for d in self.api.device_list() {
            if d.vendor_id() != TOPRE_VID {
                continue;
            }
            let vendor = d.usage_page() == VENDOR_USAGE_PAGE
                || (d.usage_page() == 0 && d.interface_number() == VENDOR_INTERFACE);
            if !vendor {
                continue;
            }
            let path = d.path().to_string_lossy().into_owned();
            if out.iter().any(|p| p.path == path) {
                continue;
            }
            out.push(Port {
                vid: d.vendor_id(),
                pid: d.product_id(),
                product: d.product_string().unwrap_or("").to_string(),
                path,
            });
        }
        Ok(out)
    }

    fn open(&mut self, p: &Port) -> Result<Box<dyn Link>> {
        let path = CString::new(p.path.clone())?;
        match self.api.open_path(&path) {
            Ok(d) => Ok(Box::new(HidLink(d))),
            Err(e) => bail!("could not open {} vendor interface: {e}", p.id()),
        }
    }

    fn clock(&self) -> Rc<dyn Clock> {
        self.clock.clone()
    }
}

struct HidLink(hidapi::HidDevice);

impl Link for HidLink {
    fn write(&mut self, body: &[u8]) -> Result<()> {
        if body.len() > 64 {
            bail!("request body too long ({} bytes)", body.len());
        }
        let mut buf = [0u8; 65]; // [0] = report ID 0
        buf[1..1 + body.len()].copy_from_slice(body);
        if self.0.write(&buf)? == 0 {
            bail!("HID write returned 0 bytes");
        }
        Ok(())
    }

    fn read(&mut self, timeout: Duration) -> Result<Option<[u8; 64]>> {
        let mut buf = [0u8; 64];
        let n = self.0.read_timeout(&mut buf, timeout.as_millis().clamp(1, i32::MAX as u128) as i32)?;
        Ok((n > 0).then_some(buf))
    }
}

// ---- what runs on a keyboard -----------------------------------------------------------------------------------

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Running {
    /// The application: it answers ROM block reads (`C1` 0, status 0, 32 bytes).
    Application,
    /// No ROM reads: Topre's updater (what openrealforce assumes, and what the RC1 showed on hardware).
    Updater,
}

/// A Topre vendor interface and, for an RC1 JIS, what it said to `01`, `02` and `C1` (read-only).
#[derive(Debug, Clone)]
pub struct Rc1 {
    pub port: Port,
    pub info: Option<Info>,
    pub running: Option<Running>,
    /// The unit number, when ROM block 2 carries one as text. Printed, never written to a file.
    pub unit: Option<String>,
}

impl Rc1 {
    /// One line, like `ikarosu list`.
    pub fn describe(&self) -> String {
        let id = format!("({} \"{}\")", self.port.id(), self.port.product);
        match self.port.model() {
            PortModel::Rc1Us => return format!("REALFORCE RC1 US {id}: not supported (JIS only); nothing sent"),
            PortModel::OtherTopre => return format!("Topre device {id}: not an RC1 JIS; nothing sent"),
            PortModel::Rc1Jis => {}
        }
        let unit = self.unit.as_deref().unwrap_or("(none)");
        match (self.running, &self.info) {
            (Some(Running::Application), Some(i)) => {
                let what = match classify_version(i.version) {
                    Firmware::StockA012 => "Topre's stock A0.12".to_string(),
                    Firmware::Ikarosu(n) => format!("ikarosu-rc1 A0.0{n:x}"),
                    Firmware::Other => format!("other firmware {}", format_version(&i.version)),
                };
                format!("{} {}  unit {unit}  {what}  application  {id}", i.model, format_version(&i.version))
            }
            (Some(Running::Application), None) => format!("(no reply to 0x02)  unit {unit}  application  {id}"),
            (_, Some(i)) => format!(
                "Topre's updater (no ROM reads; 0x02: {} {})  unit (not readable)  {id}",
                i.model,
                format_version(&i.version)
            ),
            (_, None) => format!("Topre's updater (no ROM reads, no reply to 0x02)  unit (not readable)  {id}"),
        }
    }
}

/// The unit number in ROM block 2 (factory data, flash-layout.md). On our RC1 the block starts with the model name
/// (`C1HJ53`) and then the label's serial, so this is the first run of at least 4 letters, digits or '-' that is not
/// the model name (does not start with "C1H"). None when there is no such run. The rest of the block is never printed.
pub fn unit_from_block(b: &[u8]) -> Option<String> {
    let ok = |c: u8| c.is_ascii_alphanumeric() || c == b'-';
    b.split(|&c| !ok(c))
        .find(|run| run.len() >= 4 && !run.starts_with(b"C1H"))
        .map(|run| String::from_utf8_lossy(run).into_owned())
}

/// Read-only identification of one port: `01 00`, `02`, `C1` 0 and (application only) `C1` 2, then `01 01`. Only
/// RC1 JIS ports are spoken to.
pub fn identify(bus: &mut dyn Bus, port: &Port) -> Rc1 {
    let mut r = Rc1 { port: port.clone(), info: None, running: None, unit: None };
    if port.model() != PortModel::Rc1Jis {
        return r;
    }
    let Ok(link) = bus.open(port) else { return r };
    let p = Proto::new(link, bus.clock());
    let session = p.session(false).is_ok();
    r.info = p.info().ok();
    r.running = Some(if p.answers_rom() { Running::Application } else { Running::Updater });
    if r.running == Some(Running::Application) {
        r.unit = p.rom_read(crate::proto::UNIT_BLOCK).ok().and_then(|b| unit_from_block(&b));
    }
    if session {
        let _ = p.session(true); // best effort: hands the keyboard back for normal typing
    }
    r
}

/// Every Topre vendor interface, the RC1 JIS ones identified.
pub fn discover(bus: &mut dyn Bus) -> Result<Vec<Rc1>> {
    let ports = bus.ports()?;
    Ok(ports.iter().map(|p| identify(bus, p)).collect())
}

/// The RC1 JIS to install on: the one with unit number `target`, or the only one connected.
pub fn select(all: &[Rc1], target: Option<&str>) -> Result<Rc1> {
    let jis: Vec<&Rc1> = all.iter().filter(|r| r.port.model() == PortModel::Rc1Jis).collect();
    if let Some(t) = target {
        let hits: Vec<&Rc1> = jis.iter().copied().filter(|r| r.unit.as_deref() == Some(t)).collect();
        return match hits.len() {
            1 => Ok(hits[0].clone()),
            0 if jis.len() == 1 && jis[0].unit.is_none() => bail!(
                "the connected RC1 doesn't report a unit number (Topre's updater can't, and not every unit has one): \
                 run without --target"
            ),
            0 => bail!("no connected RC1 (JIS) reports unit {t:?} (run `ikarosu-rc1 list`)"),
            n => bail!("{n} keyboards report unit {t:?}; refusing to guess"),
        };
    }
    match jis.len() {
        1 => Ok(jis[0].clone()),
        0 if all.iter().any(|r| r.port.model() == PortModel::Rc1Us) => {
            bail!("the connected RC1 is the US model (0853:031b): ikarosu-rc1 supports the JIS RC1 (0853:031a) only")
        }
        0 => bail!("no REALFORCE RC1 (JIS, 0853:031a) found"),
        n => bail!("{n} RC1s (JIS) are connected: name one with --target <unit> (see `ikarosu-rc1 list`)"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unit_number() {
        let mut b = [0u8; 32];
        assert_eq!(unit_from_block(&b), None);
        b[3..13].copy_from_slice(b"AB12345678");
        assert_eq!(unit_from_block(&b).as_deref(), Some("AB12345678"));
        let mut c = [0xFFu8; 32];
        c[0..3].copy_from_slice(b"\x01AB"); // too short
        assert_eq!(unit_from_block(&c), None);
        let mut d = [0u8; 32];
        d[0..17].copy_from_slice(b"C1HJ53 A 12345678"); // the model name first, then the unit number
        assert_eq!(unit_from_block(&d).as_deref(), Some("12345678"));
    }

    fn rc1(pid: u16, unit: Option<&str>, path: &str) -> Rc1 {
        Rc1 {
            port: Port { vid: TOPRE_VID, pid, product: "REALFORCE C1H".into(), path: path.into() },
            info: None,
            running: Some(Running::Application),
            unit: unit.map(str::to_string),
        }
    }

    #[test]
    fn selecting() {
        let one = vec![rc1(PID_JIS, Some("U1"), "a"), rc1(PID_US, None, "b")];
        assert_eq!(select(&one, None).unwrap().port.path, "a");
        assert_eq!(select(&one, Some("U1")).unwrap().port.path, "a");
        assert!(select(&one, Some("U2")).is_err());
        let us = vec![rc1(PID_US, None, "b")];
        assert!(select(&us, None).unwrap_err().to_string().contains("US model"));
        let two = vec![rc1(PID_JIS, Some("U1"), "a"), rc1(PID_JIS, Some("U2"), "c")];
        assert!(select(&two, None).unwrap_err().to_string().contains("--target"));
        assert_eq!(select(&two, Some("U2")).unwrap().port.path, "c");
        assert!(select(&[], None).is_err());
        let anon = vec![rc1(PID_JIS, None, "a")];
        assert!(select(&anon, Some("U1")).unwrap_err().to_string().contains("without --target"));
    }
}
