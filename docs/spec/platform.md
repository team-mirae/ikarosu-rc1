# Platform

Behaviour spec for the REALFORCE RC1 (JIS, `C1HJ`) control board, as Topre's application A0.12 sets it up. It covers
the MCU, clocks, the vector table, the pin map, the peripherals and interrupts, and faults. Our application replaces
A0.12 in the application region and has to fit next to Topre's updater, which we never replace
([flash-layout.md](flash-layout.md), [updater-handoff.md](updater-handoff.md)).

Confidence labels used throughout:

- **hardware**: seen on our own RC1 (read-only USB scan, passthrough captures, the same-version re-flash of 2026-12-20).
- **emulated**: A0.12 running in `openhhkb/tools/rc1-emu` (Unicorn). The emulator models RCC, PWR, FLASH, GPIO,
  timers, SPI, USB and the NVIC well enough to boot A0.12 over USB. It does **not** model the ADC, the I2C device, the
  Bluetooth module, the matrix, or the APB prescalers for timer clocks (it clocks timers from SYSCLK), and its GPIO
  registers reset to zero rather than to the silicon reset values.
- **static**: read from the A0.12 image (literals, tables, code structure).
- **guess**: inference with no direct evidence.

Unless a section says otherwise, everything was observed with the USB/Bluetooth select line (PC6) low, which is
USB mode. Bluetooth mode has not been emulated.

## MCU

| Item | Value | Confidence |
|---|---|---|
| Part | STM32L433RCT6: Cortex-M4F, 256 KB flash, 64 KB SRAM (48 KB SRAM1 + 16 KB SRAM2), LQFP64 | static + teardown photos |
| Flash | 0x08000000-0x0803FFFF, 128 pages of 2 KB, 64-bit (double-word) programming | static |
| SRAM | 0x20000000-0x2000FFFF as one block (SRAM2 also aliased at 0x10000000). A0.12's initial stack pointer is 0x20010000, the top of SRAM | static |
| USB | USB FS device only (no OTG, no HS). Full speed, EP0 max packet 8 | hardware |
| FPU | Enabled by A0.12 at reset (CPACR CP10/CP11 full access) | emulated |
| Supply | Built-in Li-ion battery (720 mAh per the reviews) behind a regulator; USB-C for power and data. The MCU supply voltage has not been measured. Treat VDD as 3.3 V nominal, VDDUSB valid only in USB mode | guess |

## Reset and what the application can expect on entry

Topre's updater lives at 0x08000000 and runs first after every reset. It jumps to the application at 0x08010000
when the boot record does not ask for an update ([updater-handoff.md](updater-handoff.md)). The updater's code is not
available to us; nothing below depends on it beyond what A0.12 shows it needs.

A0.12 assumes very little from the updater:

- It sets **VTOR = 0x08010000 itself** (during its clock set-up, about 12 ms after reset in the emulator). Our
  application must do the same, early, before enabling any interrupt.
- It configures every clock it uses from scratch through the standard ST HAL sequence (MSI range 6 = 4 MHz assumed as
  the starting clock: the first SysTick reload it programs is 3999, 1 ms at 4 MHz).
- It enables every peripheral clock it uses itself.
- It does not read anything the updater might leave in RAM.

What we do **not** know is whether the updater leaves the system in reset state when it jumps (clocks on MSI 4 MHz,
peripherals off, interrupts disabled) or jumps after it has run USB. A0.12's own clock code would fail (HAL error)
if entered with the PLL already driving SYSCLK, which suggests the updater leaves MSI as SYSCLK, but this is a guess.
**Our application must not assume reset state.** On entry it must: disable interrupts, set VTOR, switch SYSCLK to
MSI, turn the PLL off, reset the peripherals it will use through their RCC reset bits, clear any pending NVIC
interrupts, and set the stack pointer from its own vector table.

## Vector table

