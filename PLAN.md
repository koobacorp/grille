# GRILLE v1.0 — plan

GRILLE is a VST3 mic-emulation plugin for a vocal recorded on a **Shure SM58**. It first takes the SM58's own colour out (gently), then puts a target mic's character in. Eight mic flavors, one per genre, plus the clean-up tools a home vocal usually needs. Zero latency, so it can stay on while recording.

## Signal flow

```
in -> plosive tamer -> SM58 de-colour -> distance (proximity) -> [voice: low cut + flavor EQ + preamp drive]
   -> air -> de-esser -> room tamer -> auto level x distance level -> mix with dry -> A/B -> output -> -0.1 dBFS ceiling
```

The "voice" (low cut + flavor curve + preamp colour) is crossfaded over 40 ms whenever the flavor or the low cut changes, so switching never clicks. All other controls are smoothed (gains per sample, filter shelves every 16 samples).

## Step 1: SM58 de-colour

The SM58 curve used (relative to 1 kHz): low roll-off below ~100 Hz (−4 dB at 100 Hz, −9 dB at 50 Hz), presence lift peaking around +5 dB at 5 kHz, roll-off above 10 kHz (−7 dB at 15 kHz). The de-colour curve is a **limited inverse**:

- presence: fully undone (−5 dB at 5 kHz);
- lows: only +2 dB (not the full +9 dB), because SM58 vocals are usually sung close to the mic and the proximity effect already adds bass; the full inverse would boost rumble and handling noise;
- top: capped at +4 dB (15 kHz), so hiss is never pushed hard.

Result: SM58 x de-colour is flat within ±0.7 dB from 150 Hz to 10 kHz (test: ±1.5 dB).

## Step 2: the 8 flavors

Each flavor curve is a table (30 Hz–18 kHz, relative to 1 kHz) drawn from the published on-axis response of the mic it is inspired by, with each mic's signature pushed a little so the eight are clearly apart. `scripts/fit_curves.py` fits 6 biquads per flavor to each table, separately for 44.1 / 48 / 88.2 / 96 kHz (so filter cramping near Nyquist is fitted out), plus an analog-domain fit for other rates. Brand names stay out of the plugin.

| UI name | Genre | Inspired by | Character | Preamp drive colour |
|---|---|---|---|---|
| GLOSS | Pop | Neumann U87-style FET condenser | clean, bright, polished; gentle 3–6 kHz presence, +4.5 dB air | transformer (symmetric) |
| SATIN | R&B | Sony C800G-style tube condenser | silky, very airy top (+9 dB at 12–15 kHz), soft mids | transformer |
| BOOTH | Rap | Shure SM7B-style broadcast dynamic | thick and upfront: +3 dB 70–200 Hz, +5 dB at 4 kHz, top rolled | solid-state (harder knee) |
| EMBER | Indie | Neumann U47-style tube condenser | warm and round: +3 dB low mids, dark top; a little built-in tube colour | tube (2nd harmonic) |
| PORCH | Folk | Royer R-121-style ribbon | soft and natural: steady top roll-off (−8.5 dB at 10 kHz), strongest proximity | transformer |
| HALO | Ambient | Neumann U67-style tube condenser | dreamy and open: −3.5 dB scoop at 3–4 kHz, +3 dB air | tube |
| STAGE | Rock | Sennheiser MD421-style dynamic | punchy: tight lows, scooped 200–500 Hz, +4 dB bite at 2 kHz, +5.5 dB at 5 kHz | solid-state |
| RADIO | Lo-fi | old radio / telephone mic | band-limited ~300 Hz–3.5 kHz with a 2 kHz honk, built-in grit | lo-fi clip |

## Controls

