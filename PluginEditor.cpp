#include "PluginEditor.h"

namespace
{
    struct Def { const char* id; const char* name; };

    const Def knobDefs[18] = {
        { "pitch", "Pitch" },  { "feed", "Feed" },   { "orbit", "Orbit" }, { "matter", "Matter" }, { "ebb", "Ebb" },   { "flow", "Flow" },
        { "rend", "Rend" },    { "bind", "Bind" },   { "etch", "Etch" },   { "q", "Q" },           { "melt", "Melt" }, { "seep", "Seep" },
        { "leech", "Leech" },  { "bankclip", "Bank Clip" }, { "bpm", "Clock BPM" },
        { "inlvl", "In Lvl" }, { "mix", "Mix" },    { "output", "Out Lvl" }
    };

    const Def comboDefs[6] = {
        { "routemut", "Mutation Route" }, { "routerev", "Reverb Route" },
        { "routeetch", "Etch Route" },    { "quant", "Pitch Quantize" },
        { "etchmode", "Etch Mode" },      { "modmode", "Mod Mode" }
    };

    const Def toggleDefs[7] = { { "combmorph", "Comb Morph" }, { "mutmorph", "Mutation Morph" },
                                { "freeze", "Freeze" },     { "freezeedit", "Freeze Edit" },
                                { "aeolian", "Aeolian" },   { "clockmode", "Clock Mode" },
                                { "hostsync", "Host Sync" } };

    const Def modDefs[13] = {
        { "m_feed", "Feed" },   { "m_matter", "Matter" }, { "m_ebb", "Ebb" },   { "m_flow", "Flow" },  { "m_rend", "Rend" },
        { "m_bind", "Bind" },   { "m_melt", "Melt" },     { "m_seep", "Seep" }, { "m_etch", "Etch" },  { "m_q", "Q" },
        { "m_leech", "Leech" }, { "m_orbit", "Orbit" },   { "m_pitch", "Pitch" }
    };

    const char* roman[9] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX" };

    const juce::Colour bgTop    (0xff15181d);
    const juce::Colour bgBottom (0xff0b0d10);
    const juce::Colour accent   (0xffe8a33d);
    const juce::Colour cellOff  (0xff1f242b);
}

CombMutateEditor::CombMutateEditor (CombMutateProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 18);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, cellOff);
        k.slider.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);

        k.label.setText (knobDefs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        k.label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<Apvts::SliderAttachment> (proc.apvts, knobDefs[i].id, k.slider);
    }

    for (size_t i = 0; i < combos.size(); ++i)
    {
        auto& c = combos[i];

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (comboDefs[i].id)))
            c.box.addItemList (choice->choices, 1);
        addAndMakeVisible (c.box);

        c.label.setText (comboDefs[i].name, juce::dontSendNotification);
        c.label.setJustificationType (juce::Justification::centredLeft);
        c.label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible (c.label);

        c.attachment = std::make_unique<Apvts::ComboBoxAttachment> (proc.apvts, comboDefs[i].id, c.box);
    }

    for (size_t i = 0; i < toggles.size(); ++i)
    {
        auto& t = toggles[i];
        t.button.setButtonText (toggleDefs[i].name);
        t.button.setColour (juce::ToggleButton::textColourId, juce::Colours::lightgrey);
        t.button.setColour (juce::ToggleButton::tickColourId, accent);
        addAndMakeVisible (t.button);
        t.attachment = std::make_unique<Apvts::ButtonAttachment> (proc.apvts, toggleDefs[i].id, t.button);
    }

    for (size_t i = 0; i < modKnobs.size(); ++i)
    {
        auto& k = modKnobs[i];

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 44, 14);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, cellOff);
        k.slider.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (k.slider);

        k.label.setText (modDefs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (juce::FontOptions (11.0f));
        k.label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        k.label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<Apvts::SliderAttachment> (proc.apvts, modDefs[i].id, k.slider);
    }

    modTitle.setText ("MOD BUS  (Huellkurve des Ausgangs, Abschwaecher mit Vorzeichen je Ziel)", juce::dontSendNotification);
    modTitle.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible (modTitle);

    setSize (1000, 670);
    startTimerHz (30);
}

