#pragma once
#include "PluginProcessor.h"

class GrilleLook : public juce::LookAndFeel_V4 {
public:
    GrilleLook();
    juce::Colour accent { 0xFFFFD400 };
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(juce::FontOptions(16.0f, juce::Font::bold)); }
    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(17.0f)); }
    juce::Label* createSliderTextBox(juce::Slider&) override;
};

// Everything is laid out at kW x kH and scaled with a transform, so the whole UI resizes cleanly.
class GrilleContent : public juce::Component {
public:
    static constexpr int kW = 980, kH = 620;
    explicit GrilleContent(GrilleProcessor&);
    ~GrilleContent() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void tick();                    // ~30 Hz from the editor timer
    juce::Rectangle<int> displayArea() const { return { 330, 70, 630, 300 }; }

    struct Knob { juce::Slider s; juce::String title, left, right; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att; };
    std::array<Knob, 8> knobs;
    std::array<juce::TextButton, grl::kNumFlavors> flavorBtns;
    juce::TextButton abBtn, autoBtn, specBtn;
    juce::ComboBox lowCutBox;

private:
    void drawDisplay(juce::Graphics&, juce::Rectangle<float>);
    void updateCurve();
    GrilleProcessor& proc;
    GrilleLook look;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> abAtt, autoAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lcAtt;
    grl::SpectrumAnalyzer analyzer;
    std::vector<float> snapB, snapA;
    std::array<float, 160> curve {};
    grl::Params lastCurveParams; double lastCurveSr = 0; bool curveValid = false;
    grl::Meters meters;
    int shownFlavor = -1;
};

class GrilleEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GrilleEditor(GrilleProcessor&);
    ~GrilleEditor() override { stopTimer(); }
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black); }
    GrilleContent& content() { return body; }
    void pump() { body.tick(); }   // tests
private:
    void timerCallback() override { body.tick(); }
    GrilleProcessor& proc;
    GrilleContent body;
    bool ready = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrilleEditor)
};
