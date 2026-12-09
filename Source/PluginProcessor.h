#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include "CombMutateDSP.h"

class CombMutateProcessor : public juce::AudioProcessor
{
public:
    CombMutateProcessor();
    ~CombMutateProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Comb Mutate"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Gemeinsame Hilfen fuer den Pitch-Regler (Verarbeitung und Anzeige im Editor)
    static float quantisePitch (float v, int quantMode, bool clocked);   // quantMode: 0 Free, 1 Semitone/Divisions, 2 Octave
    static float clockBeats (float pitch);                              // Taktperiode in Vierteln (Clock-Modus)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Index der geglaetteten Parameter
    enum Sm { smComb, smMut, smPitch, smFeed, smOrbit, smMatter, smEbb, smFlow, smRend, smBind,
              smEtch, smQ, smMelt, smSeep, smMix, smIn, smOut, smClip, numSm };

    static const char* idFor (int i);
    float targetFor (int i) const;
    static int leechDest (int smIndex);
    static int modDest (int smIndex);

    cm::Engine engine;
    cm::Leech leech;
    double sampleRate = 48000.0;

    // Freeze-Edit: der Kamm behaelt die Einstellungen von Pitch, Ebb, Flow, Rend, Bind, die Regler steuern die Schleife
    bool editLatched = false;
    std::array<float, 5> latched {};       // Pitch, Ebb, Flow, Rend, Bind beim Einrasten
    std::array<bool, 5> moved {};          // Regler seit dem Einrasten bewegt (weiche Uebernahme)
    float fzJog = 0.0f, fzSpeed = 0.0f, fzDetune = 0.0f, fzMosaic = 0.0f, fzRot = 0.0f;
    std::array<float, numSm> prevKnob {};
    std::array<float, 11> leechMod {};

    // Mod-Bus (Huellkurvenfolger auf dem Ausgang) und Clock-Modus
    cm::ModEnv modEnv;
    float modEnvValue = 0.0f;
    bool clockedNow = false;
    double bpmNow = 120.0;

    std::array<juce::SmoothedValue<float>, numSm> sm;
    std::array<std::atomic<float>*, numSm> raw {};
    std::atomic<float>* pRouteMut = nullptr;
    std::atomic<float>* pRouteRev = nullptr;
    std::atomic<float>* pRouteEtch = nullptr;
    std::atomic<float>* pQuant = nullptr;
    std::atomic<float>* pCombMorph = nullptr;
    std::atomic<float>* pMutMorph = nullptr;
    std::atomic<float>* pLeech = nullptr;
    std::atomic<float>* pFreeze = nullptr;
    std::atomic<float>* pFreezeEdit = nullptr;
    std::atomic<float>* pEtchMode = nullptr;
    std::atomic<float>* pAeolian = nullptr;
    std::atomic<float>* pModMode = nullptr;
    std::atomic<float>* pClock = nullptr;
    std::atomic<float>* pBpm = nullptr;
    std::atomic<float>* pHostSync = nullptr;
    std::array<std::atomic<float>*, 13> pModAmt {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombMutateProcessor)
};
