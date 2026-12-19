//! `flash`: the checks against the target keyboard, and the install.
//!
//! The install is openrealforce's `firmware-flash` (openhhkb, CC0), the path that re-flashed A0.12 on our RC1 on
//! 2026-12-20 (docs/spec/updater-handoff.md, "After the reset: what the hosts do"):
//!
//! 1. `01 00`, `02` (the model must start with the file's tag), `C1` 0: if the application answers, `E0` (3 s), then
//!    up to 15 s for the keyboard to leave the bus. If `C1` 0 fails, Topre's updater is already running: no `E0`.
//! 2. Up to 30 s for Topre's updater: a new Topre vendor interface on the same VID:PID (the RC1's updater keeps
//!    0853:031A) or on a PID no model claims. Exactly one candidate, or nothing is sent.
//! 3. `E1` (size + CRC, 30 s), `E2` × 2301 (57 bytes each, 5 s, the block number echoed), `E3` (60 s).
//! 4. Up to 15 s for the updater to leave, then up to 60 s for the application: same VID:PID, `C1` 0 and `02`
//!    answering.
//!
//! Interfaces of other keyboards seen before the install are never candidates, so a second RC1 is never touched.

use crate::device::{self, Bus, Port, PortModel, Rc1, Running, PID_JIS, PID_US, TOPRE_VID};
use crate::proto::{Proto, E2_CHUNK};
use crate::rfb::{self, Checked};
use anyhow::{anyhow, bail, Context, Result};
use std::io::Write;
use std::time::Duration;

/// Waits around the install, as openrealforce's tested path.
#[derive(Debug, Clone, Copy)]
pub struct Waits {
    pub gone_after_e0: Duration,
    pub updater: Duration,
    pub gone_after_e3: Duration,
    pub app: Duration,
    pub poll: Duration,
}

pub const WAITS: Waits = Waits {
    gone_after_e0: Duration::from_secs(15),
    updater: Duration::from_secs(30),
    gone_after_e3: Duration::from_secs(15),
    app: Duration::from_secs(60),
    poll: Duration::from_millis(250),
};

/// Errors (never overridable) from the target keyboard; the file's own errors are in `Checked`.
pub fn target_errors(c: &Checked, target: &Rc1) -> Vec<String> {
    let mut errors = Vec::new();
    match target.port.model() {
        PortModel::Rc1Jis => {}
        PortModel::Rc1Us => errors.push(format!(
            "the target is a REALFORCE RC1 US ({}): ikarosu-rc1 installs on the JIS RC1 (0853:031a) only",
            target.port.id()
        )),
        PortModel::OtherTopre => errors.push(format!("the target ({}) is not a REALFORCE RC1 JIS", target.port.id())),
    }
    if let Some(i) = &target.info {
        if !c.tag.is_empty() && !i.model.starts_with(&c.tag) {
            errors.push(format!("the file is for {}, the keyboard reports {:?}", c.tag, i.model));
        }
    }
    errors
}

/// Whether to ask before installing: warnings, and no `--yes`.
pub fn needs_confirmation(warnings: &[String], ignore_warnings: bool) -> bool {
    !warnings.is_empty() && !ignore_warnings
}

/// What to tell the user when an install stops after E0.
pub fn restart_hint() -> &'static str {
    "The RC1 has a built-in battery: unplugging USB will NOT restart it, and the power button only asks the \
firmware to turn off. Leave it plugged in and run the same `ikarosu-rc1 flash` again: it finds Topre's updater \
(`ikarosu-rc1 list` shows it) and installs without E0. To return to stock: `ikarosu-rc1 flash vendor/C1HJ_verA012.rfb`."
}

fn poll<T>(
    bus: &mut dyn Bus,
    wait: Duration,
    step: Duration,
    mut f: impl FnMut(&mut dyn Bus, Vec<Port>) -> Option<T>,
) -> Option<T> {
    let clock = bus.clock();
    let end = clock.now() + wait;
    loop {
        if let Ok(ports) = bus.ports() {
            if let Some(t) = f(bus, ports) {
                return Some(t);
            }
        }
        if clock.now() >= end {
            return None;
        }
        clock.sleep(step);
    }
}