| Item | A0.12 | Our application |
|---|---|---|
| Location | 0x08010000, the first bytes of the application region | Same: the updater jumps to the vector table at 0x08010000 |
| Size | 99 words (16 system + 83 IRQ), 0x18C bytes, the STM32L43x IRQ count | At least through IRQ 82 (FPU); the updater only reads words 0 and 1 (guess) |
| Word 0 | Initial MSP 0x20010000 | Must point into SRAM; 0x20010000 recommended |
| Word 1 | Reset handler, Thumb bit set | Same |
| Installed IRQ handlers | IRQ 23 EXTI9_5, IRQ 54 TIM6_DAC, IRQ 55 TIM7, IRQ 67 USB_FS. Every other IRQ slot points to one shared default handler; the slots for peripherals the L43x lacks are zero | Whatever we need |

Static: the reserved/zero IRQ slots (29, 30, 42-48, 50, 52, 53, 61-63, 75, 79) match the peripherals the L43x lacks,
which is how the part was pinned down.

## Clocks

### Clock tree A0.12 uses

| Item | Value | Confidence |
|---|---|---|
| PLL source | MSI, range 6 (4 MHz), MSI PLL-mode (LSE trimming) off | emulated |
| PLL | M = 1, N = 40 (VCO 160 MHz), R = 2 (PLLCLK 80 MHz), P = 7 and Q = 8 programmed but their outputs not enabled | emulated |
| SYSCLK / HCLK | 80 MHz (AHB /1) | emulated |
| PCLK1 (APB1) | /4 = 20 MHz; APB1 timer clock 40 MHz (TIM2, TIM6, TIM7) | emulated (register values); the timer doubling is from RM0394 |
| PCLK2 (APB2) | /16 = 5 MHz; APB2 timer clock 10 MHz (TIM1, TIM15, TIM16) | emulated |
| Flash latency | 4 wait states, prefetch on | emulated |
| 48 MHz clock | HSI48 on, CLK48SEL = HSI48. **CRS is not enabled** (HSI48 runs untrimmed, not synced to USB SOF) | emulated |
| ADC clock | CCIPR ADCSEL = system clock, ADC common CKMODE = 0 (asynchronous kernel clock) | emulated |
| I2C2 clock | I2C2SEL left at reset = PCLK1 (20 MHz) | emulated |
| LSE, LSI, RTC | Not used | emulated (no writes) |
| SysTick | HAL time base, 1 ms, reload set for the current HCLK each time the clock changes (79999 at 80 MHz, 19999 at 20 MHz, 3999 at 4 MHz), priority 15 | emulated |

### Clock sequence at boot (emulated, USB mode)

1. About 12 ms after reset: voltage range 1, then MSI + HSI48 + PLL as above: **80 MHz**.
2. GPIO, EXTI, ADC, I2C2, SPI1 and TIM6/TIM7 set up (13 ms).
3. About 71 ms: a power-up sequence for the board (pins in the pin map: PB15 high, PB0 low, then PB2, PB10, PB11, PC8
   low). The clock drops to **20 MHz** (same PLL, R = 8). A 60 ms HAL delay runs.
4. About 132 ms: PB12 goes high, then the **voltage scaling is set to range 2**, and immediately afterwards the clock
   is reconfigured back to **80 MHz** (R = 2), with HSI48 kept for USB in USB mode. A second, otherwise identical
   configuration without HSI48 exists for Bluetooth mode (static); which one runs is chosen by reading PC6.
5. The USB peripheral is started (VDDUSB marked valid, USB IRQ enabled) at about 133 ms.

**Finding (static + emulated): A0.12 runs SYSCLK at 80 MHz in voltage range 2.** RM0394 limits range 2 to 26 MHz.
Our application must stay in **range 1** whenever SYSCLK is above 26 MHz. Do not copy this.

### What our application should do

Use the same tree (MSI 4 MHz -> PLL 80 MHz, HSI48 for USB, 4 wait states, range 1) unless a later spec decides on
a lower clock for battery life. Enable **CRS synchronised to USB SOF** when USB is in use; A0.12 does not, but the
part's HSI48 accuracy is only within spec for USB when CRS trims it. Any change to APB prescalers changes the timer
and I2C/SPI clocks below; the timer values in this spec assume A0.12's /4 and /16.

## Pin map

