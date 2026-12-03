// GRILLE engine tests: design vs targets, engine vs design, every control, safety rules, rates/blocks, CPU.
#include "testutil.h"
using namespace grl; using namespace tu;

static const double kRates[4] = { 44100, 48000, 88200, 96000 };

static void testDesignTargets() {
    std::printf("[design] de-colour and flavor curves vs their tables\n");
    for (double fs : kRates) {
        Coefs d[4]; Design::decolor(fs, d);
        double worstD = 0, worstFlat = 0;
        for (int i = 0; i < 22; ++i) {
            const double hz = kCurveHz[i]; if (hz < 50 || hz > 15000) continue;
            double r = 0; for (auto& c : d) r += c.magDb(hz, fs);
            worstD = std::max(worstD, std::abs(r - kDecolorDb[i]));
            if (hz >= 150 && hz <= 10000) worstFlat = std::max(worstFlat, std::abs(r + kSm58Db[i]));
        }
        CHECKM(worstD <= 1.0, "fs %.0f decolor err %.2f dB", fs, worstD);
        CHECKM(worstFlat <= 1.5, "fs %.0f SM58 x decolor not flat 150-10k: %.2f dB", fs, worstFlat);
        for (int f = 0; f < kNumFlavors; ++f) {
            Coefs v[kVoiceSecs]; Design::voice(f, 0, fs, v);
            double worst = 0;
            for (int i = 0; i < 22; ++i) {
                const double hz = kCurveHz[i]; if (hz < 60 || hz > 14000) continue;
                double r = 0; for (int k = 2; k < kVoiceSecs; ++k) r += v[k].magDb(hz, fs);
                const double tgt = kMicDb[f][i];
                if (f == 7) { if (tgt < -20) { if (r > -15) worst = std::max(worst, 9.0); continue; } }
                worst = std::max(worst, std::abs(r - tgt));
            }
            const double tol = (f == 7) ? 3.0 : 1.5;
            CHECKM(worst <= tol, "fs %.0f %s curve error %.2f dB (tol %.1f)", fs, kFlavors[f].name, worst, tol);
            if (fs == 48000) std::printf("  %-5s (%s) max error vs target 60 Hz-14 kHz: %.2f dB\n", kFlavors[f].name, kFlavors[f].genre, worst);
        }
    }
}

