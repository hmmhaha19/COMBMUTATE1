#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
#include "CombMutateDSP.h"
#include "NatureData.h"

class CombMutateProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    CombMutateProcessor();
    ~CombMutateProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Comb Mutate"; }
    bool acceptsMidi() const override { return true; }      // MIDI-Controller (CC) steuern Parameter, auch ueber MIDI-Learn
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

    // Naturdaten: eigene Aufnahme laden (Audio oder CSV/TXT mit Zahlenwerten). Nur vom Message-Thread aufrufen.
    // Rueckgabe: leer bei Erfolg, sonst eine kurze Fehlermeldung.
    juce::String loadNatureFile (const juce::File& file);
    juce::String getNatureFileName() const { return natFileName; }
    // Anzeige (LEDs): Werte aus dem Audio-Thread, nur lesen
    float getLedIn() const { return ledIn.load(); }
    float getLedOut() const { return ledOut.load(); }
    float getLedMod() const { return ledMod.load(); }
    float getLedLeech() const { return ledLeech.load(); }
    float getCombPosShown() const { return ledCombPos.load(); }
    float getMutPosShown() const { return ledMutPos.load(); }
    int getClockTicks() const { return ledClockTicks.load(); }

    // MIDI-Learn: ein Controller (CC) pro Parameter, unabhaengig vom Host. Nur vom Message-Thread aufrufen.
    void startMidiLearn (const juce::String& paramId);
    void cancelMidiLearn() { learnIndex.store (-1); }
    int getLearnIndex() const { return learnIndex.load(); }
    juce::String getLearnParamId() const;
    int getMidiCcFor (const juce::String& paramId) const;          // -1, wenn nicht belegt
    void clearMidiMapping (const juce::String& paramId);
    void clearAllMidiMappings();

    // MIDI-Monitor: zeigt im Editor, ob und welche MIDI-Nachrichten im Plugin ankommen (Diagnose fuer FL Studio)
    int getMidiEventCount() const { return midiEventCount.load(); }
    int getLastMidiPacked() const { return lastMidiPacked.load(); }    // Typ<<24 | Kanal<<16 | Nummer<<8 | Wert

    float getNatureModValue() const { return natModShown.load(); }         // wirksamer Modulationswert (-1..1) fuer die Anzeige
    int getNatureEventCount() const { return natEventCount.load(); }       // zaehlt erkannte Ereignisse (fuer die Anzeige)
    bool isNatureSourceReady (int index) const { return index >= 0 && index < nd::numSources && natReady[(size_t) index].load(); }

