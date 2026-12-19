# Calibration and key decision

Behaviour spec for the REALFORCE RC1 JIS (`C1HJ`). Reference: Topre's A0.12 image run in
`openhhkb/tools/rc1-emu` with an ADC model, and the three read-only dumps of our unit
(`openhhkb/firmware/rc1-dump-*.json`). Confidence labels (**hardware**, **emulated**, **static**, **guess**) are
as defined in [ec-scan.md](ec-scan.md).

[ec-scan.md](ec-scan.md) delivers one 12-bit ADC count per key every 2 ms. This spec turns that count into
pressed or released: rest-level learning, the travel ("span") estimate, the actuation point (APC), hysteresis,
debounce, the stored parameters, and the C3 diagnostic blocks that let us compare our firmware with A0.12 using
the same reads.

## Units

- **Raw**: the ADC count, 0–4095. On our unit idle keys read 696–1066 (**hardware**, three dumps). A pressed key
  reads higher: the reading rises with key travel.
- **Delta** *d* = raw − rest (signed).
- **Depth**: key travel in units of 0.01 mm, 0–400 (Topre's 4.0 mm stroke). Depth is derived from delta and span.
- **Span**: the delta that corresponds to full travel (400 = 4.0 mm). Learned per key, never below a minimum.

## Parameters

Seven 16-bit parameters drive the learner and the decision. A0.12 has built-in defaults and an optional stored
copy (below). On our unit the stored copy holds exactly the defaults (**hardware**).

| # | Name used here | Default | Use |
|---|---|---|---|
| P1 | low-run limit | 30 | samples below rest before rest snaps to the sample |
| P2 | drift floor | 20 | deltas above this (and below P4) count as slow upward drift |
| P3 | hysteresis | 20 | half-width of the press/release band, and the dead band of the span learner (raw counts) |
| P4 | drift ceiling | 500 | deltas at or above this are treated as a press, not drift |
| P5 | initial rest | 1500 | rest value of every key at start-up |
| P6 | minimum span | 1400 | span at start-up and the floor the span learner never goes below |
| P7 | absolute threshold | 1700 | raw threshold used only in the absolute mode (below) |

### Stored parameters (identity page bytes 128-143, ROM block 55)

A0.12 keeps the parameters in the identity page at 0x08030000 ([flash-layout.md](flash-layout.md)), reads them
once at start-up from its RAM copy of that page, and serves them as ROM block 55 (32-byte blocks read with `C1`,
[vendor-protocol.md](vendor-protocol.md)). Static and emulated (position-coded page contents):

| Page bytes | Content | Block 55 bytes |
|---|---|---|
| 128 | 0x01 = parameters valid; anything else (for example 0xFF, erased) = use the built-in defaults | 0 |
| 129 | unused | - |
| 130-131 | P1, little-endian 16-bit | 1 (**low byte only**) |
| 132-143 | P2-P7, six little-endian 16-bit values | 2-13, as stored |
| - | - | 14-31 are 0 |

On our unit all three dumps show block 55 = 01 1E 14 00 14 00 F4 01 DC 05 78 05 A4 06 then zeros, that is valid
with P1-P7 = 30, 20, 20, 500, 1500, 1400, 1700 (**hardware**; P1's high byte is not visible in block 55 and is
presumably 0). A freshly flashed image in the emulator has the page erased and falls back to the same values
(**emulated**). This is the only factory-style calibration data A0.12 uses for the scan: there is **no per-key
calibration table in flash**. Rest and span are learned at run time and are not saved.

Our firmware must read page bytes 128-143 the same way (flag 0x01, else defaults; P1 as a 16-bit value), must serve
block 55 in the layout above, and must never write the page.

## Per-key state

Kept in RAM for every key number 1–128 (unpopulated ones are simply never updated):

| Field | Start-up value | Meaning |
|---|---|---|
| raw | 0 | latest ADC count |
| rest | P5 (1500) | learned rest level |
| span | P6 (1400) | learned full-travel delta |
| low-run | 0 | consecutive samples with d < 0 |
| drift-run | 0 | consecutive samples with P2 < d < P4 |
| class | 0 | span-learner class 0, 1 or 2 (all keys are 0 in A0.12's defaults; see "Span learner") |
| decided | released | output of the decision for the last sample |
| state | released | debounced key state (what the keymap sees) |

## Processing order (every sample of a populated key)

1. Store the new raw value. Compute d = raw − rest.
2. Rest learner.
3. Span learner.
4. Decision (pressed/released for this sample), using the APC threshold of the key.
5. Debounce into the key state.

Steps 2 and 3 use the d computed in step 1 (before any rest change). Step 4 recomputes d from the raw value and the
rest value after step 2.

## Rest learner (*emulated*, exact)

- If d ≥ 0:
  - low-run = 0.
  - If P2 < d < P4 (strictly): drift-run += 1. When drift-run exceeds 83 (on the 84th such sample in a row),
    set drift-run = 0 and rest += 1.
  - Otherwise drift-run = 0.
- If d < 0:
  - drift-run = 0; low-run += 1.
  - If low-run > P1: rest = raw, low-run = 0.
  - Otherwise, if low-run > 5 and rest > 0: rest −= 1.

Effect: rest follows a falling level quickly (1 count per sample after 5 samples, and a snap after 31), and a
rising level very slowly (1 count per 84 samples, about 168 ms, and only while the delta is between 21 and 499). A
held key (d ≥ 500) does not move rest. At start-up every key's rest is 1500, above any real idle level, so each key
snaps to its real level after 31 samples (about 62 ms). During that time d is negative and no key can be pressed.

## Span learner (*emulated*, exact)

Let d′ be d scaled by class: class 0: d′ = d; class 1: d′ = d + d/5 (integer division, ×1.2); class 2:
d′ = (3·d) / 2 (×1.5, arithmetic shift).

- If d′ > span + P3: span += (d′ − span) / 2 (integer). Then if rest + span > 3200, span = 3200 − rest.
- Else if d′ ≤ span − P3 and d > 0: compute depth = scale(d, span) (below). Then
  - class 0: if depth > 380, span = max(span − 1, P6);
  - class 1: if depth > 280, span = max(span − 3, P6);
  - class 2: if depth > 180, span = max(span − 5, P6).
- Otherwise no change.

So span grows quickly when a key is pressed further than the current estimate, and shrinks slowly toward the real
bottom-out delta, never below P6. On our unit every key's span is 1400 in all three dumps (**hardware**), i.e. no
key's full press has exceeded 1420 counts above rest, or the keys were not bottomed out while the learner ran.

All keys are class 0 in A0.12's defaults (**emulated**); where class is set, and whether any RC1 key is ever class 1
or 2, is unknown (open question 3). An implementation may support class 0 only.

### The scale function

scale(a, b) = min(400, ((⌊a·65536 / b⌋ · 400) >> 16)), all unsigned integer arithmetic. The same helper turns a
depth into a delta: thr = min(span, ((⌊depth·65536 / 400⌋ · span) >> 16)). The rounding matters for test vectors:
for span 1400, depth 220 gives 769 (not 770), depth 80 gives 279, depth 150 gives 525, depth 300 gives 1050.

## Actuation point (APC)

The RC1's adjustable actuation point is **per key and per APC map**, selected from a table of **16 points**.

### Points (ROM blocks 4, 5, 6)

| Block | Content (16 points, point 0 first) | Stock values |
|---|---|---|
| 5 | depth of each point, 16 × big-endian 16-bit, unit 0.01 mm | 80, 150, 220, 300, then 220 for points 4–15 |
| 6 | two bytes per point: press sensitivity, release sensitivity (0.01 mm), used only by rapid trigger | 40, 40 for every point |
| 4 | two bytes per point: a flag byte, then 0 | 0x01, 0x00 for every point |

Stock points 0–3 are 0.8, 1.5, 2.2 and 3.0 mm. *emulated* (the RAM copy of the points matches these blocks);
blocks 4 and 6 were not write-tested.

### Per-key point assignment (ROM blocks 56–63, 138–145)

For each of the four APC maps there is one byte per key (byte index = key number − 1, 128 bytes = 4 blocks):

| APC map (Fn+) | Blocks | Stock content |
|---|---|---|
| APC1 (Fn+Q) | 56–59 | point 0 (0.8 mm) for every key |
| APC2 (Fn+W) | 60–63 | point 1 (1.5 mm) |
| APC3 (Fn+E) | 138–141 | point 2 (2.2 mm) |
| APC4 (Fn+R) | 142–145 | point 3 (3.0 mm) |

*emulated*: writing these blocks with `C2` in the emulator changed exactly the matching key's entry for the matching
map, and took effect at once.

### Active APC map (ROM block 48, byte 0)

Byte 0 of block 48 is the active APC map, 0–3. Stock: 2 (APC3, 2.2 mm). Fn+Q sets it to 0, Fn+W to 1 (*emulated*:
pressing the keys in the emulator changed byte 0 and the threshold the decision used). On our unit it is 3 (APC4,
3.0 mm) in all three dumps (**hardware**). Saving it across power cycles is the job of Fn+SAVE and the settings
spec, not this one.

## Decision (*emulated*, exact)

For key k with active APC map m: point p = assignment[m][k]; depth T = depth of point p; thr = depth-to-delta of T
with the key's current span (see the scale function). With d = raw − rest:

- If the key was released: pressed when d > thr + P3.
- If the key was pressed: released when d < thr − P3.
- Otherwise it keeps its previous decision.

Test points on a key with rest 850, span 1400 (verified in the emulator):

| APC | thr | Press at raw ≥ | Release at raw ≤ |
|---|---|---|---|
| 0.8 mm | 279 | 1150 | 1108 |
| 1.5 mm | 525 | 1396 | 1354 |
| 2.2 mm (stock) | 769 | 1640 | 1598 |
| 3.0 mm | 1050 | 1921 | 1879 |

(Press needs d ≥ thr + P3 + 1; release needs d ≤ thr − P3 − 1.)

### Absolute mode

A0.12 also has a mode that ignores rest and span: pressed when raw > P7 + P3 (1720), released when raw < P7 − P3
(1680). It is selected by a flag that A0.12 sets to "normal mode" at the start of every processing pass, so in the
emulator it was never used. Implement it only if a later spec needs it (open question 4).

### Rapid trigger (present in A0.12, not used on the RC1)

Each key's entry for an APC map also has a rapid-trigger flag (0 in every stock map; CONNECT offers no rapid trigger
for the RC1). When it is set, A0.12 decides on depth (scale(d, span)) instead of the linear threshold:

- T = the point's depth, or 40 (0.4 mm) when the point's flag byte (block 4) is 1. Below T − 20 the key is released
  and the tracking is reset.
- Released key: track the lowest depth seen. Press when depth > T on the first stroke, or, once tracking, when depth
  exceeds the lowest depth by more than the press sensitivity, or when depth ≥ 380.
- Pressed key: track the highest depth seen. Release when depth < highest − release sensitivity (only below 380).

*emulated by reading only; not exercised.* Our firmware does not need it.

## Debounce (*emulated*)

- Press: the key state becomes pressed on the **first** sample whose decision is pressed. No press debounce.
- Release: the key state becomes released only after **two consecutive** samples decide released (about 2 ms after
  the first one). A pressed decision in between is assumed to cancel the pending release (*guess*; not exercised).

Observed in the emulator: a 1.9 ms pulse above the threshold gave a press at the next sample and a release two
passes later; a 10 ms pulse gave a press at once and a release on the second pass after the level fell.

## C3 live blocks (diagnostic reads; compare our firmware with A0.12)

The vendor command `C3` with one data byte n reads RAM block n (format of request and reply framing in
`vrc1.md`: reply header `55 55 C3 00 00 18`, then 24 bytes). For n = 0–127, block n is the key with key number
n + 1 (key numbers: matrix-map.md). All fields are **big-endian** 16-bit:

| Word | Content | Idle on our unit (**hardware**) |
|---|---|---|
| 0 | high byte: key state (1 pressed, 0 released); low byte: rapid-trigger state (0 while rapid trigger is off) | 0x0000 |
| 1 | raw (latest ADC count) | 696–1066 |
| 2 | rest | within −6…+23 of raw |
| 3 | span | 1400 for every key |
| 4–11 | eight constants 280, 420, 560, 700, 840, 980, 1120, 1260 | same for every key, including unpopulated ones |

- Unpopulated key numbers read raw 0, rest 1500, span 1400 (their records are never updated).
- Blocks 128–160 are not per-key; they are not part of this spec.
- Words 4–11 equal 1400 × 0.2 … 0.9 but do not follow a key's span; their meaning is unknown (open question 2).
  Our firmware should return them unchanged so tools that read C3 see the same layout.

Our firmware should answer C3 n with the same layout from its own state: that is how we check, key by key, that
our rest and span learners and our decisions match A0.12 on the same keyboard. The dumps give the expected idle
picture: 82 live keys, word 0 = 0, raw − rest small, span 1400.

## Test vectors

1. **Start-up**: all keys rest = 1500, span = 1400; with a steady input of 850, rest stays 1500 for samples 1–5,
   is 1499 after sample 6, 1475 after sample 30, and 850 after sample 31 (verified in the emulator).
2. **Slow upward drift**: rest 850, raw held at 880 (d = 30): rest becomes 851 on the 84th sample (168 ms)
   (verified); raw held at 860 (d = 10) never moves rest; raw held at 1400 (d = 550) never moves rest.
3. **Threshold** (stock APC3, rest 850, span 1400): raw 1639 → released; 1640 → pressed; then 1600 → still
   pressed; 1598 → released after two samples.
4. **APC switch**: same key, active map APC2: raw 1395 → released, 1396 → pressed.
5. **Span growth**: rest 850, span 1400, raw 2400 (d = 1550 > 1420): span is 1475 after one sample, 1512 after
   two, 1531 after three (the emulator showed 1512 and 1531).
6. **Span cap**: rest 850, span 1400, raw 4095 (d = 3245): span is 2322 after one sample; the second sample would
   give 2783, which is capped to 2350 (rest + span = 3200) (the emulator showed 2350).
7. **C3 shape**: a populated idle key reads word 0 = 0, word 3 = 1400, words 4–11 = 280…1260; an unpopulated key
   reads 0, 0, 1500, 1400, 280…1260.

## Open questions

1. How the raw count relates to physical travel on a real RC1 (is the delta linear in depth, is 1400 a realistic
   full-travel delta?). The dumps only show idle keys. A read-only C3 capture while slowly pressing one key would
   answer it. *hardware data missing*
2. Meaning of C3 words 4–11 (280…1260). *emulated*: they come from a shared table, not from the key's record.
3. Where the span-learner class (0/1/2) is set and whether any key uses 1 or 2 (perhaps for stabilised keys such
   as Space). *emulated*: all 0 in stock.
4. When A0.12 uses the absolute mode (P7), if ever. *static*: a flag selects it; it is reset to normal every pass.
5. Meaning of the fourth byte of each per-key APC entry (50 in every stock entry) and of block 48 bytes 16–19
   (also 50). Not used by the decision paths above. *emulated*
6. Point flag byte (block 4) outside rapid trigger: no other use was found. *static*
