# Spec: Bluetooth (radio module, wire protocol, pairing, slots, reports)

Status: written 2026-12-20 from Topre's A0.12 application (`C1HJ_verA012.rfb`) by static analysis, plus runs of
A0.12 in the emulator (`openhhkb/tools/rc1-emu`) with a stub radio on SPI1, the printed manual
(`E13C1HJ11JP-Rev1`), the underside label of our unit and the user's observations. Board: REALFORCE RC1 JIS
(`C1HJ`). This is the last feature to build; anything not marked [HW] has not been seen on the wire of a real
unit.

Related specs: [power.md](power.md) (power states, USB/Bluetooth output selection, eco timeouts, battery level),
[indicators.md](indicators.md) (LED patterns #1–#6).

Confidence labels: **[HW]** confirmed on our hardware, **[E]** emulator running A0.12, **[S]** static analysis of
A0.12, **[M]** manual, **[D]** label/dump/capture of our unit, **[U]** user's report, **[G]** guess.

## 1. Purpose

Talk to the Bluetooth module so the keyboard can pair with up to four hosts (slots 1–4), connect to one of them,
send keyboard and media-key reports, report the battery level, and go quiet when off.

## 2. The module

- **Kaga FEI EC2832** (Nordic **nRF52832**), the same module as the HHKB Professional Hybrid. Our unit's underside
  label carries 技適 `005-103090`, which the MIC database lists as a 工事設計認証 to 加賀FEI for model EC2832. [D]
- It is a shielded module on the control board. Its firmware is Topre's and is **not** in the `.rfb` (the file
  holds only the STM32 application), so it cannot be updated or replaced through Topre's updater. [S]
- **Its protocol is not the HHKB Hybrid's.** On the Hybrid the radio is the SPI master and frames start with
  `0xAA`; on the RC1 the **STM32 is the SPI master** and sends one command byte per transaction (section 5).
  Nothing from the Hybrid radio code carries over except the general idea. [S]

## 3. Pins

| Pin | Set-up | Function | Confidence |
|---|---|---|---|
| **PB3** | AF5, push-pull, no pull, very high speed | SPI1_SCK | [S] |
| **PB4** | AF5 | SPI1_MISO | [S] |
| **PB5** | AF5 | SPI1_MOSI | [S] |
| **PA15** | GPIO output, push-pull, initial low | **Chip select, active low** (software NSS) | [S][E] |
| **PC12** | input, no pull | **READY from the module, high = ready** for a transaction | [S] |
| **PB6** | input, no pull, no EXTI | **ATTENTION from the module, active low** = status waiting to be read | [S] |
| **PC10** | GPIO output, initial low | [G] **module reset**: pulsed high for 10 ms during bring-up | [S] |
| **PC11** | GPIO output, initial low | [G] **module power/enable**, driven high during bring-up and left high | [S] |

There is no UART: the L433's USART/LPUART blocks are never used. [S]

## 4. SPI1 settings [S]

| Field | Value |
|---|---|
| Role | master |
| Mode | **3** (CPOL = 1, CPHA = 1) |
| Frame | 8 bit, MSB first, no CRC, Motorola |
| NSS | software (PA15 by hand) |
| Clock | PCLK2 (5 MHz) ÷ 16 = **312.5 kHz** |
| Transfers | blocking transmit-receive, 1000 ms timeout |

## 5. Wire protocol

### 5.1 Write transaction (MCU → module)

1. Wait until READY (PC12) is high. A0.12 waits forever (no timeout).
2. CS low.
3. Clock out the command byte, then the payload bytes in the same CS assertion.
4. CS high.

Bytes clocked in on MISO are ignored. If the command byte transfer fails, CS is released and the payload is not
sent. [S][E]

### 5.2 Read transaction (MCU ← module)

