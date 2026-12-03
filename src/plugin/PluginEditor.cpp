#include "PluginEditor.h"
using namespace grl;

static const juce::Colour kBg { 0xFF000000 }, kPanel { 0xFF121212 }, kLine { 0xFF3A3A3A }, kText { 0xFFFFFFFF }, kDim { 0xFFB8B8B8 };

GrilleLook::GrilleLook() {
    setColour(juce::ComboBox::backgroundColourId, kPanel); setColour(juce::ComboBox::textColourId, kText);
    setColour(juce::ComboBox::outlineColourId, kText); setColour(juce::ComboBox::arrowColourId, kText);
    setColour(juce::PopupMenu::backgroundColourId, kPanel); setColour(juce::PopupMenu::textColourId, kText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, kText); setColour(juce::PopupMenu::highlightedTextColourId, kBg);
    setColour(juce::Slider::textBoxTextColourId, kText); setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::textColourId, kText); setColour(juce::TextEditor::backgroundColourId, kPanel);
    setColour(juce::TextEditor::textColourId, kText); setColour(juce::TextEditor::highlightColourId, kDim);
}

juce::Label* GrilleLook::createSliderTextBox(juce::Slider& s) {
    auto* l = LookAndFeel_V4::createSliderTextBox(s);
    l->setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    l->setJustificationType(juce::Justification::centred);
    return l;
}

void GrilleLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) {
    auto r = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(6.0f);
    const float d = juce::jmin(r.getWidth(), r.getHeight()); r = r.withSizeKeepingCentre(d, d);
    const auto c = r.getCentre(); const float rad = d * 0.5f, th = juce::jmax(5.0f, d * 0.1f);
    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    juce::Path bg; bg.addCentredArc(c.x, c.y, rad - th * 0.5f, rad - th * 0.5f, 0, a0, a1, true);
    g.setColour(kLine); g.strokePath(bg, juce::PathStrokeType(th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float ang = a0 + pos * (a1 - a0);
    const float from = bipolar ? (a0 + a1) * 0.5f : a0;
    juce::Path v; v.addCentredArc(c.x, c.y, rad - th * 0.5f, rad - th * 0.5f, 0, juce::jmin(from, ang), juce::jmax(from, ang), true);
    g.setColour(s.isEnabled() ? accent : kDim); g.strokePath(v, juce::PathStrokeType(th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(kPanel); g.fillEllipse(r.reduced(th * 1.6f));
    g.setColour(kText);
    juce::Path ptr; ptr.addRoundedRectangle(-th * 0.32f, -(rad - th * 1.7f), th * 0.64f, (rad - th * 1.7f) * 0.62f, th * 0.3f);
    g.fillPath(ptr, juce::AffineTransform::rotation(ang).translated(c.x, c.y));
}

void GrilleLook::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(1.5f);
    const auto col = b.findColour(juce::TextButton::buttonOnColourId);
    if (b.getToggleState()) { g.setColour(col); g.fillRoundedRectangle(r, 8.0f); }
    else { g.setColour(over || down ? juce::Colour(0xFF222222) : kPanel); g.fillRoundedRectangle(r, 8.0f); }
    g.setColour(b.getToggleState() ? col : (over ? kText : col.withAlpha(0.85f)));
    g.drawRoundedRectangle(r, 8.0f, 2.5f);
}

void GrilleLook::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) {
    const bool on = b.getToggleState();
    auto r = b.getLocalBounds().reduced(8, 4);
    const auto lines = juce::StringArray::fromLines(b.getButtonText());
    g.setColour(on ? kBg : kText);
    if (lines.size() >= 2) {
        g.setFont(juce::Font(juce::FontOptions(21.0f, juce::Font::bold)));
        g.drawText(lines[0], r.removeFromTop(r.getHeight() / 2 + 3), juce::Justification::centredBottom);
        g.setColour(on ? kBg : kDim); g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText(lines[1], r, juce::Justification::centredTop);
    } else {
        g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        g.drawText(b.getButtonText(), r, juce::Justification::centred);
    }
}

void GrilleLook::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) {
    auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(1.5f);
    g.setColour(kPanel); g.fillRoundedRectangle(r, 8.0f); g.setColour(kText); g.drawRoundedRectangle(r, 8.0f, 2.0f);
    juce::Path a; const float cx = (float)w - 16.0f, cy = (float)h * 0.5f; a.addTriangle(cx - 6, cy - 3, cx + 6, cy - 3, cx, cy + 5);
    g.fillPath(a);
}

GrilleContent::GrilleContent(GrilleProcessor& p) : proc(p) {
    setLookAndFeel(&look);
    setSize(kW, kH);
    snapB.assign(SpectrumAnalyzer::kN, 0.f); snapA.assign(SpectrumAnalyzer::kN, 0.f);
    struct K { const char* id; const char* t; const char* l; const char* r; };
    const K ks[8] = { { "distance", "DISTANCE", "close", "far" }, { "air", "AIR", "", "" }, { "drive", "PREAMP DRIVE", "", "" }, { "plosive", "PLOSIVE TAMER", "", "" },
                      { "room", "ROOM TAMER", "", "" }, { "deess", "DE-ESSER", "", "" }, { "mix", "MIX", "dry", "wet" }, { "output", "OUTPUT", "", "" } };
    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[(size_t)i];
        k.title = ks[i].t; k.left = ks[i].l; k.right = ks[i].r;
        k.s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 110, 24);
        k.s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
        k.s.setName(ks[i].id);
        addAndMakeVisible(k.s);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, ks[i].id, k.s);
        k.s.setDoubleClickReturnValue(true, proc.apvts.getParameter(ks[i].id)->convertFrom0to1(proc.apvts.getParameter(ks[i].id)->getDefaultValue()));
    }
    for (int f = 0; f < kNumFlavors; ++f) {
        auto& b = flavorBtns[(size_t)f];
        b.setButtonText(juce::String(kFlavors[f].name) + "\n" + kFlavors[f].genre);
        b.setColour(juce::TextButton::buttonOnColourId, juce::Colour(kFlavors[f].colour));
        b.setClickingTogglesState(false);
        b.onClick = [this, f] { proc.setParam("flavor", (float)f); tick(); };
        addAndMakeVisible(b);
    }
    abBtn.setButtonText("A/B: HEAR RAW"); abBtn.setClickingTogglesState(true);
    abBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFFFFFFF));
    abAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "ab", abBtn);
    autoBtn.setButtonText("AUTO LEVEL"); autoBtn.setClickingTogglesState(true);
    autoBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF7CFF6B));
    autoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "autoLevel", autoBtn);
    specBtn.setButtonText("LIVE SPECTRUM"); specBtn.setClickingTogglesState(true); specBtn.setToggleState(proc.analyzerOn.load(), juce::dontSendNotification);
    specBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF4FD8FF));
    specBtn.onClick = [this] { proc.analyzerOn = specBtn.getToggleState(); repaint(); };
    for (int i = 0; i < kNumLowCuts; ++i) lowCutBox.addItem(juce::String("LOW CUT ") + kLowCutNames[i], i + 1);
    lcAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "lowCut", lowCutBox);
    for (juce::Component* c : { (juce::Component*)&abBtn, (juce::Component*)&autoBtn, (juce::Component*)&specBtn, (juce::Component*)&lowCutBox }) addAndMakeVisible(c);
    tick();
}

