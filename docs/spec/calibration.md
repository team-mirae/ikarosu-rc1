# Calibration and key decision

Behaviour spec for the REALFORCE RC1 JIS (`C1HJ`). Reference: Topre's A0.12 image run in
`openhhkb/tools/rc1-emu` with an ADC model, and the three read-only dumps of our unit
(`openhhkb/firmware/rc1-dump-*.json`). Confidence labels (**hardware**, **emulated**, **static**, **guess**) are
as defined in [ec-scan.md](ec-scan.md).

[ec-scan.md](ec-scan.md) delivers one 12-bit ADC count per key per pass: every **4 ms** in A0.12 (emulated with the
corrected timer clock, 2026-12-20), every **2 ms** in ikarosu-rc1 (on purpose, see "ikarosu-rc1 feel" below). This
spec turns that count into pressed or released: rest-level learning, the travel ("span") estimate, the actuation
point (APC), hysteresis, debounce, the stored parameters, and the C3 diagnostic blocks that let us compare our
firmware with A0.12 using the same reads.

**Time base.** A0.12 states every learner rule *per sample*, and its samples come every 4 ms. Our firmware runs the
two learners (rest and span) on a fixed **4 ms learner step** whatever its scan rate, so that the same stroke gives
the same rest and span as A0.12 ("Learner step" below). The decision and the debounce run on every sample. Until
0.3.2 this spec gave the learners per sample without tying them to A0.12's sample period; at our 2 ms pass that
learned spans 4–5 % lower than A0.12 (emulated) and is treated as a bug.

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

The actuation bias B ("ikarosu-rc1 feel", F4) is not one of these parameters and is not stored in the page or in
block 55: it is a firmware constant (default 42), so block 55 and C3 stay comparable with A0.12.

## Per-key state

Kept in RAM for every key number 1–128 (unpopulated ones are simply never updated):

