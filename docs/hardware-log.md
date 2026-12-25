# Hardware log

Every install on a real RC1, newest last. One change per install; the user checks the keyboard after each.

- 2026-12-20: **bring-up image 0.1.0** (`ikarosu-rc1-0.1.0-c1hj.rfb`, version A0.01, 12,688 B of 128 KiB) installed
  on our RC1 JIS (`C1HJ53`) with `ikarosu-rc1 flash`, from stock A0.12, on a Mac mini front port with the YubiKey
  unplugged. Topre's updater kept `0853:031A`; the image came back as `C1HJ53 A0.01` with the four interfaces.
  User: **LED green-blue, once a second** (the "configured" pattern). Keys don't type in this image, as designed.
  Difference from stock: ROM blocks 1–4 come from the 0x08030000 page, but stock answers them from elsewhere (block 2
  holds the unit number, block 4 the APC point flags), so `list` showed no unit number. To fix in the specs.
- 2026-12-20: **back to stock** with `ikarosu-rc1 flash vendor/C1HJ_verA012.rfb`: `C1HJ53 A0.12`, unit number back.
  User: works. REALFORCE CONNECT 4.1.3 (in the VM, through the write-blocking passthrough) opened the keyboard:
  model C1HJ53, name RC1, A0.12, Japanese, battery 100 %, and its heatmap updated live while typing.
  **Both goals of the bring-up met: our image installs, and the CLI takes the keyboard back to stock.**
- 2026-12-20: **firmware 0.2.0** (`ikarosu-rc1-0.2.0-c1hj.rfb`, A0.02, 20,136 B) installed with `ikarosu-rc1 flash`
  from stock A0.12. Came back as `C1HJ53 A0.02`, unit number now read correctly. User: **LED green/blue; typing
  works**, including JIS symbols ("The quick brown fox, jumps over; the lazy - dog, @@@"). First build that types. User: the Fn layer works too.
