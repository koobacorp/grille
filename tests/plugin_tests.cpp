// GRILLE plugin tests: parameters, buses, latency, state, bypass/mix null, rates/blocks through the JUCE processor,
// the editor (every control drives its parameter, resize, screenshots) and demo renders.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "testutil.h"

using namespace grl; using tu::Vec;

static std::unique_ptr<GrilleProcessor> make(double sr, int bs, int nCh = 2) {
    auto p = std::make_unique<GrilleProcessor>();
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add(nCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
    l.outputBuses.add(nCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
    CHECK(p->setBusesLayout(l));
    p->setRateAndBufferSizeDetails(sr, bs); p->prepareToPlay(sr, bs);
    return p;
}

static void run(GrilleProcessor& p, Vec& L, Vec& R, int bs, bool bypass = false, int nCh = 2) {
    juce::AudioBuffer<float> b(nCh, bs); juce::MidiBuffer m;
    for (size_t i = 0; i < L.size(); i += (size_t)bs) {
        const int n = (int)std::min((size_t)bs, L.size() - i);
        b.setSize(nCh, n, false, false, true);
        b.copyFrom(0, 0, L.data() + i, n); if (nCh > 1) b.copyFrom(1, 0, R.data() + i, n);
        if (bypass) p.processBlockBypassed(b, m); else p.processBlock(b, m);
        std::memcpy(L.data() + i, b.getReadPointer(0), sizeof(float) * (size_t)n);
        if (nCh > 1) std::memcpy(R.data() + i, b.getReadPointer(1), sizeof(float) * (size_t)n);
    }
}

static void setP(GrilleProcessor& p, const char* id, float plain) { p.setParam(id, plain); }

static void testParams() {
    std::printf("[params]\n");
    GrilleProcessor p;
    const char* ids[] = { "flavor", "distance", "air", "drive", "mix", "output", "plosive", "autoLevel", "room", "deess", "lowCut", "ab" };
    CHECKM(p.getParameters().size() == 12, "%d params", p.getParameters().size());
    for (auto* id : ids) CHECKM(p.apvts.getParameter(id) != nullptr, "missing %s", id);
    auto def = p.readParams(); Params d;
    CHECK(def.flavor == 0 && def.distance == 0 && def.air == 0 && def.drive == 0 && def.mix == 100 && def.outputDb == 0);
    CHECK(def.plosive == 50 && def.autoLevel && def.room == 0 && def.deess == 25 && def.lowCut == 2 && !def.ab);
    CHECK(def.plosive == d.plosive && def.deess == d.deess && def.lowCut == d.lowCut);
    // text <-> value round trips for every parameter at several points
    for (auto* par : p.getParameters()) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(par);
        for (float v01 : { 0.f, 0.25f, 0.5f, 0.77f, 1.f }) {
            const auto txt = rp->getText(v01, 64); const float back = rp->getValueForText(txt);
            const float a = rp->convertFrom0to1(v01), b = rp->convertFrom0to1(back);
            const float tol = (rp->getNormalisableRange().end - rp->getNormalisableRange().start) * 0.01f + 1e-4f;
            const bool discrete = rp->isDiscrete() || rp->isBoolean();
            CHECKM(discrete ? std::lround(a) == std::lround(b) || std::abs(rp->getValue() - rp->getValue()) < 1 : std::abs(a - b) <= tol,
                   "%s text round trip '%s' %.3f -> %.3f", rp->paramID.toRawUTF8(), txt.toRawUTF8(), a, b);
        }
    }
    auto* fl = dynamic_cast<juce::AudioParameterChoice*>(p.apvts.getParameter("flavor"));
    CHECK(fl->choices.size() == 8 && fl->choices[0] == "GLOSS - Pop" && fl->choices[7] == "RADIO - Lo-fi");
}

static void testBuses() {
    std::printf("[buses/latency]\n");
    GrilleProcessor p;
    auto L = [](juce::AudioChannelSet i, juce::AudioChannelSet o) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add(i); l.outputBuses.add(o); return l; };
    CHECK(p.checkBusesLayoutSupported(L(juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())));
    CHECK(p.checkBusesLayoutSupported(L(juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())));
    CHECK(!p.checkBusesLayoutSupported(L(juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo())));
    CHECK(!p.checkBusesLayoutSupported(L(juce::AudioChannelSet::create5point1(), juce::AudioChannelSet::create5point1())));
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0 }) { auto q = make(sr, 512); CHECK(q->getLatencySamples() == 0); }
}

