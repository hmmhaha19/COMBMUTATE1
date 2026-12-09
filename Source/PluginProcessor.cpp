#include "PluginProcessor.h"
#include "PluginEditor.h"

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
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "freeze", 1 }, "Freeze", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "freezeedit", 1 }, "Freeze Edit", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "aeolian", 1 }, "Aeolian", true));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "clockmode", 1 }, "Clock Mode", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "hostsync", 1 }, "Host Sync", true));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "modmode", 1 }, "Mod Mode",
                                                              juce::StringArray { "Regular", "Slewed", "Ping", "Gate", "Sidechain" }, 0));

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

    // Leech (elf Ziele) und Mod-Bus (13 Ziele, Huellkurve mal Abschwaecher mit Vorzeichen); Mix und Pegel bleiben unberuehrt
    const bool bipolar = (i == smFeed || i == smMatter || i == smMelt || i == smEtch);
    const int d = leechDest (i), md = modDest (i);
    if (d >= 0)  v += leechMod[(size_t) d] * 0.35f * (bipolar ? 2.0f : 1.0f);
    if (md >= 0) v += modEnvValue * pModAmt[(size_t) md]->load() * (i == smPitch ? 5.0f : 1.0f);
    if (d >= 0 || md >= 0)
    {
        if (i == smOrbit)       v -= std::floor (v);                      // Orbit dreht endlos
        else if (i == smPitch)  v = juce::jlimit (0.0f, 10.0f, v);
        else                    v = juce::jlimit (bipolar ? -1.0f : 0.0f, 1.0f, v);
    }

    switch (i)
    {
        case smComb: return pCombMorph->load() < 0.5f ? std::round (v) : v;
        case smMut:  return pMutMorph->load()  < 0.5f ? std::round (v) : v;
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

void CombMutateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (getTotalNumInputChannels(), 2);
    const int numSamples = buffer.getNumSamples();

    for (int ch = numCh; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    // --- Clock-Modus: Tempo der DAW (Host Sync an), sonst der Parameter "Clock BPM"
    clockedNow = pClock->load() >= 0.5f;
    bpmNow = pBpm->load();
    if (pHostSync->load() >= 0.5f)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b >= 20.0) bpmNow = *b;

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
        float remaining = dt;
        while (remaining > 0.0f)
        {
            const float chunk = juce::jmin (remaining, 0.05f);
            leech.step (chunk, juce::jlimit (-1.0f, 1.0f, pLeech->load() + modEnvValue * pModAmt[10]->load()), env, activity);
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

        const float inL = left[n] * inGain;
        const float inR = right != nullptr ? right[n] * inGain : inL;
        float outL, outR;
        engine.process (inL, inR, frame, outL, outR);

        left[n] = outL * outGain;
        if (right != nullptr) right[n] = outR * outGain;

        // Mod-Bus: Huellkurve des Ausgangs (wirkt ab dem naechsten Block auf die Ziele)
        modEnvValue = modEnv.process (std::max (std::abs (left[n]), right != nullptr ? std::abs (right[n]) : 0.0f),
                                      (int) pModMode->load(), sampleRate);
    }
}

void CombMutateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void CombMutateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CombMutateProcessor();
}