GrilleContent::~GrilleContent() { setLookAndFeel(nullptr); }

void GrilleContent::resized() {
    abBtn.setBounds(500, 14, 170, 42); autoBtn.setBounds(680, 14, 130, 42); lowCutBox.setBounds(820, 14, 144, 42);
    specBtn.setBounds(810, 378, 150, 30);
    for (int f = 0; f < kNumFlavors; ++f) flavorBtns[(size_t)f].setBounds(20 + (f % 2) * 150, 70 + (f / 2) * 76, 142, 68);
    for (int i = 0; i < 8; ++i) knobs[(size_t)i].s.setBounds(20 + i * 120, 448, 110, 140);
}

void GrilleContent::updateCurve() {
    const auto p = proc.readParams(); const double sr = proc.currentSampleRate();
    const bool same = curveValid && sr == lastCurveSr && p.flavor == lastCurveParams.flavor && p.distance == lastCurveParams.distance && p.air == lastCurveParams.air
                      && p.lowCut == lastCurveParams.lowCut && p.autoLevel == lastCurveParams.autoLevel;
    if (same) return;
    const double ag = p.autoLevel ? Design::autoGainDb(p, sr) : 0.0;
    Params q = p; q.autoLevel = false;
    for (size_t i = 0; i < curve.size(); ++i) {
        const double hz = 20.0 * std::pow(1000.0, (double)i / (double)(curve.size() - 1));
        curve[i] = hz < 0.49 * sr ? (float)(Design::netDb(q, sr, hz, false) + ag) : curve[i > 0 ? i - 1 : 0];
    }
    lastCurveParams = p; lastCurveSr = sr; curveValid = true;
}