static void testEngineMatchesDesign() {
    std::printf("[engine] rendered impulse response == designed curve\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int f = 0; f < kNumFlavors; ++f)
            for (int lc : { 0, 2, 5 }) {
                Run r(fs, 512); r.e.forceClean = true;
                Params p = toneOnly(f); p.lowCut = lc;
                Vec L((size_t)(fs * 1.5), 0.f), R = L; L[0] = R[0] = 0.05f;
                r.process(L, R, p);
                double worst = 0;
                for (double hz : { 40.0, 80.0, 150.0, 300.0, 700.0, 1500.0, 3000.0, 5000.0, 8000.0, 12000.0, 16000.0 }) {
                    const double got = irMagDb(L, fs, hz) - db(0.05), want = Design::netDb(p, fs, hz, false);
                    if (want < -40) continue;
                    worst = std::max(worst, std::abs(got - want));
                }
                CHECKM(worst < 0.05, "fs %.0f %s lowcut %d: engine vs design %.3f dB", fs, kFlavors[f].name, lc, worst);
            }
}

static void testDistinct() {
    std::printf("[flavors] each flavor is clearly different\n");
    const double fs = 48000; std::vector<std::vector<double>> c(kNumFlavors);
    std::vector<double> hz; for (double f = 80; f <= 12000; f *= std::pow(2.0, 1.0 / 6)) hz.push_back(f);
    for (int f = 0; f < kNumFlavors; ++f) { Params p = toneOnly(f); for (double h : hz) c[(size_t)f].push_back(Design::netDb(p, fs, h, false)); }
    double minMax = 99, minRms = 99;
    for (int a = 0; a < kNumFlavors; ++a) for (int b = a + 1; b < kNumFlavors; ++b) {
        std::vector<double> d; double mean = 0; for (size_t i = 0; i < hz.size(); ++i) { d.push_back(c[(size_t)a][i] - c[(size_t)b][i]); mean += d.back(); }
        mean /= (double)d.size(); double mx = 0, e = 0; for (double x : d) { mx = std::max(mx, std::abs(x - mean)); e += (x - mean) * (x - mean); }
        e = std::sqrt(e / (double)d.size());
        CHECKM(mx >= 3.0, "%s vs %s only %.2f dB apart (max)", kFlavors[a].name, kFlavors[b].name, mx);
        CHECKM(e >= 1.5, "%s vs %s only %.2f dB apart (rms)", kFlavors[a].name, kFlavors[b].name, e);
        minMax = std::min(minMax, mx); minRms = std::min(minRms, e);
    }
    std::printf("  closest pair: %.2f dB max / %.2f dB rms (level-matched curve difference, 80 Hz-12 kHz)\n", minMax, minRms);
    // on the vocal-like signal too (full engine, defaults)
    Vec v = vocal(48000 * 3, fs); std::vector<std::vector<double>> sp(kNumFlavors);
    for (int f = 0; f < kNumFlavors; ++f) { Run r(fs); Params p; p.flavor = f; auto o = r.mono(v, p); auto P = psd(o, 4096, 4800);
        for (double lo = 100; lo < 12000; lo *= std::pow(2.0, 1.0 / 3)) sp[(size_t)f].push_back(bandDb(P, fs, lo, lo * std::pow(2.0, 1.0 / 3))); }
    double minV = 99;
    for (int a = 0; a < kNumFlavors; ++a) for (int b = a + 1; b < kNumFlavors; ++b) {
        double mean = 0, e = 0; size_t n = sp[0].size();
        for (size_t i = 0; i < n; ++i) mean += sp[(size_t)a][i] - sp[(size_t)b][i]; mean /= (double)n;
        for (size_t i = 0; i < n; ++i) { double d = sp[(size_t)a][i] - sp[(size_t)b][i] - mean; e += d * d; }
        e = std::sqrt(e / (double)n); minV = std::min(minV, e);
        CHECKM(e >= 1.5, "vocal: %s vs %s only %.2f dB rms", kFlavors[a].name, kFlavors[b].name, e);
    }
    std::printf("  closest pair on the vocal test signal: %.2f dB rms (1/3-octave bands)\n", minV);
}

// band balance on pink noise (dB): low (<250 Hz) and high (>6 kHz) relative to 500 Hz-3 kHz
struct Bal { double low, high, top, level; };
static Bal balance(const Params& p, double fs = 48000) {
    Run r(fs); Vec in = pink((int)fs * 2, 0.25f); auto o = r.mono(in, p); auto P = psd(o, 8192, (size_t)(fs * 0.3));
    const double mid = bandDb(P, fs, 500, 3000);
    return { bandDb(P, fs, 60, 250) - mid, bandDb(P, fs, 6000, 12000) - mid, bandDb(P, fs, 9000, 16000) - mid, db(rms(o, (size_t)(fs * 0.3))) };
}

static void testControls() {
    std::printf("[controls] every knob moves the sound the right way, for every flavor\n");
    const double fs = 48000;
    for (int f = 0; f < kNumFlavors; ++f) {
        const char* nm = kFlavors[f].name;
        Params base; base.flavor = f; base.plosive = 0; base.deess = 0; base.room = 0;
        // Distance
        Params close = base, far = base; close.distance = -100; far.distance = 100;
        Bal b0 = balance(base), bc = balance(close), bf = balance(far);
        CHECKM(bc.low > b0.low + 1.5, "%s close: low %.2f vs %.2f", nm, bc.low, b0.low);
        CHECKM(bf.low < b0.low - 1.5, "%s far: low %.2f vs %.2f", nm, bf.low, b0.low);
        CHECKM(bf.high < b0.high - 1.5, "%s far: high %.2f vs %.2f", nm, bf.high, b0.high);
        {
            Vec v = vocal((int)fs * 4, fs); Run r0(fs), r1(fs), r2(fs);
            auto L0 = r0.mono(v, base), L1 = r1.mono(v, close), L2 = r2.mono(v, far);
            auto tail = [&](const Vec& o) { return kLoud(Vec(o.begin() + (long)(fs * 2.5), o.end()), fs); };
            const double lc = tail(L1) - tail(L0), lf = tail(L2) - tail(L0);
            CHECKM(lc > 1.0 && lf < -1.5, "%s distance level close %+.2f far %+.2f dB", nm, lc, lf);
        }
        // Air
        Params a50 = base, a100 = base; a50.air = 50; a100.air = 100;
        Bal ba = balance(a50), bb = balance(a100);
        CHECKM(ba.top > b0.top + 1.5 && bb.top > ba.top + 1.5, "%s air: %.2f %.2f %.2f", nm, b0.top, ba.top, bb.top);
        // Drive: harmonics up, level kept
        {
            auto thd = [&](float drive, double& lvl) {
                Params p = base; p.drive = drive; p.lowCut = 0; Run r(fs); Vec s = sine((int)fs, fs, 400, 0.2f); auto o = r.mono(s, p);
                auto P = psd(o, 8192, 9600); const double fund = bandDb(P, fs, 380, 420);
                double h = 0; for (int k = 2; k <= 8; ++k) h += std::pow(10.0, bandDb(P, fs, 400.0 * k - 20, 400.0 * k + 20) / 10);
                lvl = db(rms(o, 9600)); return 10 * std::log10(h + 1e-30) - fund;
            };
            double l0, l1, l2; const double t0 = thd(0, l0), t1 = thd(50, l1), t2 = thd(100, l2);
            const double step1 = kFlavors[f].baseDrive > 0 ? 3.0 : 6.0;   // flavors with built-in colour start higher
            CHECKM(t1 > t0 + step1 && t2 > t1 + 3, "%s drive THD %.1f %.1f %.1f dB", nm, t0, t1, t2);
            CHECKM(std::abs(l2 - l0) < 3.0, "%s drive level change %.2f dB", nm, l2 - l0);
            if (f == 0 || f == 3 || f == 7) std::printf("  %s drive THD: 0%% %.1f dB, 50%% %.1f dB, 100%% %.1f dB (level change %.2f dB)\n", nm, t0, t1, t2, l2 - l0);
        }
        // Mix
        {
            Vec v = vocal((int)fs, fs); Run r0(fs), r5(fs), r1(fs);
            Params m0 = base, m5 = base; m0.mix = 0; m5.mix = 50;
            auto o0 = r0.mono(v, m0), o5 = r5.mono(v, m5), o1 = r1.mono(v, base);
            CHECKM(o0 == v, "%s mix 0 not bit-exact", nm);
            double e5 = 0, e1 = 0; for (size_t i = 0; i < v.size(); ++i) { e5 += std::pow(o5[i] - v[i], 2); e1 += std::pow(o1[i] - v[i], 2); }
            (void)0;
            CHECKM(e5 > 0 && e5 < e1, "%s mix 50 not between (%.3g vs %.3g)", nm, e5, e1);
        }
        // Output
        {
            Vec v = vocal((int)fs, fs, 0.1f); Run r0(fs), r1(fs), r2(fs); Params up = base, dn = base; up.outputDb = 6; dn.outputDb = -12;
            auto o0 = r0.mono(v, base), o1 = r1.mono(v, up), o2 = r2.mono(v, dn);
            const double d1 = db(rms(o1, 4800)) - db(rms(o0, 4800)), d2 = db(rms(o2, 4800)) - db(rms(o0, 4800));
            CHECKM(std::abs(d1 - 6) < 0.1 && std::abs(d2 + 12) < 0.1, "%s output %.2f %.2f", nm, d1, d2);
        }
        // Low cut: more cut -> less 45 Hz
        {
            double prev = 1e9; bool mono = true; double first = 0;
            for (int lc = 0; lc < kNumLowCuts; ++lc) { Params p = base; p.lowCut = lc; p.autoLevel = false; Run r(fs); Vec s = sine((int)fs, fs, 45, 0.2f); auto o = r.mono(s, p); double l = db(rms(o, 24000));
                if (lc == 0) first = l; if (l >= prev - 1.0) mono = false; prev = l; }
            CHECKM(mono && first - prev > 15, "%s low cut not monotonic (%.1f -> %.1f dB)", nm, first, prev);
        }
        // Auto level: flavor loudness near input with it on
        {
            Vec v = vocal((int)fs * 5, fs); Run r(fs); Params p = base; auto o = r.mono(v, p);
            const long A = (long)(fs * 2.5);
            const double d = kLoud(Vec(o.begin() + A, o.end()), fs) - kLoud(Vec(v.begin() + A, v.end()), fs);
            CHECKM(std::abs(d) < 2.0, "%s auto level: loudness off by %.2f dB", nm, d);
        }
    }
    // Auto level off -> raw levels differ more across flavors than with it on
    {
        const double fs = 48000; Vec v = vocal((int)fs * 5, fs);
        auto L = [&](const Vec& o) { return kLoud(Vec(o.begin() + (long)(fs * 2.5), o.end()), fs); };
        double onMin = 99, onMax = -99, offMin = 99, offMax = -99;
        for (int f = 0; f < kNumFlavors; ++f) {
            Params p; p.flavor = f; p.plosive = 0; p.deess = 0; Run r1(fs), r2(fs); Params q = p; q.autoLevel = false;
            const double a = L(r1.mono(v, p)), b = L(r2.mono(v, q));
            onMin = std::min(onMin, a); onMax = std::max(onMax, a); offMin = std::min(offMin, b); offMax = std::max(offMax, b);
        }
        std::printf("  loudness spread across flavors: auto level ON %.2f dB, OFF %.2f dB\n", onMax - onMin, offMax - offMin);
        CHECKM(onMax - onMin < 1.0 && offMax - offMin > onMax - onMin, "auto level spread on %.2f off %.2f", onMax - onMin, offMax - offMin);
        // also across knob settings
        double mn = 99, mx = -99;
        for (float air : { 0.f, 100.f }) for (float dist : { -100.f, 0.f, 100.f }) for (int lc : { 0, 5 }) {
            Params p; p.air = air; p.distance = dist; p.lowCut = lc; p.plosive = 0; p.deess = 0; Run r(fs);
            float pr, fh, lv; Design::distanceDb(dist, 0, pr, fh, lv);
            const double l = L(r.mono(v, p)) - lv; mn = std::min(mn, l); mx = std::max(mx, l);
        }
        CHECKM(mx - mn < 2.0, "auto level across air/distance/low cut spread %.2f dB", mx - mn);
        std::printf("  loudness spread across Air/Distance/Low cut with auto level: %.2f dB (distance level offset excluded)\n", mx - mn);
    }
}

static void testPlosive() {
    std::printf("[plosive] LF bursts get ducked, normal voice is left alone\n");
    const double fs = 48000; const int n = (int)fs * 2;
    Vec v = vocal(n, fs, 0.2f), burst = v;
    // a "p" thump at 1.0 s: 60 ms, 35-80 Hz, very loud
    Rng rr(11); grl::Coefs lp = design({ St::LowPass, 90, 0, 0.7f }, fs); BiquadState s;
    const int at = (int)fs, len = (int)(0.06 * fs);
    for (int i = 0; i < len; ++i) { double t = i / fs; burst[(size_t)(at + i)] += (float)(0.8 * std::sin(2 * M_PI * 55 * t) * std::exp(-t / 0.02) + s.tick(lp, rr.uni() * 0.8)); }
    auto lowE = [&](const Vec& o, size_t a, size_t b) { Vec seg(o.begin() + (long)a, o.begin() + (long)b); grl::Coefs c1 = design({ St::LowPass, 80, 0, 0.5412f }, fs), c2 = design({ St::LowPass, 80, 0, 1.3066f }, fs); BiquadState q1, q2; double e = 0; for (float x : seg) { double y = q2.tick(c2, q1.tick(c1, x)); e += y * y; } return 10 * std::log10(e + 1e-30); };
    for (int f : { 0, 2, 4, 7 }) {
        Params off; off.flavor = f; off.plosive = 0; off.deess = 0; off.lowCut = 0; off.autoLevel = false;
        Params mid = off, on = off; mid.plosive = 50; on.plosive = 100;
        Run a(fs), b(fs), c(fs);
        auto o0 = a.mono(burst, off), o5 = b.mono(burst, mid), o1 = c.mono(burst, on);
        // zero latency: the detector needs ~5 ms to see the thump, so judge from 5 ms after its start
        const size_t A0 = (size_t)at + (size_t)(0.005 * fs), B0 = (size_t)(at + len);
        const double r0 = lowE(o0, A0, B0), r5 = lowE(o5, A0, B0), r1 = lowE(o1, A0, B0);
        const double whole = lowE(o0, (size_t)at, B0) - lowE(o1, (size_t)at, B0);
        if (f == 7) {   // RADIO's band-pass already removes the lows: check the whole thump got quieter instead
            const double t0 = db(rms(o0, (size_t)at, (size_t)(at + len))), t1 = db(rms(o1, (size_t)at, (size_t)(at + len)));
            CHECKM(t1 < t0 + 0.5, "RADIO plosive thump %.2f -> %.2f dB", t0, t1);
        } else
        CHECKM(r0 - r5 > 4.0 && r0 - r1 > 8.0 && r1 < r5, "%s plosive LF %.1f / %.1f / %.1f dB", kFlavors[f].name, r0, r5, r1);
        Run d(fs), e(fs); auto v0 = d.mono(v, off), v1 = e.mono(v, mid);
        const double ch = std::abs(db(rms(v1, 4800, (size_t)fs)) - db(rms(v0, 4800, (size_t)fs)));
        CHECKM(ch < 0.5, "%s plosive tamer at 50%% changes clean voice by %.2f dB", kFlavors[f].name, ch);
        if (f == 0) std::printf("  thump energy below 80 Hz (after the first 5 ms): 50%% %.1f dB, 100%% %.1f dB; whole thump incl. onset %.1f dB; clean voice change %.2f dB\n", r5 - r0, r1 - r0, -whole, ch);
    }
}

static void testDeEss() {
    std::printf("[de-esser] sibilance down, vowels untouched\n");
    const double fs = 48000; const int n = (int)fs * 2;
    Vec v = vocal(n, fs, 0.2f), s = v;
    grl::Coefs hp = design({ St::HighPass, 5500, 0, 0.7f }, fs); BiquadState st; Rng r(5);
    const int at = (int)fs, len = (int)(0.15 * fs);
    for (int i = 0; i < len; ++i) s[(size_t)(at + i)] = 0.2f * v[(size_t)(at + i)] + (float)st.tick(hp, r.uni() * 0.6);
    for (int f = 0; f < kNumFlavors; ++f) {
        Params off; off.flavor = f; off.deess = 0; off.plosive = 0; Params on = off, mid = off; on.deess = 100; mid.deess = 50;
        Run a(fs), b(fs), c(fs); auto o0 = a.mono(s, off), o5 = b.mono(s, mid), o1 = c.mono(s, on);
        const size_t A = (size_t)at + 480, B = (size_t)(at + len);
        const double d5 = db(rms(o5, A, B)) - db(rms(o0, A, B)), d1 = db(rms(o1, A, B)) - db(rms(o0, A, B));
        if (f == 7) { CHECKM(std::abs(d1) < 0.5, "RADIO de-ess should leave it alone (no top left): %.2f", d1); continue; }
        CHECKM(d1 < -4.0 && d1 <= d5 + 0.2, "%s de-ess on 'sss': 50%% %.2f dB, 100%% %.2f dB", kFlavors[f].name, d5, d1);
        Run d(fs), e(fs); auto v0 = d.mono(v, off), v1 = e.mono(v, mid);
        const double ch = std::abs(db(rms(v1, 4800, (size_t)fs)) - db(rms(v0, 4800, (size_t)fs)));
        CHECKM(ch < 0.5, "%s de-esser 50%% changes vowels by %.2f dB", kFlavors[f].name, ch);
        if (f == 0) std::printf("  'sss' level: 50%% %.2f dB, 100%% %.2f dB; vowels change %.2f dB\n", d5, d1, ch);
    }
}

static void testRoom() {
    std::printf("[room tamer] decay tails shorter, the words themselves kept\n");
    const double fs = 48000; const int n = (int)fs * 3; Vec x((size_t)n, 0.f); Rng r(3);
    // three 'words' (150 ms vocal bursts) each followed by a 0.5 s room tail (RT60 ~ 0.5 s)
    Vec v = vocal(n, fs, 0.3f);
    for (int w = 0; w < 3; ++w) {
        const int a = (int)(fs * (0.2 + w * 0.9)), len = (int)(fs * 0.15);
        for (int i = 0; i < len; ++i) x[(size_t)(a + i)] = v[(size_t)(a + i)];
        for (int i = 0; i < (int)(fs * 0.7); ++i) x[(size_t)(a + len + i)] += 0.06f * r.uni() * (float)std::exp(-6.9 * i / (fs * 0.5));
    }
    for (int f : { 0, 3, 5 }) {
        Params off; off.flavor = f; off.plosive = 0; off.deess = 0; off.room = 0; Params on = off, mid = off; on.room = 100; mid.room = 50;
        Run a(fs), b(fs), c(fs); auto o0 = a.mono(x, off), o5 = b.mono(x, mid), o1 = c.mono(x, on);
        double t0 = 0, t5 = 0, t1 = 0, w0 = 0, w1 = 0;
        for (int w = 0; w < 3; ++w) {
            const size_t a0 = (size_t)(fs * (0.2 + w * 0.9)), e0 = a0 + (size_t)(fs * 0.15);
            t0 += std::pow(rms(o0, e0 + 4800, e0 + 24000), 2); t5 += std::pow(rms(o5, e0 + 4800, e0 + 24000), 2); t1 += std::pow(rms(o1, e0 + 4800, e0 + 24000), 2);
            w0 += std::pow(rms(o0, a0 + 480, e0), 2); w1 += std::pow(rms(o1, a0 + 480, e0), 2);
        }
        const double d5 = 10 * std::log10(t5 / t0), d1 = 10 * std::log10(t1 / t0), dw = 10 * std::log10(w1 / w0);
        CHECKM(d5 < -2 && d1 < -5 && d1 < d5, "%s room tail %.2f / %.2f dB", kFlavors[f].name, d5, d1);
        CHECKM(std::abs(dw) < 1.0, "%s room tamer changes words by %.2f dB", kFlavors[f].name, dw);
        if (f == 0) std::printf("  tail level: 50%% %.2f dB, 100%% %.2f dB; words %.2f dB\n", d5, d1, dw);
    }
}

static void testAB() {
    std::printf("[A/B] raw input, level-matched to the processed sound\n");
    const double fs = 48000; Vec v = vocal((int)fs * 4, fs);
    for (int f = 0; f < kNumFlavors; ++f) {
        Params p; p.flavor = f; p.outputDb = -4; p.autoLevel = false; p.air = 60;
        Params q = p; q.ab = true;
        Run a(fs); auto pr = a.mono(v, p);
        Run b(fs); auto o = b.change(v, p, q, (int)fs * 2);
        const size_t A = (size_t)fs * 3, B = v.size();
        double xy = 0, xx = 0, yy = 0; for (size_t i = A; i < B; ++i) { xy += (double)o[i] * v[i]; xx += (double)v[i] * v[i]; yy += (double)o[i] * o[i]; }
        const double corr = xy / std::sqrt(xx * yy);
        const double lvl = kLoud(Vec(o.begin() + (long)A, o.end()), fs) - kLoud(Vec(pr.begin() + (long)A, pr.end()), fs);
        CHECKM(corr > 0.9999, "%s A/B raw correlation %.5f", kFlavors[f].name, corr);
        CHECKM(std::abs(lvl) < 1.5, "%s A/B level mismatch %.2f dB", kFlavors[f].name, lvl);
        if (f == 0) std::printf("  A/B raw vs processed loudness: %.2f dB (corr with raw %.5f)\n", lvl, corr);
    }
}

static void testSafety() {
    std::printf("[safety] ceiling, NaN/inf, denormals, latency, null, determinism\n");
    const double fs = 48000; Rng r(77);
    // ceiling
    for (int f = 0; f < kNumFlavors; ++f) {
        Params p; p.flavor = f; p.outputDb = 12; p.drive = 100; p.air = 100; p.distance = -100;
        Vec L = noise((int)fs, 1.0f, 3 + (uint32_t)f), R = noise((int)fs, 1.0f, 99); for (auto& x : L) x *= 4.0f;
        Run e(fs); e.process(L, R, p); float pk = 0; for (size_t i = 0; i < L.size(); ++i) pk = std::max(pk, std::max(std::abs(L[i]), std::abs(R[i])));
        CHECKM(pk <= kCeiling, "%s ceiling breached %.6f", kFlavors[f].name, pk);
    }
    // NaN / inf / garbage inputs and random settings
    bool finite = true;
    for (int trial = 0; trial < 60; ++trial) {
        Params p; p.flavor = trial % 8; p.distance = r.uni() * 100; p.air = (r.uni() + 1) * 50; p.drive = (r.uni() + 1) * 50; p.mix = (r.uni() + 1) * 50;
        p.outputDb = r.uni() * 12; p.plosive = (r.uni() + 1) * 50; p.room = (r.uni() + 1) * 50; p.deess = (r.uni() + 1) * 50; p.lowCut = trial % 6; p.ab = trial % 5 == 0; p.autoLevel = trial % 3 != 0;
        Vec L = noise(4096, 2.0f, (uint32_t)trial), R = L;
        if (trial % 4 == 0) { L[100] = NAN; R[200] = INFINITY; L[300] = -INFINITY; }
        if (trial % 4 == 1) for (auto& x : L) x = 1e-40f;
        if (trial % 4 == 2) for (auto& x : L) x = 1.0f;   // DC
        Run e(fs, 1 + trial * 37 % 700); e.process(L, R, p);
        for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || !std::isfinite(R[i]) || std::abs(L[i]) > kCeiling) finite = false;
    }
    CHECKM(finite, "non-finite or over-ceiling output");
    // denormals: signal, then 20 s of silence: output exactly 0 (or normal) and fast
    {
        Params p; p.room = 50; p.drive = 30; Run e(fs, 512);
        Vec L = vocal((int)fs, fs), R = L; e.process(L, R, p);
        Vec S((size_t)fs * 20, 0.f), T = S; auto t0 = std::chrono::steady_clock::now(); e.process(S, T, p); auto dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        bool sub = false; for (float x : S) if (x != 0.f && std::fpclassify(x) == FP_SUBNORMAL) sub = true;
        CHECKM(!sub, "subnormal output in silence");
        CHECKM(S.back() == 0.f, "silence did not decay to exact zero (%g)", S.back());
        std::printf("  20 s of silence processed in %.3f s (no denormal slowdown)\n", dt);
    }
    // latency: zero; cross-correlation peak at lag 0 on noise
    for (int f = 0; f < kNumFlavors; ++f) {
        Run e(fs); CHECK(e.e.latencySamples() == 0);
        Params p; p.flavor = f; p.plosive = 0; p.deess = 0; Vec in = noise(48000, 0.2f, 5); auto o = e.mono(in, p);
        int best = 0; double bv = -1;
        for (int lag = -16; lag <= 64; ++lag) { double s = 0; for (int i = 1000; i < 40000; ++i) s += (double)in[(size_t)i] * o[(size_t)(i + lag)]; if (std::abs(s) > bv) { bv = std::abs(s); best = lag; } }
        // zero latency; only RADIO's steep band-pass has a visible group delay (a filter property, not latency)
        CHECKM(best >= 0 && best <= (f == 7 ? 24 : 6), "%s alignment lag %d", kFlavors[f].name, best);
    }
    // bit-exact null at Mix 0 for every flavor, with every other control on, mono and stereo, all rates
    for (double rate : kRates) for (int f = 0; f < kNumFlavors; ++f) {
        Params p; p.flavor = f; p.mix = 0; p.drive = 80; p.air = 70; p.room = 60; p.deess = 80; p.distance = -60; p.lowCut = 5;
        Vec L = vocal((int)rate, rate), R = noise((int)rate, 0.3f); Vec L0 = L, R0 = R; Run e(rate, 333); e.process(L, R, p);
        CHECKM(L == L0 && R == R0, "fs %.0f %s mix 0 not bit-exact", rate, kFlavors[f].name);
        Vec M = L0, D = M; Run m(rate, 77); m.process(M, D, p, 1);
        CHECKM(M == L0, "fs %.0f %s mono mix 0 not bit-exact", rate, kFlavors[f].name);
    }
    // determinism after reset
    { Params p; p.drive = 40; p.room = 40; Run e(fs); Vec a = vocal(24000, fs), b = a, c = a, d = a; e.process(a, b, p); e.e.reset(); e.process(c, d, p); CHECK(a == c && b == d); }
}

