#pragma once
// GRILLE before/after spectrum display maths (shared with GOD ATOM). No JUCE, so it is unit-tested with the engine.
// Audio thread: SpectrumRing::push (relaxed atomic stores, no locks, no allocation).
// UI thread:    SpectrumAnalyzer::update (two 4096-point FFTs, about 24 times a second).
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace grl {

struct SpectrumRing {
    static constexpr int kSize = 8192;           // power of two
    std::array<std::atomic<float>, kSize> buf {};
    std::atomic<uint32_t> pos { 0 };
    void clear() { for (auto& b : buf) b.store(0.0f, std::memory_order_relaxed); pos.store(0, std::memory_order_relaxed); }
    // Push a block of samples. The write position is published once per block.
    void pushBlock(const float* x, int n) {
        uint32_t p = pos.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) buf[(p + (uint32_t)i) & (kSize - 1)].store(x[i], std::memory_order_relaxed);
        pos.store(p + (uint32_t)n, std::memory_order_release);
    }
    // Copy the latest n samples (oldest first). A block that lands mid-copy only blurs one frame.
    void copyLatest(float* dst, int n) const {
        uint32_t p = pos.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) dst[i] = buf[(p - (uint32_t)n + (uint32_t)i) & (kSize - 1)].load(std::memory_order_relaxed);
    }
};

struct SpectrumAnalyzer {
    static constexpr int kN = 4096;              // FFT size
    static constexpr int kPts = 128;             // display points, log-spaced
    static constexpr float kFmin = 20.0f, kFmax = 20000.0f;

    float sr = 48000.0f;
    // smoothed band power (mean-square), before and after
    std::array<float, kPts> pB {}, pA {};
    // display values, dB (after already shifted by the level match when match is on)
    std::array<float, kPts> dbBefore {}, dbAfter {}, diffDb {};
    float totB = 0.0f, totA = 0.0f;              // smoothed total mean-square (for the level match)
    float matchDb = 0.0f;                        // applied offset (dB)
    float lowDiff = 0.0f, midDiff = 0.0f, highDiff = 0.0f;   // average after-before in three regions
    bool  valid = false;
    float refTop = -30.0f;                       // auto-range top, dB (slow)

    SpectrumAnalyzer() { init(); }

    static float pointHz(int i) { return kFmin * std::pow(kFmax / kFmin, ((float)i + 0.5f) / (float)kPts); }
    static float edgeHz(int i)  { return kFmin * std::pow(kFmax / kFmin, (float)i / (float)kPts); }

