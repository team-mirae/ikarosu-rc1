# EC matrix scan

Behaviour spec for the REALFORCE RC1 JIS (`C1HJ`, STM32L433RCT6, Cortex-M4F at 80 MHz). Reference: Topre's
application image A0.12 (`C1HJ_verA012.rfb`), run in `openhhkb/tools/rc1-emu` with an ADC model, plus the three
read-only dumps of our unit (`openhhkb/firmware/rc1-dump-*.json`). Nothing in this spec was measured on the
keyboard with a scope; see the confidence labels.

What a reading *means* (rest level, depth, pressed or released) is in [calibration.md](calibration.md). Which key
sits at which cell, and what it sends, is in [matrix-map.md](matrix-map.md). This spec covers getting the readings:
pins, the analog sequence, order, timing and scheduling.

Confidence labels used below:

- **hardware**: confirmed on our RC1 (read-only dumps; nothing was sent to the keyboard for this spec).
- **emulated**: observed by running A0.12 in the emulator. Pin sequences and register values are exact;
  absolute timing is only as good as the emulator's clock model.
- **static**: read from the image without running it.
- **guess**: inferred; must be checked on hardware before relying on it.

## Purpose

Measure each of the 82 populated electrostatic-capacitive key positions with the MCU's own 12-bit ADC: A0.12 does
it once every **4 ms** (emulated, timer clock corrected 2026-12-20), ikarosu-rc1 once every **2 ms** on purpose
([calibration.md](calibration.md), "ikarosu-rc1 feel", F1). Each measurement gives a raw count; calibration.md turns
it into pressed or released.

**Correction (2026-12-20).** Earlier versions of this spec said A0.12 reads each key every 2 ms. The emulator used to
clock TIM7 from 80 MHz; the real timer clock is 40 MHz (APB1 /4, doubled, RM0394 6.2.14), so every emulated tick
came twice as fast. With the clock fixed, A0.12's pass is 4 ms. The pin sequence and the order are unchanged.

## The three sensing ICs (what the image allows us to say)

The teardowns show three unidentified ICs on the matrix board. A0.12 does **not** talk to any sensing IC over SPI
or I2C, and it sends them no commands or registers (*emulated*: the per-cell sequence uses only GPIO and ADC1;
SPI1 and I2C2 are configured at start-up for other parts of the firmware). The MCU does all the work itself:

- it pulls one of six **drive lines** low (a strobe; one per physical key row), directly from GPIOA pins;
- it selects one of sixteen **sense channels** (one per physical key column) through two 8-to-1 analogue
  multiplexers that share a 3-bit address and each have their own select line;
- it reads the selected sense channel, after an analogue front end, on ADC1 channel 4 (PC3);
- two further GPIOs (PA0, PC4) are dropped low just before the strobe and raised just after the conversion. They
  control the analogue front end.

So the three ICs are most likely two 8-channel analogue multiplexers (3 address inputs plus one select or enable
input each, for example a 4051-type part) and one analogue front end (an op-amp/integrator with a reset or
discharge switch, controlled by PA0 and PC4). *guess* for the part types; the pin behaviour is *emulated*.
This is the same architecture as the HHKB Professional HYBRID (two multiplexers, a sense op-amp, a discharge
switch, MCU ADC), with six strobes instead of five and sixteen channels instead of fifteen.

## Hardware interface

"High"/"low" are the levels the firmware drives. All outputs are push-pull, low speed, no pull-up or pull-down
(GPIOx_OSPEEDR and GPIOx_PUPDR bits 0 for these pins). *emulated*

| Pin | Role | Level between cells | Level during the measured window |
|---|---|---|---|
| PA1, PA3, PA4, PA5, PA6, PA7 | drive lines D0–D5 (strobes), **active low**; D0 = PA1 … D5 = PA7 | all high | the one being measured low, the rest high |
| PC14, PC0, PC1 | multiplexer address bits a0, a1, a2 (a0 = PC14 is the least significant), shared by both multiplexers | address of the current channel | same |
| PC2 | select multiplexer A (sense channels A0–A7): high while an A channel is scanned, low otherwise | follows the channel | same |
| PC13 | select multiplexer B (sense channels B0–B7): high while a B channel is scanned, low otherwise | follows the channel | same |
| PA0 | front-end control 1; idle high | high | low |
| PC4 | front-end control 2; idle high | high | low |
| PC3 | analogue input, ADC1 channel 4 (ADC1_IN4); GPIO analogue mode | analogue | analogue |
| PB2, PB11 | driven low again at the start of every channel slot. These are the status LED's blue and red channels (indicators.md): the LED is blanked while a cell is measured and lit by its software PWM between slots. Our scan does the same: LED channels low during each measurement | low | low |

