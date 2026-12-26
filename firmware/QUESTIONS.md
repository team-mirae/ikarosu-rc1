# Spec questions hit while writing the firmware (0.1.0 bring-up, 0.2.0 "it types", 0.3.0 Vial)

Each entry says where the specs (`docs/spec/`) left a choice open and what the image chose. The conservative
choice was always the one that keeps the keyboard recoverable through Topre's updater. Entries 1-22 date from the
bring-up image 0.1.0 (updated where later versions changed them); 23-34 are new in 0.2.0, 35-43 in 0.3.0, 44 onwards
in 0.3.3.

1. **Voltage range at 80 MHz** (platform.md, REENGINEER.md). A0.12 runs 80 MHz in range 2, which is out of spec.
   *Chosen:* range 1, PLL from MSI 4 MHz (M = 1, N = 40, R = 2), 4 flash wait states, the prefetch and caches as
   at reset, and APB prescalers as A0.12 (/4, /16).
2. **Topre version reported in `02` and the `.rfb` footer.** *Chosen:* A0.0n (REENGINEER.md "Version A0.0n"): 0.1.0
   reported A0.01 (`0A 00 00 01`), 0.2.0 reported A0.02, 0.3.0 reported A0.03, 0.3.1 reported A0.04, 0.3.2 reported A0.05, 0.3.3 reports A0.06 (`0A 00 00 06`). It is never newer than A0.12, so CONNECT will reinstall stock. The build refuses anything
   newer than A0.12, or with byte 0 not `0x0A`.
3. ~~**`02` model bytes when the identity page does not start with `C1HJ`.**~~ Settled by the spec (flash-layout.md
   "Model validity rule"): A0.12 keeps bytes 0-7 when bytes 0-2 are `C1H` and substitutes `C1HJ0000` otherwise.
   0.2.0 follows it (0.1.0 checked a `C1HJ` prefix). The `.rfb` model tag `C1HJ` must be a prefix of the model.
4. **`C1` block 191 when the boot record's CRC field is zero or absent.** CONNECT drops a device whose CRC reads
   zero. *Chosen:* report the CRC-16/MCRF4XX of our own 128 KB application region, computed once at boot (it
   takes a few ms at 80 MHz).
5. **`C3` blocks other than 157.** *Chosen:* 158-160 (Bluetooth slot, battery, last slot) answer status 0 with
   one zero byte. Any other block answers status 0 with length 0.
6. **`E0` on battery.** *Chosen:* refused (status 1), nothing written, because the updater path needs the cable.
7. **`E0` a second time while the hand-off is counting down.** *Chosen:* answered with status 0, nothing written
   again, the countdown left unchanged.
8. **`E0` when the record does not read back correctly.** *Chosen:* refused (status 1), no reset; the image
   carries on.
9. **Hand-off delay.** The spec gives a window and says `openrealforce` waits. *Chosen:* 5 s from acceptance, then
   a 50 ms USB detach (D+ pull-up off, at least the 10 ms the spec asks), then `NVIC_SystemReset`.
10. **Boot-record append when the next slot is not blank or slot 63 was the last.** *Chosen:* erase page 97 and
    write slot 0, as flash-layout.md's append rule says. Interrupts are masked and the IWDG is fed around the
    erase and program.
11. **Safety net (not in the spec; our choice).** The image hands off to the updater through the same E0 record
    when:
    - USB is not configured within 20 s of start;
    - any fault or unexpected interrupt happens;
    - the previous reset was the IWDG's.

    On a flash ECC double error (NMI), it zeroes the failing double word if it lies in page 97, then hands off.
    Everywhere else it hands off without writing.

    *Trade-off:* on a charger with no host, the keyboard ends up in updater mode after 20 s. Stock can be put back
    from there.
12. **Watchdog.** The spec does not ask for one (A0.12 starts neither IWDG nor WWDG). *Chosen:* IWDG, LSI/64,
    reload 2000 (about 4 s), fed from the main loop. A system reset stops it before the updater runs.
13. **USB suspend.** The spec leaves the suspend current to scope item 5. *Chosen:* this image does not enter a
    low-power mode on suspend. It turns the LED off and keeps running at 80 MHz. Hosts do not enforce the 2.5 mA
    limit (usb.md), and a later image handles suspend properly. 0.2.0 keeps scanning while suspended so that a key
    press can signal remote wakeup; no reports are queued while suspended.