1. Wait until READY is high (no timeout). CS low, clock out the command byte (1 byte), CS high.
2. Short busy-wait: A0.12 counts 512 loop iterations, **about 50–100 µs** at 80 MHz [S, estimated].
3. Wait until READY is high again. CS low, clock N bytes, CS high. The first MOSI byte is `0xFF`; A0.12 sends
   whatever is in an uninitialised buffer for the rest [E] (`ff 22`, `ff ff`, `ff 08` were seen). ikarosu-rc1
   sends `0xFF` for every byte.
4. The same short busy-wait.

The N bytes on MISO in step 3 are the reply. No length byte, no checksum. [S][E]

### 5.3 Commands

| Cmd | Dir | Payload / reply | Meaning | Used by A0.12 when | Confidence |
|---|---|---|---|---|---|
| `0x02` | read | 1 byte | **Module version / alive.** `0x00` or `0xFF` = no module | Bring-up (section 6) | [S][E] |
| `0x04` | read | 2 bytes | **Status** (section 5.4) | Each 1 ms while ATTENTION (PB6) is low | [S][E] |
| `0x06`+n | read | 1 byte | **Slot n bonded** (n = 0–3, commands `0x06`–`0x09`); `1` = bonded | Fn+1…4 outside pairing mode; a vendor command that reports the four slots | [S] |
| `0xB0` | write | 36 bytes | **Identity**: name (32 bytes, ASCII, NUL-padded), VID (2 bytes, big-endian), PID (2 bytes, big-endian) | After every bring-up | [S][E] |
| `0xB1` | write | 1 byte: slot 0–3 | **Pair on slot n**: advertise for a new host and store the bond in slot n | Pair-wait (section 7.3) | [S][E] |
| `0xB2` | write | 1 byte: slot 0–3 | **Connect to slot n** (reconnect to its bonded host) | Connect (7.3), link lost (7.6) | [S][E] |
| `0xB3` | write | 1 byte: `0x99` | **Delete all bonds** (only `0x99` is ever sent) | Fn+Delete in pairing mode | [S] |
| `0xB4` | write | 1 byte: `0x01` | **Radio idle**: disconnect and stop advertising (only `0x01` is ever sent) | Entering pairing mode, choosing USB, wireless-off timeout, power-off | [S][E] |
| `0xC0` | write | 8 bytes | **Keyboard report** (5.5) | Key state change, Bluetooth output | [S] |
| `0xC1` | write | 5 bytes | **Consumer (media) report** (5.5) | Media key change, Bluetooth output | [S] |
| `0xC3` | write | 1 byte: 0–100 | **Battery level** in % (5.6) | Connect; level change | [S][E] |

No other command byte appears in A0.12. In particular there is no command to read host LED state (caps lock)
over Bluetooth, and no NKRO or mouse report. [S]

### 5.4 Status (command `0x04`)

Byte 0 is a bit set; A0.12 tests bits 0–7 in order and acts on two of them [S]:

| Bit | Meaning | A0.12's action |
|---|---|---|
| 1 (`0x02`) | **Disconnected** | If the link was Connected on a Bluetooth slot: reconnect to the same slot (`B2 n`), reset the eco timer. |
| 3 (`0x08`) | **Connected** | If powered on, the link is Waiting and the target slot is 0–3: link becomes Connected on that slot (LED blue 1.2 s), reset the eco timer, send the battery level (`C3`). |
| others | — | ignored |

Byte 1 is read but not used. [S] Bits 0, 2, 4–7 are unknown (open question 3).

### 5.5 Reports

Over Bluetooth A0.12 sends only two report kinds; both are copies of what it sends on USB [S]:

- **`C0` keyboard**: the 8-byte boot keyboard report exactly as on USB interface 0: byte 0 modifiers (bit 0 LCtrl …
  bit 7 RGUI), byte 1 reserved (0), bytes 2–7 up to six key codes. So Bluetooth is **6-key rollover**; the USB
  NKRO report is never sent to the radio.
- **`C1` consumer**: 5 bytes = the 3 data bytes of USB interface 1's consumer report (report ID 2, the ID byte
  dropped) followed by `00 00`. The 3 bytes are a bitmap, LSB of byte 0 first, 20 bits then 4 padding bits:

| Bit | Usage (Consumer page) | Bit | Usage |
|---|---|---|---|
| 0 | 0x06F Brightness Up | 10 | 0x223 AC Home |
| 1 | 0x070 Brightness Down | 11 | 0x22A AC Bookmarks |
| 2 | 0x0B5 Scan Next Track | 12 | 0x183 AL Consumer Control Config |
| 3 | 0x0B6 Scan Previous Track | 13 | 0x18A AL Email Reader |
| 4 | 0x0B7 Stop | 14 | 0x192 AL Calculator |
| 5 | 0x0B8 Eject | 15 | 0x194 AL Local Machine Browser |
| 6 | 0x0CD Play/Pause | 16 | 0x224 AC Back |
| 7 | 0x0E2 Mute | 17 | 0x225 AC Forward |
| 8 | 0x0EA Volume Down | 18 | 0x221 AC Search |
| 9 | 0x0E9 Volume Up | 19 | 0x227 AC Refresh |

Sending: from the 1 ms task, when a report is pending and the active output is a Bluetooth slot. If the SPI
transfer returns an error the report stays pending and is retried on the next 1 ms task; otherwise the pending flag
is cleared. One `C0` and one `C1` at most per millisecond. [S]

### 5.6 Battery level (`C3`)

The value is the battery percentage from power.md 4.2 (1–100), or **100 when charging has finished**. It is sent
(a) when the link becomes Connected and (b) in the 1 s task, once per gauge rotation (every 7 s), if it differs
from the last value sent. Nothing is sent while the level is 0 (no reading yet). A0.12 does not check the link
state for (b), so `C3` can also go out while pairing or connecting. [S][E]

## 6. Bring-up

Run at every power-up (boot, and wake from Off). Up to **three tries** [S][E]:

1. CS (PA15) high. PC11 high.
2. Wait **350 ms**.
3. PC10 high for **10 ms**, then low.
4. Wait **350 ms**.
5. Wait up to **1000 ms** for READY (PC12) high, checking every 1 ms (continue even if it never rises).
6. Read command `0x02` (1 byte). If the reply is neither `0x00` nor `0xFF`, the module is present: keep the byte
   as the module version and stop trying.

After the tries, **whether or not the module answered**, A0.12 sends `B0` with the identity (section 6.1). [S]
The emulator with no module gives up after three tries, about 5 s [E]; with a stub that answers `0x12`, the first
`02` goes out about 846 ms after reset and `B0` follows about 0.2 ms later [E].

### 6.1 Identity (`B0`)

| Bytes | Content |
|---|---|
| 0–31 | Device name: ASCII, NUL-padded to 32 bytes. It is the name CONNECT edits (Device panel; ROM blocks `0x28`–`0x2C` read back `RC1` on our unit [D]). With blank settings A0.12 uses `REALFORCE` [E]. |
| 32–33 | USB VID, big-endian: `08 53` |
| 34–35 | USB PID, big-endian: `03 1A` on the JIS board (`03 1B` on US), the same value chosen for USB at run time |

Emulator capture with blank settings [E]:
`b0 52 45 41 4c 46 4f 52 43 45 00 … 00 08 53 03 1a` (36 bytes after `b0`).

What the host sees: the manual says the keyboard appears as **"RC1_n"**, n = the slot (1–4), and that the "RC1"
part can be changed with the software [M]; the user's Mac listed **RC1_1**, VID:PID **0853:031A** [U]. So the
module appends `_` and the slot number to the name and uses the VID/PID from `B0` (in the PnP ID) [G, consistent
with all sources].

## 7. Link management

### 7.1 State [S]

| Field | Values |
|---|---|
| Link state | **Idle** (0), **Pairing mode** (1), **Waiting** (2: pairing on a slot, or connecting), **Connected** (3) |
| Target | slot 0–3, 4 = USB, `0xFF` = none |
| Current | the connected slot (0–3, 4 = USB) |

Eco timeouts per state: power.md 7.2. LED per state: indicators.md #1–#5.

### 7.2 Pairing mode (Fn+P, "PAIR RUN")

