#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
    const char* modIds[13] = { "m_feed", "m_matter", "m_ebb", "m_flow", "m_rend", "m_bind", "m_melt", "m_seep",
                               "m_etch", "m_q", "m_leech", "m_orbit", "m_pitch" };

    // Clock-Modus: Verzoegerung in Sekunden aus Tempo und Teilung (Pitch-Regler)
    float clockDelaySeconds (float pitch, double bpm)
    {
        return juce::jlimit (0.05f, 21.8f, (float) (60.0 / bpm) * CombMutateProcessor::clockBeats (pitch));
    }

    juce::String algoName (bool comb, float v)
    {
        const int i = juce::jlimit (0, 8, (int) std::lround (v));
        return juce::String (comb ? cm::combName (i) : cm::mutationName (i));
    }
}

// Clock-Modus: zehn Verhaeltnisse zur Taktperiode (Pitch-Regler 0..9), danach linear im Logarithmus fortgesetzt
float CombMutateProcessor::clockBeats (float pitch)
{
    static const float ratio[10] = { 32.0f, 24.0f, 16.0f, 12.0f, 8.0f, 4.0f, 2.0f, 1.0f, 1.0f / 1.5f, 0.5f };
    const float x = juce::jlimit (0.0f, 10.0f, pitch);
    const int i = juce::jmin ((int) x, 8);
    const float f = x - (float) i;
    return std::exp (std::log (ratio[i]) + f * (std::log (ratio[i + 1]) - std::log (ratio[i])));
}

float CombMutateProcessor::quantisePitch (float v, int q, bool clocked)
{
    if (clocked)   // Divisions rastet auf jedes Verhaeltnis, Octave nur auf binaere
    {
        if (q == 1) return juce::jlimit (0.0f, 9.0f, std::round (v));
        if (q == 2)
        {
            static const float bin[7] = { 0.0f, 2.0f, 4.0f, 5.0f, 6.0f, 7.0f, 9.0f };
            float best = bin[0];
            for (float b : bin) if (std::abs (b - v) < std::abs (best - v)) best = b;
            return best;
        }
        return v;
    }
    if (q == 1) return std::round (v * 12.0f) / 12.0f;
    if (q == 2) return std::round (v);
    return v;
}

const char* CombMutateProcessor::idFor (int i)
{
    static const char* ids[numSm] = { "comb", "mutation", "pitch", "feed", "orbit", "matter", "ebb", "flow",
                                      "rend", "bind", "etch", "q", "melt", "seep", "mix", "inlvl", "output", "bankclip" };
    return ids[i];
}

CombMutateProcessor::CombMutateProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (int i = 0; i < numSm; ++i)
        raw[(size_t) i] = apvts.getRawParameterValue (idFor (i));

    pRouteMut  = apvts.getRawParameterValue ("routemut");
    pRouteRev  = apvts.getRawParameterValue ("routerev");
    pRouteEtch = apvts.getRawParameterValue ("routeetch");
    pQuant     = apvts.getRawParameterValue ("quant");
    pCombMorph = apvts.getRawParameterValue ("combmorph");
    pMutMorph  = apvts.getRawParameterValue ("mutmorph");
    pLeech      = apvts.getRawParameterValue ("leech");
    pFreeze     = apvts.getRawParameterValue ("freeze");
    pFreezeEdit = apvts.getRawParameterValue ("freezeedit");
    pEtchMode   = apvts.getRawParameterValue ("etchmode");
    pAeolian    = apvts.getRawParameterValue ("aeolian");
    pModMode    = apvts.getRawParameterValue ("modmode");
    pClock      = apvts.getRawParameterValue ("clockmode");
    pBpm        = apvts.getRawParameterValue ("bpm");
    pHostSync   = apvts.getRawParameterValue ("hostsync");
    for (size_t k = 0; k < pModAmt.size(); ++k)
        pModAmt[k] = apvts.getRawParameterValue (modIds[k]);

    pNatSrc      = apvts.getRawParameterValue ("natsrc");
    pNatDest     = apvts.getRawParameterValue ("natdest");
    pNatAmt      = apvts.getRawParameterValue ("natamt");
    pNatPitch    = apvts.getRawParameterValue ("natpitch");
    pNatMix      = apvts.getRawParameterValue ("natmix");
    pNatMixPitch = apvts.getRawParameterValue ("natmixpitch");
    pNatShift    = apvts.getRawParameterValue ("natmixshift");
    pNatPitchMode = apvts.getRawParameterValue ("natpitchmode");
    pNatSens     = apvts.getRawParameterValue ("natsens");
    pModRange    = apvts.getRawParameterValue ("modrange");
    pNatRange    = apvts.getRawParameterValue ("natrange");
    pNatSpeed    = apvts.getRawParameterValue ("natspeed");
    pCombFade    = apvts.getRawParameterValue ("combfade");
    pMutFade     = apvts.getRawParameterValue ("mutfade");

    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            allParams.push_back (rp);
    for (auto& c : ccMap) c.store (-1);

    pendingCc = std::make_unique<std::atomic<float>[]> (allParams.size());
    for (size_t i = 0; i < allParams.size(); ++i) pendingCc[i].store (-1.0f);
    startTimerHz (60);

    // Die zehn festen Naturdaten werden im Hintergrund berechnet (zusammen etwa eine halbe Sekunde)
    for (auto& r : natReady) r.store (false);
    natThread = std::thread ([this]
    {
        for (int i = 0; i < nd::numSources; ++i)
        {
            nd::generate (i, natClips[(size_t) i]);
            natReady[(size_t) i].store (true);
        }
    });
}

