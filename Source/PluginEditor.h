#pragma once

#include "PluginProcessor.h"
#include <array>
#include <memory>
#include <vector>

// ---------------------------------------------------------------------------------------------
// Oberflaeche: links die Comb x Mutation Matrix (klicken und ziehen), rechts die Regler in Gruppen
// wie auf dem Serratus-Panel: COMB, MUTATION, ETCH, REVERB, LEECH, Pegel, Freeze, Mod-Bus.
// ---------------------------------------------------------------------------------------------

// Drehregler: Bogen vom Mittelpunkt bei bipolaren Reglern, vom Anfang bei den anderen
class CmLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (3.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX(), cy = bounds.getCentreY();
        const float arcR = radius - 2.0f;
        const bool bipolar = (bool) s.getProperties()["bipolar"];
        const float alpha = s.isEnabled() ? 1.0f : 0.4f;

        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff2a3038).withAlpha (alpha));
        g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float angle = startAngle + pos * (endAngle - startAngle);
        const float a0 = bipolar ? 0.5f * (startAngle + endAngle) : startAngle;
        juce::Path value;
        value.addCentredArc (cx, cy, arcR, arcR, 0.0f, juce::jmin (a0, angle), juce::jmax (a0, angle), true);
        g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId).withAlpha (alpha));
        g.strokePath (value, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (bipolar)   // Raste in der Mitte
        {
            const float am = 0.5f * (startAngle + endAngle);
            g.setColour (juce::Colour (0xff6a7480).withAlpha (alpha));
            g.drawLine (cx + std::sin (am) * (arcR - 6.0f), cy - std::cos (am) * (arcR - 6.0f),
                        cx + std::sin (am) * (arcR + 3.0f), cy - std::cos (am) * (arcR + 3.0f), 1.5f);
        }

        const float bodyR = arcR - 7.0f;
        g.setColour (juce::Colour (0xff2b313a).withAlpha (alpha));
        g.fillEllipse (cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f);
        g.setColour (juce::Colour (0xff414955).withAlpha (alpha));
        g.drawEllipse (cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.5f, -bodyR + 2.0f, 3.0f, bodyR * 0.5f, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (alpha));
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (cx, cy));
    }
};

// Regler und Schalter, die einen Rechtsklick nicht als Bedienung auswerten (Rechtsklick oeffnet das MIDI-Learn-Menue)
struct LearnSlider : juce::Slider
{
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
};

struct LearnButton : juce::TextButton
{
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::TextButton::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::TextButton::mouseDrag (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::TextButton::mouseUp (e); }
};

// Umschalter mit mehreren Feldern (z. B. PRE | MID | POST), haengt direkt an einem Parameter
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (juce::RangedAudioParameter& p, juce::StringArray names, juce::Colour c)
        : labels (std::move (names)), colour (c),
          attachment (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        attachment.sendInitialUpdate();
    }

    void setLabels (juce::StringArray newLabels) { labels = std::move (newLabels); repaint(); }

    void paint (juce::Graphics& g) override
    {
        const int n = labels.size();
        if (n == 0) return;

        const auto b = getLocalBounds().toFloat().reduced (0.5f);
        const float w = b.getWidth() / (float) n;
        g.setColour (juce::Colour (0xff1a1e24));
        g.fillRoundedRectangle (b, 5.0f);

        for (int i = 0; i < n; ++i)
        {
            const auto r = juce::Rectangle<float> (b.getX() + w * (float) i, b.getY(), w, b.getHeight()).reduced (2.0f);
            const bool on = (i == index);
            if (on)
            {
                g.setColour (colour);
                g.fillRoundedRectangle (r, 4.0f);
            }
            g.setColour (on ? juce::Colour (0xff101317) : juce::Colours::lightgrey);
            g.setFont (juce::FontOptions (11.5f, on ? juce::Font::bold : juce::Font::plain));
            g.drawText (labels[i], r, juce::Justification::centred);
        }

        g.setColour (juce::Colour (0xff3a424d));
        g.drawRoundedRectangle (b, 5.0f, 1.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;      // Rechtsklick = MIDI-Learn-Menue
        const int n = labels.size();
        if (n == 0) return;
        const int i = juce::jlimit (0, n - 1, e.x * n / juce::jmax (1, getWidth()));
        attachment.setValueAsCompleteGesture ((float) i);
    }

private:
    juce::StringArray labels;
    juce::Colour colour;
    int index = 0;
    juce::ParameterAttachment attachment;
};

class CombMutateEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit CombMutateEditor (CombMutateProcessor&);
    ~CombMutateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setFromMouse (juce::Point<int> p);
    void setParam (const char* id, float value);
    void updateLabels();
    void showLearnMenu (const juce::MouseEvent& e);       // Rechtsklick: MIDI-Learn
    juce::String pitchText (float v) const;               // Anzeige des Pitch-Reglers je nach Modus
    double pitchFromText (const juce::String& t) const;   // Eingabe per Tastatur

    using Apvts = juce::AudioProcessorValueTreeState;

    struct Knob
    {
        LearnSlider slider;
        juce::Label label, hint;
        std::unique_ptr<Apvts::SliderAttachment> attachment;
    };

    struct Toggle
    {
        LearnButton button;
        std::unique_ptr<Apvts::ButtonAttachment> attachment;
    };

    struct SectionFrame
    {
        juce::Rectangle<int> r;
        juce::String title;
        int sec;
    };

    CmLookAndFeel laf;
    juce::TooltipWindow tooltipWindow { this, 600 };
    CombMutateProcessor& proc;
    juce::Rectangle<int> matrixBounds;
    juce::Rectangle<int> combTitleArea, distTitleArea;   // grosse Beschriftung COMB / DIST zwischen Ebb und Flow bzw. Rend und Bind
    bool dragging = false;

    std::array<Knob, 25> knobs;        // Pitch ... Bank Clip, danach die fuenf Naturdaten-Regler (Reihenfolge siehe PluginEditor.cpp)
    std::array<Knob, 14> modKnobs;     // Mod-Bus: Abschwaecher mit Vorzeichen je Ziel
    std::array<Toggle, 6> toggles;     // Comb Morph, Mutation Morph, Freeze, Freeze Edit, Aeolian, Host Sync
    std::vector<SectionFrame> frames;

    // Naturdaten: Quelle, Ziel, eigene Aufnahme laden
    juce::ComboBox natSrcBox, natDestBox;
    std::unique_ptr<Apvts::ComboBoxAttachment> natSrcAtt, natDestAtt;
    juce::TextButton natLoadButton { "Load..." };
    juce::Label natFileLabel, natInfoLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Point<int> natCaptionSrc, natCaptionDst;
    std::unique_ptr<Segmented> natPitchModeSeg;
    int lastNatSrc = -1;
    int lastEventCount = 0;
    float eventGlow = 0.0f, modShown = 0.0f;
    bool lastNatReady = false;
    juce::String lastNatFile;

    LearnSlider bpmSlider;
    LearnSlider combFadeSlider, mutFadeSlider;      // Ueberblendtiefe der Matrix
    std::unique_ptr<Apvts::SliderAttachment> combFadeAtt, mutFadeAtt;
    juce::Label bpmLabel;
    std::unique_ptr<Apvts::SliderAttachment> bpmAttachment;

    std::unique_ptr<Segmented> pitchModeSeg, quantSeg, routeMutSeg, routeRevSeg, routeEtchSeg, etchModeSeg, modModeSeg;

    // LED-Anzeigen (wie am Original) und MIDI-Learn
    struct LedSpot { juce::Point<float> pos; int kind; const char* caption; };
    std::vector<LedSpot> leds;                              // 0 In, 1 Out, 2 Mod-Huellkurve, 3 Leech, 4 Freeze, 5 Takt
    float ledLevel[6] = { 0, 0, 0, 0, 0, 0 };
    float combShown = 0.0f, mutShown = 0.0f;
    int lastClockTicks = 0;
    std::vector<std::pair<juce::Component*, juce::String>> learnTargets;
    struct Watcher : juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onDown;
        void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (e); }
    } watcher;

    int lastMidiShown = 0;
    bool lastEdit = false, lastClock = false, lastHost = false;
    int lastQuant = -1, lastCombIdx = -1, lastMutIdx = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombMutateEditor)
};
