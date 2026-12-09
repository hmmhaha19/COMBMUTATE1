#pragma once

#include "PluginProcessor.h"
#include <array>
#include <memory>

// Oberflaeche: links die Comb x Mutation Matrix (klicken und ziehen),
// rechts die Regler, darunter Routing und Modi.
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

    using Apvts = juce::AudioProcessorValueTreeState;

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<Apvts::SliderAttachment> attachment;
    };

    struct Combo
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<Apvts::ComboBoxAttachment> attachment;
    };

    struct Toggle
    {
        juce::ToggleButton button;
        std::unique_ptr<Apvts::ButtonAttachment> attachment;
    };

    CombMutateProcessor& proc;
    juce::Rectangle<int> matrixBounds;
    bool dragging = false;

    std::array<Knob, 18> knobs;
    std::array<Knob, 13> modKnobs;     // Mod-Bus: Abschwaecher mit Vorzeichen je Ziel
    juce::Label modTitle;
    std::array<Combo, 6> combos;
    std::array<Toggle, 7> toggles;
    bool lastEdit = false, lastClock = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombMutateEditor)
};