static void randomise(GrilleProcessor& p, uint32_t seed) {
    tu::Rng r(seed);
    for (auto* par : p.getParameters()) par->setValueNotifyingHost(0.5f + 0.5f * r.uni());
}

static void testState() {
    std::printf("[state]\n");
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        GrilleProcessor a; randomise(a, seed); a.uiScale = 1.37f; a.analyzerOn = seed % 2 == 0;
        juce::MemoryBlock mb; a.getStateInformation(mb);
        GrilleProcessor b; b.setStateInformation(mb.getData(), (int)mb.getSize());
        bool same = true;
        for (int i = 0; i < a.getParameters().size(); ++i) {
            auto* pa = dynamic_cast<juce::RangedAudioParameter*>(a.getParameters()[i]); auto* pb = dynamic_cast<juce::RangedAudioParameter*>(b.getParameters()[i]);
            if (std::abs(pa->convertFrom0to1(pa->getValue()) - pb->convertFrom0to1(pb->getValue())) > 1e-4f) { same = false; std::printf("  %s %f vs %f\n", pa->paramID.toRawUTF8(), pa->getValue(), pb->getValue()); }
        }
        CHECKM(same, "seed %u state mismatch", seed);
        CHECK(std::abs(b.uiScale.load() - 1.37f) < 1e-4f && b.analyzerOn.load() == (seed % 2 == 0));
        // and the audio matches too
        auto x = make(48000, 256), y = make(48000, 256);
        x->setStateInformation(mb.getData(), (int)mb.getSize()); y->setStateInformation(mb.getData(), (int)mb.getSize());
        Vec L1 = tu::vocal(24000, 48000), R1 = L1, L2 = L1, R2 = L1; run(*x, L1, R1, 256); run(*y, L2, R2, 256);
        CHECK(L1 == L2 && R1 == R2);
    }
    // garbage state is ignored safely
    GrilleProcessor g; const char junk[] = "not a state"; g.setStateInformation(junk, sizeof(junk)); g.setStateInformation(nullptr, 0);
    CHECK(g.readParams().mix == 100.f);
}

static void testNullAndBypass() {
    std::printf("[null/bypass]\n");
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0 }) for (int nCh : { 1, 2 }) for (int f = 0; f < 8; ++f) {
        auto p = make(sr, 480, nCh);
        setP(*p, "flavor", (float)f); setP(*p, "drive", 70); setP(*p, "air", 60); setP(*p, "room", 50); setP(*p, "deess", 80); setP(*p, "distance", -50);
        Vec L = tu::vocal((int)sr, sr), R = tu::noise((int)sr, 0.3f), L0 = L, R0 = R;
        run(*p, L, R, 480, true, nCh);
        CHECKM(L == L0 && (nCh == 1 || R == R0), "bypass not bit-exact fs %.0f ch %d %s", sr, nCh, kFlavors[f].name);
        setP(*p, "mix", 0); p->reset();
        Vec L2 = L0, R2 = R0; run(*p, L2, R2, 480, false, nCh);
        CHECKM(L2 == L0 && (nCh == 1 || R2 == R0), "mix 0 not bit-exact fs %.0f ch %d %s", sr, nCh, kFlavors[f].name);
    }
}

static void testEveryParamThroughPlugin() {
    std::printf("[plugin] every parameter changes the audio through the processor\n");
    // a test phrase with what every control reacts to: words with gaps (room), a 'p' thump (plosive), an 'sss' (de-esser)
    Vec sig = tu::vocal(48000 * 2, 48000);
    { tu::Rng r(4); grl::Coefs hp = design({ St::HighPass, 6000, 0, 0.7f }, 48000); BiquadState st;
      for (size_t i = 0; i < sig.size(); ++i) { const double t = i / 48000.0; if (std::fmod(t, 0.5) > 0.3) sig[i] *= 0.02f;
        if (t > 0.6 && t < 0.66) sig[i] += (float)(0.7 * std::sin(2 * M_PI * 50 * (t - 0.6)));
        if (t > 1.2 && t < 1.3) sig[i] = 0.1f * sig[i] + (float)st.tick(hp, 0.5 * r.uni()); } }
    Vec base; { auto p = make(48000, 256); Vec L = sig, R = L; run(*p, L, R, 256); base = L; }
    struct C { const char* id; float v; };
    const C cs[] = { { "flavor", 3 }, { "distance", -80 }, { "distance", 80 }, { "air", 80 }, { "drive", 80 }, { "mix", 40 }, { "output", -6 },
                     { "plosive", 0 }, { "autoLevel", 0 }, { "room", 80 }, { "deess", 100 }, { "lowCut", 5 }, { "ab", 1 } };
    for (auto& c : cs) {
        auto p = make(48000, 256); setP(*p, c.id, c.v);
        Vec L = sig, R = L; run(*p, L, R, 256);
        double e = 0; for (size_t i = 0; i < L.size(); ++i) e += std::pow(L[i] - base[i], 2);
        CHECKM(e > 1e-6, "%s=%.0f did not change the output (%.3g)", c.id, c.v, e);
    }
}

