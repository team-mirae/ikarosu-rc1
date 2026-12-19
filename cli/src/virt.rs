//! Virtual RC1s, so nothing has to touch a real keyboard to try the CLI.
//!
//! `IKAROSU_RC1_VIRTUAL` replaces the USB bus (hidapi is then not opened at all):
//!
//! - `builtin`, `builtin:updater`, `builtin:ikarosu`: [`FakeRc1`], an in-process RC1 that answers as the specs say
//!   (vendor-protocol.md, updater-handoff.md): A0.12 (or ikarosu-rc1 A0.01) as the application, `E0` resets it into
//!   Topre's updater on the same VID:PID about 5 s later, the updater takes `E1`–`E3`, checks the image the way the
//!   spec's model does and restarts into it. Time is simulated, so a whole install takes no real time. The tests use
//!   the same fake, with fault knobs.
//! - anything else: a command line speaking openrealforce's virtual-keyboard protocol (JSON lines on stdin/stdout),
//!   e.g. `python3 ../openhhkb/tools/responder/pipe.py realforce-rc1-jis --fast`.

use crate::device::{Bus, Clock, Link, Port, RealClock, PID_JIS, TOPRE_VID};
use crate::proto::{
    CMD_FIRMUP_END, CMD_FIRMUP_MODE, CMD_FIRMUP_SEND, CMD_FIRMUP_START, CMD_INFO, CMD_ROM_READ, CMD_SESSION,
};
use crate::rfb::{crc16, A012, APP_SIZE};
use anyhow::{anyhow, bail, Context, Result};
use std::cell::{Cell, RefCell};
use std::collections::VecDeque;
use std::io::{BufRead, BufReader, Write};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::rc::Rc;
use std::time::Duration;

/// Simulated time: sleeping and waiting for a reply only move it forward.
#[derive(Default)]
pub struct FakeClock(Cell<Duration>);