void GrilleContent::tick() {
    const auto p = proc.readParams();
    if (p.flavor != shownFlavor) {
        shownFlavor = p.flavor;
        for (int f = 0; f < kNumFlavors; ++f) flavorBtns[(size_t)f].setToggleState(f == p.flavor, juce::dontSendNotification);
        look.accent = juce::Colour(kFlavors[p.flavor].colour);
        for (auto& k : knobs) k.s.repaint();
    }
    abBtn.setButtonText(p.ab ? "A/B: RAW (SM58)" : "A/B: HEAR RAW");
    updateCurve();
    if (proc.analyzerOn.load()) {
        proc.copySpectrum(snapB.data(), snapA.data(), SpectrumAnalyzer::kN);
        analyzer.update(snapB.data(), snapA.data(), (float)proc.currentSampleRate(), true);
    }
    meters = proc.currentMeters();
    repaint();
}

void GrilleContent::drawDisplay(juce::Graphics& g, juce::Rectangle<float> r) {
    g.setColour(kPanel); g.fillRoundedRectangle(r, 10.0f); g.setColour(kLine); g.drawRoundedRectangle(r, 10.0f, 1.5f);
    auto plot = r.reduced(44, 26).withTrimmedBottom(6);
    const float top = 15.0f, bot = -15.0f;
    auto xOf = [&](double hz) { return plot.getX() + (float)(std::log(hz / 20.0) / std::log(1000.0)) * plot.getWidth(); };
    auto yOf = [&](float dbv) { return plot.getY() + (top - juce::jlimit(bot, top, dbv)) / (top - bot) * plot.getHeight(); };
    g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
        const float x = xOf(hz); g.setColour(kLine); g.drawVerticalLine((int)x, plot.getY(), plot.getBottom());
        g.setColour(kDim); g.drawText(hz >= 1000 ? juce::String((int)(hz / 1000)) + "k" : juce::String((int)hz), (int)x - 20, (int)plot.getBottom() + 4, 40, 16, juce::Justification::centred);
    }
    for (float dbv : { -12.f, -6.f, 0.f, 6.f, 12.f }) {
        const float y = yOf(dbv); g.setColour(dbv == 0.f ? kDim : kLine); g.drawHorizontalLine((int)y, plot.getX(), plot.getRight());
        g.setColour(kDim); g.drawText((dbv > 0 ? "+" : "") + juce::String((int)dbv), (int)r.getX() + 4, (int)y - 8, 34, 16, juce::Justification::centredRight);
    }
    const auto acc = juce::Colour(kFlavors[juce::jlimit(0, kNumFlavors - 1, shownFlavor)].colour);
    // live spectra (relative, level-matched), drawn faint behind the tone curve
    if (proc.analyzerOn.load() && analyzer.valid) {
        auto spec = [&](const std::array<float, SpectrumAnalyzer::kPts>& d, juce::Colour c, float w) {
            juce::Path pth; bool st = false;
            for (int i = 0; i < SpectrumAnalyzer::kPts; ++i) {
                const float x = xOf(SpectrumAnalyzer::pointHz(i)); if (x < plot.getX() || x > plot.getRight()) continue;
                const float y = plot.getY() + (analyzer.refTop - d[(size_t)i]) / 60.0f * plot.getHeight();
                const float yy = juce::jlimit(plot.getY(), plot.getBottom(), y);
                if (!st) { pth.startNewSubPath(x, yy); st = true; } else pth.lineTo(x, yy);
            }
            g.setColour(c); g.strokePath(pth, juce::PathStrokeType(w));
        };
        spec(analyzer.dbBefore, juce::Colour(0xFF6E6E6E), 1.5f);
        spec(analyzer.dbAfter, acc.withAlpha(0.9f), 1.5f);
    }
    // the tone curve: what GRILLE does to an SM58 (de-colour + mic + distance + air + low cut + auto level)
    juce::Path cp;
    for (size_t i = 0; i < curve.size(); ++i) {
        const double hz = 20.0 * std::pow(1000.0, (double)i / (double)(curve.size() - 1));
        const float x = xOf(hz), y = yOf(curve[i]);
        if (i == 0) cp.startNewSubPath(x, y); else cp.lineTo(x, y);
    }
    juce::Path fill = cp; fill.lineTo(plot.getRight(), yOf(0)); fill.lineTo(plot.getX(), yOf(0)); fill.closeSubPath();
    g.setColour(acc.withAlpha(0.18f)); g.fillPath(fill);
    g.setColour(acc); g.strokePath(cp, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // legend
    g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    g.setColour(acc); g.drawText("TONE CHANGE (dB)", (int)plot.getX() + 6, (int)r.getY() + 5, 170, 18, juce::Justification::centredLeft);
    if (proc.analyzerOn.load()) {
        g.setColour(juce::Colour(0xFF8E8E8E)); g.drawText("BEFORE", (int)plot.getX() + 180, (int)r.getY() + 5, 70, 18, juce::Justification::centredLeft);
        g.setColour(acc.withAlpha(0.8f)); g.drawText("AFTER", (int)plot.getX() + 250, (int)r.getY() + 5, 70, 18, juce::Justification::centredLeft);
    }
}