Send `B4 01`; target = none; state = Pairing mode; LED blue breathing. The module is not told to advertise until
a slot is chosen. **Fn+Esc** ("PAIR ESC"), unless Connected: resume (7.4). Timeout: 180 s. [S][M]

### 7.3 Choosing an output

| Action | Condition | A0.12 does |
|---|---|---|
| Fn+1…4 (slot n) | in Pairing mode | **Pair on n**: target = n, state = Waiting, send `B1 n`, LED pair-wait groups (N = n+1) |
| Fn+1…4 | otherwise | Read `0x06+n`. If `1`: **Connect to n**. Else: **Pair on n**. |
| Connect to slot n (0–3) | — | target = n, state = Waiting, send `B2 n`, LED fast groups (N = n+1) |
| Choose USB (Fn+5, or automatic) | USB power present | target = 4, state = Waiting, send `B4 01`; if USB is already configured → Connected on USB at once (green 1.2 s), else green solid until the host configures it |
| Any slot number > 4 | — | USB if powered, else Pair on slot 0 |

Becoming Connected (7.6, or USB configured): state = Connected, current = target, LED blue/green 1.2 s, then save
the output if it differs from the saved one (7.5). [S]

### 7.4 Resume (power-on, PAIR ESC, button short press while idle, USB plug/unplug)

| Saved last output | USB power | Result |
|---|---|---|
| none | yes | USB |
| none | no | **Pair on slot 0** ("slot 1" in the manual) [M] |
| USB | yes | USB |
| USB | no | Use entry 1 of the most-recently-used list (7.5), normally the last Bluetooth slot |
| slot n | either | Connect to n |

[S][E] In the emulator with no saved output, waking from Off on battery sent `02`, `B0` and then `B1 00`. [E]

### 7.5 Persistence of the last output

A0.12 keeps the last output in its own journal in the flash page at **`0x08031000`** (2 KB): 64 records of
32 bytes; byte 0 = value, byte 30 = marker `0x03`, byte 31 = bitwise NOT of the 8-bit sum of bytes 0–30; the last
valid record wins; when the page is full it is erased and writing restarts at its start. [S] The data is a
**most-recently-used list of 5 outputs** in bytes 0–4 (0–3 = slots, 4 = USB, `0xFF` = none): saving output x
writes a new record `[x, then the previous list in order with x removed]`. "Last output" is entry 0; the
fallback used when the last output was USB but USB power is gone is entry 1. No valid record reads as `0xFF`.
PAIR DEL saves `0xFF` as entry 0. [S] This is the page [flash-layout.md](flash-layout.md) calls the small journal
(page 98, 5 data bytes). ikarosu-rc1 may keep the list anywhere, but must not corrupt pages A0.12 needs if A0.12
is flashed back.

### 7.6 Events from the module

The 1 ms task reads status (`04`, 2 bytes) whenever ATTENTION (PB6) is low and acts as in 5.4. [S][E] Emulator
sequence (stub raising ATTENTION) [E]: status `08` while Waiting on slot 0 → Connected; status `02` → `b2 00`
(reconnect to slot 0).

### 7.7 Delete all pairings (Fn+Delete, "PAIR DEL")

Only in Pairing mode: send `B3 99`; set the saved last output to none (`0xFF`); then, on USB power, choose USB;
on battery, **power off** (yellow fade). [S] The manual: "ペアリングモード中：ペアリング情報を全削除". [M]

### 7.8 Radio idle (`B4 01`)

Sent when entering Pairing mode, when USB becomes the output, at the wireless-off eco timeout (which also sets the
link Idle and clears the LED) and at power-off (before STOP2 on battery). [S][E] In the emulator it was the only
frame at power-off. [E]

### 7.9 Slot check

