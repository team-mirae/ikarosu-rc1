# Spec: power (battery, charging, power button, USB/Bluetooth selection, eco mode, sleep)

Status: written 2026-12-20 from Topre's A0.12 application (`C1HJ_verA012.rfb`) by static analysis, with some
behaviour run in the emulator (`openhhkb/tools/rc1-emu`), the printed manual (`E13C1HJ11JP-Rev1`), CONNECT
passthrough captures and the read-only RAM/ROM dumps of our unit. Board: REALFORCE RC1 JIS (`C1HJ`),
STM32L433RCT6, built-in 3.7 V 720 mAh Li-ion cell.

ikarosu-rc1 (2026-12-20): feature 5's first slice, the battery level on request, is specified in section 4.5
(read-only gauge access); implementation not started. Everything else here describes A0.12 and is not implemented
yet; section 4.5 says what ikarosu-rc1 does about each area meanwhile.

Related specs: [indicators.md](indicators.md) (every LED pattern named here), [bluetooth.md](bluetooth.md) (radio
module, link states, slots).

Confidence labels: **[HW]** confirmed on our hardware, **[E]** emulator running A0.12, **[S]** static analysis of
A0.12, **[M]** manual, **[D]** read-only dump or capture of our unit, **[G]** guess.

## 1. Purpose

Run on USB power or on the battery; measure and report the battery; charge it safely; turn the keyboard on and
off with the power button; pick the output (USB or a Bluetooth slot); save power when idle (eco mode, sleep,
STOP2 when off).

## 2. Pins and peripherals

| Pin / peripheral | Direction, set-up | Function | Confidence |
|---|---|---|---|
| **PC6** | input, no pull, EXTI falling edge (line 6, IRQ EXTI9_5) | **USB power present, active low.** Low = cable/VBUS present. Polled every 1 ms and also a STOP2 wake source. | [S][E] |
| **PA8** | input, no pull, EXTI falling edge (line 8, IRQ EXTI9_5) | **Power button, active low** (pressed = low). [G] external pull-up on the board. STOP2 wake source. | [S] |
| **I2C2**: PB13 SCL, PB14 SDA | AF4, open-drain, no internal pull, very high speed; clock PCLK1 (20 MHz); TIMINGR `0x00100822` (about 400 kHz) | **Battery fuel gauge** at 7-bit address `0x36` (section 4) | [S] |
| **PC9** | output, push-pull, initial low | [G] **charger enable**, high = charge. Driven high 150 ms after charging starts, low when charging stops. Read back to confirm "charging" before declaring full. | [S] |
| **PC7** | output, push-pull, initial low | [G] **charge-current select** (high = higher current). Driven high when charging starts or stops; driven low once the battery passes 70 % while charging. | [S] |
| **PB15, PB12, PB0** | outputs, initial low | **Power-rail sequencing** (section 6.4). [G] PB15/PB12 enable rails for the sensing/radio side; PB0 is their complement. | [S] |
| PC15, PA0, PC4 | outputs | Key-sensing supplies, switched off during idle sleep (keys spec) | [S] |
| PC8, PB1 | outputs | LED supply/enable (indicators.md section 2) | [S] |
| PC10, PC11, PC12, PA15, PB6, SPI1 | — | Bluetooth module (bluetooth.md) | [S] |
| **ADC1 IN4 = PC3** | analog | **Key sensing, not the battery.** A0.12 uses the ADC only from the matrix scan. | [S] |
| TIM7 | PSC 39, ARR 124 on a 40 MHz timer clock | 125 µs system tick (8 kHz) | [S][E] |
| TIM6 | PSC 19, ARR 39999 | 20 ms wake timer for idle sleep (section 6.2) | [S][E] |

There is **no resistor divider or ADC channel for the battery**: the battery is measured only by the fuel gauge.
There is **no wired/wireless slide switch** [M][public reviews]; the output is chosen in firmware (section 8).

## 3. Clocks and time base

- MSI 4 MHz (range 6) → PLL → SYSCLK **80 MHz**; AHB ÷1, APB1 ÷4 (20 MHz, timer clock 40 MHz), APB2 ÷16 (5 MHz,
  timer clock 10 MHz); flash latency 4; HSI48 on for USB. The emulator reads back RCC_CFGR = `0x3D0F`. [S][E]