CombMutateProcessor::~CombMutateProcessor()
{
    stopTimer();
    if (natThread.joinable())
        natThread.join();
}

juce::AudioProcessorEditor* CombMutateProcessor::createEditor()
{
    return new CombMutateEditor (*this);
}

juce::AudioProcessorValueTreeState::ParameterLayout CombMutateProcessor::createLayout()
{
    using P  = juce::AudioParameterFloat;
    using NR = juce::NormalisableRange<float>;
    using A  = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto add = [&] (const char* id, const char* name, float lo, float hi, float def, A attr = A())
    {
        layout.add (std::make_unique<P> (juce::ParameterID { id, 1 }, name, NR (lo, hi, 0.001f), def, attr));
    };

    add ("comb", "Comb", 0.0f, 8.0f, 0.0f,
         A().withStringFromValueFunction ([] (float v, int) { return algoName (true, v); }));
    add ("mutation", "Mutation", 0.0f, 8.0f, 0.0f,
         A().withStringFromValueFunction ([] (float v, int) { return algoName (false, v); }));
    add ("pitch", "Pitch", 0.0f, 10.0f, 7.0f,
         A().withStringFromValueFunction ([] (float v, int)
         {
             const float hz = cm::pitchToHz (v);
             return hz < 100.0f ? juce::String (hz, 2) + " Hz" : juce::String (hz, 1) + " Hz";
         }));
    add ("feed", "Feed", -1.0f, 1.0f, 0.3f);
    add ("orbit", "Orbit", 0.0f, 1.0f, 0.0f,
         A().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 360.0f)) + juce::String::fromUTF8 (" \xc2\xb0"); }));
    add ("matter", "Matter", -1.0f, 1.0f, 0.0f);
    add ("ebb", "Ebb", 0.0f, 1.0f, 0.5f);
    add ("flow", "Flow", 0.0f, 1.0f, 0.5f);
    add ("rend", "Rend", 0.0f, 1.0f, 0.3f);
    add ("bind", "Bind", 0.0f, 1.0f, 0.5f);
    add ("etch", "Etch", -1.0f, 1.0f, 0.0f);
    add ("q", "Q", 0.0f, 1.0f, 0.0f);
    add ("melt", "Melt", -1.0f, 1.0f, 0.0f,
         A().withStringFromValueFunction ([] (float v, int)
         {
             if (std::abs (v) < 0.02f) return juce::String ("Off");
             return juce::String (v < 0.0f ? "Ore " : "Aer ") + juce::String (juce::roundToInt (std::abs (v) * 100.0f)) + " %";
         }));
    add ("seep", "Seep", 0.0f, 1.0f, 0.5f);
    add ("leech", "Leech", -1.0f, 1.0f, 0.0f,
         A().withStringFromValueFunction ([] (float v, int)
         {
             if (std::abs (v) < 0.02f) return juce::String ("Off");
             return juce::String (v < 0.0f ? "Chaotic " : "Organic ") + juce::String (juce::roundToInt (std::abs (v) * 100.0f)) + " %";
         }));
    add ("mix", "Mix", 0.0f, 1.0f, 0.8f);
    add ("inlvl", "In Lvl", -18.0f, 18.0f, 0.0f, A().withLabel ("dB"));
    add ("output", "Out Lvl", -24.0f, 12.0f, 0.0f, A().withLabel ("dB"));
    add ("bankclip", "Bank Clip", 0.0f, 1.0f, 0.0f);
    add ("bpm", "Clock BPM", 40.0f, 300.0f, 120.0f, A().withLabel ("BPM"));
    {
        static const char* modNames[13] = { "Mod > Feed", "Mod > Matter", "Mod > Ebb", "Mod > Flow", "Mod > Rend", "Mod > Bind", "Mod > Melt",
                                            "Mod > Seep", "Mod > Etch", "Mod > Q", "Mod > Leech", "Mod > Orbit", "Mod > Pitch" };
        for (int k = 0; k < 13; ++k) add (modIds[k], modNames[k], -1.0f, 1.0f, 0.0f);
        add ("modrange", "Mod Range", 0.0f, 1.0f, 0.4f);   // Gesamtstaerke aller Mod-Bus-Ziele
    }

    const juce::StringArray routes { "PRE", "MID", "POST" };
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "routemut", 1 }, "Mutation Route", routes, 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "routerev", 1 }, "Reverb Route", routes, 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "routeetch", 1 }, "Etch Route", routes, 2));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "etchmode", 1 }, "Etch Mode",
                                                              juce::StringArray { "DJ Filter", "Filterbank" }, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "quant", 1 }, "Pitch Quantize",
                                                              juce::StringArray { "Free", "Semitone / Divisions", "Octave" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "combmorph", 1 }, "Comb Morph", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "mutmorph", 1 }, "Mutation Morph", true));
    {
        auto pct = [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };
        add ("combfade", "Comb Fade", 0.0f, 1.0f, 1.0f, A().withStringFromValueFunction (pct));
        add ("mutfade", "Mutation Fade", 0.0f, 1.0f, 1.0f, A().withStringFromValueFunction (pct));
    }
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "freeze", 1 }, "Freeze", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "freezeedit", 1 }, "Freeze Edit", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "aeolian", 1 }, "Aeolian", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "clockmode", 1 }, "Clock Mode", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "hostsync", 1 }, "Host Sync", true));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "modmode", 1 }, "Mod Mode",
                                                              juce::StringArray { "Regular", "Slewed", "Ping", "Gate", "Sidechain" }, 0));

    // Naturdaten: Quelle, Ziel, Tiefe, Tonhoehe fuer das Ziel; Mischung in den Ausgang mit eigener Tonhoehe und Frequenzschieber
    {
        juce::StringArray src;
        for (int i = 0; i < nd::numSources; ++i) src.add (nd::sourceName (i));
        src.add ("Own Recording");
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "natsrc", 1 }, "Nature Source", src, 0));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "natdest", 1 }, "Nature Target",
                                                                  juce::StringArray { "Off", "Excite", "Tune", "Trigger",
                                                                                      "Comb (Matrix X)", "Mutation (Matrix Y)", "Pitch", "Feed", "Orbit", "Matter", "Ebb", "Flow", "Rend", "Bind",
                                                                                      "Etch", "Q", "Melt", "Seep", "Leech", "Mix", "In Lvl", "Out Lvl", "Bank Clip",
                                                                                      "Rend + Bind", "Ebb + Flow" }, 0));
        auto semis = [] (float v, int) { return juce::String (v >= 0.0f ? "+" : "") + juce::String (v, 1) + " st"; };
        add ("natamt", "Nature Amount", 0.0f, 1.0f, 0.5f);
        add ("natpitch", "Nature Pitch", -24.0f, 24.0f, 0.0f, A().withStringFromValueFunction (semis));
        add ("natmix", "Nature Mix", 0.0f, 1.0f, 0.0f);
        add ("natmixpitch", "Nature Mix Pitch", -36.0f, 36.0f, 0.0f, A().withStringFromValueFunction (semis));
        add ("natmixshift", "Nature Shift", -400.0f, 400.0f, 0.0f,
             A().withStringFromValueFunction ([] (float v, int) { return juce::String (v >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (v)) + " Hz"; }));
        // Varispeed: Tonhoehe und Tempo aendern sich zusammen (wie ein Band). Shifter: Tonhoehe aendert sich, das Tempo bleibt.
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "natpitchmode", 1 }, "Nature Pitch Mode",
                                                                  juce::StringArray { "Varispeed", "Shifter" }, 1));
        add ("natsens", "Nature Event Sensitivity", 0.0f, 1.0f, 0.5f);   // nur fuer das Ziel Trigger
        add ("natrange", "Nature Range", 0.0f, 1.0f, 0.5f);               // Hub der Modulationsziele
        {
            // Abspielgeschwindigkeit der Naturdaten: bis viermal langsamer und bis doppelt so schnell, Mitte = 1x
            auto r = juce::NormalisableRange<float> (0.25f, 2.0f, 0.001f);
            r.setSkewForCentre (1.0f);
            layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "natspeed", 1 }, "Nature Speed", r, 1.0f,
                                                                     A().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + "x"; })));
        }
    }

    return layout;
}

