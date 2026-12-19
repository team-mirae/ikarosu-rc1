//! `.rfb` container checks for the REALFORCE RC1 (JIS), from docs/spec/updater-handoff.md ("The `.rfb` container").
//!
//! Layout (131,104 bytes): `[outer CRC-16 LE] [inner CRC-16 LE] [128 KiB application for 0x08010000, FF-padded]
//! ["FMT2" + 8 × FF] [model tag, '#'-padded: "C1HJ####"] [version, 4 bytes] [4 × FF]`. Both CRCs are
//! CRC-16/MCRF4XX (reflected 0x8408, init 0xFFFF, no final XOR): the outer one over `[2..]`, the inner one over the
//! application. Topre's updater gets everything after the outer CRC (the "stream").

use anyhow::{bail, Result};
use sha2::{Digest, Sha256};

pub const RFB_SIZE: usize = 0x20020; // 131,104
pub const APP_START: usize = 4;
/// The application region: 0x08010000-0x0802FFFF (128 KiB).
pub const APP_SIZE: usize = 0x20000;
pub const APP_END: usize = APP_START + APP_SIZE;
const APP_BASE: u32 = 0x0801_0000;
const FMT2: [u8; 12] = *b"FMT2\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF";
const TAG_AT: usize = APP_END + 12;
const VERSION_AT: usize = APP_END + 20;
const TAIL_AT: usize = APP_END + 24;
pub const TAG_JIS: &[u8; 8] = b"C1HJ####";
const TAG_US: &[u8; 8] = b"C1HK####";
/// Topre's A0.12 version bytes.
pub const A012: [u8; 4] = [0x0A, 0x00, 0x01, 0x02];
/// The official file, relative to the repository (git-ignored; your own copy from realforce.co.jp).
pub const OFFICIAL_FILE: &str = "vendor/C1HJ_verA012.rfb";
/// SHA-256 of Topre's official `C1HJ_verA012.rfb`.
pub const OFFICIAL_A012_SHA256: &str = "c959500a3523ed0dac42172104a1b0b749450c5623f5771c2feec2356ba78028";

pub fn crc16(data: &[u8]) -> u16 {
    let mut crc: u16 = 0xFFFF;
    for &b in data {
        crc ^= b as u16;
        for _ in 0..8 {
            crc = if crc & 1 != 0 { (crc >> 1) ^ 0x8408 } else { crc >> 1 };
        }
    }
    crc
}

pub fn sha256_hex(data: &[u8]) -> String {
    Sha256::digest(data).iter().map(|b| format!("{b:02x}")).collect()
}

/// A version as Topre prints it: `0a 00 01 02` -> "A0.12".
pub fn format_version(v: &[u8]) -> String {
    if v.len() < 4 {
        return String::new();
    }
    format!("{:X}{:x}.{:x}{:x}", v[0], v[1], v[2], v[3])
}

/// What firmware a version number names (REENGINEER.md, "Version `A0.0n`").
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Firmware {
    /// A0.12: Topre's stock application.
    StockA012,
    /// `0A 00 00 0n`, n ≥ 1: ikarosu-rc1 A0.0n.
    Ikarosu(u8),
    Other,
}

pub fn classify_version(v: [u8; 4]) -> Firmware {
    match v {
        A012 => Firmware::StockA012,
        [0x0A, 0x00, 0x00, n] if (1..=0x0F).contains(&n) => Firmware::Ikarosu(n),
        _ => Firmware::Other,
    }
}

#[derive(Debug, Clone, PartialEq)]
pub enum Kind {
    /// Topre's official A0.12, byte for byte.
    OfficialA012,
    /// A0.12 with some bytes changed (the rollout's first step: a repack Topre's updater must accept).
    RepackedA012 {
        changed: usize,
    },
    /// An ikarosu-rc1 build, A0.0n (by its version).
    Ikarosu(u8),
    Unknown,
}

#[derive(Debug, Clone)]
pub struct Checked {
    pub kind: Kind,
    /// The model tag without its '#' padding ("C1HJ").
    pub tag: String,
    pub version: [u8; 4],
    pub errors: Vec<String>,
    pub warnings: Vec<String>,
}

impl Checked {
    pub fn version_str(&self) -> String {
        format_version(&self.version)
    }

    pub fn label(&self) -> String {
        match &self.kind {
            Kind::OfficialA012 => "Topre's official A0.12".into(),
            Kind::RepackedA012 { changed } => format!("Topre's A0.12 with {changed} byte(s) changed (repacked)"),
            Kind::Ikarosu(n) => format!("ikarosu-rc1 build A0.0{n:x}"),
            Kind::Unknown => "unknown firmware".into(),
        }
    }
}