impl Clock for FakeClock {
    fn now(&self) -> Duration {
        self.0.get()
    }
    fn sleep(&self, d: Duration) {
        self.0.set(self.0.get() + d)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Mode {
    Application,
    Updater,
}

/// One simulated RC1 JIS.
pub struct FakeRc1 {
    clock: Rc<dyn Clock>,
    pub name: String,
    pub mode: Mode,
    gen: u64,
    /// A pending reset: off the bus at .0, back at .1 as .2.
    reset: Option<(Duration, Duration, Mode)>,
    /// The `02` model bytes ("C1HJ53" + 13 03 on our unit).
    pub model: [u8; 8],
    pub app_version: [u8; 4],
    pub unit_block: [u8; 32],
    pub pid_updater: u16,
    /// E0 to leaving the bus (A0.12 emulated: ~4.8 s; hardware possibly up to 10 s).
    pub e0_delay: Duration,
    pub off_time: Duration,
    // The updater's state.
    expect: Option<(usize, u16)>,
    next_block: u16,
    stream: Vec<u8>,
    // Knobs for the tests.
    /// The updater answers 01 and 02 (02 with a B version) and refuses C1; false: it ignores them.
    pub updater_talks: bool,
    pub refuse_e1: bool,
    pub bad_echo_at: Option<u16>,
    /// A0.12 acks E0 but never resets.
    pub ignore_e0: bool,
    /// After E3 the keyboard never comes back.
    pub never_returns: bool,
    /// Every request body received, with the mode that got it.
    pub log: Vec<(Mode, Vec<u8>)>,
}

impl FakeRc1 {
    pub fn new(clock: Rc<dyn Clock>, name: &str) -> FakeRc1 {
        let mut unit_block = [0u8; 32];
        unit_block[2..2 + name.len().min(20)].copy_from_slice(&name.as_bytes()[..name.len().min(20)]);
        FakeRc1 {
            clock,
            name: name.to_string(),
            mode: Mode::Application,
            gen: 0,
            reset: None,
            model: *b"C1HJ53\x13\x03",
            app_version: A012,
            unit_block,
            pid_updater: PID_JIS,
            e0_delay: Duration::from_millis(4800),
            off_time: Duration::from_millis(1200),
            expect: None,
            next_block: 0,
            stream: Vec::new(),
            updater_talks: false,
            refuse_e1: false,
            bad_echo_at: None,
            ignore_e0: false,
            never_returns: false,
            log: Vec::new(),
        }
    }

    fn tick(&mut self) {
        if let Some((_, on, next)) = self.reset {
            if self.clock.now() >= on {
                self.mode = next;
                self.gen += 1;
                self.reset = None;
            }
        }
    }

    fn present(&mut self) -> bool {
        self.tick();
        self.reset.is_none_or(|(off, _, _)| self.clock.now() < off)
    }

    fn port(&mut self) -> Option<Port> {
        if !self.present() {
            return None;
        }
        let pid = if self.mode == Mode::Updater { self.pid_updater } else { PID_JIS };
        let product = if self.mode == Mode::Updater { "REALFORCE C1H (updater)" } else { "REALFORCE C1H" };
        Some(Port { vid: TOPRE_VID, pid, product: product.into(), path: format!("virtual:{}/{}", self.name, self.gen) })
    }

    fn restart_into(&mut self, mode: Mode, after: Duration) {
        let off = self.clock.now() + after;
        let on = if self.never_returns && mode == Mode::Application { Duration::MAX } else { off + self.off_time };
        self.reset = Some((off, on, mode));
    }

    /// The replies to one request body, or an error when the device is gone (reset since `gen`).
    fn request(&mut self, gen: u64, body: &[u8]) -> Result<Vec<[u8; 64]>> {
        if !self.present() || gen != self.gen {
            bail!("device disconnected");
        }
        if body.len() < 5 || body[0..2] != [0xAA, 0xAA] {
            return Ok(vec![]);
        }
        self.log.push((self.mode, body.to_vec()));
        let (cmd, len) = (body[2], body[4] as usize);
        let data = &body[5..(5 + len).min(body.len())];
        let reply = |status: u8, payload: &[u8]| {
            let mut r = [0u8; 64];
            r[..6].copy_from_slice(&[0x55, 0x55, cmd, status, 0, payload.len() as u8]);
            r[6..6 + payload.len()].copy_from_slice(payload);
            vec![r]
        };
        Ok(match self.mode {
            Mode::Application => match cmd {
                CMD_SESSION => reply(0, &[]),
                CMD_INFO => {
                    let mut p = self.model.to_vec();
                    p.extend_from_slice(&self.app_version);
                    reply(0, &p)
                }
                CMD_ROM_READ => {
                    let block = data.first().copied().unwrap_or(0);
                    let mut p = [0u8; 32];
                    match block {
                        0 => p[..8].copy_from_slice(&self.model),
                        2 => p = self.unit_block,
                        _ => {}
                    }
                    reply(0, &p)
                }
                CMD_FIRMUP_MODE => {
                    if !self.ignore_e0 {
                        self.restart_into(Mode::Updater, self.e0_delay);
                    }
                    reply(0, &[])
                }
                _ => reply(1, &[]), // A0.12 refuses E1–E3 (and anything it doesn't know)
            },
            Mode::Updater => match cmd {
                CMD_SESSION if self.updater_talks => reply(0, &[]),
                CMD_INFO if self.updater_talks => {
                    let mut p = self.model.to_vec();
                    p.extend_from_slice(&[0x0B, 0, 0, 1]);
                    reply(0, &p)
                }
                CMD_FIRMUP_START => {
                    if self.refuse_e1 || data.len() < 8 {
                        return Ok(reply(1, &[]));
                    }
                    let size = u32::from_le_bytes(data[0..4].try_into().unwrap()) as usize;
                    let crc = u32::from_le_bytes(data[4..8].try_into().unwrap());
                    self.expect = Some((size, crc as u16));
                    self.next_block = 0;
                    self.stream.clear();
                    self.app_version = [0xFF; 4]; // the application region is erased now
                    self.clock.sleep(Duration::from_millis(1400));
                    reply(0, &[])
                }
                CMD_FIRMUP_SEND => {
                    let n = u16::from_le_bytes([data[0], data[1]]);
                    if self.expect.is_none() || n != self.next_block {
                        return Ok(reply(1, &[]));
                    }
                    self.stream.extend_from_slice(&data[2..]);
                    self.next_block += 1;
                    let echo = if self.bad_echo_at == Some(n) { n.wrapping_add(1) } else { n };
                    reply(0, &echo.to_le_bytes())
                }
                CMD_FIRMUP_END => {
                    let Some((size, crc)) = self.expect else { return Ok(reply(1, &[])) };
                    let s = &self.stream;
                    let ok = s.len() == size
                        && size == APP_SIZE + 0x1E
                        && crc16(s) == crc
                        && crc16(&s[2..2 + APP_SIZE]) == u16::from_le_bytes([s[0], s[1]])
                        && &s[0x20002..0x20006] == b"FMT2"
                        && &s[0x2000E..0x20012] == b"C1HJ";
                    if !ok {
                        return Ok(reply(1, &[]));
                    }
                    self.app_version = s[0x20016..0x2001A].try_into().unwrap();
                    self.expect = None;
                    self.restart_into(Mode::Application, Duration::from_millis(300));
                    reply(0, &[])
                }
                _ if self.updater_talks => reply(1, &[]),
                _ => vec![], // silent
            },
        })
    }
}

/// A bus with fake RC1s, plus ports nobody answers on (a US RC1, another Topre device).
pub struct FakeBus {
    pub clock: Rc<FakeClock>,
    pub kbs: Vec<Rc<RefCell<FakeRc1>>>,
    pub silent_ports: Vec<Port>,
    /// How often a silent port was opened (it must never be).
    pub silent_opens: Rc<Cell<usize>>,
}

impl FakeBus {
    pub fn new() -> FakeBus {
        FakeBus { clock: Rc::new(FakeClock::default()), kbs: vec![], silent_ports: vec![], silent_opens: Rc::default() }
    }

    pub fn add(&mut self, name: &str) -> Rc<RefCell<FakeRc1>> {
        let kb = Rc::new(RefCell::new(FakeRc1::new(self.clock.clone(), name)));
        self.kbs.push(kb.clone());
        kb
    }

    /// `builtin`, `builtin:updater` or `builtin:ikarosu`.
    pub fn builtin(spec: &str) -> Result<FakeBus> {
        let mut bus = FakeBus::new();
        let kb = bus.add("VIRTUAL1");
        match spec.strip_prefix("builtin").unwrap_or(spec) {
            "" => {}
            ":updater" => kb.borrow_mut().mode = Mode::Updater,
            ":ikarosu" => kb.borrow_mut().app_version = [0x0A, 0, 0, 1],
            other => bail!("IKAROSU_RC1_VIRTUAL=builtin{other}: use builtin, builtin:updater or builtin:ikarosu"),
        }
        Ok(bus)
    }
}

impl Bus for FakeBus {
    fn ports(&mut self) -> Result<Vec<Port>> {
        let mut out: Vec<Port> = self.kbs.iter().filter_map(|k| k.borrow_mut().port()).collect();
        out.extend(self.silent_ports.iter().cloned());
        Ok(out)
    }

    fn open(&mut self, p: &Port) -> Result<Box<dyn Link>> {
        for kb in &self.kbs {
            let port = kb.borrow_mut().port();
            if port.as_ref() == Some(p) {
                let gen = kb.borrow().gen;
                return Ok(Box::new(FakeLink {
                    kb: kb.clone(),
                    gen,
                    queue: VecDeque::new(),
                    clock: self.clock.clone(),
                }));
            }
        }
        if self.silent_ports.contains(p) {
            self.silent_opens.set(self.silent_opens.get() + 1);
            return Ok(Box::new(SilentLink(self.clock.clone())));
        }
        bail!("could not open {}: gone", p.id())
    }

    fn clock(&self) -> Rc<dyn Clock> {
        self.clock.clone()
    }
}

struct FakeLink {
    kb: Rc<RefCell<FakeRc1>>,
    gen: u64,
    queue: VecDeque<[u8; 64]>,
    clock: Rc<FakeClock>,
}

impl Link for FakeLink {
    fn write(&mut self, body: &[u8]) -> Result<()> {
        self.clock.sleep(Duration::from_millis(1)); // one USB frame each way
        let replies = self.kb.borrow_mut().request(self.gen, body)?;
        self.queue.extend(replies);
        Ok(())
    }

    fn read(&mut self, timeout: Duration) -> Result<Option<[u8; 64]>> {
        match self.queue.pop_front() {
            Some(r) => Ok(Some(r)),
            None => {
                self.clock.sleep(timeout);
                Ok(None)
            }
        }
    }
}

struct SilentLink(Rc<FakeClock>);

impl Link for SilentLink {
    fn write(&mut self, _: &[u8]) -> Result<()> {
        Ok(())
    }
    fn read(&mut self, timeout: Duration) -> Result<Option<[u8; 64]>> {
        self.0.sleep(timeout);
        Ok(None)
    }
}

// ---- openrealforce's virtual keyboard (tools/responder/pipe.py) ------------------------------------------------

pub struct PipeBus {
    _child: Child,
    io: Rc<RefCell<(ChildStdin, BufReader<ChildStdout>)>>,
    clock: Rc<dyn Clock>,
}

impl PipeBus {
    pub fn start(cmd: &str) -> Result<PipeBus> {
        let mut parts = cmd.split_whitespace();
        let prog = parts.next().ok_or_else(|| anyhow!("IKAROSU_RC1_VIRTUAL is empty"))?;
        let mut child = Command::new(prog)
            .args(parts)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::inherit())
            .spawn()
            .with_context(|| format!("starting {cmd:?}"))?;
        let stdin = child.stdin.take().unwrap();
        let stdout = BufReader::new(child.stdout.take().unwrap());
        Ok(PipeBus { _child: child, io: Rc::new(RefCell::new((stdin, stdout))), clock: Rc::new(RealClock::new()) })
    }
}

fn pipe_call(io: &RefCell<(ChildStdin, BufReader<ChildStdout>)>, msg: serde_json::Value) -> Result<serde_json::Value> {
    let mut io = io.borrow_mut();
    writeln!(io.0, "{msg}")?;
    io.0.flush()?;
    let mut line = String::new();
    if io.1.read_line(&mut line)? == 0 {
        bail!("the virtual keyboard's process exited");
    }
    Ok(serde_json::from_str(&line)?)
}

impl Bus for PipeBus {
    fn ports(&mut self) -> Result<Vec<Port>> {
        let v = pipe_call(&self.io, serde_json::json!({"op": "list"}))?;
        if !v["present"].as_bool().unwrap_or(false) {
            return Ok(vec![]);
        }
        Ok(vec![Port {
            vid: v["vid"].as_u64().unwrap_or(0) as u16,
            pid: v["pid"].as_u64().unwrap_or(0) as u16,
            product: format!("{} (virtual)", v["product"].as_str().unwrap_or("")),
            path: format!("pipe:{}", v["gen"].as_u64().unwrap_or(0)),
        }])
    }

