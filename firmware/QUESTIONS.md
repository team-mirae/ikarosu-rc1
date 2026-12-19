# Spec questions hit while writing the firmware (0.1.0 bring-up, 0.2.0 "it types")

Each entry says where the specs (`docs/spec/`) left a choice open and what the image chose. The conservative
choice was always the one that keeps the keyboard recoverable through Topre's updater. Entries 1-22 date from the
bring-up image 0.1.0 (updated where 0.2.0 changed them); 23 onwards are new in 0.2.0.

1. **Voltage range at 80 MHz** (platform.md, REENGINEER.md). A0.12 runs 80 MHz in range 2, which is out of spec.
   *Chosen:* range 1, PLL from MSI 4 MHz (M = 1, N = 40, R = 2), 4 flash wait states, the prefetch and caches as
   at reset, and APB prescalers as A0.12 (/4, /16).
2. **Topre version reported in `02` and the `.rfb` footer.** *Chosen:* A0.0n (REENGINEER.md "Version A0.0n"): 0.1.0
   reported A0.01 (`0A 00 00 01`), 0.2.0 reports A0.02 (`0A 00 00 02`). It is never newer than A0.12, so CONNECT will reinstall stock. The build refuses anything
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
    *Chosen:* 0.2.0 uses keys.md's default JIS base and Fn layers and ignores the bank's keymap words (they are still
    served by `C1`). A user who remapped keys with CONNECT will see the default layout until this is decided.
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
34. **`C1` blocks with both settings banks invalid.** flash-layout.md's rule: bank-derived bytes read as zeros
    (A0.12 would show its factory defaults, which we do not reproduce). Block 190 shows A0.12's start-up view at
    once (A0.12 shows the stored bytes for its first ~5 s). Both followed as written.