| Control | Range / default | What it does |
|---|---|---|
| Mic (flavor) | 8 buttons / GLOSS | picks the target mic |
| Distance | Close 100% … Farther 100% / "As sung" | closer: low shelf at 200 Hz up to +7 dB (x flavor proximity), slight top loss, +2 dB level. Farther: −8 dB lows, −5 dB top shelf at 5 kHz, −3 dB level |
| Air | 0–100% / 0 | high shelf at 11 kHz, up to +9 dB |
| Preamp Drive | 0–100% / 0 | up to +24 dB into the flavor's saturator; level kept roughly the same so it changes colour, not volume |
| Plosive Tamer | 0–100% / 50 | watches the < 120 Hz band; when it jumps above the rest of the voice, fades to a 150 Hz 4th-order high-passed copy (up to 24 dB) |
| Room Tamer | 0–100% / 0 | gentle downward expander on decay tails (anything 6 dB under the recent peak, which falls 12 dB/s) |
| De-esser | 0–100% / 25 | watches > 5.5 kHz vs the rest; when it dominates, fades toward a 4.5 kHz low-passed copy (up to 16 dB) |
| Low Cut | Off / 60 / 80 / 100 / 120 / 150 Hz, default 80 | 24 dB/oct Butterworth high-pass |
| Auto Level | on | keeps loudness the same across flavors and settings: an instant estimate from the curves (vocal-shaped, K-weighted) plus a slow (2 s) measured correction for your voice |
| A/B | off | plays the raw SM58 input, level-matched to the processed sound, for honest comparisons |
| Mix | 0–100% / 100 | dry/wet; 0% is a bit-exact null |
| Output | −24…+12 dB / 0 | final level, before the −0.1 dBFS ceiling |

UI: high-contrast black panel, 8 big flavor buttons, a tone-change display (the designed curve of what GRILLE is doing, plus live before/after spectra), 8 knobs with gain-reduction lamps for the three dynamics. The whole UI resizes 60%–200% with a fixed aspect ratio; the size is saved with the project.

## Rules

- VST3 only, mono and stereo, zero latency (reported as 0), output ceiling −0.1 dBFS.
- Bit-exact null on host Bypass and at Mix 0.
- No NaN/inf (bad input samples are treated as silence), states flushed so long silence never goes denormal.
- 44.1 / 48 / 88.2 / 96 kHz; any block size 1–4096 gives the same result.
- Low CPU (~1% of one core, stereo 48 kHz).

## Test plan (all automated)

Engine tests (`tests/test_engine.cpp`, no JUCE):
1. De-colour matches its table within 1 dB; SM58 x de-colour flat within 1.5 dB (150 Hz–10 kHz) at all four rates.
2. Each flavor's fitted curve matches its target table within 1.5 dB (RADIO 3 dB in its pass band), 60 Hz–14 kHz, at all four rates.
3. The engine's rendered impulse response equals the designed curve within 0.05 dB (8 flavors x 3 low cuts x 3 rates).
4. Every pair of flavors differs by at least 3 dB (max) and 1.5 dB (rms) level-matched, on the curves and on a vocal-like signal.
5. For every flavor: Distance close/far moves lows, top and level the right way; Air raises the top in steps; Drive raises harmonics with level kept within 3 dB; Mix 50% sits between dry and wet; Output +6/−12 dB exact; each Low Cut step removes more 45 Hz; Auto Level keeps loudness within 2 dB.
6. Plosive tamer cuts a synthetic "p" thump, de-esser cuts an "sss", room tamer cuts reverb tails — each more at 100% than at 50%, and each leaves clean vowels/words within 0.5–1 dB.
7. A/B plays the raw input (correlation > 0.9999) at the processed loudness (within 1.5 dB).
8. Ceiling never exceeded (+12 dB in, +12 dB out, full drive); 60 random-setting runs with NaN/inf/DC/denormal input stay finite; 20 s of silence decays to exact zero; latency 0; Mix 0 bit-exact at all rates, mono and stereo; reset is deterministic.
9. Same output for block sizes 1…4096; mono equals stereo with L = R.
10. No clicks: every control jumped end to end mid-note (both directions) never makes a sample step bigger than 1.25x the steady-state maximum.
11. CPU measured.

Plugin tests (`tests/plugin_tests.cpp`, JUCE): parameters/defaults/text round trips, bus layouts, latency 0 at every rate, state save/restore (20 random states, identical audio after reload, junk state ignored), host Bypass and Mix 0 bit-exact (4 rates x mono/stereo x 8 flavors), every parameter changes the audio through the processor, rates x blocks x mono/stereo and a host that changes block size every call and re-prepares, the editor (every button, knob and the low-cut box drives its parameter, host changes show in the UI, resize 60/150/200% and the size is remembered, open/close while audio runs), screenshots and demo renders.

pluginval strictness 10: on the Linux VST3 build on the box, and required in the macOS CI (public repo only).