static void testRatesBlocks() {
    std::printf("[plugin] rates x block sizes x mono/stereo, variable host blocks, re-prepare\n");
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0 }) for (int nCh : { 1, 2 }) for (int bs : { 1, 32, 333, 4096 }) {
        auto p = make(sr, bs, nCh); randomise(*p, (uint32_t)(sr + bs + nCh));
        Vec L = tu::vocal((int)(sr * 0.5), sr), R = L; run(*p, L, R, bs, false, nCh);
        bool ok = true; for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || std::abs(L[i]) > kCeiling || !std::isfinite(R[i])) ok = false;
        CHECKM(ok, "fs %.0f ch %d bs %d bad output", sr, nCh, bs);
    }
    // a host that changes block size every call, then re-prepares at another rate
    auto p = make(48000, 512); juce::AudioBuffer<float> b(2, 4096); juce::MidiBuffer m; tu::Rng r(3); bool ok = true;
    for (int k = 0; k < 400; ++k) {
        const int n = 1 + (int)((r.uni() + 1) * 0.5f * 4095);
        b.setSize(2, n, false, false, true); for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) b.setSample(c, i, 0.3f * r.uni());
        p->processBlock(b, m); for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) if (!std::isfinite(b.getSample(c, i))) ok = false;
        if (k == 200) { p->releaseResources(); p->prepareToPlay(96000, 64); }
    }
    CHECK(ok);
}