Exactly one of PC2 and PC13 is high whenever a cell is measured. Whether a high level *enables* its multiplexer
(rather than the multiplexer's enable being active low) is not visible in the image; it does not matter for an
implementation that reproduces the pin levels in this table.

Other pins seen in the same port setup but not used by the scan: PA2 (left in its reset analog mode: A0.12 never configures it; the emulator shows it as input), PA15 output high, PB10
driven high once. Their roles belong to other specs.

### Port configuration after start-up (A0.12, *emulated*)

Only the bits for the pins above matter to this spec; the rest of each register belongs to other specs.

| Register | Value A0.12 leaves |
|---|---|
| GPIOA_MODER | 0x40005545 (PA0, PA1, PA3–PA7, PA15 output; PA2 left as reset) |
| GPIOC_MODER | 0x545541D5 (PC0–PC2, PC4, PC7–PC11, PC13–PC15 output; PC3 analogue) |
| GPIOA_OTYPER, GPIOC_OTYPER | 0 (push-pull) |
| GPIOA_OSPEEDR, GPIOC_OSPEEDR | 0 (low speed) |
| GPIOA_PUPDR, GPIOC_PUPDR | 0 |

All pin changes in the scan are made through GPIOx_BSRR (set) and GPIOx_BRR (reset), never by read-modify-write
of ODR.

## Matrix

- 6 drive lines × 16 sense channels = 96 cells. 82 are populated (the JIS layout's 82 keys). **hardware**: the
  three dumps of our unit report live readings for exactly 82 keys.
- The drive lines are the physical rows: D0 = function row (Esc, F1–F12, Delete), D1 = number row, D2 = Tab row,
  D3 = Caps row, D4 = Shift row, D5 = bottom row (exceptions on the right edge, below).
- The sense channels are physical columns. A0.12's own key numbering (1–128, "key #") and the cell of every key
  are in [matrix-map.md](matrix-map.md). The cell → key table is a 128-byte constant in A0.12 indexed by
  (multiplexer × 64 + address × 8 + drive line), copied to RAM at start-up; entries 6 and 7 of each group of 8 are
  always 0 (no drive line), and 0 means "no key".

Physical column order of the sense channels, left to right (*emulated*, from the cell table and the key legends):

| Physical column | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Sense channel | A5 | A7 | A6 | A2 | A3 | A0 | B7 | B5 | B6 | B4 | B2 | B3 | B1 | B0 |

Channels A1 and A4 have no keys. Column 5 (A3) has no bottom-row key. The right-edge channel B0 does not follow
the row = drive line rule: it holds Delete (D0), ¥ (D1), Backspace (D2, physically in the number row), Enter (D3,
physically spanning the Tab and Caps rows) and Right Shift (D5, physically the last key of the Shift row). All
other keys sit on the drive line of their physical row; see matrix-map.md.

## One scan pass

A pass visits the 16 sense channels in this order: A0, A1, …, A7, then B0, B1, …, B7 (address 0 to 7 on
multiplexer A, then 0 to 7 on multiplexer B).

**A0.12** (*emulated*, 2026-12-20): each channel gets **two** consecutive 125 µs TIM7 ticks. In the first tick it
converts the cells on drive lines D0–D3, and in the second the cells on D4–D5. So a pass is 32 ticks = **4 ms**,
and each key is converted every 4.000 ms (250 Hz). For example, B0 converts Delete, ¥, Backspace and Enter in its
first tick, then Right Shift (D5; D4 is empty). A3 converts F4, 4, R and F, then V. The empty channels A1 and A4
still take their two ticks. On the RC1 every channel that has cells has all of D0–D3, so "D0–D3 first" cannot be
told apart from "the first four cells first".

**ikarosu-rc1** (decided, calibration.md F1): each channel gets **one slot** of 125 µs that converts all its
populated cells, D0 to D5. A pass is 16 slots = **2 ms**. Never shorter.

### Per channel slot (ikarosu-rc1; A0.12 does the same per tick, on its share of the cells)

1. Blank the status LED: drive PB2 and PB11 low (indicators.md; A0.12 blanks it as part of every channel's scan
   work).
2. If the channel has no populated cell (A1, A4), do nothing more; the slot still takes its 125 µs.
3. Otherwise measure each populated cell of the channel, drive line D0 first and D5 last, skipping drive lines
   with no key on this channel.

### Per populated cell (*emulated*, exact order of pin writes)

1. Select the channel: set PC2 high and PC13 low for an A channel, PC13 high and PC2 low for a B channel. Then
   write the address: clear the address bits that must be 0, then set those that must be 1 (PC14 = a0, PC0 = a1,
   PC1 = a2). A0.12 rewrites the select and address for every cell, even when they have not changed.
2. PA0 low.
3. PC4 low.
4. The cell's drive line low (the strobe edge; all other drive lines stay high).
5. Start one ADC conversion at once (ADC_CR.ADSTART), wait for ADC_ISR.EOC, read ADC_DR. There is no deliberate
   delay between the strobe edge and ADSTART: about 50 instructions pass between the two writes.
6. All six drive lines high in one write (GPIOA_BSRR = 0x00FA).
7. PC4 high.
8. PA0 high.
9. Hand the reading (a 12-bit count) to the key's record (calibration.md) and go on to the next cell.

Levels at the moment of conversion, for checking an implementation with a logic analyser:

| Channel | PC2 | PC13 | PC14 (a0) | PC0 (a1) | PC1 (a2) | PA0 | PC4 | drive line |
|---|---|---|---|---|---|---|---|---|
| A0 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | the cell's line low |
| A2 | 1 | 0 | 0 | 1 | 0 | 0 | 0 | 〃 |
| A3 | 1 | 0 | 1 | 1 | 0 | 0 | 0 | 〃 |
| A5 | 1 | 0 | 1 | 0 | 1 | 0 | 0 | 〃 |
| A6 | 1 | 0 | 0 | 1 | 1 | 0 | 0 | 〃 |
| A7 | 1 | 0 | 1 | 1 | 1 | 0 | 0 | 〃 |
| B0–B7 | 0 | 1 | address bit 0 | address bit 1 | address bit 2 | 0 | 0 | 〃 |

### Timing within a cell

The emulator counts instructions, not cycles. Between consecutive pin writes in steps 1–8 there are 20–40
instructions; the strobe edge (step 4) to ADSTART is about 50 instructions, and ADSTART to reading ADC_DR about 40
instructions including the EOC poll. A whole cell, including the per-key processing hand-off, is roughly 850
instructions (about 11 µs at 80 MHz). A0.12 converts at most four cells per 125 µs tick. Our six cells at about
10 µs apart fit well inside one 125 µs slot. *emulated*;
the real strobe-to-sample delay (likely 0.5–1.5 µs) is an open question and is the main thing to tune on
hardware.

The conversion itself: sampling time 2.5 ADC clock cycles, 12-bit, ADC clock = SYSCLK 80 MHz, so the converter
samples for about 31 ns and converts in about 190 ns.

## Peripheral set-up for the scan (*emulated*)

### Clocks

| Item | A0.12 value | Meaning |
|---|---|---|
| RCC_CR | MSI range 6 (4 MHz), MSIRGSEL = 1 | |
| RCC_PLLCFGR | 0x39602801 | source MSI, M = 1, N = 40, R = 2, R output enabled: 80 MHz |
| RCC_CFGR | 0x00003D0F after switch | SYSCLK = PLL, AHB /1, APB1 /4 (20 MHz), APB2 /16 |
| FLASH_ACR | LATENCY = 4, PRFTEN = 1 | |
| RCC_CCIPR | ADCSEL = 11 | ADC clock = SYSCLK |

### ADC1

| Register | Value | Meaning |
|---|---|---|
| ADC_CR | DEEPPWD cleared, ADVREGEN = 1 at about 13 ms after reset; ADEN = 1 at about 133 ms | regulator first, enable later |
| ADC_CCR (common) | 0 | CKMODE = 00 (asynchronous clock from RCC, i.e. SYSCLK), PRESC = /1 |
| ADC_CFGR | 0x00004000 | AUTDLY = 1; 12-bit, right-aligned, single conversion, software trigger, no DMA |
| ADC_SMPR1 | 0 | 2.5-cycle sampling on channel 4 |
| ADC_SQR1 | 0x00000100 | sequence length 1, first conversion channel 4 |
| ADC_DIFSEL | 0 | single-ended |
| ADC_IER | 0 | polled, no interrupts |

No write of ADCAL was seen in emulation. Because every decision is made relative to a learned rest level
(calibration.md), an ADC offset calibration is not needed for correctness; running it once before ADEN is harmless.

### Scan timer

TIM7 (basic timer on APB1; timer clock 40 MHz because APB1 is divided): PSC = 39, ARR = 124, update interrupt
enabled (DIER.UIE), counter enabled. Update rate 8 kHz, one per 125 µs: one half-channel per update in A0.12.
*emulated* for the register values. *emulated* with the corrected timer clock (2026-12-20) for the 125 µs spacing
seen in the ADC timestamps: 32 ticks per 4.000 ms pass, every pass. The emulator used to run TIM7 at 16 kHz (timer
clock taken as 80 MHz), which showed the same 32 ticks as a 2 ms pass.

TIM6 is also started (PSC = 39999, ARR = 19, 50 Hz). It is not part of the scan.

## Scan rate and latency

A0.12 (*emulated*, timer clock corrected 2026-12-20):

- One pass = 32 ticks × 125 µs = 4 ms. Every key is sampled once per pass: **250 Hz per key**. In a steady
  emulated run every key was converted exactly 4.000 ms after its previous conversion, and the scan ran
  continuously.
- The per-key processing runs in the main context in batches of four key numbers, one batch per tick, covering
  all 128 key numbers once per 4 ms (key numbers with no cell are skipped quickly). A sample is decided about one
  pass after it was converted.
- A press is reported on the first sample past the press threshold; a release needs two consecutive samples past
  the release threshold (calibration.md, "Debounce in A0.12"). In the emulator the key state flips about 8–16 ms
  (mean 14) after the first sample below the release line. Median latency from the line crossing to the USB report
  is about 3 ms for a press and 6 ms for a release.

### Our scan rate (decided 2026-12-20, revised the same day)

One pass every **2 ms** (16 slots × 125 µs), **never faster**. Do not shorten the slot or the pass to cut
latency. This follows ikarosu, where faster scanning on the HHKB Hybrid gave occasional doubled and dropped keys.

The first version of this decision read "no faster than A0.12", at a time when A0.12 was thought to scan every
2 ms. A0.12 actually scans every 4 ms (above), so our 2 ms pass is faster than stock. The user kept it (2026-12-20):
0.3.2 feels steadier than stock, and its two-sample press and release rely on the 2 ms pass. It is now an
intentional deviation ([calibration.md](calibration.md), "ikarosu-rc1 feel", F1–F3). The learners are tied to a
4 ms step, so the pass does not change rest or span. Press and release each need two consecutive samples (F2, F3).

On our RC1 (**hardware**, read-only C3 reads while typing, 2026-12-20), about 1 in 17 releases was still
reported as pressed in a read where the raw value was already below the release line; the next read always showed
it released. That fits A0.12 holding a release for a little while; its exact window is not measured, and no
further testing of it is planned.

## Start-up

- The cell table is copied to RAM, every key record is initialised (calibration.md: rest = 1500, span = 1400),
  ADC1 is brought up, then TIM7 starts the passes.
- In the emulator, with the fuel gauge, the Bluetooth module, ADC and I2C modelled (2026-12-20), the first
  conversion came about 1 s after reset in our run, and the scan then runs continuously.
  The older figures (first pass about 5.3 s after reset, scanning stopped after about 0.42 s) were emulator
  artefacts: HAL timeouts on peripherals that were not modelled yet. An implementation should start scanning as
  soon as the ADC is ready.

## Inputs and outputs

- Input: one 12-bit ADC count per populated cell per pass.
- Output: for each key number (1–128), the latest raw count, handed to the key record of calibration.md, which
  produces the pressed/released state used by the keymap.

## Edge cases

- Empty channels (A1, A4) still use their slot (A0.12: their two ticks), so the pass length stays exactly 2 ms
  (A0.12: 4 ms).
- Exactly one drive line is ever low, and only between steps 4 and 6 of one cell. Never leave a drive line low
  between cells.
- Never set PC2 and PC13 high at the same time.
- A key number with no cell (matrix-map.md, "Unused key numbers") is never sampled; its record keeps its initial
  values (raw 0, rest 1500), which is what the C3 diagnostic block shows for it.

## Test vectors

1. **Pin sequence** (logic analyser or GPIO trace): for key Esc (A5, D0) at the moment of conversion PC2 = 1,
   PC13 = 0, PC14 = 1, PC0 = 0, PC1 = 1, PA0 = 0, PC4 = 0, PA1 = 0, PA3–PA7 = 1. For Delete (B0, D0): PC2 = 0,
   PC13 = 1, PC14 = PC0 = PC1 = 0, PA1 = 0.
2. **Order within a pass**: the first cells of a pass are F5, 5, T, G, B, 無変換 (A0, D0–D5); the last are
   F6, 6, Y, H, N, Space (B7). A0.12 converts D0–D3 in a channel's first tick and D4–D5 in its second; the order
   is the same. Full order of populated cells by channel (channel: cells D0→D5):
   A0: F5, 5, T, G, B, 無変換 · A1: none · A2: F3, 3, E, D, C, Alt · A3: F4, 4, R, F, V ·
   A4: none · A5: Esc, 半角/全角, Tab, Caps, Left Shift, Left Ctrl · A6: F2, 2, W, S, X, Windows ·
   A7: F1, 1, Q, A, Z, Fn · B0: Delete, ¥, Backspace, Enter, Right Shift (D5; D4 empty) ·
   B1: F12, ^, [, ], ↑, → · B2: F10, 0, P, ;, /, ← · B3: F11, -, @, :, ろ, ↓ ·
   B4: F9, 9, O, L, ., Right Ctrl · B5: F7, 7, U, J, M, 変換 · B6: F8, 8, I, K, ",", かな ·
   B7: F6, 6, Y, H, N, Space.
3. **Pass period**: ikarosu-rc1: the strobe for any one key recurs every 2.000 ms ± timer jitter, and slot starts
   are 125 µs apart, including the empty slots A1 and A4. A0.12 (emulated): every 4.000 ms, with 32 ticks 125 µs
   apart; the first tick of A0 converts F5, 5, T, G and the second B, 無変換.
4. **Cell count**: 82 conversions per pass.
5. **Cross-check with A0.12 on hardware**: with the keyboard idle, every populated key's C3 block (calibration.md)
   shows a raw value within about ±25 counts of its rest value, and the 46 unused key numbers show raw 0, rest 1500.

## Open questions

1. Real delay between the strobe edge and the start of sampling, and whether the front end wants a different
   sampling time (A0.12: about 50 instructions; 2.5 ADC cycles). Needs a scope on the RC1. *emulated only*
2. What PA0 and PC4 do exactly (discharge switch, integrator reset, op-amp enable?) and their polarity in hardware
   terms. The sequence (both low only around the conversion) is *emulated*; the roles are a *guess*.
3. Part numbers of the three matrix-board ICs (two multiplexers and a front end is a *guess* from the pin usage).
   Needs a photo of the matrix board.
4. PB2 and PB11 are the LED's blue and red channels, blanked every slot. Whether the blanking is needed for clean readings (LED current coupling into the front end) is not known; we keep it. *static + emulated*.
5. Whether the slot work runs inside the TIM7 interrupt or in a loop paced by it. The pin sequence and 125 µs
   spacing do not depend on this. *emulated*
6. Behaviour on battery and in eco mode (slower scan or pauses between passes) was not reached in emulation.
   (The old emulator's stop after 0.42 s of scanning was an I2C timeout on the missing fuel gauge, not a low-power
   state.) *open*
7. No ADC calibration (ADCAL) was seen. *emulated*; harmless either way.
8. A0.12's 4 ms pass has not been timed on hardware (a scope on a drive line would show it). The release lag seen
   in live C3 reads on our unit fits the 4 ms model. *emulated, consistent with hardware*