fn wait_gone(bus: &mut dyn Bus, path: &str, wait: Duration, step: Duration) -> Result<()> {
    poll(bus, wait, step, |_, ports| (!ports.iter().any(|p| p.path == path)).then_some(()))
        .ok_or_else(|| anyhow!("the keyboard did not restart within {} s", wait.as_secs()))
}

/// Topre's updater: a Topre vendor interface that isn't one of `others`, on the RC1 JIS's PID or a PID no model claims.
fn wait_for_updater(bus: &mut dyn Bus, others: &[String], waits: &Waits) -> Result<(Proto, Port)> {
    poll(bus, waits.updater, waits.poll, |bus, ports| {
        let c: Vec<Port> = ports
            .into_iter()
            .filter(|p| p.vid == TOPRE_VID && !others.contains(&p.path))
            .filter(|p| p.pid == PID_JIS || p.model() == PortModel::OtherTopre)
            .collect();
        match c.len() {
            0 => None,
            1 => bus.open(&c[0]).ok().map(|l| Ok((Proto::new(l, bus.clock()), c[0].clone()))),
            _ => Some(Err(anyhow!("more than one Topre device appeared after E0; unplug the others and run again"))),
        }
    })
    .unwrap_or_else(|| Err(anyhow!("Topre's updater did not appear within {} s", waits.updater.as_secs())))
}

/// The application back: RC1 JIS PID, not one of `others`, answering `C1` 0 and `02`.
fn wait_for_app(bus: &mut dyn Bus, others: &[String], waits: &Waits) -> Result<Rc1> {
    poll(bus, waits.app, waits.poll, |bus, ports| {
        let p = ports.into_iter().find(|p| p.pid == PID_JIS && p.vid == TOPRE_VID && !others.contains(&p.path))?;
        let r = device::identify(bus, &p);
        (r.running == Some(Running::Application) && r.info.is_some()).then_some(r)
    })
    .ok_or_else(|| anyhow!("the keyboard did not come back as the application within {} s", waits.app.as_secs()))
}

/// E1–E3 to Topre's updater, with progress.
pub fn send_to_updater(p: &Proto, img: &[u8], mut progress: impl FnMut(usize, usize)) -> Result<()> {
    let status = p.firmup_start(&rfb::e1_payload(img)).context("E1 (start update)")?;
    if status != 0 {
        bail!(
            "E1 refused (status {status}): the device did not take the update. If it is the application (A0.12 \
             refuses E1), Topre's updater did not start"
        );
    }
    let stream = &img[2..];
    let mut sent = 0;
    for (i, chunk) in stream.chunks(E2_CHUNK).enumerate() {
        p.firmup_send(i as u16, chunk).with_context(|| format!("E2 block {i} (stream offset {:#x})", i * E2_CHUNK))?;
        sent += chunk.len();
        progress(sent, stream.len());
    }
    p.firmup_end().context("E3 (finish update)")?;
    Ok(())
}