Every pin A0.12 configures explicitly. Modes are **emulated** and exact (read from A0.12's GPIO init calls and their
arguments, not from the emulator's GPIO registers, which reset to zero instead of the silicon values). Pins not
listed are left at their silicon reset state: analog mode, except PA13/PA14/PA15 which reset to SWD/JTAG alternate
functions (A0.12 reconfigures PA15). Roles come from this spec's own tracing and from the sibling specs that own each
subsystem; the owning spec is authoritative for timing and behaviour.

| Pin | Mode (all outputs push-pull, no pull, low speed, start low) | Role | Owner spec | Confidence |
|---|---|---|---|---|
| PA0 | output | Sense front-end control 1 (dropped low just before each strobe, raised after the conversion) | [ec-scan.md](ec-scan.md) | emulated (role guess) |
| PA1, PA3, PA4, PA5, PA6, PA7 | output | Matrix drive (strobe) lines: raised together, one taken low per step | ec-scan.md | emulated |
| PA8 | input, EXTI line 8, falling edge, IRQ EXTI9_5, no pull | Power button, active low; wake source | [power.md](power.md) | static (role guess) |
| PA15 | output, idles high | SPI1 chip select for the Bluetooth module, active low (software NSS) | [bluetooth.md](bluetooth.md) | emulated |
| PB0 | output | Power-rail sequencing: low in power-up, high in power-down | power.md | emulated (role guess) |
| PB1 | output | Changes at run time; role unknown | - | emulated |
| PB2 | output | Status LED **blue** (high = lit). Also forced low at each scan slot | [indicators.md](indicators.md), ec-scan.md | static + emulated |
| PB3 / PB4 / PB5 | alternate function AF5, very high speed | SPI1_SCK / SPI1_MISO / SPI1_MOSI (Bluetooth module) | bluetooth.md | emulated |
| PB6 | input, no pull, no EXTI | Bluetooth module ATTENTION, active low | bluetooth.md | static |
| PB10 | output | Status LED **green** (high = lit) | indicators.md | static + emulated |
| PB11 | output | Status LED **red** (high = lit). Also forced low at each scan slot | indicators.md, ec-scan.md | static + emulated |
| PB12 | output | Power-rail sequencing: high 60 ms after PB15 in power-up | power.md | emulated (role guess) |
| PB13 / PB14 | alternate function AF4, **open drain**, very high speed | I2C2_SCL / I2C2_SDA (battery fuel gauge at 0x36) | power.md | emulated |
| PB15 | output | Power-rail sequencing: first high in power-up | power.md | emulated (role guess) |
| PC0, PC1, PC14 | output | Sense multiplexer address a1, a2, a0 (PC14 least significant) | ec-scan.md | emulated |
| PC2, PC13 | output | Sense multiplexer A / B select (exactly one high while a cell is measured) | ec-scan.md | emulated |
| PC3 | analog, connected to the ADC (ASCR) | **ADC1_IN4**, the matrix sense input | ec-scan.md | emulated |
| PC4 | output | Sense front-end control 2 (moves with PA0) | ec-scan.md | emulated |
| PC6 | input, EXTI line 6, falling edge, IRQ EXTI9_5, no pull | **USB power / mode select**: read at boot to choose USB or Bluetooth set-up; low = USB (emulated). Falling edge = USB plugged (power.md) | power.md | emulated + static |
| PC7, PC9 | output | Charging control lines, driven high when USB power is present | power.md | static (role guess) |
| PC8 | output | Driven low in the power-up sequence; role unknown | - | emulated |
| PC10 | output | Bluetooth module reset: pulsed high about 10 ms during module bring-up | bluetooth.md | static (role guess) |
| PC11 | output | Bluetooth module power/enable, high after bring-up | bluetooth.md | static (role guess) |
| PC12 | input, no pull | Bluetooth module READY, high = ready | bluetooth.md | static |
| PC15 | output | High from the end of the power-up sequence; role unknown | - | emulated |
| PA11, PA12 | not configured by A0.12 | USB_DM / USB_DP. A0.12 leaves them in their reset (analog) mode and USB works on hardware. Our application should configure them as RM0394 asks (AF10) | [usb.md](usb.md) | hardware + emulated |
| PA13, PA14 | not configured | SWDIO / SWCLK: stay usable for a debugger while A0.12 runs. Our application must leave them as SWD | - | emulated |
| PA2, PA9, PA10, PB7, PB8, PB9, PC5, PH0, PH1 | not configured | Unused by A0.12; leave in analog mode | - | emulated |

The status LED is one RGB LED between F12 and Delete; there is no backlight and no Caps Lock LED (hardware: the
user's unit). An early note from FaKeFORCE's reading of the US image named PC11/PC10/PC2 as the LED channels; that
does not match A0.12 (indicators.md traced the LED to PB2/PB10/PB11, and PC10/PC11 to the Bluetooth module). What
this spec's tracing saw on PC10/PC11 in USB mode (PC11 high after each module SPI exchange, PC10 pulsing about 11 ms
every 713 ms) fits the module reset/enable reading.

The matrix itself (drive/sense timing, multiplexer addressing, thresholds) belongs to ec-scan.md. This spec only
fixes which pins the matrix uses and that the sense value arrives on ADC1 channel 4.

### Power-up and power-down sequences (emulated, order exact, roles guessed)

Power-up (owned by [power.md](power.md)), run once at boot about 71 ms after reset: interrupts off; PB15 high; PB0 low; clock to 20 MHz; delay 60 ms
with interrupts on; PB12 high; voltage range 2 (see the finding above); then the mode-dependent 80 MHz set-up.
Power-down (static, not exercised): PB0 high; clock to 20 MHz; range 1; PB12 low; PB15 low.

Our application should reproduce the power-up order and the 60 ms gap until a hardware spec says why it exists,
but use range 1 throughout.

## Peripherals A0.12 uses

| Peripheral | Clock enable | Configuration (emulated register values) | Use |
|---|---|---|---|
| GPIOA/B/C | AHB2 | See the pin map | - |
| ADC1 | AHB2, kernel = SYSCLK | One regular conversion of channel 4 (PC3), sampling time 2.5 cycles, single conversion, software trigger, AUTDLY set, voltage regulator on | Matrix sense |
| SPI1 | APB2 | Master, mode 3 (CPOL 1, CPHA 1), 8-bit frames with FRXTH, MSB first, software NSS (CS on PA15), baud = PCLK2/32 = 156 kHz | Bluetooth module link. At boot the application sends the module a name ("REALFORCE") and the USB VID/PID; framing belongs in a Bluetooth spec |
| I2C2 | APB1, kernel = PCLK1 | TIMINGR 0x00100822 (about 400 kHz from 20 MHz), no own address use | One slave at 7-bit address 0x36, accessed about once a second: the battery fuel gauge ([power.md](power.md)) |
| TIM7 | APB1 | Prescaler 39, auto-reload 124, update interrupt. 8 kHz (125 us) at the 40 MHz timer clock | Scan/housekeeping tick. A0.12's scan takes two ticks per sense channel, so a 4 ms pass (ec-scan.md). Emulated with the timer clock corrected on 2026-12-20; the emulator used to take the timer clock as 80 MHz and ran TIM7 at 16 kHz |
| TIM6 | APB1 | Prescaler 19, auto-reload 39999 (50 Hz at 40 MHz), interrupt enabled in NVIC, **counter not started at boot** | Started on some event not seen in the emulator |
| EXTI | - | Lines 6 (PC6) and 8 (PA8), falling edge, interrupt mask set, event mask clear | USB power/mode change and the power button |
| PWR | APB1 | Voltage scaling (see clocks), VDDUSB valid in USB mode | - |
| USB FS | APB1 | Device, 4 HID interfaces (see vendor-protocol.md for interface 2) | USB HID |
| FLASH | - | Latency/prefetch; page erase and double-word programming in 0x08030000-0x0803FFFF ([flash-layout.md](flash-layout.md)) | Settings, boot record |
| SYSCFG | APB2 | EXTI routing only | - |

Referenced in the image but not written in a USB-mode boot (static): DMA1, COMP, TIM1, TIM2, TIM15, TIM16. The CRC
peripheral is not used; every CRC in A0.12 is a table-driven software CRC-16/MCRF4XX. **No USART, LPUART, SPI2/3,
I2C1/3 or TSC.** **IWDG and WWDG are never started.**

## Interrupt priorities

AIRCR PRIGROUP = 3 (4 bits of pre-emption priority, no sub-priority).

| Interrupt | Priority (0 = highest) |
|---|---|
| USB_FS (IRQ 67) | 0 |
| EXTI9_5 (IRQ 23) | 1 |
| TIM6_DAC (IRQ 54) | 1 |
| TIM7 (IRQ 55) | 1 |
| SysTick | 15 |

Our application is free to choose its own, but USB must not be starved by the scan tick: keep USB at least as urgent
as the scan timer, and keep flash erase/program out of interrupt context (a 2 KB page erase stalls the bus for about
22 ms; see flash-layout.md).

## Faults and watchdog

- **NMI and HardFault** (static): both check the flash ECC register for a **double ECC error** (ECCD). If one is
  flagged, the handler takes the failing address, clears the flag, and **programs that double word to all zeros**
  (RM0394 allows programming all-zero over a non-erased double word). Then, whether or not there was an ECC error,
  it calls `NVIC_SystemReset`. This is how A0.12 recovers from a settings write cut short by power loss: the torn
  double word reads back as zeros, so the journal/bank checksums reject it ([flash-layout.md](flash-layout.md)).
- MemManage, BusFault and UsageFault handlers loop forever (static). The HAL error handler disables interrupts and
  loops.
- There is **no watchdog**. A hung A0.12 stays hung until power is removed, and the built-in battery keeps it
  powered when USB is unplugged.

Our application must do better:

- Start the **IWDG** (LSI) early with a timeout of a few seconds and refresh it from the main loop only. It must
  keep being refreshed across long flash operations and across the E0 hand-off delay
  ([updater-handoff.md](updater-handoff.md)).
- Handle a flash ECC double error the way A0.12 does (NMI: zero the failing double word if it lies in the
  settings area 0x08030000-0x0803FFFF, clear ECCD, reset). Never zero a double word in the updater or application
  regions; report and reset instead.
- On HardFault and the other faults: write nothing else to flash, then `NVIC_SystemReset`. A reset lands in Topre's
  updater, which re-enters our application, so a fault loop shows up as repeated enumerations rather than a dead
  keyboard.
- Never run code that could fault between writing the boot record and the reset in the E0 path.

## Test vectors

| Check | Expected |
|---|---|
| Word 0 of the vector table at 0x08010000 | A value in 0x20000000-0x20010000 |
| VTOR after start-up | 0x08010000 |
| SYSCLK after start-up | 80 MHz with PWR VOS = range 1 |
| SysTick reload at 80 MHz, 1 ms | 79999 |
| TIM7 period with PSC 39, ARR 124 at 40 MHz | 125 us |
| A0.12 scan pass (32 TIM7 ticks), emulated | 4.000 ms per key |
| ikarosu-rc1 scan pass (16 slots of 125 us) | 2.000 ms per key |
| PC6 low at boot | USB mode: HSI48 on, USB enumerates as 0853:031A |

## Open questions

1. What state the updater leaves the MCU in when it jumps to 0x08010000 (clocks, enabled peripherals, pending
   interrupts, which stack). *guess: reset state, MSI 4 MHz.*
2. PA8 as the power button, PB6/PC12 as the Bluetooth ATTENTION/READY lines and PC10/PC11 as module reset/enable are
   static readings by the owning specs; none has been seen on hardware. *static.*
3. PB2 and PB11 are LED channels (indicators.md) that the scan blanks at every slot (ec-scan.md, settled: the LED is
   lit by software PWM between slots). Whether that blanking matters for reading quality is unknown; we keep it.
4. What PB0, PB12, PB15, PC8 and PC15 switch (sensing supply, radio supply, LDO enable). *guess.*
5. Bluetooth mode (PC6 high) has never been emulated: pin levels, the MSI-only clock variant, and when TIM6 runs are
   unknown there.
6. Whether A0.12's range-2 operation at 80 MHz has caused instability on real units. *hardware: our unit types
   fine on A0.12, so it at least mostly works; not a reason to copy it.*
7. The supply voltage and whether VDDUSB is tied to VDD. *not measured.*