| Field | Start-up value | Meaning |
|---|---|---|
| raw | 0 | latest ADC count |
| rest | P5 (1500) | learned rest level |
| span | P6 (1400) | learned full-travel delta |
| low-run | 0 | consecutive learner steps with d < 0 |
| drift-run | 0 | consecutive learner steps with P2 < d < P4 |
| class | 0 | span-learner class 0, 1 or 2 (all keys are 0 in A0.12's defaults; see "Span learner") |
| decided | released | output of the decision for the last sample |
| run | 0 | ikarosu-rc1 only: consecutive samples whose decision differs from the state ("ikarosu-rc1 feel", F2) |
| state | released | debounced key state (what the keymap sees) |

## Processing order (every sample of a populated key)

1. Store the new raw value. Compute d = raw − rest.
2. Rest learner, **only if this sample is a learner step** (below).
3. Span learner, **only if this sample is a learner step**.
4. Decision (pressed/released for this sample), using the APC threshold of the key (in ikarosu-rc1 with the
   actuation bias, F4).
5. Debounce into the key state.

Steps 2 and 3 use the d computed in step 1 (before any rest change). Step 4 recomputes d from the raw value and the
rest value after step 2.

### Learner step

A0.12 runs steps 2 and 3 on every sample, and samples each key every 4 ms (emulated). The rules below are therefore
written per **learner step**, and a learner step is defined in time:

- A key's first sample after the scan starts is a learner step (t = 0). After that, a sample is a learner step when
  it is the first sample at or after the next due time; each learner step moves the due time on by exactly 4 ms
  (0, 4, 8, … ms). At most one learner step per sample.
- With a **4 ms** pass (A0.12) every sample is a learner step.
- With a **2 ms** pass (ikarosu-rc1) every second sample is one: passes 0, 2, 4, … counted from the start of the scan.
  The samples in between (passes 1, 3, 5, …) go through steps 1, 4 and 5 only; rest and span keep their values.
- A pass longer than 4 ms is not used by ikarosu-rc1; it would make every sample a learner step and learn slower
  than A0.12 (eco and battery modes are open, ec-scan.md open question 6).

For the same raw values at the same instants, a 2 ms implementation then has exactly A0.12's rest and span at
every learner step (test vectors 8–10). The sample between two learner steps never trains the learners, just as
A0.12 never sees it.

## Rest learner (*emulated*, exact; once per learner step)

- If d ≥ 0:
  - low-run = 0.
  - If P2 < d < P4 (strictly): drift-run += 1. When drift-run exceeds 83 (on the 84th such step in a row),
    set drift-run = 0 and rest += 1.
  - Otherwise drift-run = 0.
- If d < 0:
  - drift-run = 0; low-run += 1.
  - If low-run > P1: rest = raw, low-run = 0.
  - Otherwise, if low-run > 5 and rest > 0: rest −= 1.

Effect: rest follows a falling level quickly (1 count per learner step after 5 steps, and a snap after 31), and a
rising level very slowly (1 count per 84 steps, about 336 ms, and only while the delta is between 21 and 499). A
held key (d ≥ 500) does not move rest. At start-up every key's rest is 1500, above any real idle level, so each key
snaps to its real level on the 31st learner step (t = 120 ms after its first sample). During that time d is negative
and no key can be pressed. (This spec used to give 168 ms and 62 ms: those were 84 and 31 samples at the 2 ms that
the emulator showed before its timer clock was corrected.)

## Span learner (*emulated*, exact; once per learner step)

Let d′ be d scaled by class: class 0: d′ = d; class 1: d′ = d + d/5 (integer division, ×1.2); class 2:
d′ = (3·d) / 2 (×1.5, arithmetic shift).

- If d′ > span + P3: span += (d′ − span) / 2 (integer). Then if rest + span > 3200, span = 3200 − rest.
- Else if d′ ≤ span − P3 and d > 0: compute depth = scale(d, span) (below). Then
  - class 0: if depth > 380, span = max(span − 1, P6);
  - class 1: if depth > 280, span = max(span − 3, P6);
  - class 2: if depth > 180, span = max(span − 5, P6).
- Otherwise no change.

So span grows quickly when a key is pressed further than the current estimate (it halves the gap each learner step),
and shrinks slowly toward the real bottom-out delta (class 0: 1 count per 4 ms while the key is held deeper than
3.8 mm by the current estimate), never below P6. Both rates are per learner step, that is per 4 ms of time: running
them on every 2 ms sample doubles both and makes the span settle lower, because a key held at the bottom then
shrinks it twice as fast (the 0.3.2 bug; test vector 9).

On our unit every key's span is 1400 in all three idle dumps (**hardware**): the keys had not been bottomed out
since power-up. Live C3 reads while typing (**hardware**, 2026-12-20) showed spans of 2092–2260 after the first full
press, and the emulator gives 1400 → about 2217 (emulated).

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
with the key's current span (see the scale function). In ikarosu-rc1 that span is replaced by the biased span s_eff
of F4 below; the test points in this section are A0.12's, and with span 1400 they are the same for both. With
d = raw − rest:

- If the previous decision (`decided`) was released: pressed when d > thr + P3.
- If the previous decision was pressed: released when d < thr − P3.
- Otherwise it keeps its previous decision.

The hysteresis is against the previous *decision*, not the debounced state. With A0.12's one-sample press the two
are the same for presses; with ikarosu-rc1's two-sample press (F2) they differ, and it is the decision that counts
(test vector 12).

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

## Debounce in A0.12 (*emulated*)

- Press: the key state becomes pressed on the **first** sample whose decision is pressed. No press debounce.
- Release: the key state becomes released only after **two consecutive** samples decide released (4 ms after the
  first one at A0.12's 4 ms pass). A pressed decision in between is assumed to cancel the pending release (*guess*;
  not exercised).

Observed in the emulator with the corrected timer clock (2026-12-20): a pulse above the press line is reported if a
sample lands in it (1 ms pulses 1 of 6, 2 ms 4 of 6, 4 ms or longer 6 of 6); a dip below the release line releases
only if two samples land in it (4–5 ms dips 1 of 6, 6 ms 3 of 6, 8 ms or longer 6 of 6). A0.12 also acts on a
sample about one pass after converting it, so in C3 reads the state flips about 8–16 ms (mean 14) after the first
sample below the release line; on our unit about 1 in 17 releases read "pressed" with raw already below the line
(**hardware**, 2026-12-20), which this explains. Median latency from the noiseless travel crossing the line to the
USB report: press about 3 ms, release about 6 ms (emulated).

ikarosu-rc1 debounces differently on purpose ("ikarosu-rc1 feel", F2 and F3).

## ikarosu-rc1 feel (intentional deviations from A0.12)

**Decision (2026-12-20, the user's call):** ikarosu-rc1 0.3.2 feels steadier and better to type on than stock, and
that feel stays. The span difference, which came from a gap in this spec, is fixed as a bug ("Learner step"). Every
other difference from A0.12 that shapes the feel is kept on purpose, and is listed here by name with its rule and
default, so that it is a choice and not a side effect of the scan rate. Anything not listed here follows A0.12.

The figures below come from running A0.12 and 0.3.2 through the same scenes in the emulator (2026-12-20,
**emulated**). Our unit's APC map (3.0 mm) and its measured noise were used. Nothing here was measured with a
finger on the real keyboard. The real switch's travel→signal curve is unknown (open question 1); "linear" means the
delta was modelled as proportional to travel.

| | A0.12 | ikarosu-rc1 |
|---|---|---|
| F1 Pass | 4 ms | **2 ms** |
| F2 Press | first sample decided pressed | **two consecutive** samples decided pressed |
| F3 Release | two consecutive samples (4 ms apart) | two consecutive samples (**2 ms apart**) |
| F4 Threshold | from the learned span | from the learned span **less the actuation bias** (default 4.2 %) |
| Rest and span learners | once per sample = once per 4 ms | once per 4 ms learner step (same as A0.12) |

### F1. 2 ms scan

- Rule: one pass every 2 ms ([ec-scan.md](ec-scan.md), "Our scan"). **Never faster than 2 ms.** That limit stays from
  the earlier "conservative scan rate" decision, because faster scanning on ikarosu's HHKB Hybrid gave doubled and
  dropped keys.
- Why: F2 and F3 confirm over two samples, and a 2 ms pass keeps that confirmation to 2 ms. At A0.12's 4 ms, F2
  would add 4 ms to every press.
- Side effects: the learners are tied to time, not to samples ("Learner step"), so the pass does not change rest or
  span. Noise near a line gets twice as many chances to cross it (see "Chatter near the press point").

### F2. Two consecutive reads to press

- Rule: `run` counts consecutive samples whose decision differs from the key state. A sample whose decision equals the
  state sets run = 0. When run reaches **2**, the state takes the decision and run = 0. The decision keeps its own
  hysteresis against the previous decision ("Decision"), so a sample in the band between the lines after one
  pressed decision still counts as pressed (test vector 12).
- Why: a 1–2 ms spike can't make a keystroke. With +2000-count spikes of 1 ms there were 0 ghost presses out of 40,
  against 14 out of 40 on A0.12. Pulses past the press line: 2 ms or shorter 0 of 6, 3 ms or longer 6 of 6
  (emulated). Whether the real RC1 has impulsive noise that short is unknown, because C3 reads 48 ms apart cannot
  see it. If it does, this is the likeliest reason 0.3.2 feels steadier (guess).
- Cost: press latency, median 5.7 ms (5.1–7.2), against 2.9 ms (1.4–5.2) on A0.12 at 3.0 mm. It is longer but
  more even (emulated). No tap that A0.12 registered was missed, down to 40 ms holds.

### F3. Release confirmation

- Rule: the same counter. The state becomes released after **two** consecutive samples decided released, which is
  A0.12's count at our 2 ms pass. A pressed decision in between restarts the count.
- Why: same protection as A0.12 against a one-sample dip. Releases are earlier and more even than stock: median
  4.5 ms (3.2–5.6) against 6.0 ms (4.3–8.2), and about 2.4 ms sooner in the 200-tap typing test (12.0 vs 14.4 ms).
  Dips below the release line: 2 ms 1 of 6, 3 ms 3 of 6, 4 ms or longer 6 of 6. On A0.12: 4–5 ms 1 of 6, 6 ms 3 of
  6, 8 ms or longer 6 of 6 (emulated).

### F4. Actuation bias

0.3.2 learned spans 3.7–4.8 % below A0.12's in the linear scenes, so it actuated about 0.1–0.15 mm earlier at
3.0 mm (2.86–2.89 mm by the span ratio; the comparison's sweeps read 2.8–2.9 mm). The spans were A 2033 vs 2119,
S 2053 vs 2156, D 2043 vs 2121 and F 2025 vs 2119. Now that the span matches A0.12's, that earlier actuation comes
back as a named parameter:

- **Actuation bias B**: in per mille (0.1 %) of the learned span. **Default 42** (4.2 %, the mean of the four keys
  above). Allowed 0–100. B = 0 gives A0.12's thresholds exactly.
- **Rule**: s_eff = max(P6, span − ⌊span · B / 1000⌋). The decision computes thr from s_eff instead of span (the same
  scale function: thr = min(s_eff, ((⌊T·65536/400⌋ · s_eff) >> 16))). Both lines move: press at thr + P3, release
  at thr − P3, and the hysteresis stays ±P3. The learners, the rapid-trigger depth and C3 word 3 keep using the
  learned span, so C3 still compares one-to-one with A0.12 on the same keyboard.
- **Where it lands**: on A0.12's span, B = 42 puts the 3.0 mm press line within 10 counts of 0.3.2's. With 2119:
  thr 1523, against 0.3.2's 1524 on its own span of 2033. Settled points are 3.0 → 2.87 mm, 2.2 → 2.11 mm,
  1.5 → 1.44 mm and 0.8 → 0.77 mm.
- **Why a fraction of the span, not a depth offset**: 0.3.2's shift came from a smaller span, and that moves every
  APC point by the same fraction. A fixed offset of 0.13 mm would move a 0.8 mm point by 16 %, where 0.3.2 moved it
  by about 4 %. It would also move cold keys (next point).
- **Cold start (span 1400)**: until a key is first bottomed out after power-up its span is P6 = 1400, in A0.12, in
  0.3.2 and in the fixed learner alike. So 0.3.2 actuates a cold key exactly where stock does, at 65 % of the set
  depth (1.95 mm at 3.0, thr 1050). A bias without the P6 floor would lower a cold key's threshold to 1006 (about
  1.87 mm at 3.0). That is shallower than 0.3.2, and right where 0.3.2 already chatters most: a finger resting on a
  cold key at 2.0 mm gave 21 presses, against 5 on A0.12. **Chosen: the P6 floor**, so cold keys behave exactly as on
  0.3.2 and on stock. For B = 42 the bias only starts once the learned span exceeds 1461. Between 1400 and 1461,
  s_eff stays 1400.
- **What changes compared with 0.3.2**: 0.3.2's shift depended on how long keys were held at the bottom. In the
  convex-curve scenes it was only 2.0–2.9 %. With B it is fixed, so the actuation point no longer moves with typing
  style.

### Not kept

- **Learners per 2 ms sample** (0.3.2): fixed as a bug ("Learner step"). Besides the span, 0.3.2's rest learner ran at
  twice A0.12's rate. Rest snapped to idle 60 ms after start-up instead of 120 ms, and drifted up 1 count per 168 ms
  instead of 336 ms. Nothing in the comparison ties that to the feel: in the ±150-count drift scene both firmwares
  typed 20 of 20 strokes with no ghost presses. It returns to A0.12's rate with the span.

### Chatter near the press point (known property, unchanged)

When the reading sits near a line with noise on it, 0.3.2 chatters as much as A0.12 or more (emulated):

- Noise at the middle of the hysteresis band, ×4 the measured noise: 29 extra presses against 49 (linear), 116
  against 71 (convex).
- A slow sweep with the measured noise: 0.3.2 double-pressed 2 of 4 keys (linear) and 1 (convex). A0.12 double-pressed
  none.
- A finger resting on a cold key at 2.0 mm for 8 s: 21 presses against 5.

The cause is twice as many samples with the same 40-count band (about 0.07 mm). F2 rejects a one-sample excursion,
but not noise that stays across the line for two samples. Whether to widen the hysteresis is an open question
(open question 7). This spec does not change it.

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

Vectors 1–7 are A0.12's rules, counted in learner steps (one per sample in A0.12, every 4 ms). Vectors 3 and 4 are
written with A0.12's one-sample press; ikarosu-rc1 reports the same presses one sample later (F2). Vectors 8–14 are
timestamped for a **2 ms** pass, with t in ms from the key's first sample (a learner step). Each gives A0.12 at
4 ms (samples at t = 0, 4, 8, …) and, where it differs, 0.3.2 (learners on every 2 ms sample) to show the bug.

1. **Start-up**: all keys rest = 1500, span = 1400; with a steady input of 850, rest stays 1500 for learner steps
   1–5, is 1499 after step 6, 1475 after step 30, and 850 after step 31 (verified in the emulator).
2. **Slow upward drift**: rest 850, raw held at 880 (d = 30): rest becomes 851 on the 84th learner step (about
   336 ms) (verified); raw held at 860 (d = 10) never moves rest; raw held at 1400 (d = 550) never moves rest.
3. **Threshold** (stock APC3, rest 850, span 1400): raw 1639 → released; 1640 → pressed; then 1600 → still
   pressed; 1598 → released after two samples.
4. **APC switch**: same key, active map APC2: raw 1395 → released, 1396 → pressed.
5. **Span growth**: rest 850, span 1400, raw 2400 (d = 1550 > 1420): span is 1475 after one learner step, 1512
   after two, 1531 after three (the emulator showed 1512 and 1531).
6. **Span cap**: rest 850, span 1400, raw 4095 (d = 3245): span is 2322 after one learner step; the second would
   give 2783, which is capped to 2350 (rest + span = 3200) (the emulator showed 2350).
7. **C3 shape**: a populated idle key reads word 0 = 0, word 3 = 1400, words 4–11 = 280…1260; an unpopulated key
   reads 0, 0, 1500, 1400, 280…1260.
8. **Learner timing at 2 ms** (start-up and drift). Steady raw 850 from t = 0, rest 1500: rest is 1500 up to and
   including t = 18, 1499 from t = 20, 1475 at t = 116 and 118, and 850 from t = 120 (A0.12: the same values at
   t = 16, 20, 116, 120). 0.3.2 snapped at t = 60. Drift: rest 850, raw 880 from t = 0: rest is 851 from t = 332,
   the same as A0.12. 0.3.2 reached it at t = 166.
9. **Span, same stroke at both rates**. Rest 850 (settled, low-run 0, drift-run 0), span 1400, class 0. Raw is 850
   for t < 8, 3100 (d = 2250, the bottom-out overshoot) for 8 ≤ t < 40, 3000 (d = 2150, held at the bottom) for
   40 ≤ t < 240, and 850 from t = 240. Rest stays 850 throughout. Span:

   | t (ms) | 8 | 12 | 16 | 20 | 24 | 28–36 | 40 | 44 | 100 | 140 | 172 | 200 | 236 | ≥ 240 |
   |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
   | ikarosu-rc1, 2 ms (= A0.12, 4 ms) | 1825 | 2037 | 2143 | 2196 | 2223 | 2236 | 2235 | 2234 | 2220 | 2210 | 2202 | 2195 | 2186 | 2186 |
   | 0.3.2 (bug) | 1825 | 2143 | 2223 | 2236 | 2236 | 2236 | 2235 | 2233 | 2205 | 2185 | 2169 | 2169 | 2169 | 2169 |

   The 2 ms samples between learner steps keep the previous step's value (t = 10: 1825; t = 42: 2235). While the key
   is held, span falls 1 per 4 ms and would stop at 2169, where d = 2150 is no longer ≤ span − 20. 0.3.2 falls
   1 per 2 ms and gets there at t = 172.
10. **A sample between learner steps does not train**. Rest 850, span 1400, raw 850 except one sample of 2850
    (d = 2000) at t = 6: span stays 1400 (0.3.2: 1700 from t = 6). The same sample at t = 8, a learner step, gives
    span 1700 in ikarosu-rc1 and in A0.12. In neither case does ikarosu-rc1 report a press (F2, vector 11b).
    A0.12 reports a press at t = 8 and a release at t = 16.
11. **F2, press confirmation** (rest 850, span 1400, APC 3.0 mm, B = 42 → s_eff 1400, thr 1050; press line raw ≥
    1921, release line raw ≤ 1879):
    a. t = 0: 1900 → released. t = 2: 1921 → decided pressed, state still released. t = 4: 1921 → state pressed
       (reported at t = 4; A0.12 would report at the first pressed sample).
    b. t = 0: 1950 → decided pressed. t = 2: 1870 → decided released. The state never becomes pressed.
12. **Hysteresis against the decision** (same key): t = 0: 1950 → decided pressed (run 1). t = 2: 1900, between
    the lines, so the decision stays pressed (run 2) → state pressed at t = 2.
13. **F3, release confirmation** (same key, state pressed): t = 0: 1879 → decided released. t = 2: 1900, between
    the lines, so the decision stays released → state released at t = 2. In a second run, t = 0: 1870 → decided
    released, then t = 2: 1950 → decided pressed: run resets and the state stays pressed.
14. **F4, actuation bias** (B = 42). s_eff, then thr at 3.0 / 2.2 / 1.5 / 0.8 mm (A0.12's thr in brackets):

    | span | s_eff | thr 3.0 mm | thr 2.2 mm | thr 1.5 mm | thr 0.8 mm |
    |---|---|---|---|---|---|
    | 1400 | 1400 | 1050 (1050) | 769 (769) | 525 (525) | 279 (279) |
    | 1461 | 1400 | 1050 (1095) | 769 (803) | 525 (547) | 279 (292) |
    | 1462 | 1401 | 1050 (1096) | 770 (804) | 525 (548) | 280 (292) |
    | 1800 | 1725 | 1293 (1350) | 948 (989) | 646 (675) | 344 (359) |
    | 2119 | 2031 | 1523 (1589) | 1117 (1165) | 761 (794) | 406 (423) |
    | 2156 | 2066 | 1549 (1617) | 1136 (1185) | 774 (808) | 413 (431) |
    | 2350 | 2252 | 1689 (1762) | 1238 (1292) | 844 (881) | 450 (469) |

    Rest 850, span 2119, APC 3.0 mm: press line raw ≥ 2394 and release line raw ≤ 2352 (A0.12: 2460 and 2418). For
    comparison, 0.3.2 with its own span of 2033 had thr 1524. With B = 0 every row equals A0.12's.

## Open questions

1. How the raw count relates to physical travel on a real RC1 (is the delta linear in depth?). Live C3 reads while
   typing (**hardware**, 2026-12-20) put the full-travel delta at about 2100–2260, so 1400 is only the cold-start
   floor. The shape of the curve between rest and bottom needs reads at known plunger positions. *hardware data
   missing for the curve*
2. Meaning of C3 words 4–11 (280…1260). *emulated*: they come from a shared table, not from the key's record.
3. Where the span-learner class (0/1/2) is set and whether any key uses 1 or 2 (perhaps for stabilised keys such
   as Space). *emulated*: all 0 in stock.
4. When A0.12 uses the absolute mode (P7), if ever. *static*: a flag selects it; it is reset to normal every pass.
5. Meaning of the fourth byte of each per-key APC entry (50 in every stock entry) and of block 48 bytes 16–19
   (also 50). Not used by the decision paths above. *emulated*
6. Point flag byte (block 4) outside rapid trigger: no other use was found. *static*
7. **Chatter near the press point** ("ikarosu-rc1 feel"). With noise on a reading that sits near a line, ikarosu-rc1
   chatters as much as A0.12 or more, because it samples twice as often with the same ±20-count band. Should it widen
   the hysteresis, for example a larger P3 for ikarosu-rc1 only, or a band that scales with span? *Not decided; the
   user has not asked for it, and the current feel is liked. Implementations keep P3 = 20.* On hardware nobody has
   reported chatter yet.
8. **Actuation bias default**. B = 42 matches 0.3.2 in the linear-curve scenes. If the real curve turns out convex
   (open question 1), 0.3.2's own shift there was 2.0–2.9 %, and the user may want B re-fitted. *Keep 42 until the
   user says otherwise.*
9. **A0.12 at another pass length**. A0.12's 4 ms pass is emulated with the timer clock corrected on 2026-12-20; it
   has not been timed on hardware. The release lag seen on our unit (about 1 in 17 releases, "Debounce in A0.12")
   matches the 4 ms model in the emulator (24 of 394 vs 23 of about 400). If hardware shows a different A0.12 pass,
   the learner step follows A0.12's real pass. A 2 ms A0.12 pass would mean 0.3.2's learner already matched stock, so
   the learner step would be 2 ms and B would be re-fitted toward 0. *emulated, consistent with hardware*