- The main loop handles events from an 8-slot queue. Event 0 is the TIM7 update (each carries a count of 125 µs
  ticks). For each event 0 the loop runs one LED PWM step, adds the elapsed time to two accumulators and runs
  the **1 ms task** when the first passes 1000 µs and the **1 s task** when the second passes 1 000 000 µs. [S]
- Other events: USB reset, USB configured, USB suspend, USB resume, and "vendor command received". [S]

## 4. Battery measurement (fuel gauge)

### 4.1 Part

A Maxim/Analog Devices **ModelGauge m5 fuel gauge** at I2C address **0x36**, with 16-bit little-endian
registers. The register set A0.12 uses (model unlock at 0x62/0x63, model table at 0x80–0x9F, RCompSeg 0xAF, HibCFG
0xBA, Config2 0xBB with LdMdl, Curve 0xB9, VFSOC 0xFF) matches the **MAX17055** (or a MAX1726x sibling); the part
number is not printed anywhere we have read. [S][G for the exact part]

Access [S]:
- Write: one I2C write of 3 bytes `[reg, value_lo, value_hi]`, 1000 ms timeout.
- Read: I2C memory read of 2 bytes from `reg` (1-byte register address), little-endian, 1000 ms timeout.
- Errors are ignored (no retry).

Sense resistor: A0.12 converts the Current register as `raw × 1.5625 µV / 0.115 Ω`, so the board's sense
resistor is **0.115 Ω** [S][G]. With that, capacity LSB = 5 µVh / 0.115 Ω ≈ 0.0435 mAh and DesignCap `0x44E9`
≈ 767 mAh, consistent with the 720 mAh cell.

### 4.2 Polling

The 1 s task reads **one register per second**, in a fixed 7-step rotation [S]:

| Step | Register | Stored as |
|---|---|---|
| 1 | Current (0x0A) | signed raw × 1.5625e-6 / 0.115 × 1000 → **mA** (double) |
| 2 | RepSOC (0x06) | **battery % = (RepSOC >> 8) + 1, capped at 100** |
| 3 | Age (0x07) | raw |
| 4 | Temp (0x08) | raw (high byte = °C); used by charging (section 9) |
| 5 | TTE (0x11) | raw × 5.625 s, then ÷ 36 → hundredths of an hour |
| 6 | Cycles (0x17) | high byte = cycles ÷ 100, low byte = cycles mod 100 |
| 7 | TTF (0x20) | as TTE |

Then the rotation restarts at step 1. So the percentage is refreshed every 7 s. A0.12 also has a step that reads
Status (0x00) and re-runs the gauge initialisation if bit 1 (POR) is set, but the rotation as written never reaches
it [S] (see open question 4). Note the +1: RepSOC 0 % reads as 1 %, 99.x % as 100 %.

### 4.3 RAM block 159 (`C3 9F`, CONNECT's battery block)

Our unit, on USB and full, returned 14 bytes `64 00 00 00 64 AF 18 21 27 FF 00 1D 27 FF` (2026-12-19) and
`… 63 E7 16 2C 27 FF 00 1D 27 FF` after a re-flash [D]. Reading:

| Bytes | Value | Meaning | Confidence |
|---|---|---|---|
| 0 | `0x64` | battery % (section 4.2) | [D][S] |
| 1–3 | 0 | [G] current or flags | [G] |
| 4–5 | `0x64AF`, `0x63E7` (big-endian) | [G] Age or RepSOC raw (≈ 100.7 %, 99.9 %) | [G] |
| 6–7 | `0x1821`, `0x162C` | Temp raw: 24.1 °C, 22.2 °C | [D][G] |
| 8–9 | `0x27FF` = 10239 | TTE in 0.01 h; 0xFFFF raw (not discharging) gives exactly this | [D][S] |
| 10–11 | `0x001D` | Cycles: 0 whole, 29 hundredths | [D][G] |
| 12–13 | `0x27FF` | TTF in 0.01 h | [D][G] |

### 4.4 Initialisation

At boot A0.12 decides between: full initialisation keeping the cycle count (mode 0), full initialisation clearing
it (mode 1, used when the gauge's Status POR bit is set), or no initialisation (only TAlrtTh is rewritten to
`0x37F1`). [S] The condition for mode 0 is a reset-cause check not yet decoded (open question 5).

Full initialisation, in order [S] (all values are register values in hex; "wait" loops poll every 10 ms, up to
1000 times):