/// Application bytes in use: up to the last byte that isn't FF padding.
pub fn app_used(f: &[u8]) -> usize {
    let app = &f[APP_START.min(f.len())..APP_END.min(f.len())];
    app.iter().rposition(|&b| b != 0xFF).map_or(0, |i| i + 1)
}

/// Check a container on its own and, if `official` (Topre's A0.12, already verified) is given, against it.
pub fn check(f: &[u8], official: Option<&[u8]>) -> Checked {
    let mut errors = Vec::new();
    let mut warnings = Vec::new();
    let unknown =
        |errors| Checked { kind: Kind::Unknown, tag: String::new(), version: [0; 4], errors, warnings: vec![] };
    if f.len() != RFB_SIZE {
        errors.push(format!("size {} bytes, expected {RFB_SIZE} (REALFORCE RC1 container)", f.len()));
        return unknown(errors);
    }
    if f[APP_END..TAG_AT] != FMT2 {
        errors.push(format!("no \"FMT2\" footer at {APP_END:#x}: not an RC1 .rfb"));
        return unknown(errors);
    }
    let tag_bytes: [u8; 8] = f[TAG_AT..VERSION_AT].try_into().unwrap();
    let tag: String = tag_bytes.iter().map(|&b| b as char).collect::<String>().trim_end_matches('#').to_string();
    let version: [u8; 4] = f[VERSION_AT..TAIL_AT].try_into().unwrap();
    if &tag_bytes == TAG_US {
        errors
            .push("model tag C1HK: a firmware for the US RC1; ikarosu-rc1 installs on the JIS RC1 (C1HJ) only".into());
    } else if &tag_bytes != TAG_JIS {
        errors.push(format!("model tag {tag:?}, not C1HJ: not a firmware for the REALFORCE RC1 JIS"));
    }
    if f[TAIL_AT..] != [0xFF; 4] {
        errors.push("the footer's last 4 bytes are not FF".into());
    }
    let outer = u16::from_le_bytes([f[0], f[1]]);
    if outer != crc16(&f[2..]) {
        errors.push(format!("outer CRC {outer:#06x} doesn't match the contents ({:#06x})", crc16(&f[2..])));
    }
    let inner = u16::from_le_bytes([f[2], f[3]]);
    if inner != crc16(&f[APP_START..APP_END]) {
        errors.push(format!(
            "inner (application) CRC {inner:#06x} doesn't match ({:#06x})",
            crc16(&f[APP_START..APP_END])
        ));
    }
    if version[0] == 0x0B {
        errors.push(format!(
            "version {}: a version starting with B is how Topre's updater identifies itself (REALFORCE CONNECT \
             refuses such a keyboard)",
            format_version(&version)
        ));
    }
    // The vector table at 0x08010000: initial stack pointer in SRAM (64 KiB), reset handler a Thumb address in
    // the application region. A blank or misplaced image fails this.
    let sp = u32::from_le_bytes(f[APP_START..APP_START + 4].try_into().unwrap());
    let reset = u32::from_le_bytes(f[APP_START + 4..APP_START + 8].try_into().unwrap());
    if !(0x2000_0000..=0x2001_0000).contains(&sp) || sp & 3 != 0 {
        errors.push(format!("initial stack pointer {sp:#010x} is not in SRAM (0x20000000-0x20010000)"));
    }
    if !(APP_BASE..APP_BASE + APP_SIZE as u32).contains(&(reset & !1)) || reset & 1 == 0 {
        errors.push(format!("reset vector {reset:#010x} is not a Thumb address inside 0x08010000-0x0802FFFF"));
    }

    let kind = if sha256_hex(f) == OFFICIAL_A012_SHA256 {
        Kind::OfficialA012
    } else {
        match (classify_version(version), official) {
            (Firmware::Ikarosu(n), _) => Kind::Ikarosu(n),
            (Firmware::StockA012, Some(o)) if o.len() == RFB_SIZE => Kind::RepackedA012 {
                changed: f[APP_START..APP_END].iter().zip(&o[APP_START..APP_END]).filter(|(a, b)| a != b).count(),
            },
            _ => Kind::Unknown,
        }
    };
    match &kind {
        Kind::OfficialA012 => {}
        Kind::RepackedA012 { changed } => {
            warnings.push("not Topre's official firmware (SHA-256 differs from C1HJ_verA012.rfb)".into());
            warnings.push(format!(
                "Topre's A0.12 with {changed} application byte(s) changed: a repacked image, not a build"
            ));
        }
        Kind::Ikarosu(_) => {
            warnings.push("not Topre's official firmware (SHA-256 differs from C1HJ_verA012.rfb)".into());
        }
        Kind::Unknown => {
            warnings.push("not Topre's official firmware (SHA-256 differs from C1HJ_verA012.rfb)".into());
            warnings
                .push("not the official A0.12 and not an ikarosu-rc1 build (version A0.0n): contents unknown".into());
        }
    }
    if kind != Kind::OfficialA012 {
        if version[0] == 0x0A && u32::from_be_bytes(version) > u32::from_be_bytes(A012) {
            warnings.push(format!(
                "version {} is newer than A0.12: REALFORCE CONNECT won't install A0.12 over it (only this CLI can)",
                format_version(&version)
            ));
        } else if version[0] != 0x0A && version[0] != 0x0B {
            warnings.push(format!(
                "version {} doesn't start with A: REALFORCE CONNECT may not treat it as an application",
                format_version(&version)
            ));
        }
    }
    Checked { kind, tag, version, errors, warnings }
}