static void testRatesBlocks() {
    std::printf("[rates/blocks] same result at every block size; mono == stereo with L=R; all rates sane\n");
    for (double fs : kRates) {
        Params p; p.flavor = 3; p.drive = 40; p.air = 50; p.distance = -30; p.room = 30; p.deess = 50;
        Vec in = vocal((int)fs * 2, fs); Vec ref;
        for (int bs : { 1, 2, 3, 7, 16, 64, 511, 512, 1024, 4096 }) {
            Run e(fs, bs); Vec L = in, R = in; e.process(L, R, p);
            if (ref.empty()) ref = L; else CHECKM(L == ref, "fs %.0f block %d differs from block 1", fs, bs);
        }
        Run m(fs, 256); Vec M = in, D = in; m.process(M, D, p, 1);
        CHECKM(M == ref, "fs %.0f mono differs from stereo L=R", fs);
        for (int f = 0; f < kNumFlavors; ++f) {
            Params q; q.flavor = f; Run e(fs, 4096); Vec L = in, R = in; e.process(L, R, q);
            const double d = kLoud(L, fs) - kLoud(in, fs); bool ok = true; for (float x : L) if (!std::isfinite(x)) ok = false;
            CHECKM(ok && std::abs(d) < 2.5, "fs %.0f %s loudness %.2f", fs, kFlavors[f].name, d);
        }
    }
}