14. **Battery mode.** *Chosen:* the image does nothing on battery: LED off, rails in the power-down state, sleep
    at 4 MHz, and a reset to USB mode once USB power has been stable for 100 ms. There is no Bluetooth and no
    STOP2.
15. **Mode decision at boot.** *Chosen:* PC6 must read the same for 20 ms in a row (1 ms steps) before the mode is
    fixed. A0.12's exact debounce is not given.
16. **FPU.** *Chosen:* soft float (`-mfloat-abi=soft`), CPACR left as at reset. Nothing here needs floating point.
17. **Vendor-reply queueing.** "Exactly one reply per request, in order." *Chosen:* a 4-deep reply queue. The
    interrupt OUT endpoint stays held off (NAK) while any reply is queued. A SET_REPORT on interface 2 is
    STALLed only when the queue is full.
18. **Interface 0 output report (lock LEDs).** *Chosen:* accepted and stored, but unused, because the RC1 has no
    lock LEDs.
19. **GET_REPORT contents.** 0.1.0 (no scan): all-zero reports of the right length. 0.2.0: the current state
    (usb.md 7.4): interface 0, 8 bytes; interface 1, ID 1, 31 bytes and ID 2, 4 bytes; interface 3, 8 zero bytes.
    An unknown report ID and GET_REPORT on interface 2 STALL.
20. **String descriptors for other language IDs.** *Chosen:* the same strings for every language ID, as usb.md says
    A0.12 does. Indexes other than 0, 1, 2 and 5 STALL.
21. **Super-loop or FreeRTOS.** *Chosen:* a super-loop. FreeRTOS-Kernel is added as a submodule at ikarosu's
    commit but not built.
22. **STM32 device header.** TinyUSB's FSDEV driver includes `stm32l4xx.h`. *Chosen:* `usb/stm32l4xx.h`, a
    hand-written stand-in providing only the names the driver uses, built from our own register header (which
    was written from RM0394). ST's CMSIS headers are not used.

## New in 0.2.0

23. **Edge confirmation** (REENGINEER.md "Conservative scan rate", calibration.md "Debounce"). A0.12 reports a
    press on the first sample decided pressed. *Chosen:* two consecutive passes for a press (4 ms at our 2 ms pass),
    two for a release as A0.12; a decision the other way in between restarts the count. The tests run A0.12's own
    1/2 counts against calibration.md's vectors and ours against a replayed fast-typing sequence with a one-pass
    dip mid-press (no double).
    **Settled (0.3.3):** calibration.md now names these as F2 and F3 ("ikarosu-rc1 feel"): two consecutive samples,
    2 ms apart, for a press and for a release.
24. **Scan timing inside a slot** (ec-scan.md open question 1). *Chosen:* 1.0 us from the strobe edge to ADSTART
    (A0.12 runs about 50 instructions there), and cells of one channel 10 us apart (A0.12's pace, about 850
    instructions a cell), so the front end idles as long as on stock. Unverified on hardware: compare `C3` raw values
    with A0.12's at rest and fully pressed after install.
25. **ADC sampling time and clock.** *Chosen:* ADC1 from SYSCLK, 2.5-cycle sampling, 12-bit, as ec-scan.md's
    emulated register values. No ADC offset calibration (A0.12 runs none; every decision is relative to a learned
    rest level).
26. **Scan interrupt priority.** *Chosen:* TIM7 at priority 0, above USB (1), so nothing interrupts a measurement.
    A slot takes at most about 70 us of the 125 us period.
