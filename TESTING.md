# Testing GRILLE

## Engine tests (no JUCE)

```
cmake -S . -B build-engine -G Ninja -DGRILLE_ENGINE_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-engine && ./build-engine/grille_engine_tests
```

They cover the SM58 de-colour vs its table and flatness, each flavor's curve vs its target table at 44.1 / 48 / 88.2 / 96 kHz, the rendered impulse response vs the design, distinct flavors, every control's direction for every flavor (Distance, Air, Drive, Mix, Output, Low Cut, Auto Level), the plosive tamer, de-esser and room tamer on synthetic thumps, "sss" and reverb tails, A/B level match, the −0.1 dBFS ceiling, NaN/inf/DC/denormal input, silence decaying to zero, zero latency, a bit-exact Mix 0 at every rate in mono and stereo, block-size independence (1…4096), mono equal to stereo, click-free jumps of every control, and CPU.

## Plugin tests (JUCE processor + editor)

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd build/shots && ../grille_plugin_tests_artefacts/Release/grille_plugin_tests
```

Set `GRILLE_VOCAL=/path/to/vocal.wav` (plus optional `GRILLE_VOCAL_START` / `GRILLE_VOCAL_LEN` in seconds) to render the demos from a real vocal. Without it the synthetic vocal is used. The tests write screenshots (`*.png`) and demo WAVs (`demo/`) into the working folder.

## Results (v1.0.0, Linux box build, 3 Dec 2026)

| Check | Result |
|---|---|
| Engine tests | **530 passed, 0 failed** |
| Plugin tests | **570 passed, 0 failed** |
| pluginval, strictness 10, Linux VST3 | **SUCCESS** |
| Flavor curves vs target tables (48 kHz, 60 Hz–14 kHz) | worst 0.70 dB (HALO); all within 1.5 dB at every rate |
| Engine vs design | within 0.05 dB for every flavor, 3 low cuts, 3 rates |
| Closest pair of flavors | 3.8 dB max / 1.7 dB rms (curves); 1.7 dB rms on the vocal-like signal; 1.6 dB rms on a real vocal |
| Auto level | loudness spread across the 8 flavors 0.07 dB (1.4 dB with it off); across Air/Distance/Low cut 0.1 dB |
| Plosive tamer | synthetic "p" thump below 80 Hz: −8 dB at 50%, −12 dB at 100% (after the first 5 ms); clean voice unchanged |
| De-esser | "sss": −5.5 dB at 50%, −12.7 dB at 100%; vowels within 0.05 dB |
| Room tamer | reverb tail −3 dB at 50%, −5.8 dB at 100%; words within 0.1 dB |
| A/B | raw input at the processed loudness within 0.4 dB |
| Latency | 0 samples at every rate |
| CPU | about 1% of one core, stereo 48 kHz, 256-sample blocks, everything on; 1.3% while flavors crossfade |

## Known limits

- **Zero latency means the plosive tamer needs about 5 ms to catch a thump.** The very start of a hard "p" gets through, and the rest is turned down. A lookahead would fix that, but it would add latency to recording.
- RADIO already removes everything below ~300 Hz and above ~3.5 kHz, so the plosive tamer and de-esser have almost nothing to do on it. That's expected.
- Preamp Drive is not oversampled (to keep CPU low). At high drive on bright flavors, a little aliasing is possible.
- The flavors copy each mic's tone and character, not the exact capsule, polar pattern or room pickup.
- On the Mac, pluginval and the universal build run in GitHub Actions. That only works for free on a public repo.