bool CombMutateProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

int CombMutateProcessor::leechDest (int i)
{
    switch (i)
    {
        case smFeed: return 0;   case smMatter: return 1;  case smEbb: return 2;   case smFlow: return 3;
        case smOrbit: return 4;  case smRend: return 5;    case smBind: return 6;  case smMelt: return 7;
        case smSeep: return 8;   case smEtch: return 9;    case smQ: return 10;
        default: return -1;
    }
}

int CombMutateProcessor::modDest (int i)
{
    switch (i)
    {
        case smFeed: return 0;   case smMatter: return 1;  case smEbb: return 2;   case smFlow: return 3;
        case smRend: return 4;   case smBind: return 5;    case smMelt: return 6;  case smSeep: return 7;
        case smEtch: return 8;   case smQ: return 9;       case smOrbit: return 11; case smPitch: return 12;
        default: return -1;
    }
}

float CombMutateProcessor::targetFor (int i) const
{
    float v = raw[(size_t) i]->load();

    // Freeze-Edit: der Kamm behaelt seine Einstellungen
    if (editLatched)
    {
        switch (i)
        {
            case smPitch: v = latched[0]; break;
            case smEbb:   v = latched[1]; break;
            case smFlow:  v = latched[2]; break;
            case smRend:  v = latched[3]; break;
            case smBind:  v = latched[4]; break;
            default: break;
        }
    }

    // Naturdaten als Modulation (Ziele Tune, Pitch, Feed, Mutation, Comb, Matter); Excite wirkt im Audiopfad
    if (natAmtNow > 0.0f && natDestNow >= 2)
    {
        const float rm = pNatRange->load();
        const float cv = natCV * natAmtNow * (rm * rm * 2.0f);   // Range: 0,71 entspricht dem frueheren festen Hub
        const int nd_ = natDestNow;
        switch (i)
        {
            case smComb:   if (nd_ == ndComb)   v += cv * 3.0f; break;
            case smMut:    if (nd_ == ndMut)    v += cv * 3.0f; break;
            case smPitch:  if (nd_ == ndTune && ! clockedNow) v += (natTuneOct - v) * natAmtNow;   // Kamm folgt der Tonhoehe der Daten
                           else if (nd_ == ndPitch) v += cv * 2.0f; break;
            case smFeed:   if (nd_ == ndFeed)   v += cv * 0.6f; break;
            case smOrbit:  if (nd_ == ndOrbit)  v += cv * 0.5f; break;
            case smMatter: if (nd_ == ndMatter) v += cv * 0.8f; break;
            case smEbb:    if (nd_ == ndEbb || nd_ == ndEbbFlow) v += cv * 0.5f; break;
            case smFlow:   if (nd_ == ndFlow) v += cv * 0.5f; else if (nd_ == ndEbbFlow) v -= cv * 0.5f; break;
            case smRend:   if (nd_ == ndRend || nd_ == ndRendBind) v += cv * 0.5f; break;
            case smBind:   if (nd_ == ndBind) v += cv * 0.5f; else if (nd_ == ndRendBind) v -= cv * 0.5f; break;
            case smEtch:   if (nd_ == ndEtch)   v += cv * 0.8f; break;
            case smQ:      if (nd_ == ndQ)      v += cv * 0.5f; break;
            case smMelt:   if (nd_ == ndMelt)   v += cv * 0.8f; break;
            case smSeep:   if (nd_ == ndSeep)   v += cv * 0.5f; break;
            case smMix:    if (nd_ == ndMix)    v = juce::jlimit (0.0f, 1.0f, v + cv * 0.5f); break;
            case smIn:     if (nd_ == ndIn)     v = juce::jlimit (-18.0f, 18.0f, v + cv * 9.0f); break;
            case smOut:    if (nd_ == ndOut)    v = juce::jlimit (-24.0f, 12.0f, v + cv * 9.0f); break;
            case smClip:   if (nd_ == ndClip)   v = juce::jlimit (0.0f, 1.0f, v + cv * 0.5f); break;
            default: break;
        }
        if (i == smComb || i == smMut) v = juce::jlimit (0.0f, 8.0f, v);
    }

    // Leech (elf Ziele) und Mod-Bus (13 Ziele, Huellkurve mal Abschwaecher mit Vorzeichen); Mix und Pegel bleiben unberuehrt
    const bool bipolar = (i == smFeed || i == smMatter || i == smMelt || i == smEtch);
    const int d = leechDest (i), md = modDest (i);
    if (d >= 0)  v += leechMod[(size_t) d] * 0.35f * (bipolar ? 2.0f : 1.0f);
    if (md >= 0) v += modEnvValue * modDepth (pModAmt[(size_t) md]->load()) * (i == smPitch ? 5.0f : 1.0f);
    if (d >= 0 || md >= 0)
    {
        if (i == smOrbit)       v -= std::floor (v);                      // Orbit dreht endlos
        else if (i == smPitch)  v = juce::jlimit (0.0f, 10.0f, v);
        else                    v = juce::jlimit (bipolar ? -1.0f : 0.0f, 1.0f, v);
    }

    switch (i)
    {
        case smComb: return pCombMorph->load() < 0.5f ? std::round (v) : morphDepthPos (v, pCombFade->load());
        case smMut:  return pMutMorph->load()  < 0.5f ? std::round (v) : morphDepthPos (v, pMutFade->load());
        case smPitch: return quantisePitch (v, (int) pQuant->load(), clockedNow);
        case smIn:
        case smOut:  return juce::Decibels::decibelsToGain (v);
        default:     return v;
    }
}

void CombMutateProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr;
    engine.prepare (sr);
    leech.reset();
    leechMod = {};
    editLatched = false;
    modEnv.reset();
    modEnvValue = 0.0f;

    natPlayA = {};
    natPlayB = {};
    natTracker.prepare (sr);
    natShiftL.reset();
    natShiftR.reset();
    natShiftAL.reset();
    natShiftAR.reset();
    for (auto* ps : { &natPsAL, &natPsAR, &natPsBL, &natPsBR })
        ps->prepare (sr);
    natDet.prepare (sr);
    natBurstEnv = 0.0f;
    natBurstCoef = std::exp (-1.0f / (0.0015f * (float) sr));
    natEnv = natMean = natCV = 0.0f;
    natPeak = 0.001f;
    natTuneOct = 7.0f;
    natAtk = 1.0f - std::exp (-1.0f / (0.003f * (float) sr));
    natRel = 1.0f - std::exp (-1.0f / (0.06f * (float) sr));
    natMeanC = 1.0f - std::exp (-1.0f / (1.5f * (float) sr));
    natPeakDecay = std::exp (-1.0f / (8.0f * (float) sr));
    for (auto* s : { &natSmAmt, &natSmPitchA, &natSmMix, &natSmPitchB, &natSmShift, &natSmSpeed })
        s->reset (sr, 0.03);
    natSmAmt.setCurrentAndTargetValue (pNatAmt->load());
    natSmPitchA.setCurrentAndTargetValue (pNatPitch->load());
    natSmMix.setCurrentAndTargetValue (pNatMix->load());
    natSmPitchB.setCurrentAndTargetValue (pNatMixPitch->load());
    natSmShift.setCurrentAndTargetValue (pNatShift->load());
    natSmSpeed.setCurrentAndTargetValue (pNatSpeed->load());
    {
        static const float spans[numSm] = { 8.0f, 8.0f, 10.0f, 2.0f, 1.0f, 2.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                            2.0f, 1.0f, 2.0f, 1.0f, 1.0f, 36.0f, 36.0f, 1.0f };
        for (int i = 0; i < numSm; ++i) prevKnob[(size_t) i] = raw[(size_t) i]->load() / spans[i];
    }

    for (int i = 0; i < numSm; ++i)
    {
        const double ramp = (i == smComb || i == smMut) ? 0.05 : 0.03;
        sm[(size_t) i].reset (sr, ramp);
        sm[(size_t) i].setCurrentAndTargetValue (targetFor (i));
    }
}

void CombMutateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (getTotalNumInputChannels(), 2);
    const int numSamples = buffer.getNumSamples();

    for (int ch = numCh; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    // --- MIDI: Monitor und Controller. CC-Nachrichten steuern die zugeordneten Parameter; bei aktivem MIDI-Learn bindet der naechste CC.
    // Die Werte werden hier nur abgelegt; die Meldung an den Host (setValueNotifyingHost) passiert im Message-Thread (timerCallback).
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        int type = 4, number = 0, value = 0;
        if (m.isController())        { type = 1; number = m.getControllerNumber(); value = m.getControllerValue(); }
        else if (m.isNoteOn())       { type = 2; number = m.getNoteNumber();       value = m.getVelocity(); }
        else if (m.isNoteOff())      { type = 5; number = m.getNoteNumber();       value = 0; }
        else if (m.isPitchWheel())   { type = 3; number = 0;                       value = m.getPitchWheelValue() >> 7; }
        lastMidiPacked.store ((type << 24) | ((m.getChannel() & 0xff) << 16) | ((number & 0xff) << 8) | (value & 0xff));
        midiEventCount.fetch_add (1);

        if (type != 1) continue;
        const int cc = number;
        if (cc < 0 || cc > 127) continue;

        const int li = learnIndex.load();
        if (li >= 0)
        {
            for (auto& c : ccMap) if (c.load() == li) c.store (-1);       // ein Controller pro Parameter
            ccMap[(size_t) cc].store (li);
            learnIndex.store (-1);
        }
        const int idx = ccMap[(size_t) cc].load();
        if (idx >= 0 && idx < (int) allParams.size())
            pendingCc[(size_t) idx].store ((float) value / 127.0f);
    }

    // --- Clock-Modus: Tempo der DAW (Host Sync an), sonst der Parameter "Clock BPM"
    clockedNow = pClock->load() >= 0.5f;
    bpmNow = pBpm->load();
    if (pHostSync->load() >= 0.5f)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b >= 20.0) bpmNow = *b;

    // Taktanzeige: ein Zaehler pro Viertel, die Oberflaeche laesst die LED aufleuchten
    clockAcc += numSamples;
    const double beatSamples = 60.0 / juce::jmax (20.0, bpmNow) * sampleRate;
    while (clockAcc >= beatSamples)
    {
        clockAcc -= beatSamples;
        ledClockTicks.fetch_add (1);
    }

    // --- Freeze-Edit: Kammwerte einrasten, Regler steuern die Schleife (weiche Uebernahme)
    const bool frozen = pFreeze->load() >= 0.5f;
    const bool edit = frozen && pFreezeEdit->load() >= 0.5f;
    const float knobNow[5] = { raw[smPitch]->load() / 10.0f, raw[smEbb]->load(), raw[smFlow]->load(), raw[smRend]->load(), raw[smBind]->load() };
    if (edit && ! editLatched)
    {
        latched = { raw[smPitch]->load(), raw[smEbb]->load(), raw[smFlow]->load(), raw[smRend]->load(), raw[smBind]->load() };
        moved = {};
    }
    editLatched = edit;
    if (edit)
    {
        const float ref[5] = { latched[0] / 10.0f, latched[1], latched[2], latched[3], latched[4] };
        for (size_t k = 0; k < 5; ++k)
            if (std::abs (knobNow[k] - ref[k]) > 0.02f) moved[k] = true;
        if (moved[0]) fzJog    = juce::jlimit (0.0f, 1.0f, knobNow[0]);
        if (moved[1]) fzSpeed  = (knobNow[1] - 0.5f) * 2.0f;
        if (moved[2]) fzDetune = knobNow[2];
        if (moved[3]) fzMosaic = (knobNow[3] - 0.5f) * 2.0f;
        if (moved[4]) fzRot    = (knobNow[4] - 0.5f) * 2.0f;
    }

    // --- Naturdaten: Quelle waehlen (feste Clips oder eigene Aufnahme), Ziel und Tiefe fuer diesen Block festlegen
    const int natSrc = juce::jlimit (0, nd::numSources, (int) pNatSrc->load());
    const float* natData = nullptr;
    int natN = 0, natSlot = -1;
    double natRate = nd::clipRate;
    if (natSrc < nd::numSources)
    {
        if (natReady[(size_t) natSrc].load())
        {
            natData = natClips[(size_t) natSrc].data();
            natN = (int) natClips[(size_t) natSrc].size();
        }
    }
    else if (const int s = userActive.load(); s >= 0)
    {
        natSlot = s;
        userAudioSlot.store (s);                  // meldet dem Message-Thread, dass dieser Platz gerade gelesen wird
        if (userClips[(size_t) s].data.size() > 8)
        {
            natData = userClips[(size_t) s].data.data();
            natN = (int) userClips[(size_t) s].data.size();
            natRate = userClips[(size_t) s].rate;
        }
    }
    const bool natOn = natData != nullptr && natN > 8;
    natDestNow = juce::jlimit (0, (int) numNatDest - 1, (int) pNatDest->load());
    const float natSensNow = pNatSens->load();
    const bool natDrive = natOn && natDestNow != 0 && pNatAmt->load() > 0.0001f;
    const bool natMixOn = natOn && pNatMix->load() > 0.0001f;
    natAmtNow = natDrive ? pNatAmt->load() : 0.0f;
    const float natRm = pNatRange->load();
    const float natLeechAdd = (natAmtNow > 0.0f && natDestNow == ndLeech) ? natCV * natAmtNow * (natRm * natRm * 2.0f) * 0.8f : 0.0f;
    if (! natDrive) natCV = 0.0f;
    natSmAmt.setTargetValue (pNatAmt->load());
    natSmPitchA.setTargetValue (pNatPitch->load());
    natSmMix.setTargetValue (pNatMix->load());
    natSmPitchB.setTargetValue (pNatMixPitch->load());
    natSmShift.setTargetValue (pNatShift->load());
    natSmSpeed.setTargetValue (pNatSpeed->load());
    const double natIncBase = natRate / sampleRate;
    const bool natShift = pNatPitchMode->load() >= 0.5f;       // true: Tonhoehenschieber statt Varispeed

    // --- Leech: Eingangspegel und Reglerbewegung bestimmen die organische Seite
    {
        static const float spans[numSm] = { 8.0f, 8.0f, 10.0f, 2.0f, 1.0f, 2.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                            2.0f, 1.0f, 2.0f, 1.0f, 1.0f, 36.0f, 36.0f, 1.0f };
        float env = 0.0f;
        for (int ch = 0; ch < numCh; ++ch) env = juce::jmax (env, buffer.getRMSLevel (ch, 0, numSamples));
        env = juce::jlimit (0.0f, 1.0f, env * 2.0f);

        float moveSum = 0.0f;
        for (int i = 0; i < numSm; ++i)
        {
            const float nowN = raw[(size_t) i]->load() / spans[i];
            moveSum += std::abs (nowN - prevKnob[(size_t) i]);
            prevKnob[(size_t) i] = nowN;
        }

        const float dt = (float) numSamples / (float) sampleRate;
        const float activity = juce::jlimit (0.0f, 1.0f, 0.5f * moveSum / juce::jmax (dt, 1e-4f));
        ledLeech.store (activity);
        float remaining = dt;
        while (remaining > 0.0f)
        {
            const float chunk = juce::jmin (remaining, 0.05f);
            leech.step (chunk, juce::jlimit (-1.0f, 1.0f, pLeech->load() + modEnvValue * modDepth (pModAmt[10]->load()) + natLeechAdd), env, activity);
            remaining -= chunk;
        }
        for (size_t j = 0; j < leechMod.size(); ++j) leechMod[j] = leech.mod[j];
    }

    for (int i = 0; i < numSm; ++i)
        sm[(size_t) i].setTargetValue (targetFor (i));

    cm::Params p;
    p.etchBank = pEtchMode->load() >= 0.5f;
    p.aeolian = pAeolian->load() >= 0.5f;
    p.freeze = frozen;
    p.fzJog = fzJog; p.fzSpeed = fzSpeed; p.fzDetune = fzDetune; p.fzMosaic = fzMosaic; p.fzRot = fzRot;
    p.routeMut  = juce::jlimit (0, 2, (int) pRouteMut->load());
    p.routeRev  = juce::jlimit (0, 2, (int) pRouteRev->load());
    p.routeEtch = juce::jlimit (0, 2, (int) pRouteEtch->load());

    auto* left  = buffer.getWritePointer (0);
    auto* right = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    float inPk = 0.0f, outPk = 0.0f;                       // Spitzenwerte dieses Blocks fuer die LEDs
    for (int n = 0; n < numSamples; ++n)
    {
        p.comb     = sm[smComb].getNextValue();
        p.mut      = sm[smMut].getNextValue();
        p.pitchOct = sm[smPitch].getNextValue();
        p.feed     = sm[smFeed].getNextValue();
        p.orbit    = sm[smOrbit].getNextValue();
        p.matter   = sm[smMatter].getNextValue();
        p.ebb      = sm[smEbb].getNextValue();
        p.flow     = sm[smFlow].getNextValue();
        p.rend     = sm[smRend].getNextValue();
        p.bind     = sm[smBind].getNextValue();
        p.etch     = sm[smEtch].getNextValue();
        p.q        = sm[smQ].getNextValue();
        p.melt     = sm[smMelt].getNextValue();
        p.seep     = sm[smSeep].getNextValue();
        p.mix      = sm[smMix].getNextValue();
        p.bankClip = sm[smClip].getNextValue();
        p.delaySeconds = clockedNow ? clockDelaySeconds (p.pitchOct, bpmNow) : 0.0f;
        const float inGain  = sm[smIn].getNextValue();
        const float outGain = sm[smOut].getNextValue();

        const auto frame = cm::makeFrame (sampleRate, p);

        float inL = left[n] * inGain;
        float inR = right != nullptr ? right[n] * inGain : inL;
        inPk = std::max (inPk, std::max (std::abs (inL), std::abs (inR)));

        const float amtS = natSmAmt.getNextValue(), pitchA = natSmPitchA.getNextValue();
        const float mixS = natSmMix.getNextValue(), pitchB = natSmPitchB.getNextValue(), shiftS = natSmShift.getNextValue();
        const double speedS = (double) natSmSpeed.getNextValue();

        if (natDrive)   // Spieler A: Anregung oder Modulationsquelle
        {
            // Tonhoehe und Frequenzschieber der Naturdaten gelten fuer alle Wege; der Zielweg hat zusaetzlich "Drive Pitch"
            const double totalA = (double) juce::jlimit (-60.0f, 60.0f, pitchA + pitchB);
            natPlayA.advance ((natShift ? natIncBase : natIncBase * std::exp2 (totalA / 12.0)) * speedS, natN);
            float aL = natPlayA.left (natData, natN), aR = natPlayA.right (natData, natN);
            if (natShift)
            {
                const double ratioA = std::exp2 (totalA / 12.0);
                aL = natPsAL.process (aL, ratioA);
                aR = natPsAR.process (aR, ratioA);
            }
            if (std::abs (shiftS) > 0.5f)
            {
                aL = natShiftAL.process (aL, (double) shiftS, sampleRate);
                aR = natShiftAR.process (aR, (double) shiftS, sampleRate);
            }
            const float mono = 0.5f * (aL + aR);

            const float ab = std::abs (mono);
            natEnv += (ab > natEnv ? natAtk : natRel) * (ab - natEnv);
            natMean += natMeanC * (natEnv - natMean);
            natPeak = std::max (natEnv, natPeak * natPeakDecay);
            natCV = juce::jlimit (-1.0f, 1.0f, (natEnv - natMean) / (0.5f * natPeak + 1.0e-4f));
            if (natDestNow == 2) natTracker.process (mono);

            // Ereignisse erkennen (Blitz, Beben, Anschlag): bei Ziel Trigger loest jedes Ereignis einen kurzen Rauschimpuls im Kamm aus,
            // die Staerke des Ereignisses bestimmt die Lautstaerke des Impulses
            if (const float ev = natDet.process (mono, natSensNow); ev > 0.0f)
            {
                natEventCount.fetch_add (1);
                if (natDestNow == ndTrigger) natBurstEnv = ev;
            }
            if (natDestNow == ndTrigger && natBurstEnv > 1.0e-3f)
            {
                const float g = amtS * 0.8f * natBurstEnv;
                inL += (float) (natNoise.uni() * 2.0 - 1.0) * g;
                inR += (float) (natNoise.uni() * 2.0 - 1.0) * g;
                natBurstEnv *= natBurstCoef;
            }

            if (natDestNow == 1)   // Excite: Daten speisen den Kamm
            {
                const float g = amtS * amtS * 3.0f;
                inL += aL * g;
                inR += (right != nullptr ? aR : aL) * g;
            }
        }

        float outL, outR;
        engine.process (inL, inR, frame, outL, outR);

        if (natMixOn)   // Spieler B: Daten in den Ausgang mischen, mit eigener Tonhoehe und optionalem Frequenzschieber
        {
            natPlayB.advance ((natShift ? natIncBase : natIncBase * std::exp2 ((double) pitchB / 12.0)) * speedS, natN);
            float bL = natPlayB.left (natData, natN), bR = natPlayB.right (natData, natN);
            if (natShift)
            {
                const double ratioB = std::exp2 ((double) pitchB / 12.0);
                bL = natPsBL.process (bL, ratioB);
                bR = natPsBR.process (bR, ratioB);
            }
            if (std::abs (shiftS) > 0.5f)
            {
                bL = natShiftL.process (bL, (double) shiftS, sampleRate);
                bR = natShiftR.process (bR, (double) shiftS, sampleRate);
            }
            // Mischung: 0 = nur Ausgangssignal, 1 = nur Naturdaten (gleichbleibende Gesamtlautstaerke)
            const float th = mixS * 1.5707963f, sg = std::cos (th), ng = std::sin (th) * 1.5f;
            outL = outL * sg + bL * ng;
            outR = outR * sg + (right != nullptr ? bR : bL) * ng;
        }

        left[n] = outL * outGain;
        if (right != nullptr) right[n] = outR * outGain;
        outPk = std::max (outPk, std::max (std::abs (left[n]), right != nullptr ? std::abs (right[n]) : 0.0f));

        // Mod-Bus: Huellkurve des Ausgangs (wirkt ab dem naechsten Block auf die Ziele)
        modEnvValue = modEnv.process (std::max (std::abs (left[n]), right != nullptr ? std::abs (right[n]) : 0.0f),
                                      (int) pModMode->load(), sampleRate);
    }

    if (natDrive && natDestNow == ndTune) natTuneOct = natTracker.octave();
    ledIn.store (inPk);
    ledOut.store (outPk);
    ledMod.store (modEnvValue);
    ledCombPos.store (sm[smComb].getCurrentValue());
    ledMutPos.store (sm[smMut].getCurrentValue());
    natModShown.store (natAmtNow > 0.0f ? juce::jlimit (-1.0f, 1.0f, natCV * natAmtNow * (natRm * natRm * 2.0f)) : 0.0f);
    if (natSlot >= 0) userAudioSlot.store (-1);
}

void CombMutateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("midimap", encodeMidiMap(), nullptr);       // MIDI-Learn-Zuordnungen
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void CombMutateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            decodeMidiMap (apvts.state.getProperty ("midimap").toString());

            // Eigene Aufnahme: nur der Dateipfad liegt im Projekt, die Datei wird neu geladen
            const juce::File f (apvts.state.getProperty ("natfile").toString());
            if (f.existsAsFile() && f.getFileName() != natFileName)
                loadNatureFile (f);
        }
}

// ----- MIDI-Learn --------------------------------------------------------------------------------

void CombMutateProcessor::timerCallback()
{
    for (size_t i = 0; i < allParams.size(); ++i)
    {
        const float v = pendingCc[i].exchange (-1.0f);
        if (v >= 0.0f)
            allParams[i]->setValueNotifyingHost (v);
    }
}

int CombMutateProcessor::indexOfParam (const juce::String& id) const
{
    for (size_t i = 0; i < allParams.size(); ++i)
        if (allParams[i]->paramID == id)
            return (int) i;
    return -1;
}

void CombMutateProcessor::startMidiLearn (const juce::String& paramId) { learnIndex.store (indexOfParam (paramId)); }

juce::String CombMutateProcessor::getLearnParamId() const
{
    const int i = learnIndex.load();
    return (i >= 0 && i < (int) allParams.size()) ? allParams[(size_t) i]->paramID : juce::String();
}