private:
    void timerCallback() override;                                 // setzt per MIDI empfangene Werte im Message-Thread (Host-Benachrichtigung)
    std::unique_ptr<std::atomic<float>[]> pendingCc;               // je Parameter: neuer normalisierter Wert oder -1
    std::atomic<int> midiEventCount { 0 }, lastMidiPacked { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Index der geglaetteten Parameter
    enum Sm { smComb, smMut, smPitch, smFeed, smOrbit, smMatter, smEbb, smFlow, smRend, smBind,
              smEtch, smQ, smMelt, smSeep, smMix, smIn, smOut, smClip, numSm };

    // Ziele der Naturdaten (Reihenfolge wie im Auswahlfeld)
    enum NatDest { ndOff, ndExcite, ndTune, ndTrigger,
                   ndComb, ndMut, ndPitch, ndFeed, ndOrbit, ndMatter, ndEbb, ndFlow, ndRend, ndBind,
                   ndEtch, ndQ, ndMelt, ndSeep, ndLeech, ndMix, ndIn, ndOut, ndClip, ndRendBind, ndEbbFlow, numNatDest };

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

    // --- Naturdaten (zehn feste Quellen, eigene Aufnahme in zwei Plaetzen mit Umschaltung)
    struct UserClip { std::vector<float> data; double rate = nd::clipRate; };
    std::array<std::vector<float>, nd::numSources> natClips;
    std::array<std::atomic<bool>, nd::numSources> natReady;
    std::thread natThread;
    std::array<UserClip, 2> userClips;
    std::atomic<int> userActive { -1 }, userAudioSlot { -1 };
    juce::String natFileName;

    std::atomic<float>* pNatSrc = nullptr;
    std::atomic<float>* pNatDest = nullptr;
    std::atomic<float>* pNatAmt = nullptr;
    std::atomic<float>* pNatPitch = nullptr;
    std::atomic<float>* pNatMix = nullptr;
    std::atomic<float>* pNatMixPitch = nullptr;
    std::atomic<float>* pNatShift = nullptr;
    std::atomic<float>* pNatPitchMode = nullptr;
    std::atomic<float>* pNatSens = nullptr;
    std::atomic<float>* pModRange = nullptr;
    std::atomic<float>* pNatRange = nullptr;
    std::atomic<float>* pNatSpeed = nullptr;
    std::atomic<float>* pCombFade = nullptr;
    std::atomic<float>* pMutFade = nullptr;

    nd::Player natPlayA, natPlayB;               // A: Ziel (Anregung/Modulation), B: Mischung in den Ausgang
    nd::PitchTracker natTracker;
    nd::FreqShifter natShiftL, natShiftR;                    // Beimischung
    nd::FreqShifter natShiftAL, natShiftAR;                  // Zielweg (Anregung, Modulation, Trigger)
    nd::EventDetector natDet;                                // Ereignis-Trigger
    nd::Rng natNoise { 2024 };
    float natBurstEnv = 0.0f, natBurstCoef = 0.99f;
    std::atomic<int> natEventCount { 0 };
    std::atomic<float> natModShown { 0.0f };

    // Anzeige und MIDI-Learn
    std::atomic<float> ledIn { 0.0f }, ledOut { 0.0f }, ledMod { 0.0f }, ledLeech { 0.0f }, ledCombPos { 0.0f }, ledMutPos { 0.0f };
    std::atomic<int> ledClockTicks { 0 };
    double clockAcc = 0.0;
    std::vector<juce::RangedAudioParameter*> allParams;
    std::array<std::atomic<int>, 128> ccMap;                // CC-Nummer -> Index in allParams, -1 = frei
    std::atomic<int> learnIndex { -1 };
    int indexOfParam (const juce::String& id) const;
    juce::String encodeMidiMap() const;
    void decodeMidiMap (const juce::String& s);
    nd::PitchShifter natPsAL, natPsAR, natPsBL, natPsBR;    // Tonhoehenschieber nur fuer die Naturdaten (Tempo bleibt)
    juce::SmoothedValue<float> natSmAmt, natSmPitchA, natSmMix, natSmPitchB, natSmShift, natSmSpeed;
    float natEnv = 0.0f, natMean = 0.0f, natPeak = 0.001f, natCV = 0.0f, natTuneOct = 7.0f;
    float natAtk = 0.01f, natRel = 0.001f, natMeanC = 0.0001f, natPeakDecay = 0.9999f;
    int natDestNow = 0;

    // Mod-Bus: Abschwaecher mit feiner Aufloesung um die Mitte (quadratische Kennlinie) mal Gesamtstaerke "Mod Range"
    // Ueberblendtiefe der Matrix: 1 = stufenlos wie bisher, 0 = harte Stufen, dazwischen eine schmale Ueberblendzone um die Mitte
    static float morphDepthPos (float pos, float depth)
    {
        const float i = std::floor (pos), f = pos - i;
        const float d = juce::jlimit (0.0f, 1.0f, depth);
        if (d >= 0.999f) return pos;
        const float g = d < 0.001f ? (f >= 0.5f ? 1.0f : 0.0f) : juce::jlimit (0.0f, 1.0f, (f - (0.5f - 0.5f * d)) / d);
        return i + g;
    }

    float modDepth (float a) const { return a * std::abs (a) * pModRange->load(); }
    float natAmtNow = 0.0f;                      // wirksame Tiefe (0, wenn das Ziel aus ist oder keine Daten da sind)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombMutateProcessor)
};