static double maxStep(const Vec& o, size_t a, size_t b) { double m = 0; for (size_t i = std::max<size_t>(a, 1); i < b; ++i) m = std::max(m, (double)std::abs(o[i] - o[i - 1])); return m; }

static void testNoClicks() {
    std::printf("[smoothing] no clicks when any control jumps from one end to the other\n");
    const double fs = 48000; const int n = (int)fs, at = (int)fs / 2 + 77;
    Vec s = sine(n, fs, 220, 0.25f);
    struct Case { const char* name; std::function<void(Params&, bool)> set; };
    std::vector<Case> cases = {
        { "flavor", [](Params& p, bool b) { p.flavor = b ? 7 : 0; } }, { "flavor2", [](Params& p, bool b) { p.flavor = b ? 2 : 4; } },
        { "distance", [](Params& p, bool b) { p.distance = b ? 100.f : -100.f; } }, { "air", [](Params& p, bool b) { p.air = b ? 100.f : 0.f; } },
        { "drive", [](Params& p, bool b) { p.drive = b ? 100.f : 0.f; } }, { "mix", [](Params& p, bool b) { p.mix = b ? 0.f : 100.f; } },
        { "output", [](Params& p, bool b) { p.outputDb = b ? 12.f : -24.f; } }, { "plosive", [](Params& p, bool b) { p.plosive = b ? 100.f : 0.f; } },
        { "autoLevel", [](Params& p, bool b) { p.autoLevel = b; } }, { "room", [](Params& p, bool b) { p.room = b ? 100.f : 0.f; } },
        { "deess", [](Params& p, bool b) { p.deess = b ? 100.f : 0.f; } }, { "lowCut", [](Params& p, bool b) { p.lowCut = b ? 5 : 0; } },
        { "ab", [](Params& p, bool b) { p.ab = b; } },
    };
    for (auto& c : cases) for (int dir = 0; dir < 2; ++dir) {
        Params a, b; c.set(a, dir == 0); c.set(b, dir != 0);
        Run e(fs, 256); auto o = e.change(s, a, b, at);
        const double before = maxStep(o, (size_t)at - 4800, (size_t)at), after = maxStep(o, (size_t)at + 9600, (size_t)n), during = maxStep(o, (size_t)at, (size_t)at + 9600);
        const double lim = 1.25 * std::max(before, after) + 1e-4;
        CHECKM(during <= lim, "%s jump (%d): step %.5f vs steady %.5f/%.5f", c.name, dir, during, before, after);
    }
}