    void init() {
        win.resize(kN); re.resize(kN); im.resize(kN);
        double sw2 = 0;
        for (int i = 0; i < kN; ++i) {
            win[(size_t)i] = 0.5f - 0.5f * std::cos(2.0f * 3.14159265358979f * (float)i / (float)kN);
            sw2 += (double)win[(size_t)i] * win[(size_t)i];
        }
        norm = (float)(2.0 / ((double)kN * sw2));
        pB.fill(1.0e-12f); pA.fill(1.0e-12f); dbBefore.fill(-120.f); dbAfter.fill(-120.f); diffDb.fill(0.f);
        // bit reversal + twiddles
        rev.resize(kN);
        int bits = 0; while ((1 << bits) < kN) ++bits;
        for (int i = 0; i < kN; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t)i] = r; }
        tw.resize(kN / 2 * 2);
        for (int i = 0; i < kN / 2; ++i) { float a = -2.0f * 3.14159265358979f * (float)i / (float)kN; tw[(size_t)(2 * i)] = std::cos(a); tw[(size_t)(2 * i + 1)] = std::sin(a); }
    }

    // Mean-square power of band i from the cumulative one-sided spectrum.
    void bandPowers(const float* x, std::array<float, kPts>& out, float& total) {
        for (int i = 0; i < kN; ++i) { re[(size_t)rev[(size_t)i]] = x[i] * win[(size_t)i]; }
        std::fill(im.begin(), im.end(), 0.0f);
        // iterative radix-2 (input already bit-reversed)
        for (int len = 2; len <= kN; len <<= 1) {
            int half = len >> 1, step = kN / len;
            for (int s = 0; s < kN; s += len) {
                for (int k = 0; k < half; ++k) {
                    float wr = tw[(size_t)(2 * k * step)], wi = tw[(size_t)(2 * k * step + 1)];
                    int a = s + k, b = a + half;
                    float tr = re[(size_t)b] * wr - im[(size_t)b] * wi, ti = re[(size_t)b] * wi + im[(size_t)b] * wr;
                    re[(size_t)b] = re[(size_t)a] - tr; im[(size_t)b] = im[(size_t)a] - ti;
                    re[(size_t)a] += tr; im[(size_t)a] += ti;
                }
            }
        }
        // cumulative power over bins 0..kN/2 (bin k covers [k-0.5, k+0.5] bins)
        const int nb = kN / 2;
        cum.assign((size_t)nb + 2, 0.0f);
        for (int k = 0; k <= nb; ++k) cum[(size_t)k + 1] = cum[(size_t)k] + (re[(size_t)k] * re[(size_t)k] + im[(size_t)k] * im[(size_t)k]) * norm;
        const float binHz = sr / (float)kN;
        auto C = [&](float hz) {   // cumulative power up to hz, linear inside a bin
            float b = hz / binHz + 0.5f;
            if (b <= 0) return 0.0f;
            if (b >= (float)nb + 1.0f) return cum[(size_t)nb + 1];
            int k = (int)b; float f = b - (float)k;
            return cum[(size_t)k] + f * (cum[(size_t)k + 1] - cum[(size_t)k]);
        };
        for (int i = 0; i < kPts; ++i) out[(size_t)i] = std::max(C(edgeHz(i + 1)) - C(edgeHz(i)), 1.0e-12f);
        total = std::max(cum[(size_t)nb + 1], 1.0e-12f);
    }

    // before / after: the latest kN samples of each (mid signal). match: level-match 'after' to 'before'.
    void update(const float* before, const float* after, float sampleRate, bool match) {
        sr = sampleRate;
        std::array<float, kPts> nb, na; float tb, ta;
        bandPowers(before, nb, tb);
        bandPowers(after, na, ta);
        const float a = valid ? 0.35f : 1.0f;            // display smoothing (power domain)
        const float am = valid ? 0.10f : 1.0f;           // slower smoothing for the level match (~400 ms at 24 Hz)
        for (int i = 0; i < kPts; ++i) { pB[(size_t)i] += a * (nb[(size_t)i] - pB[(size_t)i]); pA[(size_t)i] += a * (na[(size_t)i] - pA[(size_t)i]); }
        totB += am * (tb - totB); totA += am * (ta - totA);
        float want = 0.0f;
        if (match && totB > 1.0e-9f && totA > 1.0e-9f) want = std::max(-24.0f, std::min(24.0f, 10.0f * std::log10(totB / totA)));
        matchDb += (valid ? 0.25f : 1.0f) * (want - matchDb);
        // light spatial smoothing [1 2 1]/4 in the power domain
        auto smooth = [&](const std::array<float, kPts>& p, std::array<float, kPts>& out, float offsetDb) {
            for (int i = 0; i < kPts; ++i) {
                float l = p[(size_t)std::max(0, i - 1)], c = p[(size_t)i], r = p[(size_t)std::min(kPts - 1, i + 1)];
                out[(size_t)i] = 10.0f * std::log10(std::max(0.25f * l + 0.5f * c + 0.25f * r, 1.0e-12f)) + offsetDb;
            }
        };
        smooth(pB, dbBefore, 0.0f);
        smooth(pA, dbAfter, matchDb);
        float peak = -200.0f;
        for (int i = 0; i < kPts; ++i) { diffDb[(size_t)i] = dbAfter[(size_t)i] - dbBefore[(size_t)i]; peak = std::max(peak, std::max(dbBefore[(size_t)i], dbAfter[(size_t)i])); }
        // region averages: low < 150 Hz, mid 150 Hz – 6 kHz, high > 6 kHz (power-weighted by the before trace)
        double ws[3] = {0, 0, 0}, ds[3] = {0, 0, 0};
        for (int i = 0; i < kPts; ++i) {
            float hz = pointHz(i); int r = hz < 150.f ? 0 : hz < 6000.f ? 1 : 2;
            double w = pB[(size_t)i]; ws[r] += w; ds[r] += w * diffDb[(size_t)i];
        }
        lowDiff = ws[0] > 0 ? (float)(ds[0] / ws[0]) : 0.f; midDiff = ws[1] > 0 ? (float)(ds[1] / ws[1]) : 0.f; highDiff = ws[2] > 0 ? (float)(ds[2] / ws[2]) : 0.f;
        // auto range: jump up at once, drift down slowly
        float top = std::ceil((peak + 3.0f) / 6.0f) * 6.0f;
        if (!valid || top > refTop) refTop = top; else refTop += 0.04f * (top - refTop);
        valid = true;
    }

private:
    std::vector<float> win, re, im, tw, cum;
    std::vector<int> rev;
    float norm = 1.0f;
};

} // namespace grl