/// Pack an application (≤ 128 KiB, linked for 0x08010000) into an RC1 `.rfb` (updater-handoff.md, "Packing our
/// image"). The firmware's own build packs; this is the reference the tests check it against.
#[cfg_attr(not(test), allow(dead_code))]
pub fn pack(app: &[u8], tag: &[u8; 8], version: [u8; 4]) -> Result<Vec<u8>> {
    if app.len() > APP_SIZE {
        bail!("application is {} bytes, more than {APP_SIZE}", app.len());
    }
    let mut image = app.to_vec();
    image.resize(APP_SIZE, 0xFF);
    let mut out = vec![0u8; 4];
    out.extend_from_slice(&image);
    out.extend_from_slice(&FMT2);
    out.extend_from_slice(tag);
    out.extend_from_slice(&version);
    out.extend_from_slice(&[0xFF; 4]);
    let inner = crc16(&image);
    out[2..4].copy_from_slice(&inner.to_le_bytes());
    let outer = crc16(&out[2..]);
    out[0..2].copy_from_slice(&outer.to_le_bytes());
    Ok(out)
}

/// E1's payload: the stream's size (LE32) and its CRC-16 zero-extended (LE32). The stream is the file minus its
/// first two bytes.
pub fn e1_payload(f: &[u8]) -> [u8; 8] {
    let stream = &f[2..];
    let mut p = [0u8; 8];
    p[..4].copy_from_slice(&(stream.len() as u32).to_le_bytes());
    p[4..].copy_from_slice(&(crc16(stream) as u32).to_le_bytes());
    p
}

#[cfg(test)]
pub mod tests {
    use super::*;

    /// A synthetic application with a plausible vector table and some code bytes.
    pub fn app(len: usize) -> Vec<u8> {
        let mut a = vec![0u8; len.max(8)];
        a[0..4].copy_from_slice(&0x2001_0000u32.to_le_bytes());
        a[4..8].copy_from_slice(&0x0801_0101u32.to_le_bytes());
        for (i, b) in a.iter_mut().enumerate().skip(8) {
            *b = (i * 7 % 251) as u8;
        }
        a
    }

    pub fn ikarosu_image(n: u8) -> Vec<u8> {
        pack(&app(40_000), TAG_JIS, [0x0A, 0, 0, n]).unwrap()
    }

    #[test]
    fn crc_check_value() {
        assert_eq!(crc16(b"123456789"), 0x6F91);
    }

    #[test]
    fn spec_all_ff_vector() {
        // updater-handoff.md, test vectors: all-FF application, C1HJ####, 0A 00 00 01.
        let f = pack(&[], TAG_JIS, [0x0A, 0x00, 0x00, 0x01]).unwrap();
        assert_eq!(f.len(), 131_104);
        assert_eq!(u16::from_le_bytes([f[2], f[3]]), 0xF0B8);
        assert_eq!(u16::from_le_bytes([f[0], f[1]]), 0xDDEC);
        assert_eq!(&f[0x20004..0x20008], b"FMT2");
        assert_eq!(&f[0x20010..0x20018], b"C1HJ####");
        // A blank application has no vector table: packing works, installing is refused.
        let c = check(&f, None);
        assert!(c.errors.iter().any(|e| e.contains("stack pointer")));
        assert!(c.errors.iter().any(|e| e.contains("reset vector")));
        assert_eq!(app_used(&f), 0);
    }