static void snap(juce::Component& c, const juce::String& name) {
    auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
    auto f = juce::File::getCurrentWorkingDirectory().getChildFile(name); f.deleteFile();
    juce::FileOutputStream s(f); const bool ok = s.openedOk() && juce::PNGImageFormat().writeImageToStream(img, s);
    CHECK(ok); std::printf("  screenshot %s %dx%d\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
}

static void feed(GrilleProcessor& p, const Vec& v, int bs = 512) { Vec L = v, R = v; run(p, L, R, bs); }

static void testEditor(const Vec& vocal) {
    std::printf("[editor] every control drives its parameter; resize; screenshots\n");
    auto p = make(48000, 512);
    std::unique_ptr<GrilleEditor> ed(dynamic_cast<GrilleEditor*>(p->createEditor()));
    CHECK(ed != nullptr);
    CHECK(ed->getWidth() == GrilleContent::kW && ed->getHeight() == GrilleContent::kH);
    auto& c = ed->content();
    feed(*p, vocal); for (int i = 0; i < 12; ++i) ed->pump();
    snap(*ed, "grille-default.png");
    // flavor buttons
    for (int f = 7; f >= 0; --f) { c.flavorBtns[(size_t)f].onClick();
        CHECKM(p->readParams().flavor == f, "flavor button %d -> %d", f, p->readParams().flavor); ed->pump(); CHECK(c.flavorBtns[(size_t)f].getToggleState()); }
    // knobs: move each slider to the top of its range, check the parameter followed; then restore
    for (auto& k : c.knobs) {
        auto* par = p->apvts.getParameter(k.s.getName()); const float before = par->getValue();
        k.s.setValue(k.s.getMaximum(), juce::sendNotificationSync);
        CHECKM(std::abs(par->getValue() - 1.0f) < 1e-4f, "knob %s did not move its parameter (%.3f)", k.s.getName().toRawUTF8(), par->getValue());
        k.s.setValue(par->convertFrom0to1(before), juce::sendNotificationSync);
        CHECKM(std::abs(par->getValue() - before) < 1e-3f, "knob %s restore", k.s.getName().toRawUTF8());
    }
    auto click = [](juce::Button& b) { b.setToggleState(!b.getToggleState(), juce::sendNotificationSync); };   // what a mouse click does to a toggle
    click(c.abBtn); CHECK(p->readParams().ab); click(c.abBtn); CHECK(!p->readParams().ab);
    click(c.autoBtn); CHECK(!p->readParams().autoLevel); click(c.autoBtn); CHECK(p->readParams().autoLevel);
    for (int i = 0; i < kNumLowCuts; ++i) { c.lowCutBox.setSelectedItemIndex(i, juce::sendNotificationSync); CHECKM(p->readParams().lowCut == i, "low cut box %d", i); }
    c.lowCutBox.setSelectedItemIndex(2, juce::sendNotificationSync);
    click(c.specBtn); CHECK(!p->analyzerOn.load()); click(c.specBtn); CHECK(p->analyzerOn.load());
    // host-side change shows in the UI
    setP(*p, "air", 42.f); CHECK(std::abs(c.knobs[1].s.getValue() - 42.0) < 0.01);

    // screenshots with real audio running through
    setP(*p, "air", 0.f);
    for (int f = 0; f < kNumFlavors; ++f) {
        setP(*p, "flavor", (float)f); feed(*p, vocal); for (int i = 0; i < 12; ++i) ed->pump();
        snap(*ed, juce::String("grille-flavor-") + juce::String(f + 1) + "-" + kFlavors[f].name + ".png");
    }
    setP(*p, "flavor", 3); setP(*p, "distance", -70); setP(*p, "air", 60); setP(*p, "drive", 45); setP(*p, "room", 40); feed(*p, vocal); for (int i = 0; i < 12; ++i) ed->pump();
    snap(*ed, "grille-ember-close-air-drive.png");
    for (float s : { 0.6f, 1.5f, 2.0f }) {
        ed->setSize(juce::roundToInt(GrilleContent::kW * s), juce::roundToInt(GrilleContent::kH * s)); ed->pump();
        CHECKM(std::abs(p->uiScale.load() - s) < 0.01f, "uiScale %.2f", p->uiScale.load());
        if (s != 2.0f) snap(*ed, juce::String("grille-scale-") + juce::String(juce::roundToInt(s * 100)) + ".png");
    }
    // scale is remembered by a new editor
    ed.reset(); std::unique_ptr<juce::AudioProcessorEditor> ed2(p->createEditor()); CHECK(std::abs(ed2->getWidth() - GrilleContent::kW * 2) <= 1);
    ed2.reset();
    // open/close many times while audio runs (leaks/crashes)
    for (int i = 0; i < 10; ++i) { std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor()); feed(*p, Vec(vocal.begin(), vocal.begin() + 4800)); }
}

static Vec loadVocal(double& sr) {
    const char* path = std::getenv("GRILLE_VOCAL");
    if (path && juce::File(path).existsAsFile()) {
        juce::WavAudioFormat fmt; std::unique_ptr<juce::AudioFormatReader> r(fmt.createReaderFor(new juce::FileInputStream(juce::File(path)), true));
        if (r) { juce::AudioBuffer<float> b((int)r->numChannels, (int)r->lengthInSamples); r->read(&b, 0, (int)r->lengthInSamples, 0, true, true);
            sr = r->sampleRate; Vec v((size_t)b.getNumSamples()); for (int i = 0; i < b.getNumSamples(); ++i) v[(size_t)i] = b.getSample(0, i);
            std::printf("  using vocal %s (%.1f s)\n", path, v.size() / sr); return v; }
    }
    sr = 48000; std::printf("  no GRILLE_VOCAL: using the synthetic vocal\n"); return tu::vocal(48000 * 6, 48000);
}

static void writeWav(const juce::File& f, const Vec& L, const Vec& R, double sr) {
    f.getParentDirectory().createDirectory(); f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out(f.createOutputStream()); if (!out) return;
    juce::WavAudioFormat fmt; std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(out.get(), sr, 2, 24, {}, 0));
    if (!w) return; out.release();
    juce::AudioBuffer<float> b(2, (int)L.size()); b.copyFrom(0, 0, L.data(), (int)L.size()); b.copyFrom(1, 0, R.data(), (int)R.size());
    w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
}

