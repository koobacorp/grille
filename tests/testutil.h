#pragma once
// Shared helpers for the GRILLE tests: signals, FFT/Welch spectra, loudness, simple checks.
#include "Engine.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;
#define CHECKM(cond, ...) do { if (cond) ++g_pass; else { ++g_fail; std::printf("FAIL %s:%d: %s | ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define CHECK(cond) CHECKM(cond, "%s", "")

namespace tu {
using Vec = std::vector<float>;

struct Rng { uint32_t s; explicit Rng(uint32_t seed = 1) : s(seed) {} float uni() { s = s * 1664525u + 1013904223u; return (float)((s >> 8) & 0xFFFFFF) / 8388608.0f - 1.0f; } };

inline Vec noise(int n, float amp, uint32_t seed = 7) { Rng r(seed); Vec v((size_t)n); for (auto& x : v) x = amp * r.uni(); return v; }
inline Vec pink(int n, float amp, uint32_t seed = 9) {
    Rng r(seed); Vec v((size_t)n); float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (auto& x : v) { float w = r.uni(); b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
        x = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f) * 0.11f * amp; b6 = w * 0.115926f; }
    return v;
}
inline Vec sine(int n, double fs, double hz, float amp) { Vec v((size_t)n); for (int i = 0; i < n; ++i) v[(size_t)i] = amp * (float)std::sin(2 * M_PI * hz * i / fs); return v; }

// Vocal-like test signal: gliding pulse train with vibrato, three formants, syllable envelope, breath.
inline Vec vocal(int n, double fs, float amp = 0.25f, uint32_t seed = 3) {
    Vec v((size_t)n); Rng r(seed); double ph = 0;
    grl::Coefs f[3] = { grl::design({ grl::St::Peak, 700, 14, 4 }, fs), grl::design({ grl::St::Peak, 1200, 11, 4 }, fs), grl::design({ grl::St::Peak, 2700, 9, 4 }, fs) };
    grl::Coefs tilt = grl::design({ grl::St::LowPass, 900, 0, 0.6f }, fs);
    grl::BiquadState st[4];
    for (int i = 0; i < n; ++i) {
        const double t = i / fs;
        const double f0 = 150 + 70 * std::sin(2 * M_PI * 0.23 * t) + 4 * std::sin(2 * M_PI * 5.5 * t);
        ph += f0 / fs; double s = 0;
        if (ph >= 1) { ph -= 1; s = 1; }
        double x = st[3].tick(tilt, s * 6.0) + 0.05 * s;
        for (int k = 0; k < 3; ++k) x = st[k].tick(f[k], x);
        const double env = 0.55 + 0.45 * std::sin(2 * M_PI * 3.1 * t) * std::sin(2 * M_PI * 3.1 * t);
        v[(size_t)i] = (float)(x * env * 0.35 + 0.004 * r.uni());
    }
    float pk = 0; for (float x : v) pk = std::max(pk, std::abs(x));
    for (auto& x : v) x *= amp / std::max(pk, 1e-9f);
    return v;
}

inline double rms(const Vec& v, size_t a = 0, size_t b = SIZE_MAX) { b = std::min(b, v.size()); double e = 0; for (size_t i = a; i < b; ++i) e += (double)v[i] * v[i]; return std::sqrt(e / std::max<size_t>(1, b - a)); }
inline double db(double x) { return 20 * std::log10(std::max(x, 1e-15)); }

// K-weighted RMS (BS.1770 pre-filter, ungated), dB
inline double kLoud(const Vec& v, double fs) {
    grl::Coefs a = grl::design({ grl::St::HighShelf, 1681.97f, 3.99984f, 0.7071752f }, fs), b = grl::design({ grl::St::HighPass, 38.13547f, 0, 0.5003270f }, fs);
    grl::BiquadState s1, s2; double e = 0;
    for (float x : v) { double y = s2.tick(b, s1.tick(a, x)); e += y * y; }
    return 10 * std::log10(std::max(e / std::max<size_t>(1, v.size()), 1e-20));
}

inline void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * M_PI / (double)len; const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) { std::complex<double> w(1); for (size_t j = 0; j < len / 2; ++j) { auto u = a[i + j], v = a[i + j + len / 2] * w; a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl; } }
    }
}
// Welch power spectrum (Hann, 50% overlap). Returns power per bin.
inline std::vector<double> psd(const Vec& v, int N = 8192, size_t a = 0, size_t b = SIZE_MAX) {
    b = std::min(b, v.size()); std::vector<double> P((size_t)N / 2 + 1, 0.0); int cnt = 0;
    std::vector<std::complex<double>> buf((size_t)N);
    for (size_t s = a; s + (size_t)N <= b; s += (size_t)N / 2) {
        for (int i = 0; i < N; ++i) { double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / N); buf[(size_t)i] = v[s + (size_t)i] * w; }
        fft(buf); for (int k = 0; k <= N / 2; ++k) P[(size_t)k] += std::norm(buf[(size_t)k]); ++cnt;
    }
    for (auto& p : P) p /= std::max(1, cnt);
    return P;
}
inline double bandDb(const std::vector<double>& P, double fs, double lo, double hi) {
    const int N = (int)(P.size() - 1) * 2; double e = 0;
    for (size_t k = 0; k < P.size(); ++k) { double f = k * fs / N; if (f >= lo && f < hi) e += P[k]; }
    return 10 * std::log10(std::max(e, 1e-30));
}
// Magnitude response (dB) at hz from an impulse response, exact DFT bin interpolation-free (Goertzel style).
inline double irMagDb(const Vec& ir, double fs, double hz) {
    std::complex<double> s(0); const double w = -2 * M_PI * hz / fs;
    for (size_t i = 0; i < ir.size(); ++i) s += (double)ir[i] * std::polar(1.0, w * (double)i);
    return 20 * std::log10(std::max(std::abs(s), 1e-15));
}

// Run the engine over (L,R) in blocks. Returns outputs.
struct Run {
    grl::Engine e; double fs; int block;
    Run(double rate = 48000, int bs = 256) : fs(rate), block(bs) { e.prepare(fs, bs); }
    void process(Vec& L, Vec& R, const grl::Params& p, int nCh = 2) {
        const int n = (int)L.size();
        for (int i = 0; i < n; i += block) {
            int m = std::min(block, n - i); float* ch[2] = { L.data() + i, R.data() + i };
            e.process(ch, nCh, m, p);
        }
    }
    // mono convenience: duplicates to stereo, returns left
    Vec mono(const Vec& in, const grl::Params& p) { Vec L = in, R = in; process(L, R, p); return L; }
    // parameter change mid-stream: p1 for the first `at` samples, then p2
    Vec change(const Vec& in, const grl::Params& p1, const grl::Params& p2, int at) {
        Vec L = in, R = in; const int n = (int)L.size();
        for (int i = 0; i < n; i += block) { int m = std::min(block, n - i); float* ch[2] = { L.data() + i, R.data() + i }; e.process(ch, 2, m, i < at ? p1 : p2); }
        return L;
    }
};

inline grl::Params toneOnly(int flavor) {   // pure tone path: no dynamics, no drive, no auto level, low cut off
    grl::Params p; p.flavor = flavor; p.plosive = 0; p.deess = 0; p.room = 0; p.autoLevel = false; p.lowCut = 0; p.drive = 0; p.mix = 100;
    return p;
}
} // namespace tu