static void testCpu() {
    std::printf("[cpu]\n");
    const double fs = 48000; Vec L = vocal((int)fs * 10, fs), R = L;
    Params p; p.drive = 50; p.room = 50; p.deess = 50; p.plosive = 50; p.air = 50; p.distance = -30;
    Run e(fs, 256); auto t0 = std::chrono::steady_clock::now(); e.process(L, R, p); double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  stereo 48 kHz, 256-sample blocks, all extras on: %.2f%% of one core (10 s in %.3f s)\n", 100 * dt / 10, dt);
    CHECKM(dt / 10 < 0.05, "CPU %.2f%%", 100 * dt / 10);
    // worst case: flavor changing every 50 ms (always crossfading)
    Vec L2 = vocal((int)fs * 5, fs), R2 = L2; Run e2(fs, 256); t0 = std::chrono::steady_clock::now();
    for (int i = 0, k = 0; i < (int)L2.size(); i += 256, ++k) { Params q = p; q.flavor = (k / 9) % 8; float* ch[2] = { L2.data() + i, R2.data() + i }; e2.e.process(ch, 2, std::min(256, (int)L2.size() - i), q); }
    dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  worst case (always crossfading flavors): %.2f%% of one core\n", 100 * dt / 5);
}

int main() {
    testDesignTargets(); testEngineMatchesDesign(); testDistinct(); testControls(); testPlosive(); testDeEss(); testRoom();
    testAB(); testSafety(); testRatesBlocks(); testNoClicks(); testCpu();
    std::printf("\nengine tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
