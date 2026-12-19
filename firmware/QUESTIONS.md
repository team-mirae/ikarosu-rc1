# Spec questions hit while writing the bring-up image (v0.1.0)

Each entry says where the specs (`docs/spec/`) left a choice open and what this image chose. The conservative
choice was always the one that keeps the keyboard recoverable through Topre's updater.

1. **Voltage range at 80 MHz** (platform.md, REENGINEER.md). A0.12 runs 80 MHz in range 2, which is out of spec.
   *Chosen:* range 1, PLL from MSI 4 MHz (M = 1, N = 40, R = 2), 4 flash wait states, the prefetch and caches as
   at reset, and APB prescalers as A0.12 (/4, /16).
2. **Topre version reported in `02` and the `.rfb` footer.** *Chosen:* A0.01 (`0A 00 00 01`, REENGINEER.md
   "Version A0.0n"). It is never newer than A0.12, so CONNECT will reinstall stock. The build refuses anything
   newer than A0.12, or with byte 0 not `0x0A`.
3. **`02` model bytes when the identity page does not start with `C1HJ`.** *Chosen:* `C1HJ0000`, matching A0.12's
   blank-page behaviour in the test vector. The `.rfb` model tag `C1HJ` must be a prefix of it.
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
    limit (usb.md), and a later image handles suspend properly.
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
19. **GET_REPORT contents in an image that does not scan.** *Chosen:* all-zero reports of the right length:
    - interface 0: 8 bytes;
    - interface 1, ID 1: 31 bytes;
    - interface 1, ID 2: 4 bytes;
    - interface 3: 8 bytes.

    GET_REPORT on interface 2 STALLs.
20. **String descriptors for other language IDs.** *Chosen:* the same strings for every language ID, as usb.md says
    A0.12 does. Indexes other than 0, 1, 2 and 5 STALL.
21. **Super-loop or FreeRTOS.** *Chosen:* a super-loop. FreeRTOS-Kernel is added as a submodule at ikarosu's
    commit but not built.
22. **STM32 device header.** TinyUSB's FSDEV driver includes `stm32l4xx.h`. *Chosen:* `usb/stm32l4xx.h`, a
    hand-written stand-in providing only the names the driver uses, built from our own register header (which
    was written from RM0394). ST's CMSIS headers are not used.
