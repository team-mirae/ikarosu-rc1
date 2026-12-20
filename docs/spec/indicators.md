# Spec: indicators (the single status LED)

Status: written 2026-12-20 from Topre's A0.12 application (`C1HJ_verA012.rfb`), by static analysis and by running
A0.12's own LED code in the emulator (`openhhkb/tools/rc1-emu`). Not yet checked against the real LED except where
marked. Board: REALFORCE RC1 JIS (`C1HJ`), STM32L433RCT6.

ikarosu-rc1 (2026-12-20): the LED rule (section 1.1), the battery check with its own thresholds (section 5.1, feature
5's first slice; implementation not started) and every pattern checked against the rule (section 5.2).

Related specs: [power.md](power.md) (power states, charging, battery level, eco mode, sleep),
[bluetooth.md](bluetooth.md) (link states and slots that most patterns report).

Confidence labels used below: **[HW]** confirmed on our hardware, **[E]** seen in the emulator running A0.12,
**[S]** static analysis of A0.12, **[M]** Topre's printed manual (`E13C1HJ11JP-Rev1`, page 3 "LED インジケータ"),
**[G]** guess.

## 1. Purpose

Drive the one status LED (between F12 and Delete) so the user can see the connection (USB or Bluetooth slot),
pairing, power-off, charging, low battery and the result of Fn functions.

### 1.1 ikarosu-rc1 LED rule

**Decision (2026-12-20, the user's call): the LED is off unless there is a genuine reason the user needs to take
action, or the keyboard is in a special temporary state (such as US ANSI compatibility mode).** It is a design rule
for every future spec, not only for the battery. Two decisions of the same day apply it:

- **The keyboard shows its battery only when asked** (the battery key, section 5.1). No automatic battery LEDs:
  A0.12's low-battery alert (row 15) is not implemented.
- **No charging indicator** (row 14 is not implemented): if USB is plugged in, the battery is charging, and no
  indicator is needed. (This is about the LED only. Whether the firmware actually enables the charger is a
  separate question: power.md open question 12.)

Read with the battery decision, the rule also allows a short answer to something the user has just asked for with
a key whose only effect is that answer (battery check, slot check). Section 5.2 checks every pattern against the
rule.

## 2. Hardware

The status LED is **one RGB LED with three channels**, each on its own GPIO, driven high to light. It is not
bi-colour and it is not driven by a hardware timer. **[S][E]** (The earlier analysis note "PC11/PC10/PC2", from
FaKeFORCE's reading of the US image and repeated in [platform.md](platform.md), does not match A0.12: the LED
render code writes only GPIOB bits 11, 10 and 2, and in the emulator the host LED command `A1` with mask 1/2/4
toggles exactly PB2/PB10/PB11. PC10/PC11 are the Bluetooth module's reset and enable lines (bluetooth.md 3),
which explains platform.md's "PC11 high, PC10 pulses about 11 ms"; PC2 belongs to the key matrix. platform.md's
pin map should be reconciled with this section.)

| Channel | Pin | Lit when | Confidence |
|---|---|---|---|
| Red | **PB11** | pin high | [S][E] |
| Green | **PB10** | pin high | [S][E] |
| Blue | **PB2** | pin high | [S][E] |

Two more outputs are switched with the LED [S]:

| Pin | A0.12 behaviour | Reading |
|---|---|---|
| **PC8** | Driven high whenever the LED becomes active (any pattern starts); driven low when the LED is switched fully off; also forced low in the last 100 ms of the power-off fade. | [G] supply/enable for the LED (or its driver). |
| **PB1** | If it reads low when the LED becomes active, it is driven high. Driven low only by the power-off sequence (after the fade, before sleep/off). | [G] a shared peripheral rail that the LED needs. |

All five pins are push-pull outputs, no pull, low speed, initial level low (from the GPIO set-up at boot) [S].

### 2.1 Software PWM

Brightness per channel is 0–255 in the firmware's colour model, rendered as a 6-bit software PWM [S][E]:

- Duty value per channel `d = colour >> 2` (0–63).
- One PWM step per 125 µs system tick (TIM7, 8 kHz; see power.md section 3). 63 steps make one PWM period:
  **7.875 ms, about 127 Hz**.
- At step 0 every channel with `d != 0` is driven high, every channel with `d == 0` low. At each later step
  `s` (1–62) a channel is driven low once `d <= s`. So a channel is high for `d` of 63 steps; `d = 63` (colour
  252–255) is always on.
- While the LED is active the MCU never sleeps (the sleep condition in power.md section 6.2 requires the LED
  inactive), because the PWM needs the 8 kHz tick.

Deliberate freedom for ikarosu-rc1: any PWM method (hardware timer channels are not available on these pins, so
software PWM or plain on/off) is acceptable if the perceived colours below are kept. [G] Plain on/off with
"any non-zero channel = on" would turn orange (255,128,0) into yellow and purple (64,0,255) into magenta-ish, so
keep at least two duty levels.

## 3. Colours

| Name | R,G,B (0–255) | Used for |
|---|---|---|
| Green | 0,255,0 | USB, battery ≥ 30 %, eco level |
| Blue | 0,0,255 | Bluetooth (pairing, connecting, connected, slot number) |
| Red | 255,0,0 | Battery < 10 %, low-battery alert |
| Yellow | 255,255,0 | Power-off, battery 10–29 %, simple mode "will disable" |
| Orange | 255,128,0 | Charging |
| Cyan | 0,255,255 | Keymap number |
| Purple | 64,0,255 | APC setting number, simple mode "will enable" |
| White | 255,255,255 | Settings saved, simple-mode toggle done |
| Magenta | 255,0,255 | Shown 1.5 s by one vendor command (not identified) [S] |

## 4. Animation engine

A0.12 runs the LED state machine from a **1 ms tick** [S][E]. It keeps three layers; the highest active layer is
shown [E]:

(The 1 ms tick is counted from TIM7's 125 µs ticks, eight per millisecond. Until 2026-12-20 the emulator ran TIM7
twice as fast as the real 40 MHz timer clock allows (ec-scan.md, "Correction"). The durations below are given in
firmware milliseconds, i.e. counted ticks, and agree with the static reading. They do not change.)

1. **Flash layer** (highest, expires by itself). Kinds:
   - *Solid for T*: colour for T ms, then the layer ends.
   - *Fade for T*: brightness ramps up from 0 by 1/255 of full scale per ms (full after 255 ms), holds, and ramps
     down over the last 255 ms, total T ms. With T = 1000: 100 at 100 ms, 200 at 200 ms, full from about 255 ms to
     745 ms, back to 0 at 1000 ms [E].
   - *N blinks of period P*: on for P/2, off for P/2, repeated N times, then the layer ends.
2. **Pattern layer** (persists until replaced or cleared). Kinds:
   - *Solid* (no timeout).
   - *Groups*: N blinks (on P/2, off P/2), then a further gap G off, repeated. Example N=1, P=1000, G=1500: on
     500 ms, off 2000 ms, period 2500 ms [E]. Example N=4, P=200, G=300: four 100/100 ms blinks, then 400 ms off
     (the last blink's 100 ms off plus G), period 1100 ms [E].
   - *Breathing*: triangle wave from 0 to full over P/2 and back to 0 over P/2, repeated. With P = 3000: 42 at
     250 ms, 127 at 750 ms, 255 at 1500 ms, 127 at 2250 ms, 0 at 3000 ms [E].
3. **Base layer** (lowest, persists): a solid colour. Only charging uses it.

When a flash ends the display returns to the pattern layer (restarting its cycle) or, if none, the base layer
[E]. [E] quirk: if the pattern is *solid*, A0.12 keeps showing the flash's colour after the flash ends instead of
the solid pattern's colour, until the pattern is set again. Treat this as a bug, not intended behaviour.

Clearing: "clear flash" ends the flash layer; "clear pattern" ends flash and pattern layers; "clear base" ends the
base layer. When no layer is active the LED is switched off fully (PC8 low).

## 5. Every pattern A0.12 shows, and when

N below means "slot or setting number": slot 1 → 1 blink … slot 4 → 4 blinks. Internally slots are 0–3 and the
blink count is index + 1.

| # | Situation | Layer and pattern | Ends | Confidence |
|---|---|---|---|---|
| 1 | **Pairing mode** (Fn+P, PAIR RUN) | Pattern, blue *breathing*, P = 3000 ms | Slot chosen, PAIR ESC, timeout (power.md 7) | [S][E]; manual says "青点滅（ゆっくり）" [M]; user saw a slow blue blink on the real unit [HW] |
| 2 | **Waiting to pair on slot N** (Fn+1…4 in pairing mode; Fn+1…4 on an empty slot; first power-on with no saved output → slot 1) | Pattern, blue *groups*: N blinks of 500 on/500 off, then 1500 ms off, repeated | Host bonds and connects, or timeout | [S][E]; [M] "ペアリング待ち: 指定したスロット番号と同じ回数だけ青点灯" |
| 3 | **Connecting to bonded slot N** (power-on, Fn+1…4 on a bonded slot, link lost) | Pattern, blue *groups*: N blinks of 100 on/100 off, then 300 ms off, repeated | Connected or timeout | [S]. The manual's "接続待ち: Bluetooth 青点灯" describes this loosely [M]. |
| 4 | **Waiting for USB** (output switched to USB, host not yet configured the device) | Pattern, green *solid* | Configured | [S] |
| 5 | **Connected** | Pattern cleared, then flash *solid for 1200 ms*: blue (Bluetooth) or green (USB) | 1.2 s | [S]; [M] "接続完了 … (その後消灯)" |
| 6 | **Slot check** (Fn+F9 PAIR CHK, or a short power-button press while connected) | USB: flash green *solid 2200 ms*. Bluetooth slot N: flash blue *N blinks, P = 500* (250/250) | — | [S]; [M] "接続中スロット確認" |
| 7 | **Battery check** (Fn+F10 BATT CHK) | Flash *solid 1000 ms*: green if level ≥ 30 %, yellow if 10–29 %, red if < 10 % | 1 s | [S]; [M] same thresholds. **ikarosu-rc1 uses other thresholds: section 5.1** |
| 8 | **Eco level** (Fn+F11 ECO, cycles Lv1→Lv2→Lv3→Lv4→Lv1) | Flash green *N blinks, P = 500*, N = new level (1–4) | — | [S]. The manual says "緑点灯（その後消灯）, OFF は赤点灯" [M]; A0.12's key never reaches OFF, and no red eco pattern was found. See open question 3. |
| 9 | **Keymap** (Fn+F1…F4 MAP1–4, or the keymap-cycle function) | Flash cyan *N blinks, P = 500* | — | [S]; [M] "水色点灯" |
| 10 | **APC setting** (Fn+Q/W/E/R APC1–4, and APC next/previous functions) | Flash purple *N blinks, P = 500* | — | [S]; [M] "紫色点灯" |
| 11 | **Save settings** (Fn+SAVE) | Flash white *fade, T = 1000* | 1 s | [S]; [M] "白点灯" |
| 12 | **Simple mode chord** (Fn+S+M held) | While held: purple (the chord will enable simple mode) or yellow (will disable), refreshed as a 120 ms solid flash every 100 ms, so it looks solid. After 3 s held: white *solid 1000 ms*, mode toggled and saved | Release or 3 s | [S]; [M] (page 7) |
| 13 | **Power-off** (button held, unplugging while on USB, PAIR DEL on battery, eco timeout) | All layers cleared, then flash yellow *fade, T = 1500* | Off after 1.5 s | [S]; [M] "電源オフ: 黄点灯（その後消灯）". The first power-off after a reset is silent (no fade), whatever triggers it: A0.12 boots on battery straight into "off" through this path (power.md 5.1). After a USB boot, the first user power-off is therefore also silent [S] (open question 7). |
| 14 | **Charging** (USB power present, charger on) | Base orange *solid* | Full, charging stopped, or USB removed | [S]; [M] "充電中: 橙色に点灯". Suppressed when eco is Lv4-custom with its LED flag off [S]. **Never shown by ikarosu-rc1** (section 1.1). |
| 15 | **Low-battery alert** (level ≤ 10 %, not charging, powered on) | Every 10 s: flash red *2 blinks, P = 500* (250/250 twice) | While the condition holds | [S]; the manual says "赤点滅（10秒に1回）" [M]; a reviewer saw a double red blink at 10 % (public source, matches A0.12). **Never shown by ikarosu-rc1** (section 1.1). |
| 16 | **Host-set colour** (vendor command `A1`) | Channel mask bit 0 = blue, bit 1 = green, bit 2 = red, with a level and a duration | Duration | [E] (mask 1 → PB2, 2 → PB10, 4 → PB11). Byte layout belongs in the vendor-channel spec. |
| 17 | One unidentified vendor command | Flash magenta *solid 1500 ms* | 1.5 s | [S] |

Physical keys come from A0.12's default Fn layer ([keys.md](keys.md) 4 and 5, read from our unit's ROM defaults)
[S][D]: 1–4 = slots, 5 = USB, P = PAIR RUN, Esc = PAIR ESC, Delete = PAIR DEL, F1–F4 = MAP1–4, Q/W/E/R = APC1–4,
F6/F7/F8 = mute/vol−/vol+, **F9 = PAIR CHK, F10 = BATT CHK, F11 = ECO, F12 = SAVE**. (Corrected 2026-12-20: this
paragraph said F10/F11/F12 for PAIR CHK/BATT CHK/ECO; the codes `10A2` `10B3` `10B0` `1001` sit at F9-F12 in the
ROM defaults, and a review also gives Fn+F10 = battery, Fn+F11 = eco.)

Nothing is shown for caps lock or other host LEDs (the RC1 has no caps-lock indicator).

**ikarosu-rc1 decision (2026-12-20, the user's call): no "running" heartbeat.** Once the host has configured the
device, the LED stays fully off while the keyboard is in normal use, as A0.12 does after row 5. Bring-up images
may signal differently, but a released image must not blink green or blue while it simply runs. Patterns that
report an event (waiting for the host, updater hand-off, and the rows above once implemented) are unaffected.

**ikarosu-rc1 addition (0.4.0): ANSI mode.** While ANSI compatibility mode is on, pattern layer, cyan (0,255,255)
*groups* N = 1, P = 2000, G = 0: 1000 ms on, 1000 ms off. It is the lowest pattern: any event pattern replaces it
and it is set again when that pattern ends; it is not shown during USB suspend. Cyan is free on ikarosu-rc1 because
A0.12's only cyan pattern (row 9, Topre keymaps MAP1-4) is never implemented. Not a heartbeat: it reports a
non-default state that changes what the keys type. Details and reasons: [ansi.md](ansi.md) 8.

### 5.1 ikarosu-rc1: battery check (feature 5, first slice)

**Decision (2026-12-20, the user's call).**

| Item | ikarosu-rc1 |
|---|---|
| Key | **Fn + F10** (key index 120): the position of A0.12's BATT CHK. Today our default keymap has `0000` (no key) there; it becomes the custom keycode **`7E0A` "Battery"** ([keys.md](keys.md) 4, [vial.md](vial.md) 7.3 and 8.3). Any key the user maps to `7E0A` in Vial does the same. |
| Level | Read from the fuel gauge at the press ([power.md](power.md) 4.5): a whole percent 1-100. |
| Pattern | Flash layer, *solid*, **1000 ms** (A0.12's duration, row 7). |
| Colour | **green** (0,255,0) if level ≥ 70 %; **yellow** (255,255,0) if 30 % ≤ level < 70 %; **red** (255,0,0) if level < 30 %. |
| No level (gauge reset, not ready, absent or an I2C error) | **Nothing**: no flash, the LED stays as it is ([power.md](power.md) 4.5, "Errors"). |
| Release, holding the key | Release does nothing. Holding gives one flash (one press). |

**Deliberate difference from A0.12 [D]: thresholds 70 % / 30 % instead of 30 % / 10 %.** The user prefers three
even, readable bands. With A0.12's thresholds green covers 30-100 %, so green says little, and red only appears
when the cell is almost empty. Only the battery check uses these thresholds; ikarosu-rc1 has no other battery
pattern.

The colours are plain on/off channels (green = G, yellow = R + G, red = R), so they need no PWM. Green is free on
ikarosu-rc1: its "waiting for the host" is magenta, not A0.12's green (row 4).

Not part of this slice: blink counts, gradients, a CLI or vendor command for the level, and any automatic battery
LED (section 1.1).

**Priority** (highest first) among the patterns ikarosu-rc1 shows:

1. Updater hand-off, solid white: a battery flash running at the hand-off is dropped; a press during the hand-off
   shows nothing.
2. **Battery check** (this section): shown over everything below for its 1000 ms.
3. Waiting for the host, magenta blink: covered during the flash and continues on its own clock afterwards (its
   phase is not reset).
4. ANSI mode, cyan blink: covered during the flash and set again when the flash ends, starting from its "on" phase
   (section 5, the ANSI addition).
5. Off.

While USB is suspended the LED stays off (USB suspend current): a press shows nothing, and a flash running when
the suspend starts ends at once. On battery the firmware does not run keys yet ([power.md](power.md) 4.5), so the
key cannot be pressed there.

**Repeated presses**: every press reads the gauge again. If it gives a level, the flash restarts with that level's
colour for a full 1000 ms from the read. If it gives no level, the running flash (if any) continues unchanged.

**With ANSI mode on**: pressing Fn leaves ANSI mode first ([ansi.md](ansi.md) 6), so Fn + F10 normally ends the
mode (cyan stops at once) and then flashes the level; the LED is off afterwards. The one exception is the Fn key
used to enter the mode, still held: F10 is transparent on layer 3, so it resolves to `7E0A` on layer 1 while the
mode stays on. The flash then covers the cyan blink, and the blink restarts from "on" when the flash ends. `7E0A`
is not an exit code and does not change the mode.

### 5.2 Patterns against the LED rule

Every pattern ikarosu-rc1 shows today or that a spec plans, checked against section 1.1 (2026-12-20). Nothing here
changes behaviour; drop and unsure entries are open questions (section 8, 8-12).

| Pattern | Where | Verdict | Reason |
|---|---|---|---|
| Waiting for the host: magenta, 250/250 ms (ours) | firmware 0.3.1 on | **Keep** | The keyboard does not work yet; the user may need to check the cable or the host. |
| Updater hand-off: solid white (ours) | firmware | **Keep** | Special temporary state; the user must not unplug. |
| ANSI mode: cyan, 1 s/1 s (ours) | firmware 0.4.0 | **Keep** | The user's own example of a special temporary state. |
| Battery check (5.1) | this slice | **Keep** | An answer to the user's request (user decision). |
| Row 1, pairing mode (blue breathing) | Bluetooth, planned | **Keep** | Temporary state; the user acts on the host. |
| Row 2, waiting to pair on slot N | Bluetooth, planned | **Keep** | Temporary state; the user acts on the host. |
| Row 3, connecting to a bonded slot | Bluetooth, planned | **Keep** | Temporary state in which the keyboard does not work yet, like waiting for the host. |
| Row 4, waiting for USB (green solid) | replaced | **Keep**, as magenta | ikarosu-rc1 shows its own waiting-for-the-host pattern instead. |
| Row 5, connected (1.2 s blue or green) | Bluetooth, planned | **Drop** | Nothing to do: the keys working is the confirmation. Open question 8. |
| Row 6, slot check | Bluetooth, planned | **Keep** | An answer to the user's request. |
| Row 7, battery check | this slice | **Keep**, new thresholds | Section 5.1. |
| Row 8, eco level | eco, planned | **Keep** | An answer to a setting change the user just made; the only feedback it has. |
| Row 9, Topre keymap (cyan) | never | **Drop** | Vial's layers replace Topre's maps (keys.md 5); cyan now means ANSI mode. |
| Row 10, APC setting (purple) | APC, planned | **Keep** | An answer to a setting change the user just made. |
| Row 11, save (white fade) | never | **Drop** | No SAVE key: Vial saves by itself (keys.md 5). |
| Row 12, simple-mode chord | not planned | **Unsure** | Simple mode itself is not planned. Open question 9. |
| Row 13, power-off (yellow fade) | power, planned | **Unsure** | Answers a held power button, but an eco timeout or unplug power-off is automatic with nothing to do. Open question 10. |
| Row 14, charging (orange) | never | **Drop** | User decision (section 1.1). |
| Row 15, low-battery alert | never | **Drop** | User decision (section 1.1). |
| Row 16, host-set colour (vendor `A1`) | refused today | **Unsure** | Shown only when a host app asks; vendor-protocol.md lists it as optional. Open question 11. |
| Row 17, magenta 1.5 s (unidentified vendor command) | never | **Drop** | Unidentified, and magenta is our waiting-for-the-host colour. Open question 12. |

## 6. Timing summary

| Item | Value | Confidence |
|---|---|---|
| PWM step / period / resolution | 125 µs / 7.875 ms (127 Hz) / 6 bit | [S] |
| Animation tick | 1 ms | [S] |
| Pairing-mode breathing period | 3000 ms | [S][E] |
| Pair-wait groups | 500/500 ms blinks, 1500 ms gap | [S][E] |
| Connecting groups | 100/100 ms blinks, 300 ms gap | [S][E] |
| Connected flash | 1200 ms | [S] |
| USB slot-check flash | 2200 ms | [S] |
| Number blinks (slot, keymap, APC, eco) | 250 on / 250 off | [S][E] |
| Battery check | 1000 ms | [S] |
| Save / simple-mode done | 1000 ms | [S] |
| Power-off fade | 1500 ms | [S] |
| Low-battery alert | 2 × 250/250 ms every 10 s | [S][E] |

## 7. Test vectors

Run the animation engine with a 1 ms tick from t = 0 (pattern or flash set at t = 0, first tick at t = 1):

| Set-up | Expected (R,G,B) |
|---|---|
| Breathing blue, P=3000 | t=250: (0,0,42); t=1500: (0,0,255); t=2250: (0,0,127); t=3000: (0,0,0) |
| Groups blue N=1, P=1000, G=1500 | on t=1–499, off t=500–2500, on from t=2501 |
| Groups blue N=4, P=200, G=300 | on 1–99, off 100–199, … 4th on 600–699, off 700–1100, on from 1101 |
| Base orange, then flash green solid 500 ms | green until t=499, orange from t=500 |
| Groups blue, then flash green solid 300 ms | green until 300, groups restart at t=301 |
| Fade white T=1000 | t=100: 100; t=300…700: 255; t=900: 100; t=1000: off |
| 2 red blinks, P=500 | red 1–249, off 250–499, red 500–749, off 750–999, layer ends |
| Battery 30 %, 29 %, 10 %, 9 % → battery check | green, yellow, yellow, red |

ikarosu-rc1 battery check (section 5.1; levels from [power.md](power.md) 11), press at t = 0 with the read done in
the same tick:

| Set-up | Expected |
|---|---|
| Level 100 %, 70 % | green (0,255,0) for 1000 ms, then off |
| Level 69 %, 30 % | yellow (255,255,0) for 1000 ms, then off |
| Level 29 %, 1 % | red (255,0,0) for 1000 ms, then off |
| No level (POR, DNR, NACK, timeout) | LED unchanged (off stays off; a running flash or blink continues) |
| Level 50 %, then a second press at t = 600 giving 80 % | yellow until t = 600, green t = 600-1599, off from t = 1600 |
| ANSI mode on (cyan "on"), press with the entry Fn still held, level 20 % | red for 1000 ms, then cyan restarting from "on" (1000 ms on, 1000 ms off); mode still on |
| ANSI mode on, press Fn then F10, level 20 % | cyan off at the Fn press (mode left), red for 1000 ms, then off |
| Waiting for the host (magenta), level 80 % | green for 1000 ms, then magenta on its own clock |
| Hand-off pending (white), any level | white; no flash |
| USB suspended, any level | off; no flash |

## 8. Open questions

1. **PC8 and PB1** — what they power. If PC8 is the LED supply, can it stay high? [G]
2. Does the real LED look right at 127 Hz software PWM (no visible flicker)? [HW pending]
3. **Eco "OFF" display.** The manual shows red for eco OFF; A0.12's Fn+ECO cycles only Lv1–Lv4 and blinks green.
   Does any path show red for OFF (e.g. when the level was set to OFF by CONNECT)? [S: none found]
4. The 120 ms/100 ms refresh in the simple-mode chord: confirm it looks solid on the real unit. [G]
5. The solid-pattern-after-flash quirk (section 4): confirm it is a bug and not visible in normal use. [E]
6. "Connected" flash duration (1.2 s) vs the manual's "その後消灯" – fine to keep 1.2 s. [S]
7. Silent first power-off after a USB boot (row 13): a side effect of the boot path, so probably a bug. ikarosu-rc1
   should show the fade for every user-visible power-off and skip it only for the boot-time "start off". [S][G]
8. **Drop row 5 (connected flash)?** Section 5.2 says drop: nothing to do once connected. Affects Bluetooth and
   USB connection feedback only. [D pending]
9. **Row 12 (simple-mode chord)**: drop with simple mode, or keep as an answer to the chord if simple mode is ever
   planned? [D pending]
10. **Row 13 (power-off fade)**: keep only for a held power button (the user asked), drop for automatic
    power-offs (eco timeout, unplug), or keep for all? [D pending]
11. **Row 16 (host-set colour `A1`)**: refused today; implement it when a host app needs it, or drop? [D pending]
12. **Row 17 (magenta 1.5 s, unidentified vendor command)**: drop (proposed). [D pending]
13. **Battery key position**: the battery check is specified on **Fn + F10**, where A0.12 has BATT CHK. Fn + F11
    is A0.12's ECO. If Fn + F11 was meant, it is one keymap entry. [D pending]
