#pragma once
// GRILLE mic emulation engine. Pure C++ (no JUCE) so it is unit-tested on its own.
//
// Signal flow (per sample, zero latency):
//   in -> plosive tamer -> SM58 de-colour -> distance (proximity) -> [voice: low cut + flavor EQ + preamp drive]
//      -> air -> de-esser -> room tamer -> auto level x distance level -> mix with dry -> A/B -> output -> -0.1 dBFS ceiling
// A "voice" is crossfaded (40 ms) when the flavor or the low cut changes, so switching never clicks.
#include "Biquad.h"
#include "Flavors.h"
#include "FlavorTables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace grl {

inline float dbToLin(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linToDb(float x) { return 20.0f * std::log10(std::max(x, 1.0e-12f)); }

struct Params {
    int   flavor   = 0;      // 0..7
    float distance = 0.f;    // -100 (close) .. +100 (far)
    float air      = 0.f;    // 0..100 %
    float drive    = 0.f;    // 0..100 %
    float mix      = 100.f;  // 0..100 %
    float outputDb = 0.f;    // -24..+12 dB
    float plosive  = 50.f;   // 0..100 %
    bool  autoLevel = true;
    float room     = 0.f;    // 0..100 %
    float deess    = 25.f;   // 0..100 %
    int   lowCut   = 2;      // index into kLowCutHz
    bool  ab       = false;  // true = hear the raw input, level-matched to the processed sound
};

inline constexpr float kCeiling = 0.98855309f;   // -0.1 dBFS
inline constexpr int kMaxCh = 2;
inline constexpr int kVoiceSecs = 8;              // 2 low cut + 6 flavor
inline constexpr float kAirMaxDb = 9.0f;

inline int rateIndex(double fs) {
    const double r[4] = { 44100, 48000, 88200, 96000 };
    for (int i = 0; i < 4; ++i) if (std::abs(fs - r[i]) < 1.0) return i;
    return 4;
}

// --- static design helpers (shared by the engine, the UI curve and the tests) ---
struct Design {
    static void voice(int flavor, int lowCut, double fs, Coefs* c) {
        const int ri = rateIndex(fs);
        const float hz = kLowCutHz[std::clamp(lowCut, 0, kNumLowCuts - 1)];
        if (hz > 0.f) {   // 4th-order Butterworth high-pass
            c[0] = design({ St::HighPass, hz, 0.f, 0.5411961f }, fs);
            c[1] = design({ St::HighPass, hz, 0.f, 1.3065630f }, fs);
        } else { c[0] = c[1] = Coefs::identity(); }
        for (int i = 0; i < 6; ++i) c[2 + i] = design(kFlavorEq[ri][std::clamp(flavor, 0, kNumFlavors - 1)][i], fs);
    }
    static void decolor(double fs, Coefs* c) { const int ri = rateIndex(fs); for (int i = 0; i < 4; ++i) c[i] = design(kDecolor[ri][i], fs); }
    // distance -100..100 -> proximity low shelf, far high shelf, level (dB)
    static void distanceDb(float distance, int flavor, float& proxDb, float& farHsDb, float& levelDb) {
        const float d = std::clamp(distance / 100.f, -1.f, 1.f), close = std::max(0.f, -d), far = std::max(0.f, d);
        const float ps = kFlavors[std::clamp(flavor, 0, kNumFlavors - 1)].proximity;
        proxDb = ps * (7.0f * close - 8.0f * far);
        farHsDb = -1.0f * close - 5.0f * far;
        levelDb = 2.0f * close - 3.0f * far;   // applied after auto level, so it is always heard
    }
    static Coefs prox(float db, double fs)  { return design({ St::LowShelf, 200.f, db, 0.6f }, fs); }
    static Coefs farHs(float db, double fs) { return design({ St::HighShelf, 5000.f, db, 0.6f }, fs); }
    static Coefs air(float pct, double fs)  { return design({ St::HighShelf, (float)std::min(11000.0, 0.42 * fs), kAirMaxDb * std::clamp(pct, 0.f, 100.f) / 100.f, 0.7f }, fs); }

    // Long-term average vocal spectrum (1/3 octave, dB) with a K-weighting-like top lift: used for auto level.
    static constexpr int kLt = 24;
    static constexpr float kLtHz[kLt] = { 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000 };
    static constexpr float kLtDb[kLt] = { -15, -12, -9, -6, -3, -1, 0, 0, 0, -1, -1.5f, -2.5f, -3.5f, -5, -6.5f, -8, -9, -10, -11, -12, -13, -14, -15, -17 };
    static float weight(int i) {
        const float f = kLtHz[i], k = 4.0f / (1.0f + (1700.f / f) * (1700.f / f));
        return std::pow(10.0f, (kLtDb[i] + k) / 10.0f);
    }

    // Net designed response (dB) of the tone path at hz. Includes auto level and the distance level if asked.
    static double netDb(const Params& p, double fs, double hz, bool withLevel) {
        Coefs v[kVoiceSecs], d[4];
        voice(p.flavor, p.lowCut, fs, v); decolor(fs, d);
        float pr, fh, lv; distanceDb(p.distance, p.flavor, pr, fh, lv);
        double db = prox(pr, fs).magDb(hz, fs) + farHs(fh, fs).magDb(hz, fs) + air(p.air, fs).magDb(hz, fs);
        for (auto& c : v) db += c.magDb(hz, fs);
        for (auto& c : d) db += c.magDb(hz, fs);
        if (withLevel) db += (p.autoLevel ? autoGainDb(p, fs) : 0.0) + lv;
        return db;
    }
    // Gain that brings a typical vocal back to the same loudness after the tone path (dB, limited to +/-12).
    static double autoGainDb(const Params& p, double fs) {
        Coefs v[kVoiceSecs], d[4];
        voice(p.flavor, p.lowCut, fs, v); decolor(fs, d);
        float pr, fh, lv; distanceDb(p.distance, p.flavor, pr, fh, lv);
        const Coefs ex[3] = { prox(pr, fs), farHs(fh, fs), air(p.air, fs) };
        double num = 0, den = 0;
        for (int i = 0; i < kLt; ++i) {
            const double hz = std::min((double)kLtHz[i], 0.45 * fs);
            double db = 0;
            for (auto& c : v) db += c.magDb(hz, fs);
            for (auto& c : d) db += c.magDb(hz, fs);
            for (auto& c : ex) db += c.magDb(hz, fs);
            num += weight(i); den += weight(i) * std::pow(10.0, db / 10.0);
        }
        return std::clamp(10.0 * std::log10(num / std::max(den, 1e-12)), -12.0, 12.0);
    }
};

// Preamp drive shapers. Each has unity small-signal gain; makeUp() keeps a vocal-level sine at the same RMS.
struct Shaper {
    static float shape(Sat t, float u) {
        switch (t) {
            case Sat::Tube: {        // asymmetric: adds 2nd harmonic like a triode
                constexpr float b = 0.35f; const float tb = std::tanh(b), d = 1.0f - tb * tb;
                return (std::tanh(u + b) - tb) / d;
            }
            case Sat::Transformer: return std::tanh(u);
            case Sat::Solid: { const float u4 = u * u * u * u; return u / std::sqrt(std::sqrt(1.0f + u4)); }
            case Sat::LoFi: default: {   // asymmetric, harder clip
                const float v = u + 0.18f * u * u;
                return v / std::pow(1.0f + std::pow(std::abs(v), 6.0f), 1.0f / 6.0f);
            }
        }
    }
    static constexpr int kTab = 65;
    std::array<std::array<float, kTab>, 4> comp {};
    static float kOf(float amt) { return std::pow(10.0f, 24.0f * amt / 20.0f); }   // up to +24 dB into the shaper
    void build() {
        for (int t = 0; t < 4; ++t)
            for (int i = 0; i < kTab; ++i) {
                const float amt = (float)i / (kTab - 1), k = kOf(amt);
                double ein = 0, eout = 0, dc = 0; const int N = 512; const float A = 0.25f;
                std::array<float, 512> y {};
                for (int n = 0; n < N; ++n) { float x = A * std::sin(2.0f * (float)M_PI * n / N); y[(size_t)n] = shape((Sat)t, k * x) / k; dc += y[(size_t)n]; ein += x * x; }
                dc /= N;
                for (int n = 0; n < N; ++n) eout += (y[(size_t)n] - dc) * (y[(size_t)n] - dc);
                comp[(size_t)t][(size_t)i] = (float)std::sqrt(ein / std::max(eout, 1e-20));
            }
    }
    float makeUp(Sat t, float amt) const {
        const float x = std::clamp(amt, 0.f, 1.f) * (kTab - 1); const int i = std::min((int)x, kTab - 2); const float f = x - (float)i;
        const auto& c = comp[(size_t)t];
        return c[(size_t)i] + f * (c[(size_t)i + 1] - c[(size_t)i]);
    }
};

struct OnePole {   // per-sample smoother with snap-to-target
    float cur = 0, tgt = 0, a = 0.001f;
    void setTime(double fs, double sec) { a = (float)(1.0 - std::exp(-1.0 / (sec * fs))); }
    void jump(float v) { cur = tgt = v; }
    inline float next() { if (cur != tgt) { cur += a * (tgt - cur); if (std::abs(tgt - cur) < 1.0e-6f * std::max(1.0f, std::abs(tgt))) cur = tgt; } return cur; }
};

struct Meters { float plosiveGr = 0, deessGr = 0, roomGr = 0, ceilingGr = 0, autoDb = 0, abDb = 0; };

class Engine {
public:
    void prepare(double sampleRate, int /*maxBlock*/) {
        fs = sampleRate;
        shaper.build();
        auto coef = [&](double sec) { return (float)std::exp(-1.0 / (sec * fs)); };
        cAtt1 = coef(0.0005); cAtt2 = coef(0.002); cRel60 = coef(0.060); cRel80 = coef(0.080);
        cDeAtt = coef(0.0005); cDeRel = coef(0.040); cRoomAtt = coef(0.001); cRoomRel = coef(0.025);
        cGOpen = coef(0.001); cGClose = coef(0.060); cCeilRel = coef(0.050); cAb = coef(1.5); cAbFast = coef(0.050);
        roomDecayPerSample = (float)(12.0 / fs);
        Design::decolor(fs, decol);
        // Linkwitz-Riley 4th-order crossovers (LP + HP sum to an all-pass, so the split itself is flat)
        plLp = design({ St::LowPass, 120.f, 0.f, 0.70710678f }, fs); plHp = design({ St::HighPass, 120.f, 0.f, 0.70710678f }, fs);
        const float deHz = (float)std::min(5500.0, 0.4 * fs);
        deLp = design({ St::LowPass, deHz, 0.f, 0.70710678f }, fs); deHp = design({ St::HighPass, deHz, 0.f, 0.70710678f }, fs);
        plCut = design({ St::HighPass, 150.f, 0.f, 0.5411961f }, fs); plCut2 = design({ St::HighPass, 150.f, 0.f, 1.3065630f }, fs);
        deCut = design({ St::LowPass, (float)std::min(4500.0, 0.4 * fs), 0.f, 0.70710678f }, fs);
        kwA = design({ St::HighShelf, 1681.97f, 3.99984f, 0.7071752f }, fs); kwB = design({ St::HighPass, 38.13547f, 0.f, 0.5003270f }, fs);
        cResE = coef(2.0); cResS = coef(0.5); cAb50 = coef(0.05);
        dcC = (float)(1.0 - 2.0 * M_PI * 8.0 / fs);
        for (auto* s : { &sMix, &sOut, &sAuto, &sDrive, &sDistLvl, &sAbMix, &sAbGain }) s->setTime(fs, 0.020);
        sAuto.setTime(fs, 0.050); sAbMix.setTime(fs, 0.015);
        xfStep = (float)(1.0 / (0.040 * fs));
        prepared = true;
        reset();
    }

    void reset() {
        for (auto& v : voices) { for (auto& ch : v.st) for (auto& s : ch) s.reset(); for (auto& d : v.dc) d = { 0, 0 }; }
        for (auto& ch : stDecol) for (auto& s : ch) s.reset();
        for (auto& ch : stShared) for (auto& s : ch) s.reset();
        for (auto& ch : stPl) for (auto& s : ch) s.reset();
        for (auto& ch : stDe) for (auto& s : ch) s.reset();
        plEnvLo = plEnvHi = 0; plGrDb = 0; deEnvHi = deEnvLo = 0; deGrDb = 0; roomEnv = 0; roomRef = -120; roomGrDb = 0;
        ceilG = 1; abEd = abEp = 0; meters = {}; resEi = resEw = resGate = 0; resG = 1;
        for (auto& k : kwSt) for (auto& q : k) q.reset();
        initialised = false;
    }

    // In-place processing of nCh (1 or 2) channels.
    void process(float* const* ch, int nCh, int n, const Params& p) {
        if (!prepared || n <= 0) return;
        nCh = std::clamp(nCh, 1, kMaxCh);
        updateTargets(p);
        const float plAmt = std::clamp(p.plosive, 0.f, 100.f) / 100.f;
        const float deAmt = std::clamp(p.deess, 0.f, 100.f) / 100.f;
        const float rmAmt = std::clamp(p.room, 0.f, 100.f) / 100.f;
        float maxPl = 0, maxDe = 0, maxRm = 0, maxCeil = 0;

        for (int i0 = 0; i0 < n; i0 += kSub) {
            const int m = std::min(kSub, n - i0);
            stepSharedCoefs(m);
            for (int i = i0; i < i0 + m; ++i) {
                float dry[kMaxCh], x[kMaxCh], raw[kMaxCh];
                for (int c = 0; c < nCh; ++c) { dry[c] = ch[c][i]; raw[c] = x[c] = std::isfinite(dry[c]) ? dry[c] : 0.0f; }

                // 1) plosive tamer: LR4 split at 120 Hz, duck the low band during low-frequency bursts
                {
                    double lo[kMaxCh], hi[kMaxCh], hp[kMaxCh]; float eL = 0, eH = 0;
                    for (int c = 0; c < nCh; ++c) {
                        lo[c] = stPl[c][1].tick(plLp, stPl[c][0].tick(plLp, x[c]));     // detection bands (LR4)
                        hi[c] = stPl[c][3].tick(plHp, stPl[c][2].tick(plHp, x[c]));
                        hp[c] = stPl[c][5].tick(plCut2, stPl[c][4].tick(plCut, x[c]));     // what we fade to: a 4th-order 150 Hz high-pass
                        eL = std::max(eL, (float)std::abs(lo[c])); eH = std::max(eH, (float)std::abs(hi[c]));
                    }
                    plEnvLo = eL > plEnvLo ? eL + cAtt1 * (plEnvLo - eL) : eL + cRel60 * (plEnvLo - eL);
                    plEnvHi = eH > plEnvHi ? eH + cAtt2 * (plEnvHi - eH) : eH + cRel60 * (plEnvHi - eH);
                    float want = 0.f;
                    if (plAmt > 0.f && plEnvLo > 0.003f) {   // > -50 dBFS
                        const float exc = linToDb(plEnvLo) - linToDb(plEnvHi + 1e-9f) - (4.0f - 8.0f * plAmt);
                        if (exc > 0.f) want = std::min(24.0f * plAmt, 1.5f * exc);
                    }
                    plGrDb = want > plGrDb ? want + cAtt1 * (plGrDb - want) : want + cRel80 * (plGrDb - want);
                    if (plGrDb < 1e-4f) plGrDb = 0.f;
                    const double g = plGrDb > 0.f ? (double)dbToLin(-plGrDb) : 1.0;
                    // g = 1 leaves the input untouched (bit-exact); lower g fades toward the high-passed copy
                    if (g < 1.0) for (int c = 0; c < nCh; ++c) x[c] = (float)(g * x[c] + (1.0 - g) * hp[c]);
                    maxPl = std::max(maxPl, plGrDb);
                }

                // 2) de-colour + distance, shared
                double y[kMaxCh];
                for (int c = 0; c < nCh; ++c) {
                    double v = x[c];
                    for (int k = 0; k < 4; ++k) v = stDecol[c][k].tick(decol[k], v);
                    v = stShared[c][0].tick(cProx, v);
                    v = stShared[c][1].tick(cFar, v);
                    y[c] = v;
                }
                // 3) voice(s): low cut + flavor EQ + preamp drive, crossfaded on change
                const float drv = sDrive.next();
                double out[kMaxCh];
                for (int c = 0; c < nCh; ++c) out[c] = runVoice(voices[active], c, y[c], drv);
                if (xf < 1.0f) {
                    xf = std::min(1.0f, xf + xfStep);
                    for (int c = 0; c < nCh; ++c) { double o2 = runVoice(voices[1 - active], c, y[c], drv); out[c] = out[c] * (1.0f - xf) + o2 * xf; }
                    if (xf >= 1.0f) active = 1 - active;
                }
                // 4) air
                for (int c = 0; c < nCh; ++c) out[c] = stShared[c][2].tick(cAir, out[c]);

                // 5) de-esser: LR4 split at 5.5 kHz, duck the top during sibilance
                {
                    double lo[kMaxCh], hi[kMaxCh], lp[kMaxCh]; float eL = 0, eH = 0;
                    for (int c = 0; c < nCh; ++c) {
                        lo[c] = stDe[c][1].tick(deLp, stDe[c][0].tick(deLp, out[c]));     // detection bands (LR4)
                        hi[c] = stDe[c][3].tick(deHp, stDe[c][2].tick(deHp, out[c]));
                        lp[c] = stDe[c][4].tick(deCut, out[c]);                            // what we fade to: a 4.5 kHz low-pass
                        eL = std::max(eL, (float)std::abs(lo[c])); eH = std::max(eH, (float)std::abs(hi[c]));
                    }
                    deEnvLo = eL > deEnvLo ? eL + cAtt2 * (deEnvLo - eL) : eL + cDeRel * (deEnvLo - eL);
                    deEnvHi = eH > deEnvHi ? eH + cDeAtt * (deEnvHi - eH) : eH + cDeRel * (deEnvHi - eH);
                    float want = 0.f;
                    if (deAmt > 0.f && deEnvHi > 0.001f) {
                        const float exc = linToDb(deEnvHi) - linToDb(deEnvLo + 1e-9f) - (2.0f - 12.0f * deAmt);
                        if (exc > 0.f) want = std::min(16.0f * deAmt, 0.8f * exc);
                    }
                    deGrDb = want > deGrDb ? want + cDeAtt * (deGrDb - want) : want + cDeRel * (deGrDb - want);
                    if (deGrDb < 1e-4f) deGrDb = 0.f;
                    const double g = deGrDb > 0.f ? (double)dbToLin(-deGrDb) : 1.0;
                    if (g < 1.0) for (int c = 0; c < nCh; ++c) out[c] = g * out[c] + (1.0 - g) * lp[c];
                    maxDe = std::max(maxDe, deGrDb);
                }

                // 6) room tamer: gentle downward expansion of decay tails
                {
                    float e = 0; for (int c = 0; c < nCh; ++c) e = std::max(e, (float)std::abs(out[c]));
                    roomEnv = e > roomEnv ? e + cRoomAtt * (roomEnv - e) : e + cRoomRel * (roomEnv - e);
                    const float eDb = linToDb(roomEnv + 1e-9f);
                    roomRef = eDb > roomRef ? eDb : roomRef - roomDecayPerSample;
                    float want = 0.f;
                    if (rmAmt > 0.f && roomRef > -70.f) { const float below = roomRef - 6.0f - eDb; if (below > 0.f) want = std::min(18.0f * rmAmt, below * rmAmt); }
                    roomGrDb = want < roomGrDb ? want + cGOpen * (roomGrDb - want) : want + cGClose * (roomGrDb - want);
                    if (roomGrDb < 1e-4f) roomGrDb = 0.f;
                    if (roomGrDb > 0.f) { const double g = dbToLin(-roomGrDb); for (int c = 0; c < nCh; ++c) out[c] *= g; }
                    maxRm = std::max(maxRm, roomGrDb);
                }

                // 7) level: auto level x distance level, mix, A/B, output, ceiling
                // auto level, part 2: a slow measured correction for how this voice differs from the average vocal
                {
                    double mi = 0, mw = 0; for (int c = 0; c < nCh; ++c) { mi += x[c]; mw += out[c]; }
                    mi /= nCh; mw *= sAuto.cur / nCh;
                    const double ki = kwSt[0][1].tick(kwB, kwSt[0][0].tick(kwA, mi)), kw = kwSt[1][1].tick(kwB, kwSt[1][0].tick(kwA, mw));
                    resGate = (float)(ki * ki) + cAb50 * (resGate - (float)(ki * ki));
                    if (autoOn && resGate > 1e-6f) { resEi = (float)(ki * ki) + cResE * (resEi - (float)(ki * ki)); resEw = (float)(kw * kw) + cResE * (resEw - (float)(kw * kw)); }
                    float rt = 1.0f;
                    if (autoOn && resEi > 1e-9f && resEw > 1e-9f) rt = std::clamp(std::sqrt(resEi / resEw), 0.5f, 2.0f);
                    resG = rt + cResS * (resG - rt);
                }
                const float wetG = sAuto.next() * resG * sDistLvl.next(), mx = sMix.next(), og = sOut.next(), abm = sAbMix.next();
                float o[kMaxCh];
                float edry = 0, eproc = 0;
                for (int c = 0; c < nCh; ++c) {
                    const float wet = (float)(out[c] * wetG);
                    float proc = (mx == 1.0f) ? wet : (mx == 0.0f ? dry[c] : dry[c] * (1.0f - mx) + wet * mx);
                    if (!std::isfinite(proc)) proc = 0.0f;
                    proc *= og;
                    edry += raw[c] * raw[c]; eproc += proc * proc;
                    o[c] = proc;
                }
                // A/B level match: slow energy ratio of processed vs raw while there is signal
                if (edry > 1e-7f) { abEd = edry + cAb * (abEd - edry); abEp = eproc + cAb * (abEp - eproc); }
                if (abm > 0.f || sAbMix.tgt > 0.f) {
                    const float r = (abEd > 1e-12f) ? std::sqrt(abEp / abEd) : 1.0f;
                    sAbGain.tgt = std::clamp(r, 0.125f, 8.0f);
                    const float ag = sAbGain.next();
                    for (int c = 0; c < nCh; ++c) o[c] = o[c] * (1.0f - abm) + raw[c] * ag * abm;
                }
                // ceiling (-0.1 dBFS, zero latency, linked)
                float pk = 0; for (int c = 0; c < nCh; ++c) pk = std::max(pk, std::abs(o[c]));
                const float need = pk > kCeiling ? kCeiling / pk : 1.0f;
                if (need < ceilG) ceilG = need;
                else if (ceilG < 1.0f) { ceilG = 1.0f + cCeilRel * (ceilG - 1.0f); if (ceilG > 0.99999f) ceilG = 1.0f; ceilG = std::min(ceilG, need); }
                if (ceilG < 1.0f) { for (int c = 0; c < nCh; ++c) o[c] = std::clamp(o[c] * ceilG, -kCeiling, kCeiling); maxCeil = std::max(maxCeil, -linToDb(ceilG)); }
                for (int c = 0; c < nCh; ++c) ch[c][i] = o[c];
            }
        }
        flushAll();
        meters.plosiveGr = maxPl; meters.deessGr = maxDe; meters.roomGr = maxRm; meters.ceilingGr = maxCeil;
        meters.autoDb = linToDb(sAuto.cur * resG); meters.abDb = linToDb(sAbGain.cur);
    }

    Meters meters;
    double sampleRate() const { return fs; }
    int latencySamples() const { return 0; }
    // tests
    float abGainDb() const { return linToDb(abEd > 1e-12f ? std::sqrt(abEp / abEd) : 1.0f); }
    bool crossfading() const { return xf < 1.0f; }
    bool forceClean = false;   // tests only: skip the preamp shaper so the tone path is linear

private:
    struct Voice {
        int flavor = -1, lowCut = -1; Sat sat = Sat::Transformer; float base = 0;
        Coefs c[kVoiceSecs];
        BiquadState st[kMaxCh][kVoiceSecs];
        struct Dc { float x1, y1; } dc[kMaxCh] {};
        void configure(int fl, int lc, double fs) { flavor = fl; lowCut = lc; sat = kFlavors[fl].sat; base = kFlavors[fl].baseDrive; Design::voice(fl, lc, fs, c); }
    };

    inline double runVoice(Voice& v, int c, double in, float drive) {
        double s = in;
        for (int k = 0; k < kVoiceSecs; ++k) s = v.st[c][k].tick(v.c[k], s);
        const float amt = v.base + (1.0f - v.base) * drive;
        if (amt <= 0.0f || forceClean) return s;
        const float k = Shaper::kOf(amt);
        float y = Shaper::shape(v.sat, k * (float)s) / k * shaper.makeUp(v.sat, amt);
        if (amt < 0.33f) y = (float)s + (y - (float)s) * (amt / 0.33f);   // fade the colour in gently at low settings
        if (v.sat == Sat::Tube || v.sat == Sat::LoFi) {   // remove the DC the asymmetric shapers make
            auto& d = v.dc[c]; const float o = y - d.x1 + dcC * d.y1; d.x1 = y; d.y1 = o; y = o;
        }
        return y;
    }

    void updateTargets(const Params& p) {
        const int fl = std::clamp(p.flavor, 0, kNumFlavors - 1), lc = std::clamp(p.lowCut, 0, kNumLowCuts - 1);
        float pr, fh, lv; Design::distanceDb(p.distance, fl, pr, fh, lv);
        tProx = pr; tFar = fh; tAir = kAirMaxDb * std::clamp(p.air, 0.f, 100.f) / 100.f;
        sDistLvl.tgt = dbToLin(lv);
        sDrive.tgt = std::clamp(p.drive, 0.f, 100.f) / 100.f;
        sMix.tgt = std::clamp(p.mix, 0.f, 100.f) / 100.f;
        sOut.tgt = dbToLin(std::clamp(p.outputDb, -24.f, 12.f));
        sAbMix.tgt = p.ab ? 1.0f : 0.0f;
        // auto level is a pure function of the settings: recompute only when they change
        autoOn = p.autoLevel;
        if (!initialised || fl != lastFl || lc != lastLc || p.distance != lastDist || p.air != lastAir || p.autoLevel != lastAuto) {
            Params q = p; q.flavor = fl; q.lowCut = lc;
            const float g = p.autoLevel ? dbToLin((float)Design::autoGainDb(q, fs)) : 1.0f;
            sAuto.tgt = g;
            lastFl = fl; lastLc = lc; lastDist = p.distance; lastAir = p.air; lastAuto = p.autoLevel;
        }
        if (!initialised) {
            voices[active].configure(fl, lc, fs); xf = 1.0f;
            cProx = Design::prox(tProx, fs); cFar = Design::farHs(tFar, fs); cAir = Design::air(p.air, fs);
            curProx = tProx; curFar = tFar; curAir = tAir;
            for (auto* s : { &sMix, &sOut, &sAuto, &sDrive, &sDistLvl, &sAbMix }) s->jump(s->tgt);
            sAbGain.jump(1.0f);
            initialised = true;
        } else if (xf >= 1.0f && (voices[active].flavor != fl || voices[active].lowCut != lc)) {
            Voice& nv = voices[1 - active];
            std::memcpy(nv.st, voices[active].st, sizeof(nv.st));
            std::memcpy(nv.dc, voices[active].dc, sizeof(nv.dc));
            nv.configure(fl, lc, fs);
            xf = 0.0f;
        }
    }

    void stepSharedCoefs(int m) {
        const float a = 1.0f - std::exp(-(float)m / (0.025f * (float)fs));
        auto step = [&](float& cur, float tgt) { if (cur == tgt) return false; cur += a * (tgt - cur); if (std::abs(cur - tgt) < 0.01f) cur = tgt; return true; };
        if (step(curProx, tProx)) cProx = Design::prox(curProx, fs);
        if (step(curFar, tFar)) cFar = Design::farHs(curFar, fs);
        if (step(curAir, tAir)) cAir = Design::air(curAir / kAirMaxDb * 100.f, fs);
    }

    void flushAll() {
        for (auto& v : voices) { for (auto& chs : v.st) for (auto& s : chs) s.flush(); for (auto& d : v.dc) { if (std::abs(d.x1) < 1e-20f) d.x1 = 0; if (std::abs(d.y1) < 1e-20f) d.y1 = 0; } }
        for (auto& chs : stDecol) for (auto& s : chs) s.flush();
        for (auto& chs : stShared) for (auto& s : chs) s.flush();
        for (auto& chs : stPl) for (auto& s : chs) s.flush();
        for (auto& chs : stDe) for (auto& s : chs) s.flush();
        for (auto& k : kwSt) for (auto& q : k) q.flush();
        for (float* e : { &resEi, &resEw, &resGate, &plEnvLo, &plEnvHi, &deEnvLo, &deEnvHi, &roomEnv, &abEd, &abEp, &plGrDb, &deGrDb, &roomGrDb }) if (std::abs(*e) < 1e-20f) *e = 0;
    }

    static constexpr int kSub = 16;
    double fs = 48000; bool prepared = false, initialised = false;
    Shaper shaper;
    Voice voices[2]; int active = 0; float xf = 1.0f, xfStep = 0.001f;
    Coefs decol[4]; BiquadState stDecol[kMaxCh][4];
    Coefs cProx, cFar, cAir; BiquadState stShared[kMaxCh][3];
    float tProx = 0, tFar = 0, tAir = 0, curProx = 0, curFar = 0, curAir = 0;
    Coefs plLp, plHp, deLp, deHp, plCut, plCut2, deCut, kwA, kwB; BiquadState stPl[kMaxCh][6], stDe[kMaxCh][5], kwSt[2][2];
    float resEi = 0, resEw = 0, resGate = 0, cAb50 = 0, resG = 1, cResE = 0, cResS = 0; bool autoOn = true;
    float plEnvLo = 0, plEnvHi = 0, plGrDb = 0, deEnvLo = 0, deEnvHi = 0, deGrDb = 0;
    float roomEnv = 0, roomRef = -120, roomGrDb = 0, roomDecayPerSample = 0;
    float ceilG = 1, abEd = 0, abEp = 0, dcC = 0.999f;
    float cAtt1 = 0, cAtt2 = 0, cRel60 = 0, cRel80 = 0, cDeAtt = 0, cDeRel = 0, cRoomAtt = 0, cRoomRel = 0, cGOpen = 0, cGClose = 0, cCeilRel = 0, cAb = 0, cAbFast = 0;
    OnePole sMix, sOut, sAuto, sDrive, sDistLvl, sAbMix, sAbGain;
    int lastFl = -1, lastLc = -1; float lastDist = 1e9f, lastAir = 1e9f; bool lastAuto = false;
};

} // namespace grl