/// Install `img` (already checked) on `target` and return what came back.
pub fn install(bus: &mut dyn Bus, target: &Rc1, img: &[u8], waits: &Waits) -> Result<Rc1> {
    if target.port.model() != PortModel::Rc1Jis || target.port.pid == PID_US {
        bail!("not an RC1 JIS: {}", target.port.id());
    }
    if target.running.is_none() {
        bail!("couldn't open the keyboard's vendor interface ({}); nothing was sent", target.port.id());
    }
    // Every other Topre interface now on the bus: never a candidate later.
    let others: Vec<String> = bus.ports()?.into_iter().map(|p| p.path).filter(|p| *p != target.port.path).collect();

    let mut e0 = false;
    if target.running == Some(Running::Application) {
        let p = Proto::new(bus.open(&target.port)?, bus.clock());
        if p.answers_rom_after_session()? {
            p.firmup_enter().context("E0 (hand over to Topre's updater)")?;
            e0 = true;
        }
    }
    if e0 {
        println!("E0 accepted; waiting for the keyboard to restart into Topre's updater (A0.12: ~5 s)...");
        wait_gone(bus, &target.port.path, waits.gone_after_e0, waits.poll).map_err(stuck)?;
    } else {
        println!("Topre's updater is already running (an earlier install stopped?): no E0");
    }

    let (updater, seen) = wait_for_updater(bus, &others, waits).map_err(stuck)?;
    println!(
        "found Topre's updater ({}){}",
        seen.id(),
        if seen.pid != target.port.pid { " (on its own PID)" } else { "" }
    );
    let mut last = usize::MAX;
    send_to_updater(&updater, img, |sent, total| {
        let pct = sent * 100 / total;
        if pct != last {
            last = pct;
            print!("\r  writing {pct:3}%");
            let _ = std::io::stdout().flush();
        }
    })
    .map_err(|e| {
        println!();
        stuck(e)
    })?;
    println!("\r  writing 100%  done");
    drop(updater);

    println!("waiting for the keyboard to restart...");
    let _ = wait_gone(bus, &seen.path, waits.gone_after_e3, waits.poll);
    wait_for_app(bus, &others, waits).map_err(stuck)
}

fn stuck(e: anyhow::Error) -> anyhow::Error {
    eprintln!();
    eprintln!("{}", restart_hint());
    e
}

impl Proto {
    /// openrealforce's opening: `01 00`, `02`, then whether `C1` 0 answers. The session start and `02` must
    /// succeed when the application runs.
    fn answers_rom_after_session(&self) -> Result<bool> {
        self.session(false).context("0x01 (session start)")?;
        let info = self.info().context("0x02 (device info)")?;
        if !info.model.starts_with("C1HJ") {
            bail!("the keyboard reports {:?}, not an RC1 JIS (C1HJ)", info.model);
        }
        Ok(self.answers_rom())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::device::Clock;
    use crate::device::{discover, select};
    use crate::proto::{CMD_FIRMUP_END, CMD_FIRMUP_MODE, CMD_FIRMUP_SEND, CMD_FIRMUP_START};
    use crate::rfb::tests::ikarosu_image;
    use crate::virt::{FakeBus, Mode};

    fn cmds(log: &[(Mode, Vec<u8>)], mode: Mode) -> Vec<u8> {
        log.iter().filter(|(m, _)| *m == mode).map(|(_, b)| b[2]).collect()
    }

    fn target(bus: &mut FakeBus, unit: Option<&str>) -> Rc1 {
        let all = discover(bus).unwrap();
        select(&all, unit).unwrap()
    }

    #[test]
    fn install_from_application() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        let t = target(&mut bus, None);
        assert_eq!(t.unit.as_deref(), Some("UNIT0001"));
        assert_eq!(t.running, Some(Running::Application));
        assert_eq!(t.info.as_ref().unwrap().model, "C1HJ53");
        kb.borrow_mut().log.clear();

        let img = ikarosu_image(1);
        let back = install(&mut bus, &t, &img, &WAITS).unwrap();
        assert_eq!(back.info.as_ref().unwrap().version, [0x0A, 0, 0, 1]);
        assert_eq!(back.running, Some(Running::Application));
        assert_eq!(back.unit.as_deref(), Some("UNIT0001"));

        let k = kb.borrow();
        // To the application: openrealforce's opening, then E0; afterwards only the read-only identification.
        let app = cmds(&k.log, Mode::Application);
        assert_eq!(&app[..4], &[0x01, 0x02, 0xC1, CMD_FIRMUP_MODE]);
        assert_eq!(&app[4..], &[0x01, 0x02, 0xC1, 0xC1, 0x01]);
        // To the updater: E1, 2301 × E2, E3 and nothing else.
        let upd = cmds(&k.log, Mode::Updater);
        assert_eq!(upd.len(), 1 + 2301 + 1);
        assert_eq!(upd[0], CMD_FIRMUP_START);
        assert!(upd[1..2302].iter().all(|&c| c == CMD_FIRMUP_SEND));
        assert_eq!(upd[2302], CMD_FIRMUP_END);
    }