void GrilleContent::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    const auto acc = juce::Colour(kFlavors[juce::jlimit(0, kNumFlavors - 1, shownFlavor)].colour);
    g.setColour(kText); g.setFont(juce::Font(juce::FontOptions(38.0f, juce::Font::bold)));
    g.drawText("GRILLE", 20, 10, 200, 46, juce::Justification::centredLeft);
    g.setColour(kDim); g.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
    g.drawText("MIC EMULATION  /  SOURCE: SM58", 172, 22, 300, 24, juce::Justification::centredLeft);
    drawDisplay(g, displayArea().toFloat());
    // flavor blurb
    const auto& fi = kFlavors[juce::jlimit(0, kNumFlavors - 1, shownFlavor)];
    g.setColour(acc); g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
    g.drawText(juce::String(fi.name) + "  -  " + fi.genre, 330, 378, 300, 28, juce::Justification::centredLeft);
    g.setColour(kText); g.setFont(juce::Font(juce::FontOptions(16.0f)));
    g.drawText(juce::String(fi.blurb) + "   |   style: " + fi.inspiredBy, 330, 404, 630, 22, juce::Justification::centredLeft);
    // status line
    g.setColour(kDim); g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    juce::String st = "AUTO LEVEL " + juce::String(meters.autoDb >= 0 ? "+" : "") + juce::String(meters.autoDb, 1) + " dB";
    if (meters.ceilingGr > 0.05f) st << "   |   CEILING -" << juce::String(meters.ceilingGr, 1) << " dB";
    g.drawText(st, 20, 378, 300, 22, juce::Justification::centredLeft);
    // knob titles, end labels and gain-reduction readouts
    g.setColour(kLine); g.drawHorizontalLine(436, 20, (float)kW - 20);
    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[(size_t)i]; auto b = k.s.getBounds();
        g.setColour(kText); g.setFont(juce::Font(juce::FontOptions(14.5f, juce::Font::bold)));
        g.drawText(k.title, b.getX() - 6, 588, b.getWidth() + 12, 20, juce::Justification::centred);
        g.setColour(kDim); g.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        if (k.left.isNotEmpty()) { g.drawText(k.left, b.getX() - 4, b.getY() + 92, 40, 14, juce::Justification::centredLeft); g.drawText(k.right, b.getRight() - 36, b.getY() + 92, 40, 14, juce::Justification::centredRight); }
        float gr = -1; if (i == 3) gr = meters.plosiveGr; if (i == 4) gr = meters.roomGr; if (i == 5) gr = meters.deessGr;
        if (gr >= 0) {
            auto lamp = juce::Rectangle<float>((float)b.getCentreX() - 30, (float)b.getY() - 8, 60, 6);
            g.setColour(kLine); g.fillRoundedRectangle(lamp, 3);
            g.setColour(acc); g.fillRoundedRectangle(lamp.withWidth(juce::jlimit(0.f, 60.f, gr / 12.f * 60.f)), 3);
        }
    }
}

GrilleEditor::GrilleEditor(GrilleProcessor& p) : AudioProcessorEditor(p), proc(p), body(p) {
    const float s0 = juce::jlimit(0.6f, 2.0f, proc.uiScale.load());   // read before any resize callback can change it
    addAndMakeVisible(body);
    setResizable(true, true);
    setResizeLimits(GrilleContent::kW * 6 / 10, GrilleContent::kH * 6 / 10, GrilleContent::kW * 2, GrilleContent::kH * 2);
    getConstrainer()->setFixedAspectRatio((double)GrilleContent::kW / GrilleContent::kH);
    setSize(juce::roundToInt(GrilleContent::kW * s0), juce::roundToInt(GrilleContent::kH * s0));
    ready = true; proc.uiScale = s0;
    startTimerHz(30);
}

void GrilleEditor::resized() {
    const float s = (float)getWidth() / (float)GrilleContent::kW;
    body.setTransform(juce::AffineTransform::scale(s));
    body.setBounds(0, 0, GrilleContent::kW, GrilleContent::kH);
    if (ready) proc.uiScale = s;
}