- 2026-12-20: **firmware 0.3.0** (`ikarosu-rc1-0.3.0-c1hj.rfb`, A0.03, 23,332 B: Vial with no definition file, the
  user's keymap as default) installed with `ikarosu-rc1 flash` over 0.2.0. Came back as `C1HJ53 A0.03`; macOS shows
  the Vial interface (usage page FF60). User's key test (a HID-level logger): every key registers with the default
  keymap. Ctrl left of A (`E0`); bottom row Caps, Alt, Win, 英数 (`91`), かな (`90`), PC かな (`88`); ¥ `89`, ろ `87`;
  Fn layer: arrows to Home/PgDn/End, Insert, Delete, PrtSc, ScrLk, F6–F8 mute/volume, Fn + A/S/D/F volume down,
  volume up, mute, eject, and Fn + Tab Caps Lock. Eight keys held at once all registered (NKRO), and the logger
  flagged no chatter. Fn + ¥ (play/pause) not tried yet.
  **Vial:** Vial desktop opened the RC1 with no definition file and no unlock prompt; layers 0 and 1 show the
  default keymap (Topre-function slots such as Fn + 1–4, Q–R, F1–F4 as `KC_NO`). A rebind survived a power cycle.
  **Round trip:** with that remap saved, `ikarosu-rc1 flash` put stock A0.12 back (types; the eco key cycles the
  LED normally), then reinstalled 0.3.0 (`A0.03`).
- 2026-12-20: **firmware 0.3.1** (`ikarosu-rc1-0.3.1-c1hj.rfb`, A0.04: no running heartbeat, LED off once the host
  configures the device) installed with `ikarosu-rc1 flash` over 0.3.0. Came back as `C1HJ53 A0.04`. User: it feels
  much steadier to type on than stock A0.12 (cause unknown; see openhhkb `analysis/sensing-comparison*.md`).
- 2026-12-20: **firmware 0.3.3** (`ikarosu-rc1-0.3.3-c1hj.rfb`, A0.06: learners on 4 ms steps, actuation bias B = 42)
  installed with `ikarosu-rc1 flash` over 0.3.1 (0.3.2 was never installed). Came back as `C1HJ53 A0.06`. User: it
  works. The emulator predicted more chatter than stock with a finger hovering at the press point; nothing was
  reported on hardware, but the hover test was not done specifically.
- 2026-12-20: **firmware 0.4.0** (`ikarosu-rc1-0.4.0-c1hj.rfb`, A0.07: US ANSI compatibility mode, feature 4)
  installed with `ikarosu-rc1 flash` over 0.3.3. Came back as `C1HJ53 A0.07`. User: typing, the Fn layer and ANSI
  mode work, and a USB replug puts it back in normal mode. The individual exit keys and Shift sequences from the
  install checklist were not reported one by one.
- 2026-12-26: **firmware 0.5.0** (`ikarosu-rc1-0.5.0-c1hj.rfb`, A0.08, 25,616 B: battery level on request, feature 5's
  first slice) installed with `ikarosu-rc1 flash` over 0.4.0. Came back as `C1HJ53 A0.08`. User: **Fn + F10 lights
  green** (70 % or more), so the gauge read works on hardware; everything else seems to work. The checklist items
  (Vial remaps kept, a second press during the flash, Fn + F10 from ANSI mode) were not reported one by one. The
  keyboard was still on 0.4.0 before this install; CONNECT showed 100 % on 2026-12-20. Green does not settle whether
  the battery charges under ikarosu-rc1 (`power.md` open question 12): check the colour again over the coming days.
- 2026-12-26: **firmware 0.6.0** (`ikarosu-rc1-0.6.0-c1hj.rfb`, A0.09, 29,392 B: Bluetooth on USB power, feature 5's second slice)
  installed with `ikarosu-rc1 flash` over 0.5.0. Came back as `C1HJ53 A0.09`. User: macOS asks for a pairing code, and it
  cannot be typed. So the module starts, takes our commands and is seen by the host; 0.6.0 sent it no keys before the
  link was up. Fixed in 0.6.1.
- 2026-12-26: **firmware 0.6.1** (`ikarosu-rc1-0.6.1-c1hj.rfb`, A0.0A, 29,384 B: a pairing code can be typed) installed
  with `ikarosu-rc1 flash` over 0.6.0. Came back as `C1HJ53 A0.0a`. User: **everything seems to work on Bluetooth**
  while plugged in, and the keyboard goes dead when unplugged (as designed so far: no battery operation yet). The
  individual checks (pairing code, Shift, held key, media keys) were not reported one by one.
- 2026-12-26: **firmware 0.7.0** (`ikarosu-rc1-0.7.0-c1hj.rfb`, A0.0B, 32,824 B: charging and battery operation, feature
  5's third slice) installed with `ikarosu-rc1 flash` over 0.6.1. Came back as `C1HJ53 A0.0b`.
  **Charging measured** with `ikarosu-rc1 battery` (the gauge's current): -0.2 mA before the charger was enabled, then a
  steady +119.1 mA into the battery with PC9 high and PC7 low, at 90 % and 24 °C. So PC9 is the charger enable, active
  high, and **firmware 0.1.0-0.6.1 never charged the battery** (`power.md` open question 12). PC7 high, the end of
  charging and the temperature limits have not been seen on hardware yet. Topre's stored eco setting on this unit: off.
  User: **everything seems to work on battery.** The steps of the checklist (unplug while typing, first key after a
  pause, power button off and on, reconnect after plugging in) were not reported one by one.
- 2026-12-26: **firmware 0.7.1** (`ikarosu-rc1-0.7.1-c1hj.rfb`, A0.0C, 32,720 B: power button with USB power, no eco mode)
  installed with `ikarosu-rc1 flash` over 0.7.0. Came back as `C1HJ53 A0.0c`; charging at +119.1 mA, 90 %, 23 °C. The
  last Bluetooth slot survived the install (RTC backup register).
  Checked with a read-only log of USB and Bluetooth on the Mac: plugged in while typing over Bluetooth, it was back on
  Bluetooth 2 s later. User: from off, the power button and plugging in both switch it on right away. The user wants
  the button to switch on and off only (0.7.2). Fn + 5 and Fn + 0 both read back as `7E01` (USB) from the keyboard.
- 2026-12-26: **firmware 0.7.2** (`ikarosu-rc1-0.7.2-c1hj.rfb`, A0.0D, 32,784 B: the power button only switches on and
  off) installed with `ikarosu-rc1 flash` over 0.7.1. Came back as `C1HJ53 A0.0d`; the application CRC it reports in ROM
  block 191 (`0x74CD`) is the file's. User: **the power button works.** A status monitor was left running on the Mac
  during this install and polled the vendor channel; the install was not affected, but nothing else should talk to the
  keyboard while `flash` runs.
