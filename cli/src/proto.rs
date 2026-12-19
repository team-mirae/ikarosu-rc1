//! Topre's vendor protocol on the RC1 (docs/spec/vendor-protocol.md): 64-byte reports on interface 2.
//!
//! Request: `AA AA <cmd> <param> <len> <payload...>`; reply: `55 55 <cmd> <status> <x> <len> <payload...>`.
//!
//! Only what the CLI needs, and nothing that writes settings: `01` session, `02` device info, `C1` ROM block read,
//! and the update `E0`–`E3`. There is deliberately no `C0` (save/revert) or `C2` (ROM write) here.
//!
//! Adapted from openrealforce (openhhkb `cli/src/realforce/proto.rs`, CC0), whose E0–E3 sequence re-flashed A0.12
//! on our RC1 on 2026-12-20.

use crate::device::{Clock, Link};
use anyhow::{bail, Result};
use std::cell::RefCell;
use std::rc::Rc;
use std::time::Duration;

const REQ: [u8; 2] = [0xAA, 0xAA];
const REPLY: [u8; 2] = [0x55, 0x55];
const TIMEOUT_MS: u64 = 3000;

pub const CMD_SESSION: u8 = 0x01;
pub const CMD_INFO: u8 = 0x02;
pub const CMD_ROM_READ: u8 = 0xC1;
pub const CMD_FIRMUP_MODE: u8 = 0xE0;
pub const CMD_FIRMUP_START: u8 = 0xE1;
pub const CMD_FIRMUP_SEND: u8 = 0xE2;
pub const CMD_FIRMUP_END: u8 = 0xE3;

pub const BLOCK: usize = 32;
pub const ROM_BLOCKS: u8 = 192;
/// ROM block 2: factory data, where a unit number may be.
pub const UNIT_BLOCK: u8 = 2;
/// Stream bytes per E2 block.
pub const E2_CHUNK: usize = 57;

/// The `02` reply: the model name (printable part of 8 bytes, "C1HJ53" on our unit) and the 4 version bytes.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Info {
    pub model: String,
    pub version: [u8; 4],
}

/// Timeouts of the update, as openrealforce's tested path (ms).
#[derive(Debug, Clone, Copy)]
pub struct UpdateTimeouts {
    pub e0: u64,
    pub e1: u64,
    pub e2: u64,
    pub e3: u64,
}

pub const UPDATE_TIMEOUTS: UpdateTimeouts = UpdateTimeouts { e0: 3000, e1: 30_000, e2: 5000, e3: 60_000 };

pub struct Proto {
    link: RefCell<Box<dyn Link>>,
    clock: Rc<dyn Clock>,
}

impl Proto {
    pub fn new(link: Box<dyn Link>, clock: Rc<dyn Clock>) -> Proto {
        Proto { link: RefCell::new(link), clock }
    }

    /// Sends a request and waits for the reply to the same command. Returns (status, payload).
    pub fn transact(&self, cmd: u8, param: u8, data: &[u8], timeout_ms: u64) -> Result<(u8, Vec<u8>)> {
        if data.len() > 59 {
            bail!("request payload too long ({} bytes)", data.len());
        }
        let mut body = vec![REQ[0], REQ[1], cmd, param, data.len() as u8];
        body.extend_from_slice(data);
        let mut link = self.link.borrow_mut();
        link.write(&body)?;
        let deadline = self.clock.now() + Duration::from_millis(timeout_ms);
        loop {
            let left = deadline.saturating_sub(self.clock.now());
            if left.is_zero() {
                bail!("no reply to 0x{cmd:02x} within {timeout_ms} ms");
            }
            if let Some(buf) = link.read(left)? {
                if buf[0..2] == REPLY && buf[2] == cmd {
                    let len = (buf[5] as usize).min(58);
                    return Ok((buf[3], buf[6..6 + len].to_vec()));
                }
            }
        }
    }

    /// Like `transact`, but a non-zero status is an error.
    pub fn request(&self, cmd: u8, data: &[u8], timeout_ms: u64) -> Result<Vec<u8>> {
        let (status, payload) = self.transact(cmd, 0x00, data, timeout_ms)?;
        if status != 0 {
            bail!("keyboard refused 0x{cmd:02x} (status {status})");
        }
        Ok(payload)
    }

    /// `01` with 0 (session start, as REALFORCE CONNECT on connect) or 1 (end).
    pub fn session(&self, end: bool) -> Result<()> {
        self.request(CMD_SESSION, &[end as u8], TIMEOUT_MS)?;
        Ok(())
    }

    pub fn info(&self) -> Result<Info> {
        let d = self.request(CMD_INFO, &[], TIMEOUT_MS)?;
        if d.len() < 12 {
            bail!("short device-info reply ({} bytes)", d.len());
        }
        let model = d[..8].iter().take_while(|&&b| (0x20..0x7F).contains(&b)).map(|&b| b as char).collect();
        Ok(Info { model, version: d[8..12].try_into().unwrap() })
    }

    pub fn rom_read(&self, block: u8) -> Result<[u8; BLOCK]> {
        if block >= ROM_BLOCKS {
            bail!("ROM block {block} out of range (0-{})", ROM_BLOCKS - 1);
        }
        let d = self.request(CMD_ROM_READ, &[block], TIMEOUT_MS)?;
        if d.len() != BLOCK {
            bail!("ROM block {block}: got {} bytes, expected {BLOCK}", d.len());
        }
        Ok(d.try_into().unwrap())
    }

    /// Whether the application is answering: `C1` 0 with status 0 and 32 bytes. Topre's updater doesn't serve it.
    pub fn answers_rom(&self) -> bool {
        self.rom_read(0).is_ok()
    }

    /// E0: the application writes its boot record and resets into Topre's updater (A0.12: ~5 s later).
    pub fn firmup_enter(&self) -> Result<()> {
        self.request(CMD_FIRMUP_MODE, &[], UPDATE_TIMEOUTS.e0)?;
        Ok(())
    }

    /// E1: stream size and CRC (`rfb::e1_payload`). Returns the status: 0 = accepted (A0.12 itself answers 1).
    pub fn firmup_start(&self, payload: &[u8; 8]) -> Result<u8> {
        Ok(self.transact(CMD_FIRMUP_START, 0x00, payload, UPDATE_TIMEOUTS.e1)?.0)
    }

    /// E2: block number (LE16) + up to 57 bytes; the reply must echo the block number, as CONNECT requires.
    pub fn firmup_send(&self, block_no: u16, chunk: &[u8]) -> Result<()> {
        if chunk.len() > E2_CHUNK {
            bail!("firmware block payload must be <= {E2_CHUNK} bytes");
        }
        let mut p = Vec::with_capacity(2 + chunk.len());
        p.extend_from_slice(&block_no.to_le_bytes());
        p.extend_from_slice(chunk);
        let d = self.request(CMD_FIRMUP_SEND, &p, UPDATE_TIMEOUTS.e2)?;
        if d.len() < 2 || u16::from_le_bytes([d[0], d[1]]) != block_no {
            bail!("E2 block {block_no}: the reply does not echo the block number");
        }
        Ok(())
    }

    /// E3: the updater checks the image and restarts into the application.
    pub fn firmup_end(&self) -> Result<()> {
        self.request(CMD_FIRMUP_END, &[], UPDATE_TIMEOUTS.e3)?;
        Ok(())
    }
}
