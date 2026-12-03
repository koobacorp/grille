#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"
#include "Analyzer.h"

class GrilleProcessor : public juce::AudioProcessor {
public:
    GrilleProcessor();
    ~GrilleProcessor() override = default;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();

    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GRILLE"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    grl::Params readParams() const;
    void setParam(const juce::String& id, float plainValue);   // with a host gesture

    grl::Meters currentMeters() const;
    double currentSampleRate() const { return sr.load(); }
    void copySpectrum(float* before, float* after, int n) const { ringBefore.copyLatest(before, n); ringAfter.copyLatest(after, n); }

    // UI settings saved with the project (not automatable)
    std::atomic<float> uiScale { 1.0f };
    std::atomic<bool> analyzerOn { true };

private:
    grl::Engine engine;
    grl::SpectrumRing ringBefore, ringAfter;
    std::array<float, 512> scr {};
    std::atomic<double> sr { 48000.0 };
    std::atomic<float> mPl { 0 }, mDe { 0 }, mRm { 0 }, mAuto { 0 }, mAb { 0 }, mCeil { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrilleProcessor)
};