    #[test]
    fn ikarosu_build_passes_with_warning() {
        let f = ikarosu_image(1);
        let c = check(&f, None);
        assert!(c.errors.is_empty(), "{:?}", c.errors);
        assert_eq!(c.kind, Kind::Ikarosu(1));
        assert_eq!(c.version_str(), "A0.01");
        assert_eq!(c.tag, "C1HJ");
        assert_eq!(c.label(), "ikarosu-rc1 build A0.01");
        assert_eq!(c.warnings.len(), 1);
        assert!(c.warnings[0].contains("not Topre's official"));
        assert_eq!(app_used(&f), 40_000);
    }

    #[test]
    fn errors() {
        let good = ikarosu_image(2);
        assert!(!check(&good[..RFB_SIZE - 1], None).errors.is_empty()); // size
        let mut us = pack(&app(100), TAG_US, [0x0A, 0, 0, 2]).unwrap();
        assert!(check(&us, None).errors.iter().any(|e| e.contains("US RC1")));
        us[0] ^= 1;
        assert_eq!(check(&us, None).errors.len(), 2); // US tag + outer CRC
        let x = pack(&app(100), b"X1P#####", [0x0A, 0, 0, 2]).unwrap();
        assert!(check(&x, None).errors.iter().any(|e| e.contains("not C1HJ")));
        let mut bad = good.clone();
        bad[1000] ^= 1;
        assert!(check(&bad, None).errors.iter().any(|e| e.contains("outer CRC")));
        let o = crc16(&bad[2..]);
        bad[0..2].copy_from_slice(&o.to_le_bytes());
        let c = check(&bad, None);
        assert_eq!(c.errors.len(), 1);
        assert!(c.errors[0].contains("inner"));
        let mut nofmt = good.clone();
        nofmt[APP_END] = b'X';
        assert!(check(&nofmt, None).errors[0].contains("FMT2"));
        let boot = pack(&app(100), TAG_JIS, [0x0B, 0, 0, 1]).unwrap();
        assert!(check(&boot, None).errors.iter().any(|e| e.contains("starting with B")));
    }

    #[test]
    fn versions_and_kinds() {
        assert_eq!(classify_version(A012), Firmware::StockA012);
        assert_eq!(classify_version([0x0A, 0, 0, 3]), Firmware::Ikarosu(3));
        assert_eq!(classify_version([0x0A, 0, 0, 0]), Firmware::Other);
        assert_eq!(classify_version([0x0A, 0, 1, 3]), Firmware::Other);
        assert_eq!(format_version(&[0x0A, 0, 0, 0x0A]), "A0.0a");
        // Newer than A0.12: warned (CONNECT then can't go back).
        let newer = pack(&app(100), TAG_JIS, [0x0A, 0, 1, 3]).unwrap();
        let c = check(&newer, None);
        assert!(c.errors.is_empty());
        assert_eq!(c.kind, Kind::Unknown);
        assert!(c.warnings.iter().any(|w| w.contains("newer than A0.12")));
        assert!(c.warnings.iter().any(|w| w.contains("contents unknown")));
        // A0.12 version, compared with a stand-in "official" image: a repack.
        let a = pack(&app(5000), TAG_JIS, A012).unwrap();
        let mut b_app = app(5000);
        b_app[4000] ^= 0xFF;
        let b = pack(&b_app, TAG_JIS, A012).unwrap();
        assert_eq!(check(&b, Some(&a)).kind, Kind::RepackedA012 { changed: 1 });
        assert_eq!(check(&b, None).kind, Kind::Unknown);
    }

    #[test]
    fn e1_payload_layout() {
        let f = ikarosu_image(1);
        let p = e1_payload(&f);
        assert_eq!(&p[..4], &0x2001Eu32.to_le_bytes());
        assert_eq!(u16::from_le_bytes([p[4], p[5]]), u16::from_le_bytes([f[0], f[1]])); // = the outer CRC
        assert_eq!(&p[6..], &[0, 0]);
    }

    /// Topre's file, when it is in vendor/ (git-ignored): the spec's test vectors. Skipped without it.
    #[test]
    fn official_file_if_present() {
        let p = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("..").join(OFFICIAL_FILE);
        let Ok(f) = std::fs::read(&p) else { return };
        let c = check(&f, Some(&f));
        assert!(c.errors.is_empty(), "{:?}", c.errors);
        assert!(c.warnings.is_empty());
        assert_eq!(c.kind, Kind::OfficialA012);
        assert_eq!(c.version_str(), "A0.12");
        assert_eq!(u16::from_le_bytes([f[0], f[1]]), 0x0429);
        assert_eq!(u16::from_le_bytes([f[2], f[3]]), 0xE7DA);
        assert_eq!(e1_payload(&f), [0x1E, 0x00, 0x02, 0x00, 0x29, 0x04, 0x00, 0x00]);
    }
}