int CombMutateProcessor::getMidiCcFor (const juce::String& paramId) const
{
    const int i = indexOfParam (paramId);
    if (i < 0) return -1;
    for (int cc = 0; cc < 128; ++cc)
        if (ccMap[(size_t) cc].load() == i) return cc;
    return -1;
}

void CombMutateProcessor::clearMidiMapping (const juce::String& paramId)
{
    const int i = indexOfParam (paramId);
    if (i < 0) return;
    for (auto& c : ccMap) if (c.load() == i) c.store (-1);
}

void CombMutateProcessor::clearAllMidiMappings()
{
    for (auto& c : ccMap) c.store (-1);
}

juce::String CombMutateProcessor::encodeMidiMap() const
{
    juce::String s;
    for (int cc = 0; cc < 128; ++cc)
    {
        const int i = ccMap[(size_t) cc].load();
        if (i >= 0 && i < (int) allParams.size())
            s << cc << "=" << allParams[(size_t) i]->paramID << ";";
    }
    return s;
}

void CombMutateProcessor::decodeMidiMap (const juce::String& s)
{
    for (auto& c : ccMap) c.store (-1);
    for (const auto& tok : juce::StringArray::fromTokens (s, ";", ""))
    {
        const int eq = tok.indexOfChar ('=');
        if (eq <= 0) continue;
        const int cc = tok.substring (0, eq).getIntValue();
        const int idx = indexOfParam (tok.substring (eq + 1));
        if (cc >= 0 && cc < 128 && idx >= 0) ccMap[(size_t) cc].store (idx);
    }
}