1. Mode 0 only: read Cycles (0x17) and keep it.
2. Wait until FStat (0x3D) bit 0 (DNR) is clear. If it never clears, stop.
3. Read HibCFG (0xBA) and keep it. Write 0x60 = `0090`, 0xBA = `0000`, 0x60 = `0000` (leave hibernate).
4. Unlock the model: 0x62 = `0059`, 0x63 = `00C4`.
5. Model table, registers 0x80–0x8F:
   `96B0 A2F0 AB90 AEB0 B1B0 B300 B440 B560 B690 B7F0 BB70 BE50 C270 C6D0 CBB0 D080`
6. Registers 0x90–0x9F:
   `0080 0210 09D0 0A70 0E00 1800 1EC0 15F0 12F0 08F0 08C0 07A0 07B0 06F0 0500 0500`
7. 0xAF (RCompSeg) = `0100`.
8. Lock: 0x62 = `0000`, 0x63 = `0000`; repeat until both read back 0.
9. RepCap (0x05) = `0000`, repeat until it reads 0.
10. DesignCap (0x18) = `44E9`. FullCapRep (0x10) = `44E9`.
11. Repeat until all three read back: dQAcc (0x45) = `2274` (DesignCap ÷ 2), dPAcc (0x46) = `0C80`, FullCapNom
    (0x23) = `44E9`.
12. Read VFSOC (0xFF); write 0x1F (AvCap) = VFSOC ÷ 25600 × DesignCap (and the same seed to RemCap) [S, the exact
    second target register is not certain].
13. Wait 200 ms. IChgTerm (0x1E) = `042B` (≈ 14.5 mA). VEmpty (0x3A) = `A05F` (empty 3.20 V, recovery 3.80 V).
    RComp0 (0x38) = `0037`. TempCo (0x39) = `3B3F`.
14. QRTable00 (0x12) = `5F0C`, QRTable10 (0x22) = `2785`, QRTable20 (0x32) = `0B02`, QRTable30 (0x42) = `0780`.
15. LearnCfg (0x28) = `4402`, repeat until it reads back.
16. RelaxCfg (0x2A) = `023C`, Config (0x1D) = `8214`, Config2 (0xBB) = `1658`, FullSOCThr (0x13) = `5000`,
    TGain (0x2C) = `EF65`, TOff (0x2D) = `1C76`, Curve (0xB9) = `002C`, MiscCfg (0x2B) = `3870`,
    VAlrtTh (0x01) = `D4A0` (min 3.20 V, max 4.24 V), TAlrtTh (0x02) = `37F1` (min −15 °C, max 55 °C),
    ConvgCfg (0xB4) = `7EC7`.
17. Load the model: read Config2, set bit 5 (LdMdl), write it; wait until bit 5 reads back clear. Each time it is
    still set, A0.12 also writes 0x0A = 0 and 0x0B = 0 [S, purpose unclear].
18. Restore Cycles (0x17): the kept value in mode 0, 0 in mode 1. Restore HibCFG (0xBA).
19. Read Status (0x00), clear bit 1 (POR), write it back.

Other gauge writes: VAlrtTh = `D4A0` when charging stops and `D464` (min 2.00 V) when charging starts;
TAlrtTh = `E2E1` from one place not yet identified (open question 6). [S]

Deliberate freedom: ikarosu-rc1 may use Maxim's published EZ or custom-model procedure instead, as long as the
model values above (which describe this cell) are kept. [G] (Not used by the battery-level slice: section 4.5 is
read-only.)

### 4.5 ikarosu-rc1: battery level on request (feature 5, first slice)