    fn open(&mut self, p: &Port) -> Result<Box<dyn Link>> {
        let gen =
            p.path.strip_prefix("pipe:").and_then(|g| g.parse().ok()).ok_or_else(|| anyhow!("not a pipe port"))?;
        Ok(Box::new(PipeLink { io: self.io.clone(), gen, queue: VecDeque::new() }))
    }

    fn clock(&self) -> Rc<dyn Clock> {
        self.clock.clone()
    }
}

struct PipeLink {
    io: Rc<RefCell<(ChildStdin, BufReader<ChildStdout>)>>,
    gen: u64,
    queue: VecDeque<[u8; 64]>,
}

impl Link for PipeLink {
    fn write(&mut self, body: &[u8]) -> Result<()> {
        let hex: String = body.iter().map(|b| format!("{b:02x}")).collect();
        let v = pipe_call(&self.io, serde_json::json!({"op": "req", "gen": self.gen, "hex": hex}))?;
        if !v["ok"].as_bool().unwrap_or(false) {
            bail!("device disconnected ({})", v["error"].as_str().unwrap_or("?"));
        }
        for r in v["replies"].as_array().into_iter().flatten() {
            let s = r.as_str().unwrap_or("");
            let mut b = [0u8; 64];
            for (i, byte) in
                (0..s.len() / 2).filter_map(|i| u8::from_str_radix(&s[2 * i..2 * i + 2], 16).ok()).enumerate()
            {
                if i < 64 {
                    b[i] = byte;
                }
            }
            self.queue.push_back(b);
        }
        Ok(())
    }

    fn read(&mut self, timeout: Duration) -> Result<Option<[u8; 64]>> {
        match self.queue.pop_front() {
            Some(r) => Ok(Some(r)),
            None => {
                std::thread::sleep(timeout.min(Duration::from_millis(50)));
                Ok(None)
            }
        }
    }
}