CombMutateEditor::~CombMutateEditor() = default;

void CombMutateEditor::resized()
{
    matrixBounds = { 24, 80, 351, 351 };

    // Regler: 6 Spalten x 3 Zeilen
    const juce::Rectangle<int> knobArea (395, 64, 588, 330);
    const int cw = knobArea.getWidth() / 6, ch = knobArea.getHeight() / 3;

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        juce::Rectangle<int> r (knobArea.getX() + (int) (i % 6) * cw,
                                knobArea.getY() + (int) (i / 6) * ch, cw, ch);
        knobs[i].label.setBounds (r.removeFromTop (20));
        knobs[i].slider.setBounds (r.reduced (4));
    }

    // Routing und Modi
    const int by = 410, cellW = 140;
    for (size_t i = 0; i < 4; ++i)
    {
        juce::Rectangle<int> r (395 + (int) i * cellW, by, cellW - 12, 60);
        combos[i].label.setBounds (r.removeFromTop (22));
        combos[i].box.setBounds (r.removeFromTop (28));
    }
    {
        juce::Rectangle<int> r (395 + 380, by + 66, 190, 56);      // Etch Mode neben den Schaltern
        combos[4].label.setBounds (r.removeFromTop (22));
        combos[4].box.setBounds (r.removeFromTop (28));
    }

    toggles[0].button.setBounds (395, by + 66, 160, 24);
    toggles[1].button.setBounds (395 + 170, by + 66, 180, 24);
    toggles[2].button.setBounds (395, by + 94, 160, 24);
    toggles[3].button.setBounds (395 + 170, by + 94, 180, 24);
    toggles[4].button.setBounds (395, by + 122, 160, 24);
    toggles[5].button.setBounds (395 + 170, by + 122, 180, 24);
    toggles[6].button.setBounds (395 + 350, by + 122, 190, 24);

    // Mod-Bus unten: Modus links, 13 Abschwaecher rechts
    {
        juce::Rectangle<int> r (24, by + 178, 200, 56);
        combos[5].label.setBounds (r.removeFromTop (22));
        combos[5].box.setBounds (r.removeFromTop (28));
        modTitle.setBounds (395, by + 150, 590, 20);
        for (size_t i = 0; i < modKnobs.size(); ++i)
        {
            juce::Rectangle<int> m (395 + (int) i * 45, by + 172, 45, 80);
            modKnobs[i].label.setBounds (m.removeFromTop (14));
            modKnobs[i].slider.setBounds (m);
        }
    }
}

void CombMutateEditor::timerCallback()
{
    updateLabels();
    repaint (juce::Rectangle<int> (matrixBounds).expanded (0, 40));
}

// Bei eingefrorener Schleife mit sichtbarer Edit-Seite steuern fuenf Regler die Schleife
void CombMutateEditor::updateLabels()
{
    const bool edit = proc.apvts.getRawParameterValue ("freeze")->load() >= 0.5f
                   && proc.apvts.getRawParameterValue ("freezeedit")->load() >= 0.5f;
    const bool clock = proc.apvts.getRawParameterValue ("clockmode")->load() >= 0.5f;
    if (edit == lastEdit && clock == lastClock)
        return;

    lastEdit = edit;
    lastClock = clock;
    knobs[0].label.setText (edit ? "Jog" : (clock ? "Clock Ratio" : "Pitch"), juce::dontSendNotification);
    knobs[4].label.setText (edit ? "Varispeed" : "Ebb", juce::dontSendNotification);
    knobs[5].label.setText (edit ? "Detune" : "Flow", juce::dontSendNotification);
    knobs[6].label.setText (edit ? "Wander / Mosaic" : "Rend", juce::dontSendNotification);
    knobs[7].label.setText (edit ? "Rot / Sustain" : "Bind", juce::dontSendNotification);
}

void CombMutateEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("COMB MUTATE", 24, 16, 300, 30, juce::Justification::centredLeft);

    const float comb = proc.apvts.getRawParameterValue ("comb")->load();
    const float mut  = proc.apvts.getRawParameterValue ("mutation")->load();

    const float cell = (float) matrixBounds.getWidth() / 9.0f;
    const float bx = (float) matrixBounds.getX(), by = (float) matrixBounds.getY();

    // Spaltenbeschriftung (Kaemme I bis IX)
    g.setColour (juce::Colours::grey);
    g.setFont (juce::FontOptions (12.0f));
    for (int cx = 0; cx < 9; ++cx)
        g.drawText (roman[cx], (int) (bx + (float) cx * cell), matrixBounds.getY() - 18, (int) cell, 16,
                    juce::Justification::centred);

    // Matrix: X = Kammfilter, Y = Mutation
    for (int my = 0; my < 9; ++my)
        for (int cx = 0; cx < 9; ++cx)
        {
            const float dist = std::hypot ((float) cx - comb, (float) my - mut);
            const float glow = juce::jmax (0.0f, 1.0f - dist / 1.8f);
            g.setColour (cellOff.interpolatedWith (accent, glow * glow));
            g.fillRoundedRectangle (bx + (float) cx * cell + 2.0f, by + (float) my * cell + 2.0f,
                                    cell - 4.0f, cell - 4.0f, 5.0f);
        }

    const float px = bx + (comb + 0.5f) * cell, py = by + (mut + 0.5f) * cell;
    g.setColour (juce::Colours::white);
    g.fillEllipse (px - 6.0f, py - 6.0f, 12.0f, 12.0f);
    g.setColour (accent.withAlpha (0.8f));
    g.drawEllipse (px - 11.0f, py - 11.0f, 22.0f, 22.0f, 2.0f);

    const int ci = juce::jlimit (0, 8, (int) std::lround (comb));
    const int mi = juce::jlimit (0, 8, (int) std::lround (mut));
    g.setColour (juce::Colours::lightgrey);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (juce::String ("Comb: ") + cm::combName (ci), matrixBounds.getX(), matrixBounds.getBottom() + 8,
                matrixBounds.getWidth(), 20, juce::Justification::centred);
    g.drawText (juce::String ("Mutation: ") + cm::mutationName (mi), matrixBounds.getX(), matrixBounds.getBottom() + 28,
                matrixBounds.getWidth(), 20, juce::Justification::centred);
}

void CombMutateEditor::setParam (const char* id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void CombMutateEditor::setFromMouse (juce::Point<int> pt)
{
    const float cell = (float) matrixBounds.getWidth() / 9.0f;
    const float cx = ((float) (pt.x - matrixBounds.getX())) / cell - 0.5f;
    const float my = ((float) (pt.y - matrixBounds.getY())) / cell - 0.5f;
    setParam ("comb", juce::jlimit (0.0f, 8.0f, cx));
    setParam ("mutation", juce::jlimit (0.0f, 8.0f, my));
}

void CombMutateEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! matrixBounds.contains (e.getPosition()))
        return;

    dragging = true;
    if (auto* p = proc.apvts.getParameter ("comb"))     p->beginChangeGesture();
    if (auto* p = proc.apvts.getParameter ("mutation")) p->beginChangeGesture();
    setFromMouse (e.getPosition());
}

void CombMutateEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging)
        setFromMouse (e.getPosition());
}

void CombMutateEditor::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;

    dragging = false;
    if (auto* p = proc.apvts.getParameter ("comb"))     p->endChangeGesture();
    if (auto* p = proc.apvts.getParameter ("mutation")) p->endChangeGesture();
}