**Decision (2026-12-20, the user's call): the keyboard shows its battery only when asked.** One key, one solid
colour for 1 s ([indicators.md](indicators.md) 5.1). Nothing else about the battery is shown or done automatically.
Labels in this section: **[D]** decision for ikarosu-rc1, other labels as above.

#### Scope of this slice

| Area | What ikarosu-rc1 does for now |
|---|---|
| Battery level on request | **This slice**: read the gauge when the battery key is pressed and show the level ([indicators.md](indicators.md) 5.1). |
| Charging (section 9) | **Not implemented.** The current firmware drives PC9 and PC7 push-pull **low** from boot and never changes them (firmware 0.4.0, `firmware/platform/board.c`: "It never enables charging"). If PC9 is an active-high charger enable, as section 2 guesses [G], **the battery does not charge under ikarosu-rc1**. See open question 12; this slice does not change those pins. |
| Charging indicator (orange, indicators.md #14) | **Never shown** (user decision 2026-12-20): plugged into USB means charging; no indicator is needed. |
| Low-battery alert (section 9.2, indicators.md #15) | **Never shown** (user decision 2026-12-20): no automatic battery LEDs. |
| Power button, power-off, sleep, STOP2, eco (sections 5-7) | Not implemented. On battery the firmware keeps the rails down and idles with the LED off, so the battery key works **on USB power only** for now. |
| Battery level over Bluetooth (bluetooth.md 5.6) | Not implemented (no Bluetooth). |
| Writes to the gauge | **None** (below). |

#### Peripheral set-up

Once, when the keyboard starts its USB-powered run, after the clock is at 80 MHz (PCLK1 = 20 MHz):

1. Enable the I2C2 clock (RCC APB1ENR1, I2C2EN). I2C2SEL stays at its reset value (PCLK1).
2. PB13 = I2C2_SCL, PB14 = I2C2_SDA: alternate function **AF4**, **open-drain**, no internal pull (the board
   has its own pull-ups: A0.12 enables none [S]), very high speed as A0.12 (any speed setting works at 400 kHz).
   Write the AF number before switching the mode to AF.
3. I2C2 with PE = 0: TIMINGR = **`0x00100822`** (A0.12's value for a 20 MHz PCLK1, about 400 kHz; the gauge
   allows up to 400 kHz). Analog filter on (reset value), digital filter 0, no own address. Then PE = 1.
   If PCLK1 is ever changed, TIMINGR must be recomputed for at most 400 kHz (RM0394, I2C timings).

#### Read-only

**Decision [D]: ikarosu-rc1 never writes to the gauge.** No initialisation (section 4.4), no alert thresholds,
no clearing of Status.POR. Reasons:

- The gauge is powered by the cell, not by the MCU, so it keeps the configuration A0.12 wrote (section 4.4)
  through MCU resets and firmware installs as long as the battery stays connected. A read-only approach gives a
  valid RepSOC whenever A0.12 configured the gauge last and it has not been reset since; the POR check below
  detects the other case.
- Owning the gauge's configuration (section 4.4 or Maxim's EZ procedure) is more code and a new way to leave the
  gauge misconfigured, for nothing this slice needs.
- If the gauge was reset, leaving POR set means A0.12 re-initialises it at its next start after the user goes back
  to stock (section 4.4, mode 1) [S].

(Writes to the gauge, if a later slice ever adds them, go to the gauge chip's own registers. They never touch MCU
flash.)

#### Reading the level

**Only on a press of the battery key** ([indicators.md](indicators.md) 5.1). No polling and no background reads:
nothing else in ikarosu-rc1 uses the level, and the gauge measures on its own. The key engine only records the
request; the main loop does the reads outside interrupts and outside a scan slot.

Each read is a 2-byte register read at 7-bit address **0x36**: START, `0x6C`, register address, repeated START,
`0x6D`, two data bytes (ACK the first, NACK the second), STOP. The value is little-endian (first byte = low).

1. **Status (0x00).** If bit 1 (POR) is set, the gauge has been reset since A0.12 last configured it. Its model,
   capacity and sense-resistor settings are then the chip's defaults and RepSOC is not trusted → **no level**.
2. **FStat (0x3D).** If bit 0 (DNR, data not ready) is set → **no level**.
3. **RepSOC (0x06)** → **level = (RepSOC >> 8) + 1, capped at 100** (a whole percent, 1-100).

The formula is A0.12's (section 4.2) [S], kept on purpose [D] so that ikarosu-rc1 and A0.12 (and CONNECT) give
the same number for the same gauge reading. RepSOC's unit is 1/256 %; the +1 makes 0.x % read as 1 % and
99.x % as 100 %. Our unit's RAM block 159 agrees: byte 0 = 100 % with bytes 4-5 = `0x63E7` (99.9 %), if those
bytes are RepSOC (section 4.3) [D][G]. RepSOC can be a little above 100 % (`0x64AF` was seen): the cap handles it.
In raw terms the bands of [indicators.md](indicators.md) 5.1 start at RepSOC `0x4500` (green) and `0x1D00`
(yellow).

#### Errors

- Each transfer has a **2 ms** timeout (a good read takes about 0.1 ms at 400 kHz). A NACK on the address or
  data, a bus error, an arbitration loss or a timeout → **no level**. Stop at the first failure; **no retry**.
- After a timeout or bus error, reset the peripheral: PE = 0, keep it 0 for at least 3 APB1 clock cycles, PE = 1.
  The next press starts clean.
- A failed press therefore pauses the main loop for at most about 2 ms. Keys are not lost (the next scan pass
  sees them) and USB polls are NAKed by the hardware meanwhile.
- **No level shows nothing** [D]: the LED does not change and no error colour is shown. A wrong colour would be
  worse than none, and an error pattern would be one more thing to learn. Gauge absent, not answering, reset (POR)
  or not ready all look the same: no flash.
- A gauge that holds SDA low stays "no level" until the next power cycle. No bus-recovery clocking is done
  (accepted: not seen, and harmless).

#### USB power vs battery

- On USB power (the only state in which ikarosu-rc1 runs keys today), the level is RepSOC as read. Unlike A0.12
  it is never forced to 100 % (A0.12 forces 100 % when its charge state machine says "full", section 9.1;
  ikarosu-rc1 has no charge state machine).
- If the battery charges, the level rises over time; if it does not (open question 12), it stays where it is or
  falls slowly. The battery check is itself a way to see which: compare the colour after some days.
- When battery-powered running arrives in a later slice, the same read and display apply unchanged.

## 5. Power states and the power button

### 5.1 States

| State | Meaning |
|---|---|
| **On** | Normal operation. |
| **Powering off** | The yellow fade (indicators.md #13) runs for 1500 ms. |
| **Off** | Radio told to go idle (bluetooth.md command `B4 01`), LED off, PB1 low. On USB power the MCU stays awake (USB keeps working for the vendor channel/updater); on battery it enters STOP2 (section 6.3). |

**Boot on battery goes straight to Off**: after reset, with PC6 high, A0.12 runs the power-off procedure once
without the yellow fade (the fade is skipped only the first time after reset) and ends in STOP2. [S][E] Boot on
USB power goes to On.

### 5.2 Power button (PA8)

Debounce: the pressed level must be stable for 50 ms. Press and release times are accumulated in µs. [S]

| Action | State | Effect | Confidence |
|---|---|---|---|
| Release after < 1 s | Off | **Power on** (section 5.3) | [S]; [M] "電源オフ時にスイッチ押下で、電源オンします" |
| Release after < 1 s | On, link idle and output not USB | Reconnect: resume the last output (bluetooth.md 7.4) | [S] |
| Release after < 1 s | On, connected | **Slot check** (indicators.md #6) | [S]; [M] "電源オン時にスイッチ短押し" |
| Held ≥ 2 s | On | **Power off** (power-off procedure, then Off); the fade adds 1.5 s, so the LED goes out about 3.5 s after the press | [S]; [M] "長押し（3秒以上）" |
| Any release | — | Resets the eco inactivity timer | [S] |

### 5.3 Power on (from Off)

On battery, waking from STOP2 (PA8 or PC6 falling) re-runs the power-up rail sequence (section 6.4), the mode
selection (section 8) and the Bluetooth bring-up (bluetooth.md 6), then resumes the last output: with a saved
Bluetooth slot, connect to it; with none, start pairing on slot 1 (indicators.md #2) — the manual's "初回起動時…
自動的にペアリングスロット1とのペアリングを開始". [S][E][M] A vendor command received while Off also powers on. [S]

### 5.4 Power-off triggers

- Button held ≥ 2 s (section 5.2).
- USB unplugged (PC6 goes high) while On and connected over USB. [S]
- Fn+Delete (PAIR DEL) in pairing mode, on battery, after deleting the bonds. [S]
- Eco inactivity timeout (section 7) on battery. [S]

## 6. Low-power modes

### 6.1 Summary

| Condition | Mode | Wake |
|---|---|---|
| On, USB powered, or any key/LED activity | Run, 80 MHz | — |
| On, battery, no key pressed, LED off, sleep allowed | **Sleep** (WFI, main regulator) for **20 ms**, repeated | TIM6 update (20 ms) or any enabled interrupt |
| Off, battery | **STOP2** (WFI) | EXTI line 6 (PC6 falling = USB plugged) or line 8 (PA8 falling = button) |

### 6.2 Idle sleep (On, battery)

After each LED PWM step A0.12 checks: running on battery, sleep allowed (not within 150 ms of the power-up
sequence [S, G for the exact meaning of the flag]), not Off, a matrix scan finds no key pressed, and the LED is
inactive. If all hold [S]:

1. Switch off the key-sensing supplies (PC15, PA0, PC4 low).
2. Stop TIM7 (the 125 µs tick), start TIM6 (20 ms), suspend SysTick.
3. Enter Sleep mode (SLEEPDEEP cleared, main regulator, WFI).
4. On wake: restore the sensing supplies, resume SysTick, start TIM7, stop TIM6, and count the sleep as 20 000 µs
   of elapsed time.

So while idle on battery the keyboard scans about every 20 ms; while a key is held or the LED is lit it scans
continuously. A0.12 has **no per-eco-level scan rate** [S].

### 6.3 Off (battery): STOP2

After the yellow fade: LED off, PB1 low, radio idle (`B4 01`), USB stopped, sensing supplies off, the power-down
rail sequence (6.4), SysTick suspended, then **STOP2** with WFI (PWR_CR1.LPMS = 2, SLEEPDEEP set). On wake, the
power-up sequence runs and the keyboard powers on (5.3). [S][E]

### 6.4 Rail sequences [S]

- Power-up: PB15 high, PB0 low; voltage scaling Range 1; clock set-up (section 3); wait 60 ms; PB12 high; then
  A0.12 requests voltage scaling Range 2 (open question 7).
- Power-down (before STOP2): PB0 high; clock set-up; Range 1; PB12 low; PB15 low.

## 7. Eco mode (automatic power-off) and inactivity

### 7.1 Settings

A0.12 keeps four eco bytes [S], and CONNECT writes the level as RAM/ROM block `0x34` byte 0 [D]:

| Field | Values |
|---|---|
| Level | 0 = Lv1, 1 = Lv2 (default), 2 = Lv3, 3 = Lv4 custom, 4 = eco off ("Disable Ecomode") |
| Lv4 minutes | 1–255 (manual default 60) |
| Lv4 LED | 0 = LED off (suppresses the charging LED), non-zero = on |
| Lv4 action | 0 = power off, 1 = wireless off, 2 = always on |

[G] The Lv4 fields are in another settings block; our unit's ROM block `0x36` starts `3C 01` (60 minutes, 1),
and the manual's Lv4 default is 60 minutes. Our unit's saved level is 4 (eco off) [D].

### 7.2 Timeouts

An inactivity counter counts seconds (1 s task). It is reset by key activity, the power button, connections and
output changes. The timeout depends on the **link state** (bluetooth.md 7.1) [S]:

| Link state | Timeout |
|---|---|
| Idle | none |
| Pairing mode | **180 s** (3 min) |
| Waiting/connecting | **60 s** (1 min) |
| Connected | by eco level: Lv1 **900 s**, Lv2 **1800 s**, Lv3 **2700 s**, Lv4 *minutes × 60*, off: none |

Matches the manual: Lv1 15, Lv2 30, Lv3 45, Lv4 60 (custom) minutes; "ペアリングモードでは3分、登録機器に接続
できない場合は1分で、自動電源オフ（常時電源オン設定の場合は、無線オフ）". [M]

### 7.3 What happens at the timeout [S]

The result is "power off" for Lv1–Lv3 and for Lv4 with action 0; "wireless off" for eco off and for Lv4 with
action 1; for Lv4 with action 2, "wireless off" unless connected, else nothing.

| Result | On battery | On USB power |
|---|---|---|
| Power off | Power-off procedure (yellow fade, Off) | No power-off ([M] "USB 給電中は、自動電源オフしません"). If not connected, switch the output to USB. |
| Wireless off | Radio idle (`B4 01`), link state Idle, LED cleared; any key reconnects [M] | As above |

### 7.4 Fn+ECO (Fn+F11, the position of `10B0` in A0.12's default keymap, keys.md 5)

Cycles Lv1 → Lv2 → Lv3 → Lv4 → Lv1 (from "off" it goes to Lv1) and blinks green "level" times (indicators.md
#8). The change is in RAM until saved (Fn+SAVE). [S][M]

## 8. USB vs Bluetooth output selection

- **PC6 is a USB-power detector, not a mode switch.** It is sampled every 1 ms. [S][E]
- Outputs: Bluetooth slots 0–3 and USB (internal slot 4). The last used output and the last Bluetooth slot are
  saved in flash (bluetooth.md 7.5).
- **USB plugged** (PC6 falls) while On or Powering off: cancel a pending power-off, start USB, start the charging
  state machine, resume the last output (if it was USB, use USB), reset the inactivity timer. [S]
- **USB unplugged** (PC6 rises): stop charging. If On and connected over USB → power off. If On otherwise →
  restart in battery mode and resume the last Bluetooth output. If not On → stay off. [S]
- **Fn+5 (USB)**: switch the output to USB, only if USB power is present. [S][M]
- **Fn+1…4**: switch to that Bluetooth slot (bluetooth.md 7.3), also while USB powered.
- Reports go to USB when the active output is USB, else to the radio (bluetooth.md 5.5). [S]
- Manual hint: with no bond saved, plugging USB puts the keyboard in USB mode. [M]

## 9. Charging

**ikarosu-rc1: not implemented yet** (section 4.5, scope). PC9 and PC7 stay low; whether the battery charges
under ikarosu-rc1 is open question 12. If charging is implemented later, the temperature limits below (stop above
39 °C or at 4 °C and below, start only at 10-35 °C) are safety behaviour and must come with it. The orange charging
LED is never shown (user decision 2026-12-20).

### 9.1 State machine [S]

States: **Not charging (0)**, **Charging (1)**, **Full (2)**.

| Transition | Condition (checked in the 1 s task unless noted) | Actions |
|---|---|---|
| 0 → 1 | USB power present, at boot/plug-in (1 ms task) or when temperature returns to 10–35 °C | Gauge VAlrtTh = `D464`; start a 150 ms timer, then PC9 high; PC7 high; base LED orange (unless Lv4 LED off); restart the gauge rotation; full-check holdoff = 8 s |
| 1 → 0 | USB unplugged, or temperature > 39 °C or ≤ 4 °C | Gauge VAlrtTh = `D4A0`; PC9 low; PC7 high; clear the base LED |
| 1 → 2 | After the 8 s holdoff, current < **1.6 mA** and PC9 reads high | Same pin actions as 1 → 0 (PC9 low, PC7 high), base LED cleared, "full" flag set |
| 2 → 1 | Battery ≤ **97 %** (recharge) | as 0 → 1 |
| 2 → 0 | USB unplugged | as 1 → 0 |
| in 1 | Battery > **69 %** and PC7 high | PC7 low |

Temperature comes from the gauge (Temp high byte, whole °C), checked once per rotation (every 7 s). [S]
The manual adds a 4-hour charge limit ("所定の時間（4時間）を超えても充電が完了しない場合は充電を中止") [M]; no
4-hour timer was found in A0.12, so it is probably done by the charger IC [G].

When full, the battery level reported to the host is forced to 100 % (bluetooth.md 5.6). [S]

### 9.2 Low battery

- **≤ 10 %**, not charging, On: the low-battery alert (indicators.md #15) every 10 s. [S] **ikarosu-rc1 never
  shows it** (user decision 2026-12-20: the keyboard shows its battery only when asked, section 4.5).
- No automatic power-off at a critical level was found in A0.12 (the gauge VEmpty 3.20 V drives RepSOC to 0 %);
  the cell's own protection ends operation. [S][G]

## 10. Timing summary

| Item | Value | Confidence |
|---|---|---|
| System tick | 125 µs (TIM7) | [S] |
| 1 ms / 1 s tasks | from the tick | [S] |
| Gauge poll | one register per second, 7-step rotation | [S] |
| Button debounce / short / long | 50 ms / < 1 s / ≥ 2 s | [S] |
| Power-off fade | 1500 ms | [S] |
| Idle sleep slice | 20 ms (TIM6) | [S] |
| Charging: PC9 delay / full holdoff | 150 ms / 8 s | [S] |
| Pairing / connecting / eco timeouts | 180 s / 60 s / 900, 1800, 2700 s, Lv4 × 60 s | [S][M] |
| Low-battery alert | every 10 s at ≤ 10 % | [S] |

## 11. Test vectors

| Input | Expected |
|---|---|
| RepSOC `0x0000` / `0x09FF` / `0x6300` / `0x64AF` | 1 % / 10 % / 100 % / 100 % |
| Current raw `0xFFF0` (−16) | −0.217 mA |
| Current raw `0x0400` (1024) | 13.9 mA |
| TTE raw `0xFFFF` | 10239 (0x27FF) |
| Cycles raw 29 | `0x001D`; raw 250 → `0x0232` |
| Eco Lv2, connected, no activity | power-off procedure after 1800 s on battery; nothing on USB |
| Eco off, connecting, no activity, battery | wireless off after 60 s |
| Lv4 = 60 min, action 2, connected | nothing |
| Charging, Temp high byte 40 | stop (state 0); at 35 → restart |
| Charging 100 %, current 1.5 mA, PC9 high, holdoff over | Full; LED orange off |
| Full, battery 97 % | charging again |
| Battery boot (PC6 high) | Off and STOP2, no LED; button press → on, pairing slot 1 if no saved output |

ikarosu-rc1 battery level (section 4.5; colours in [indicators.md](indicators.md) 5.1). Status = `0x0000` and FStat
DNR clear unless stated:

| Input | Level | Shown |
|---|---|---|
| RepSOC `0x0000` (0 %) | 1 % | red |
| RepSOC `0x1CFF` (28.99 %) | 29 % | red |
| RepSOC `0x1D00` (29.0 %) | 30 % | yellow |
| RepSOC `0x44FF` (68.99 %) | 69 % | yellow |
| RepSOC `0x4500` (69.0 %) | 70 % | green |
| RepSOC `0x6300` (99.0 %) | 100 % | green |
| RepSOC `0x6400` (100.0 %) | 101 → 100 % (cap) | green |
| RepSOC `0xFFFF` | 256 → 100 % (cap) | green |
| Status `0x0002` (POR), any RepSOC | no level | nothing (LED unchanged) |
| FStat `0x0001` (DNR), any RepSOC | no level | nothing |
| Address 0x36 NACKed (gauge absent) | no level | nothing; next press tries again |
| SCL/SDA held, transfer times out after 2 ms | no level | nothing; I2C2 reset (PE 0 → 1) |
| Any of the above | - | no I2C write is ever issued |

## 12. Open questions

1. **PC9/PC7**: which charger IC and which of its pins (enable, current set, status). Measure on the board. [G]
2. **PB15/PB12/PB0**: which rails. [G]
3. **Gauge part number** (MAX17055 vs MAX1726x) and whether its ALRT pin is wired to the MCU (A0.12 configures no
   input for it). Check the board. [S]
4. The Status/POR read in the poll rotation appears unreachable (counter starts at 1). If the gauge resets
   (battery swapped), A0.12 may never re-initialise until reboot. Intended? [S]
5. The boot condition that selects initialisation mode 0 vs 1 vs none (reset cause?). [S]
6. Where TAlrtTh = `E2E1` (alert at any temperature) is written, and why. [S]
7. **Voltage scaling**: A0.12 sets Range 2 after power-up while running at 80 MHz (Range 2 allows 26 MHz).
   ikarosu-rc1 should stay in Range 1 at 80 MHz unless measured otherwise. [S]
8. Exact sources that reset the inactivity timer (all key presses? reports sent?). [S, partial]
9. RAM block 159 bytes 1–5 (section 4.3). [G]
10. Is the first power-off after reset really silent on the real unit (no yellow), and does the keyboard come
    up Off after the battery is reconnected? [HW pending]
11. Real current draw in Sleep and STOP2 (target: weeks of standby; the manual says about one month per charge).
12. **Safety: does the battery charge under ikarosu-rc1?** The current firmware drives PC9 and PC7 low from boot
    and never changes them (section 4.5). A0.12 drives PC9 high 150 ms after USB power appears and low to stop or
    when full (section 9.1), so PC9 is most likely an active-high charger enable [S][G]. If so, **the battery never
    charges while ikarosu-rc1 runs**: it self-discharges and, if the board also draws from the cell on USB (power
    path unknown), runs down until the cell's protection cuts it off; a Li-ion cell kept empty for months can be
    damaged. If PC9 is instead active-low, or the charger runs on its own, the battery may charge, at the lower
    current (PC7 low) and without A0.12's 10-35 °C rule (the charger IC may have its own limits [G]). Until this is
    known: going back to A0.12 for a while charges the battery as stock does. The battery check of section 4.5 can
    show the trend over days on USB without any write. Finding out for sure needs the board (question 1). [G]
13. With the gauge reset (Status.POR set, e.g. after the battery was disconnected), the read-only approach shows no
    level until A0.12 runs once and re-initialises the gauge. Acceptable, or should a later slice initialise the
    gauge (section 4.4, writes to the gauge only)? [D pending]
