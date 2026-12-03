#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace grl;

static juce::NormalisableRange<float> lin(float a, float b, float step = 0.f) { return { a, b, step }; }

juce::AudioProcessorValueTreeState::ParameterLayout GrilleProcessor::layout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> v;
    juce::StringArray flavors; for (auto& f : kFlavors) flavors.add(juce::String(f.name) + " - " + f.genre);
    juce::StringArray cuts; for (auto* c : kLowCutNames) cuts.add(c);
    auto pct = [](const juce::String& id, const juce::String& name, float def) {
        return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, lin(0.f, 100.f), def,
            juce::AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float x, int) { return juce::String(juce::roundToInt(x)) + "%"; }));
    };
    v.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "flavor", 1 }, "Mic", flavors, 0));
    v.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "distance", 1 }, "Distance", lin(-100.f, 100.f), 0.f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float x, int) {
            const int r = juce::roundToInt(x); return r == 0 ? juce::String("As sung") : r < 0 ? "Closer " + juce::String(-r) + "%" : "Farther " + juce::String(r) + "%"; })
            .withValueFromStringFunction([](const juce::String& s) {
                auto t = s.trim().toLowerCase(); if (t.startsWith("as")) return 0.f;
                const float n = t.retainCharacters("0123456789.-").getFloatValue();
                return t.startsWith("closer") ? -std::abs(n) : t.startsWith("farther") ? std::abs(n) : n; })));
    v.push_back(pct("air", "Air", 0.f));
    v.push_back(pct("drive", "Preamp Drive", 0.f));
    v.push_back(pct("mix", "Mix", 100.f));
    v.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "output", 1 }, "Output", lin(-24.f, 12.f), 0.f,
        juce::AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float x, int) { return juce::String(x, 1) + " dB"; })));
    v.push_back(pct("plosive", "Plosive Tamer", 50.f));
    v.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "autoLevel", 1 }, "Auto Level", true));
    v.push_back(pct("room", "Room Tamer", 0.f));
    v.push_back(pct("deess", "De-esser", 25.f));
    v.push_back(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "lowCut", 1 }, "Low Cut", cuts, 2));
    v.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "ab", 1 }, "A/B Raw", false));
    return { v.begin(), v.end() };
}

GrilleProcessor::GrilleProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "GRILLE", layout()) {}

bool GrilleProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void GrilleProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sr = sampleRate;
    engine.prepare(sampleRate, juce::jmax(1, samplesPerBlock));
    setLatencySamples(engine.latencySamples());
    ringBefore.clear(); ringAfter.clear();
}

void GrilleProcessor::reset() { engine.reset(); }

Params GrilleProcessor::readParams() const {
    auto v = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    Params p;
    p.flavor = juce::jlimit(0, kNumFlavors - 1, (int)std::lround(v("flavor")));
    p.distance = v("distance"); p.air = v("air"); p.drive = v("drive"); p.mix = v("mix"); p.outputDb = v("output");
    p.plosive = v("plosive"); p.autoLevel = v("autoLevel") >= 0.5f; p.room = v("room"); p.deess = v("deess");
    p.lowCut = juce::jlimit(0, kNumLowCuts - 1, (int)std::lround(v("lowCut"))); p.ab = v("ab") >= 0.5f;
    return p;
}

void GrilleProcessor::setParam(const juce::String& id, float plain) {
    if (auto* par = apvts.getParameter(id)) {
        par->beginChangeGesture(); par->setValueNotifyingHost(par->convertTo0to1(plain)); par->endChangeGesture();
    }
}

void GrilleProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    const int nIn = getTotalNumInputChannels(), nOut = getTotalNumOutputChannels();
    for (int c = nIn; c < nOut; ++c) buffer.clear(c, 0, n);
    const int nCh = juce::jmin(2, nIn, nOut, buffer.getNumChannels());
    if (n <= 0 || nCh <= 0) return;
    const auto p = readParams();
    const bool an = analyzerOn.load(std::memory_order_relaxed);
    float* ch[2] = { buffer.getWritePointer(0), nCh > 1 ? buffer.getWritePointer(1) : nullptr };
    auto push = [&](SpectrumRing& ring) {
        for (int i = 0; i < n; i += 512) {
            const int m = juce::jmin(512, n - i);
            for (int k = 0; k < m; ++k) scr[(size_t)k] = nCh > 1 ? 0.5f * (ch[0][i + k] + ch[1][i + k]) : ch[0][i + k];
            ring.pushBlock(scr.data(), m);
        }
    };
    if (an) push(ringBefore);
    engine.process(ch, nCh, n, p);
    if (an) push(ringAfter);
    const auto& m = engine.meters;
    mPl = m.plosiveGr; mDe = m.deessGr; mRm = m.roomGr; mAuto = m.autoDb; mAb = m.abDb; mCeil = m.ceilingGr;
}

void GrilleProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    // Host bypass: the audio passes through untouched (zero latency, so nothing to delay).
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear(c, 0, buffer.getNumSamples());
}

Meters GrilleProcessor::currentMeters() const {
    Meters m; m.plosiveGr = mPl; m.deessGr = mDe; m.roomGr = mRm; m.autoDb = mAuto; m.abDb = mAb; m.ceilingGr = mCeil; return m;
}

void GrilleProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    state.setProperty("uiScale", uiScale.load(), nullptr);
    state.setProperty("uiAnalyzer", analyzerOn.load(), nullptr);
    state.setProperty("version", JucePlugin_VersionString, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void GrilleProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName(apvts.state.getType())) return;
    auto vt = juce::ValueTree::fromXml(*xml);
    uiScale = vt.hasProperty("uiScale") ? juce::jlimit(0.6f, 2.0f, (float)vt.getProperty("uiScale")) : 1.0f;
    analyzerOn = vt.hasProperty("uiAnalyzer") ? (bool)vt.getProperty("uiAnalyzer") : true;
    apvts.replaceState(vt);
    // A host may have pushed an in-between raw value into a bool/choice while the tree already holds the saved one:
    // push every saved value explicitly so the parameters always match the state.
    for (auto* par : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(par)) {
            auto child = vt.getChildWithProperty("id", rp->paramID);
            if (child.isValid() && child.hasProperty("value")) {
                const float want = rp->convertTo0to1((float)child.getProperty("value"));
                if (std::abs(rp->getValue() - want) > 1.0e-6f) rp->setValueNotifyingHost(want);
            }
        }
}

juce::AudioProcessorEditor* GrilleProcessor::createEditor() { return new GrilleEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrilleProcessor(); }