    #[test]
    fn wire_bytes_match_the_spec() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        let t = target(&mut bus, None);
        let img = ikarosu_image(1);
        install(&mut bus, &t, &img, &WAITS).unwrap();
        let k = kb.borrow();
        let upd: Vec<&Vec<u8>> = k.log.iter().filter(|(m, _)| *m == Mode::Updater).map(|(_, b)| b).collect();
        let mut e1 = vec![0xAA, 0xAA, 0xE1, 0x00, 0x08];
        e1.extend_from_slice(&rfb::e1_payload(&img));
        assert_eq!(upd[0], &e1);
        // E2 block 5: AA AA E2 00 3B 05 00 + 57 stream bytes.
        assert_eq!(&upd[6][..7], &[0xAA, 0xAA, 0xE2, 0x00, 0x3B, 0x05, 0x00]);
        assert_eq!(&upd[6][7..], &img[2 + 5 * 57..2 + 6 * 57]);
        // The last block (2300) carries 2 bytes: payload length 4.
        assert_eq!(&upd[2301][..7], &[0xAA, 0xAA, 0xE2, 0x00, 0x04, 0xFC, 0x08]);
        assert_eq!(upd[2302], &vec![0xAA, 0xAA, 0xE3, 0x00, 0x00]);
    }

    #[test]
    fn already_in_updater_skips_e0() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().mode = Mode::Updater;
        let t = target(&mut bus, None);
        assert_eq!(t.running, Some(Running::Updater));
        assert_eq!(t.unit, None);
        assert!(t.describe().contains("updater"));
        let back = install(&mut bus, &t, &ikarosu_image(2), &WAITS).unwrap();
        assert_eq!(back.info.unwrap().version, [0x0A, 0, 0, 2]);
        assert!(!kb.borrow().log.iter().any(|(_, b)| b[2] == CMD_FIRMUP_MODE));
    }

    #[test]
    fn updater_that_talks_and_has_its_own_pid() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().updater_talks = true;
        kb.borrow_mut().pid_updater = 0x0313;
        let t = target(&mut bus, None);
        let back = install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap();
        assert_eq!(back.port.pid, PID_JIS);
        // Nothing but E1–E3 went to the updater.
        let upd = cmds(&kb.borrow().log, Mode::Updater);
        assert!(upd.iter().all(|&c| (0xE1..=0xE3).contains(&c)));
    }

    #[test]
    fn slow_reset_still_within_15_s() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().e0_delay = Duration::from_secs(10);
        let t = target(&mut bus, None);
        assert!(install(&mut bus, &t, &ikarosu_image(1), &WAITS).is_ok());
    }

    #[test]
    fn e0_without_reset_fails_before_e1() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().ignore_e0 = true;
        let t = target(&mut bus, None);
        let e = install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap_err();
        assert!(e.to_string().contains("did not restart"));
        assert!(!kb.borrow().log.iter().any(|(_, b)| b[2] == CMD_FIRMUP_START));
    }

    #[test]
    fn e1_refused() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().refuse_e1 = true;
        let t = target(&mut bus, None);
        let e = install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap_err();
        assert!(format!("{e:#}").contains("E1 refused"));
        assert!(!kb.borrow().log.iter().any(|(_, b)| b[2] == CMD_FIRMUP_SEND));
        assert_eq!(kb.borrow().mode, Mode::Updater); // stays in the updater: run flash again
    }

    #[test]
    fn bad_echo_stops() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().bad_echo_at = Some(100);
        let t = target(&mut bus, None);
        let e = install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap_err();
        assert!(format!("{e:#}").contains("echo"));
        assert!(!kb.borrow().log.iter().any(|(_, b)| b[2] == CMD_FIRMUP_END));
        // Running flash again from the updater finishes the job.
        let t = target(&mut bus, None);
        kb.borrow_mut().bad_echo_at = None;
        assert!(install(&mut bus, &t, &ikarosu_image(1), &WAITS).is_ok());
    }

    #[test]
    fn updater_rejects_a_corrupt_image() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        let t = target(&mut bus, None);
        let mut img = ikarosu_image(1);
        img[5000] ^= 1; // never passes `check`; the updater's own check refuses it at E3
        let e = install(&mut bus, &t, &img, &WAITS).unwrap_err();
        assert!(format!("{e:#}").contains("E3"));
        assert_eq!(kb.borrow().mode, Mode::Updater);
    }

    #[test]
    fn app_never_back() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().never_returns = true;
        let t = target(&mut bus, None);
        let start = bus.clock.now();
        let e = install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap_err();
        assert!(e.to_string().contains("did not come back"));
        assert!(bus.clock.now() - start >= Duration::from_secs(60));
    }

    #[test]
    fn a_second_rc1_is_never_touched() {
        let mut bus = FakeBus::new();
        let a = bus.add("UNITAAAA");
        let b = bus.add("UNITBBBB");
        let all = discover(&mut bus).unwrap();
        assert!(select(&all, None).is_err());
        let t = select(&all, Some("UNITBBBB")).unwrap();
        a.borrow_mut().log.clear();
        let back = install(&mut bus, &t, &ikarosu_image(3), &WAITS).unwrap();
        assert_eq!(back.unit.as_deref(), Some("UNITBBBB"));
        assert!(a.borrow().log.is_empty());
        assert_eq!(a.borrow().app_version, rfb::A012);
        assert_eq!(b.borrow().app_version, [0x0A, 0, 0, 3]);
    }

    #[test]
    fn us_and_other_topre_ports_get_nothing() {
        let mut bus = FakeBus::new();
        bus.add("UNIT0001");
        let us = Port { vid: TOPRE_VID, pid: PID_US, product: "REALFORCE C1H".into(), path: "us".into() };
        let other = Port { vid: TOPRE_VID, pid: 0x0322, product: "X1P".into(), path: "x1p".into() };
        bus.silent_ports = vec![us.clone(), other];
        let all = discover(&mut bus).unwrap();
        assert_eq!(all.len(), 3);
        assert!(all[1].describe().contains("not supported"));
        let t = select(&all, None).unwrap();
        install(&mut bus, &t, &ikarosu_image(1), &WAITS).unwrap();
        assert_eq!(bus.silent_opens.get(), 0);
        // A US target is an error, never a warning.
        let us_rc1 = Rc1 { port: us, info: None, running: None, unit: None };
        let c = rfb::check(&ikarosu_image(1), None);
        assert!(!target_errors(&c, &us_rc1).is_empty());
        assert!(install(&mut bus, &us_rc1, &ikarosu_image(1), &WAITS).is_err());
    }

    #[test]
    fn wrong_model_is_refused_before_e0() {
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().model = *b"C1HK53\x13\x03";
        let t = target(&mut bus, None);
        let c = rfb::check(&ikarosu_image(1), None);
        assert!(target_errors(&c, &t).iter().any(|e| e.contains("C1HK53")));
        // Even if called anyway, install stops before E0.
        assert!(install(&mut bus, &t, &ikarosu_image(1), &WAITS).is_err());
        assert!(!kb.borrow().log.iter().any(|(_, b)| b[2] == CMD_FIRMUP_MODE));
    }

    #[test]
    fn warnings_need_a_yes() {
        let c = rfb::check(&ikarosu_image(1), None);
        assert!(needs_confirmation(&c.warnings, false));
        assert!(!needs_confirmation(&c.warnings, true));
        assert!(!needs_confirmation(&[], false));
    }

    #[test]
    fn back_to_stock() {
        // An ikarosu-rc1 keyboard takes an A0.12-versioned image the same way (CONNECT's other way back aside).
        let mut bus = FakeBus::new();
        let kb = bus.add("UNIT0001");
        kb.borrow_mut().app_version = [0x0A, 0, 0, 1];
        let t = target(&mut bus, None);
        assert!(t.describe().contains("ikarosu-rc1 A0.01"));
        let stock = rfb::pack(&crate::rfb::tests::app(90_000), rfb::TAG_JIS, rfb::A012).unwrap();
        let back = install(&mut bus, &t, &stock, &WAITS).unwrap();
        assert!(back.describe().contains("Topre's stock A0.12"));
    }
}