juce::String CombMutateProcessor::loadNatureFile (const juce::File& file)
{
    std::vector<float> data;
    double rate = nd::clipRate;
    const juce::String ext = file.getFileExtension().toLowerCase();

    if (ext == ".csv" || ext == ".txt" || ext == ".dat" || ext == ".tsv")
    {
        // Zahlenwerte lesen: Zeilen mit Text (Kopfzeilen) werden uebersprungen, eine Zeitspalte (steigend) wird ignoriert
        const auto lines = juce::StringArray::fromLines (file.loadFileAsString());
        std::vector<std::vector<double>> rows;
        size_t cols = 0;
        for (const auto& line : lines)
        {
            std::vector<double> vals;
            const auto tokens = juce::StringArray::fromTokens (line, ", \t;", "");
            for (const auto& t : tokens)
            {
                const auto s = t.trim();
                if (s.isEmpty()) continue;
                if (s.containsOnly ("+-0123456789.eE")) vals.push_back (s.getDoubleValue());
                else { vals.clear(); break; }
            }
            if (vals.empty()) continue;
            if (cols == 0) cols = vals.size();
            if (vals.size() == cols) rows.push_back (std::move (vals));
        }
        if (rows.size() < 2048) return "Zu wenige Zahlenwerte (mindestens 2048 Zeilen)";

        size_t col = cols - 1;
        for (size_t c = 0; c < cols; ++c)
        {
            size_t up = 0;
            for (size_t r = 1; r < rows.size(); ++r) if (rows[r][c] > rows[r - 1][c]) ++up;
            if (up < (rows.size() - 1) * 95 / 100) { col = c; break; }     // erste Spalte, die nicht nur steigt
        }
        const size_t n = std::min<size_t> (rows.size(), 2097152);
        data.resize (n);
        for (size_t r = 0; r < n; ++r) data[r] = (float) rows[r][col];
    }
    else
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr) return "Datei konnte nicht gelesen werden";

        const int len = (int) juce::jmin ((juce::int64) reader->lengthInSamples, (juce::int64) (reader->sampleRate * 90.0));
        if (len < 2048) return "Aufnahme zu kurz";
        const int chans = (int) juce::jmax (1u, reader->numChannels);
        juce::AudioBuffer<float> buf (chans, len);
        reader->read (&buf, 0, len, 0, true, true);
        data.assign ((size_t) len, 0.0f);
        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < len; ++i)
                data[(size_t) i] += buf.getSample (c, i) / (float) chans;
        rate = reader->sampleRate;
    }

    auto loop = nd::makeLoop (data);

    // In den freien Platz schreiben, erst danach umschalten; vorher warten, bis der Audio-Thread ihn nicht mehr liest
    const int target = userActive.load() == 0 ? 1 : 0;
    for (int tries = 0; userAudioSlot.load() == target && tries < 200; ++tries)
        juce::Thread::sleep (1);
    userClips[(size_t) target].data = std::move (loop);
    userClips[(size_t) target].rate = rate;
    userActive.store (target);

    natFileName = file.getFileName();
    apvts.state.setProperty ("natfile", file.getFullPathName(), nullptr);
    return {};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CombMutateProcessor();
}