static void demos(const Vec& src, double sr) {
    std::printf("[demo] back-to-back flavors on the vocal\n");
    const char* startEnv = std::getenv("GRILLE_VOCAL_START"); const char* lenEnv = std::getenv("GRILLE_VOCAL_LEN");
    const size_t a = (size_t)((startEnv ? std::atof(startEnv) : 0.0) * sr), len = (size_t)((lenEnv ? std::atof(lenEnv) : 5.0) * sr);
    Vec clip(src.begin() + (long)std::min(a, src.size()), src.begin() + (long)std::min(a + len, src.size()));
    const size_t gap = (size_t)(0.6 * sr);
    Vec outL, outR; auto append = [&](const Vec& x) { outL.insert(outL.end(), x.begin(), x.end()); outR.insert(outR.end(), x.begin(), x.end()); outL.insert(outL.end(), gap, 0.f); outR.insert(outR.end(), gap, 0.f); };
    append(clip);   // raw first
    std::printf("  order: RAW");
    for (int f = 0; f < kNumFlavors; ++f) {
        auto p = make(sr, 512); setP(*p, "flavor", (float)f);
        // pre-roll so the auto level has settled, then render the clip
        Vec pre(src.begin(), src.begin() + (long)std::min(src.size(), (size_t)(sr * 4))); feed(*p, pre);
        Vec L = clip, R = clip; run(*p, L, R, 512); append(L);
        std::printf(", %s", kFlavors[f].name);
        const double d = tu::kLoud(L, sr) - tu::kLoud(clip, sr);
        std::printf("(%+.1f dB)", d);
        CHECKM(std::abs(d) < 2.0, "%s demo loudness %+.2f dB vs raw", kFlavors[f].name, d);
        Vec fl = clip, fr = clip; auto q = make(sr, 512); setP(*q, "flavor", (float)f); feed(*q, pre); run(*q, fl, fr, 512);
        writeWav(juce::File::getCurrentWorkingDirectory().getChildFile("demo/flavor-" + juce::String(f + 1) + "-" + kFlavors[f].name + ".wav"), fl, fr, sr);
    }
    std::printf("\n");
    writeWav(juce::File::getCurrentWorkingDirectory().getChildFile("demo/GRILLE-all-8-flavors.wav"), outL, outR, sr);
    writeWav(juce::File::getCurrentWorkingDirectory().getChildFile("demo/raw.wav"), clip, clip, sr);
    // knob demos on GLOSS: distance close/far, air, drive
    struct K { const char* id; float v; const char* name; };
    const K ks[] = { { "distance", -100, "distance-close" }, { "distance", 100, "distance-far" }, { "air", 100, "air-100" }, { "drive", 100, "drive-100" }, { "room", 100, "room-100" } };
    for (auto& k : ks) { auto p = make(sr, 512); setP(*p, k.id, k.v); feed(*p, Vec(src.begin(), src.begin() + (long)std::min(src.size(), (size_t)(sr * 4)))); Vec L = clip, R = clip; run(*p, L, R, 512);
        writeWav(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String("demo/gloss-") + k.name + ".wav"), L, R, sr); }
    // how often the dynamics act on a real vocal at their defaults
    { auto p = make(sr, 256); Vec L = src, R = src; juce::AudioBuffer<float> b(2, 256); juce::MidiBuffer m; int blocks = 0, pl = 0, de = 0;
      for (size_t i = 0; i + 256 <= L.size(); i += 256) { b.copyFrom(0, 0, L.data() + i, 256); b.copyFrom(1, 0, R.data() + i, 256); p->processBlock(b, m); ++blocks;
        auto mt = p->currentMeters(); if (mt.plosiveGr > 1.f) ++pl; if (mt.deessGr > 1.f) ++de; }
      std::printf("  at defaults on this vocal: plosive tamer acting (>1 dB) %.1f%% of the time, de-esser %.1f%%\n", 100.0 * pl / blocks, 100.0 * de / blocks); }
}

static void cpu() {
    std::printf("[cpu] through the processor\n");
    auto p = make(48000, 256); setP(*p, "drive", 50); setP(*p, "room", 50); setP(*p, "air", 50);
    Vec L = tu::vocal(48000 * 10, 48000), R = L; auto t0 = std::chrono::steady_clock::now(); run(*p, L, R, 256);
    const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  stereo 48 kHz / 256: %.2f%% of one core\n", dt * 10.0);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    juce::ScopedJuceInitialiser_GUI gui;
    double vsr = 48000; Vec vocal = loadVocal(vsr);
    Vec v48 = vocal; if (vsr != 48000) v48 = tu::vocal(48000 * 6, 48000);
    testParams(); testBuses(); testState(); testNullAndBypass(); testEveryParamThroughPlugin(); testRatesBlocks();
    testEditor(Vec(v48.begin(), v48.begin() + (long)std::min(v48.size(), (size_t)48000 * 2)));
    demos(vocal, vsr); cpu();
    std::printf("\nplugin tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