Fn+F10 ("PAIR CHK") or a short power-button press while Connected: LED shows the current slot (indicators.md #6).
No radio traffic. [S]

## 8. Timing summary

| Item | Value | Confidence |
|---|---|---|
| SPI clock | 312.5 kHz, mode 3 | [S] |
| One `C0` report on the wire | 9 bytes ≈ 0.23 ms plus READY wait | [S] |
| Read gap (cmd → data) | busy loop ≈ 50–100 µs, then READY | [S, estimated] |
| Bring-up per try | 350 ms + 10 ms + 350 ms + ≤ 1000 ms READY | [S] |
| Tries | 3 | [S][E] |
| Status poll | every 1 ms while PB6 low | [S] |
| Report rate | ≤ one `C0` + one `C1` per 1 ms task | [S] |
| Battery report | on connect, then on change (checked every 7 s) | [S] |
| Pairing-mode timeout / connecting timeout | 180 s / 60 s | [S][M] |
| Connected LED | 1.2 s | [S] |

## 9. Test vectors (emulator, stub module answering `0x12` to `02`)

Battery boot, then wake from Off, no saved output [E]:

| t (approx.) | Frame (CS low … CS high), MOSI |
|---|---|
| 846 ms | `02` |
| 846 ms | `ff` (reply byte read) |
| 846 ms | `b0` + `REALFORCE` NUL-padded to 32 + `08 53 03 1a` |
| after the silent power-off | `b4 01` |
| after wake | `02`, `ff`, `b0 …` (same 36 bytes), `b1 00` |
| ATTENTION low, status `08 xx` | `04`, `ff xx` → link Connected, slot 0 |
| ATTENTION low, status `02 xx` | `04`, `ff xx`, then `b2 00` |
| 1 s task, level changed | `c3 <percent>` |

Report vectors [S]:

| Input | Frame |
|---|---|
| Left Shift + A held | `c0 02 00 04 00 00 00 00 00` |
| All keys up | `c0 00 00 00 00 00 00 00 00` |
| Volume Up held | `c1 00 02 00 00 00` |
| Mute held | `c1 80 00 00 00 00` |
| Battery 57 %, charging not finished | `c3 39` |
| Charging finished | `c3 64` |

## 10. Open questions

1. **Bluetooth on the real wire.** Nothing above has been seen on a real RC1's SPI bus. A logic-analyser capture
   (PB3/PB4/PB5/PA15/PC12/PB6/PC10/PC11) during power-on, pairing, connect and typing would settle most items
   below. [HW pending]
2. **PC10/PC11 roles and polarity** (reset vs wake, enable vs power switch). [G]
3. **Status byte 0, bits 0, 2, 4–7 and byte 1**: pairing failed? bond table full? advertising timeout?
   encryption done? A0.12 ignores them. [S]
4. **Version byte** (`02` reply): values on real modules. [S]
5. **`B4` parameter**: only `01` is used; is `00` "radio on"? Is `B4 01` the same as the module's own low-power
   state? Module current in idle and when the MCU is in STOP2. [S]
6. **`B3` parameter**: only `0x99` (delete all). Does a per-slot delete exist? [S]
7. **Name suffix**: confirm the module appends `_n` (n = slot + 1) and what happens with a 32-character name;
   whether the `B0` name change takes effect without re-pairing. [G]
8. **Battery reporting to the host**: does the module expose `C3` as the GATT Battery Service? The user can check
   the level in the host's Bluetooth settings. [G]
9. **READY timeout**: A0.12 waits for READY with no timeout in every transaction (a dead module would hang the
   keyboard). ikarosu-rc1 should add a timeout (suggest 10 ms per transaction, then drop the frame and mark the
   radio failed) — confirm this is safe with the real module. [S]
10. **Bonded-slot reply** values other than `0`/`1`. [S]
11. **Report timing** on the radio side (connection interval, latency) and whether the module queues several
    `C0` frames or keeps only the latest. [G]
12. **Consumer report on the BT HID descriptor**: assumed to mirror the USB bitmap since A0.12 copies the bytes;
    the two trailing zero bytes may be extra usages (system control?). [S][G]
13. **Host LED state** (caps lock) over Bluetooth: no command found; the RC1 has no caps-lock LED, so it is not
    needed. [S]