27. **Calibration inputs from Topre's pages** (calibration.md "Stored parameters", "Actuation point";
    flash-layout.md "Settings banks"). *Chosen:* P1-P7 from identity bytes 128-143 when byte 128 is 0x01, else the
    built-in defaults; the active map, the 16 point depths and the per-key point indices from the bank A0.12 would
    load. Guards (ours, not A0.12's): a stored P5 or P6 above 4095 or P6 = 0 uses the defaults; a point depth outside
    1-400 (0.01-4.00 mm) keeps the stock depth of that point; a point index above 15 keeps the stock assignment; an
    active map above 3 keeps map 2 (APC3). With both banks invalid: stock points, maps and map 2. The bank is chosen
    once at start-up (two CRCs over 28 KB, about 40 ms at 80 MHz, before USB starts).
28. **Rapid trigger and absolute mode.** The per-key flag bytes (blocks 46/47/136/137) and P7's absolute mode exist
    in A0.12 but CONNECT offers neither for the RC1. *Chosen:* not implemented; every key uses the normal
    span-scaled threshold. Blocks 46/47 are still served byte-exact.
29. **Keymap source.** keys.md leaves open whether to import a user's REALFORCE CONNECT keymap (bank blocks 64-95).
    *Chosen:* 0.2.0 used keys.md's default JIS base and Fn layers and ignores the bank's keymap words (they are still
    served by `C1`). 0.3.0: the keymap is the Vial store's (page 99), else keys.md 4 with 4.0's changes (the user's
    layout, decided 2026-12-20); the bank's keymap is still ignored. A CONNECT remap is not imported.
30. **Report queue when full** (usb.md 8.1). The spec's producer waits 1 ms up to 8 times for a free slot. This
    image is a super-loop and cannot wait. *Chosen:* a full queue drops the entry and marks a resync at once (the
    outcome of 8 failed tries), so the next report carries the current state.
31. **Consumer usages in boot protocol.** *Chosen:* consumer reports go to interface 1 (report ID 2) in both
    protocols, as usb.md 7.2 says; a BIOS in boot protocol ignores them.
32. **NKRO on by default.** NKRO is feature 1 in REENGINEER.md's order. *Chosen:* the default build sets interface
    1's report descriptor offset 31 to `02` (usb.md 5); `RC1_NKRO=0` builds the stock descriptors, with every key on
    interface 0.
33. **LED pattern for 0.2.0** (indicators.md, software PWM is free for us). *Chosen:* plain on/off: green 100 ms,
    then blue 100 ms twice with 100 ms gaps, every 2 s, shown between scan slots. Magenta 2 Hz (waiting for the host)
    and solid white (hand-off) are kept from 0.1.0.
    **Superseded (0.3.1):** indicators.md's 2026-12-20 decision is no running heartbeat; the configured state shows
    nothing (LED fully off). Only the magenta and white patterns of this entry remain.
34. **`C1` blocks with both settings banks invalid.** flash-layout.md's rule: bank-derived bytes read as zeros
    (A0.12 would show its factory defaults, which we do not reproduce). Block 190 shows A0.12's start-up view at
    once (A0.12 shows the stored bytes for its first ~5 s). Both followed as written.

## New in 0.3.0

35. **Torn write in the Vial page.** platform.md's double-ECC recovery names page 97 (the E0 record). A power loss
    while programming page 99 leaves the same kind of double word, and reading it (at boot, in `vstore_load`) would
    fault every start. *Chosen:* the NMI handler treats page 99 like page 97: zero the bad double word (an all-zero
    double word over a non-erased one is allowed) and reset. Zeroing can only break that slot's magic or CRC, so
    the other slot or the defaults load. No other address is ever written.
36. **Generation wrap** (vial.md 7.2 says "upwards", not what follows `FFFFFFFE`). *Chosen:* `FFFFFFFF` is never
    valid (it reads as erased); the save after `FFFFFFFE` erases the page and writes generation 1 into slot A. At one
    save per 500 ms this takes over 60 years of constant editing.
37. **Save failure.** vial.md 7.4 does not say what happens when an erase or the read-back fails. *Chosen:* the
    failure is counted (`vstore_failures`), the RAM keymap keeps the edit, nothing on flash is assumed current,
    and the next change schedules a save that starts with an erase. No retry loop (flash wear, and a stalled bus).
38. **Pending save at a reset.** *Chosen:* `0B` (bootloader jump, a plain MCU reset as vial.md 4 says) first writes
    a pending save, so an edit made just before is kept. E0's hand-off and the safety net do not wait for a
    pending save (it is at most 500 ms of edits, and the hand-off must not be delayed by a flash erase).
39. **`RC1_VIAL` without NKRO.** usb.md 5 places the Vial interface after the NKRO layout. *Chosen:* the build
    refuses `RC1_VIAL=1` with `RC1_NKRO=0`; `RC1_NKRO=0 RC1_VIAL=0` still gives the stock descriptors.
40. **Custom keycodes 7E00 (ANSI) and 7E01 (USB)** are in the definition (vial.md 8.3) and storable, but their
    features (4 and Bluetooth) do not exist yet. *Chosen:* pressing them sends nothing. Fn + 5 and Fn + 0 (the
    user's choice) are 7E01 and so do nothing until Bluetooth.
41. **Combos and macros.** *Chosen:* stored and returned byte-exact (8 combos, 64 bytes of macros) but never
    played, as vial.md 7.5 says for v1. Tap dance and key overrides report 0 entries; QMK settings (`FE 09`-`FE 0C`)
    answer unhandled (`FF`).
42. **Short OUT reports.** The Vial OUT endpoint takes up to 64 bytes; a request shorter than 32 is zero-padded
    and longer ones use the first 32 (vial.md 2). Not tested against a host that sends 64.
43. **Hardware checks after install** (not done here, nothing was sent to a keyboard): that vial.rocks or Vial
    desktop opens the RC1 with no file and shows the layout of vial.md 8.1; that a change survives an unplug; that
    `openrealforce-flash` and CONNECT still see Topre's identity and can reinstall A0.12 with page 99 written.

## New in 0.3.3

44. **Learner-step clock.** calibration.md "Learner step" defines learner steps by sample time. *Chosen:* the time of
    a pass is its pass number from the scan (`scan_take`) x 2 ms, not SysTick, so it counts passes that were actually
    scanned. Each key keeps its own due time; its first sample is a learner step and every learner step moves the due
    time on by exactly 4 ms. With passes every 2 ms this is passes 0, 2, 4, ... A pass the main loop did not take is
    simply absent.
45. **Catch-up after a gap.** If a key's samples stop for longer than 4 ms (a pass not taken, an ADC timeout that
    skips the sample), the due time falls behind, and "exactly 4 ms" plus "at most one learner step per sample" means
    the following samples are all learner steps until the due time catches up (a brief 2 ms learner rate). *Chosen:*
    followed as written; the step count over time stays A0.12's. Resetting the due time to the next 4 ms after a gap
    would also fit the text; the spec could say which.
46. **Actuation bias API.** B is the firmware constant `CALIB_ACTUATION_BIAS` (42), not in the identity page, block 55
    or Vial. The tests check vector 14's A0.12 column through `calib_effective_span(span, 0)`; the image itself has no
    way to change B.

## New in 0.4.0

47. **"All 82 layer-3 entries are `0001`"** (vial.md 7.3 step 1). *Chosen:* checked over the 82 positions that have a
    key (`keymap_key_present`); the other positions read as `0000` after a load (vial.md 7.2) and are not counted.
    Step 2's "no entry of any layer is `7E00`" scans every position of every layer; positions without a key are
    `0000`, so this gives the same answer as scanning only the 82.
48. **"The RAM revision becomes `01`"** (vial.md 7.3 step 3). *Chosen:* there is no separate RAM revision variable.
    The upgrade runs once, at load, only for a slot with `FF`, and every save writes `KEYMAP_REVISION` (`01`) at
    `0x330` and `FF` in `0x331`-`0x3FB`. The upgrade itself schedules nothing (nothing is written at load, V36).
49. **Blink restart "at each entry"** (indicators.md, ansi.md 8, V23). *Chosen:* the key engine counts entries
    (`keys_ansi_entries`) and the LED controller restarts the cyan pattern whenever the count changes, so an exit and
    re-entry inside one main-loop pass still restarts the blink. The pattern also restarts from its start when it
    returns after suspend (V42) or after an event pattern (hand-off, waiting for the host) that replaced it ends.
50. **Ending lifted keys** (ansi.md 5.3) follows keys.md 7.2's rule for modified keys exactly: only the press of a
    key that sends a usage (plain, modified, kept or lifted translation) ends a live lifted key; `7E00`, exit codes
    without a usage, layer keys, consumer keys and an empty translation do not (ansi.md 5.3 line "ends nothing").
    The tests break this on purpose once (skipping the lifted key in the ending loop): V9, V10 and V27 fail.

## New in 0.5.0

51. **Definition numbers.** vial.md 8.1, 8.2, 8.4 and 10 still give 0.4.0's JSON (433 bytes, ID `73 91 DC 15 E6 35 24
    9D`). With 8.3's eleven codes the generator gives 1,678 bytes compact, 588 bytes LZMA, ID `07 C0 B9 9D 0F DE 61
    AC`, so `FE 01` answers `4C 02 00 00`. The titles of `BT 1`-`BT 4` are "Select or pair Bluetooth slot N", and
    shortName repeats the name where 8.3 gives only one. *The spec needs these numbers.*
52. **2 ms per transfer** (power.md 4.5). *Chosen:* measured with the cycle counter over one whole register read
    (register number, repeated START, two bytes, STOP). After a NACK the peripheral's own STOP is awaited within the
    same 2 ms; arbitration loss is treated like a bus error (I2C2 reset).
53. **A press during a hand-off or suspend** shows nothing (indicators.md 5.1). *Chosen:* the gauge is not read either,
    and the request is dropped, not kept for the resume.
54. **Several battery presses inside one main-loop pass** give one read.
55. **Hardware checks after install** (not done here, nothing was sent to a keyboard): Fn + F10 gives one colour for
    1 s; whether the stored keymap got the key (a 0.4.0 slot is upgraded in RAM); that the level matches what A0.12
    or CONNECT showed; and, over days on USB, whether the level falls (power.md open question 12).

## New in 0.6.0

bluetooth.md describes A0.12; it has no ikarosu-rc1 section yet. This image is a first slice, on USB power only, and
made these choices:

56. **Scope.** No battery operation (power.md 5, 6, 8), so unplugging still turns the keyboard off. *Chosen:* running
    on battery waits until charging is settled (power.md open question 12).
57. **Off until asked for, always starts on USB.** A0.12 starts the module at every power-up and resumes the last
    output from its small journal (7.4, 7.5). *Chosen:* the module starts with the first Bluetooth key, the last output
    is kept in RAM only (for "cancel"), and Topre's journal is not written.
58. **READY timeout** (open question 9). *Chosen:* 1000 ms instead of the suggested 10 ms: the wait does not block the
    main loop, so there is no need to be strict before the real module has been seen. Then the module is switched off
    (PC11 low) and the output is USB. READY not rising within 1000 ms of a bring-up try fails that try.
59. **Gap** (5.2). *Chosen:* at least 100 us after every CS assertion, writes included; CS leads the first clock by 10 us
    and follows the last by 5 us (the nRF52832's SPI slave needs up to 7.1 us).
60. **Bonded reply other than 0 or 1** (open question 10). *Chosen:* only 0 starts pairing; anything else connects, so an
    odd reply never replaces a pairing.
61. **Events of the link being left.** *Chosen:* "connected" counts only once our own `B1`/`B2` has gone out.
62. **Timeouts on USB power** (power.md 7.2, 7.3). *Chosen:* 180 s in pairing mode, 60 s while waiting on a slot or
    connecting, then `B4 01` and USB. The 60 s run from the choice (or the lost link); while pairing, every key typed restarts them.
    After a host has slept for more than 60 s its slot must be chosen again.
63. **Keys while not connected.** 5.5 sends reports "when the active output is a Bluetooth slot" without saying whether
    that includes waiting, and no section mentions a pairing code. 0.6.0 dropped keys until the link was up; on the
    real RC1 macOS asked for a code to be typed, which was then impossible. *Chosen (0.6.1):* key changes go out as
    `C0`/`C1` while pairing or connecting too (after `B1`/`B2`, with no state sent first), since 5.3 has no other
    command that could carry the code. *The spec should say how A0.12 does it, and whether a status bit announces it.*
64. **LED.** Row 1's breathing is a plain slow blink, 1.5 s on / 1.5 s off (no PWM yet). No "connected" flash (5.2, open
    question 8). With Bluetooth as the output the patterns are shown even if a USB host has suspended the bus.
65. **Battery level** (5.6). power.md 4.5 reads the gauge only on a key press. *Chosen:* one more read at every new link,
    and `C3` again when the battery key shows another level; no 7 s rotation.
66. **Device name** (6.1). *Chosen:* the first of the five names in Topre's settings (bank `0x0020`), read-only; blank or
    not ASCII: `REALFORCE`.
67. **Keymap revision 03.** vial.md 7.3 defines the upgrade up to `02`. *Chosen:* the same rule for `7E02`-`7E09` at
    keys.md 5's positions, each key on its own. vial.md 10's vector "layer 1, index 1 = no key" is now `7E 02`.
68. **Safety net.** *Chosen:* the 20 s without a USB host count only while USB is the output.
69. **Resets.** Before the unplug reset and VIA `0B` the module gets `B4 01` (20 ms at most), and a hand-off to the
    updater first goes back to USB. Whether PC11 low switches the module off is open question 2.
70. **Vendor `C3` 158 and 160** (active and last slot) still answer 0.

## New in 0.7.0

power.md describes A0.12; its ikarosu-rc1 section (4.5) covers only the battery check, and section 9 says charging is not
implemented yet. The user asked for charging and battery operation in one release (2026-12-26). Choices:

71. **Pin roles** (power.md 2, open questions 1, 2, 12). PC9 as the charger enable and PC7 as the current select are
    static readings, marked [G]. *Chosen:* drive them exactly as A0.12 does, under the conditions below, and report
    current and temperature over USB (`C3` 200) so that the first charge can be checked without opening the case.
72. **When to charge** (9.1). *Chosen:* A0.12's limits, and stricter where it has none: the temperature must be 10-35 C
    at every start (A0.12 may start at plug-in without looking), a valid reading is required (Status.POR and FStat.DNR
    clear; three misses stop charging), 4 hours at most (the manual's limit), and if the current ends at 97 % or
    below, no new try until USB is unplugged, so that a safety timer in the charger IC is not restarted over and over.
    A gauge that was reset (battery disconnected or fully empty) therefore needs A0.12 once.
73. **Gauge writes.** A0.12 moves VAlrtTh when charging starts and stops. *Chosen:* not done; the gauge is never written.
74. **Boot on battery is always "off"** (5.1), and every power-off is a reset into it. In STOP2 the IWDG goes on with
    its longest period (about 32 s) and resets the MCU: if the wake-up by the button or by USB ever failed, plugging in
    would still be noticed within 32 s, instead of needing the case opened (REENGINEER.md, "nothing may fail closed").
    A mark in backup register 1 keeps that reset from being taken for a hang.
75. **Last output** (bluetooth.md 7.5). *Chosen:* the last Bluetooth slot in RTC backup register 0 instead of a flash
    journal. When it is lost (empty battery), slot 1 is asked first whether it is bonded; A0.12 would pair on it.
76. **Unplugged while USB is the output**: powers off (5.4), without the yellow light (indicators.md open question 10:
    yellow only for the held button). **Plugged in**: a reset; Bluetooth reconnects if it was in use (8).
77. **Power button on USB power.** 0.7.0 ignored a 2 s hold there. *Chosen (0.7.1, user's request):* it switches off
    softly, as power.md 5.1 describes "Off" with USB power (the MCU stays awake, USB and charging go on); held for 10 s
    it hands off to the updater, because 78 removes the unconditional 20 s rule.
78. **Safety net on a charger.** The 20 s rule sent a keyboard on a wall charger into the updater, where it would neither
    charge nor type. *Chosen:* the 20 s count only after a host has sent a SETUP request.
79. **Eco** (7.1). 0.7.0 followed Topre's stored setting; removed in 0.7.1 (user, 2026-12-26: no eco mode). `7E0B` "Eco"
    (vial.md 8.3) and indicators.md row 8 are not needed; *the specs should say so.*
80. **Idle sleep** (6.2). *Chosen:* only after 3 s without a key, to keep the feel while typing, and 2 ms of scanning are
    thrown away after the sensing supply returns (its settling time is not known).
81. **Fan-out of a fault on battery.** The updater starts on battery and waits; the keyboard looks dead until plugged in.
82. **Empty battery.** As A0.12, nothing powers off at a critical level; the cell's protection ends it.
83. **Not measured:** current while typing, napping and off; whether PC11 low switches the module off.

## New in 0.7.2

84. **The power button does nothing but switch on and off** (user, 2026-12-26). power.md 5.2 gives a short press while on
    the slot check or a reconnect: neither is done. Any key reconnects, and Fn + F9 shows the output.
85. **Light at power-on** (user, 2026-12-26): green for 0.5 s, then the reconnect is silent. If no slot is bonded, the
    "waiting to pair" blinks still show, because the user has to act. After plugging in, a reconnect still blinks blue.

## New in 0.7.3

86. **Light when the output becomes USB** (user, 2026-12-26). indicators.md row 5 has a 1.2 s green "connected" light,
    which 5.2 proposes to drop. *Chosen:* two green blinks of 250/250 ms at Fn + 5 or Fn + 0, also when USB was the
    output already, and when Bluetooth gives up and falls back to USB. Not at start, not when switching off, and nothing
    on battery, where there is no USB to switch to. Bluetooth keeps "off once connected".
87. **Version numbers run out**: `A0.0F` is the last one the `A0.0n` rule and the CLI know. One more after this.
