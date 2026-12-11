#include "PluginEditor.h"

namespace
{
    // Gruppen: 0 Comb, 1 Mutation, 2 Etch, 3 Reverb, 4 Leech, 5 Pegel, 6 Freeze, 7 Mod-Bus, 8 Naturdaten
    const juce::Colour secCol[9] = {
        juce::Colour (0xffe8a33d), juce::Colour (0xffd0568c), juce::Colour (0xff3fb8c9), juce::Colour (0xff5b8def),
        juce::Colour (0xff6fbf73), juce::Colour (0xffb8c0cc), juce::Colour (0xff8fd3ff), juce::Colour (0xffa37cf0),
        juce::Colour (0xff4fd1a5)
    };

    const juce::Colour bgTop    (0xff15181d);
    const juce::Colour bgBottom (0xff0b0d10);
    const juce::Colour accent   (0xffe8a33d);
    const juce::Colour cellOff  (0xff1f242b);

    struct KnobSpec { const char* id; const char* name; int sec; bool bipolar; const char* tip; };

    // Reihenfolge: 0 Pitch ... 5 Flow (Comb), 6-7 Rend/Bind, 8-9 Etch/Q, 10-11 Melt/Seep, 12 Leech, 13-16 Pegel
    const KnobSpec knobSpecs[25] = {
        { "pitch", "Pitch", 0, false, "Tonhoehe des Kamms ueber 10 Oktaven. Im Clock-Modus waehlt der Regler eine Teilung der Taktperiode." },
        { "feed", "Feed", 0, true, "Rueckkopplung. Links der Mitte invertiert, rechts positiv, in der Mitte still. Ab etwa 9 bzw. 15 Uhr schwingt die Schleife von selbst." },
        { "orbit", "Orbit", 0, false, "Stereo-Crossfeed-Winkel in der Schleife, eine volle Drehung. 0 Grad = normal, 180 Grad = Phasenumkehr." },
        { "matter", "Matter", 0, true, "Daempfung der Rueckkopplung: links dunkel (Rubber), Mitte neutral, rechts hell (Crystal)." },
        { "ebb", "Ebb", 0, false, "Spektraler Charakter des Kamms (womit er klingt). Die Bedeutung wechselt mit dem Kamm, siehe Hinweis unter dem Namen." },
        { "flow", "Flow", 0, false, "Zeitlicher Charakter des Kamms (wie er klingt). Die Bedeutung wechselt mit dem Kamm, siehe Hinweis unter dem Namen." },
        { "rend", "Rend", 1, false, "Mutation: grob die Intensitaet. Die Bedeutung wechselt mit der Mutation, siehe Hinweis unter dem Namen." },
        { "bind", "Bind", 1, false, "Mutation: grob der Charakter. Die Bedeutung wechselt mit der Mutation, siehe Hinweis unter dem Namen." },
        { "etch", "Etch", 2, true, "Filter (DJ-Filter oder 16-Band-Filterbank, je nach Mode). Links nimmt Hoehen weg, rechts Tiefen, Mitte = flach." },
        { "q", "Q", 2, false, "Etch-Resonanz im DJ-Filter, Guete der Baender in der Filterbank." },
        { "melt", "Melt", 3, true, "Hall: links Ore (dunkle Platte), rechts Aer (heller Oktav-Shimmer), Mitte = aus. Je weiter von der Mitte, desto nasser." },
        { "seep", "Seep", 3, false, "Hallzeit und -groesse." },
        { "leech", "Leech", 4, true, "Selbstmodulation: links chaotisch (glatt, deterministisch), rechts organisch (reagiert auf Eingang und Regler), Mitte = aus." },
        { "inlvl", "In Lvl", 5, true, "Eingangspegel in dB, 0 dB in der Mitte." },
        { "mix", "Mix", 5, false, "Dry / Wet." },
        { "output", "Out Lvl", 5, false, "Ausgangspegel in dB." },
        { "bankclip", "Bank Clip", 5, false, "Clipper am Ausgang der Etch-Filterbank (nur im Etch Mode Filterbank)." },
        { "natamt", "Amount", 8, false, "Tiefe des Naturdaten-Ziels: bei Excite die Lautstaerke der Daten im Kamm, bei Pitch/Feed/Mutation/Comb/Matter die Modulationstiefe, bei Tune der Anteil der verfolgten Tonhoehe." },
        { "natpitch", "Drive Pitch", 8, true, "Zusaetzliche Tonhoehe nur fuer den Zielweg (Anregung, Modulation, Trigger, Tune), auf die Einstellung von Pitch drauf, in Halbtoenen (plus/minus 24)." },
        { "natmix", "Nat Mix", 8, false, "Mischung zwischen Ausgangssignal (ganz links) und Naturdaten (ganz rechts), unabhaengig vom Ziel. Die Gesamtlautstaerke bleibt etwa gleich." },
        { "natmixpitch", "Pitch", 8, true, "Tonhoehe der Naturdaten fuer alle Wege: Anregung, Modulation, Trigger, Tune und Beimischung, in Halbtoenen (plus/minus 36 = drei Oktaven). Im Modus Shifter bleibt das Tempo der Daten, bei Varispeed aendert es sich mit." },
        { "natmixshift", "Shift", 8, true, "Frequenzschieber fuer die Naturdaten auf allen Wegen: verschiebt alle Frequenzen um denselben Betrag in Hz, klingt metallisch und unharmonisch." },
        { "natsens", "Sens", 8, false, "Empfindlichkeit der Ereigniserkennung (nur beim Ziel Trigger): links nur starke Ereignisse, rechts auch kleine." },
        { "natrange", "Range", 8, false, "Hub der Modulationsziele (Pitch, Feed, Mutation, Comb, Matter): links kaum Modulation, Mitte etwa die halbe Staerke, rechts doppelter Hub. Wirkt zusammen mit Amount." },
        { "natspeed", "Speed", 8, true, "Abspielgeschwindigkeit der Naturdaten auf allen Wegen: Mitte = normal, links bis viermal langsamer, rechts bis doppelt so schnell. Im Modus Shifter aendert sich dabei nur das Tempo, nicht die Tonhoehe." }
    };

    struct ToggleSpec { const char* id; const char* name; const char* tip; };
    const ToggleSpec toggleSpecs[6] = {
        { "combmorph", "Comb Morph", "Aus: Schrittweise zwischen den Kaemmen. An: stufenlos ueberblenden." },
        { "mutmorph", "Mutation Morph", "Aus: Schrittweise zwischen den Mutationen. An: stufenlos ueberblenden." },
        { "freeze", "Freeze", "Fuehrt die aktuelle Schleife als Loop anstelle des Eingangs weiter." },
        { "freezeedit", "Freeze Edit", "Bei Freeze: Pitch, Ebb, Flow, Rend und Bind steuern die Schleife (Jog, Varispeed, Detune, Wander/Mosaic, Rot/Sustain)." },
        { "aeolian", "Aeolian", "Nach etwa einer halben Sekunde Stille spielt sich der Kamm selbst." },
        { "hostsync", "Host Sync", "Clock-Modus: Tempo der DAW verwenden statt Clock BPM." }
    };

    struct ModSpec { const char* id; const char* name; };
    const ModSpec modSpecs[14] = {
        { "m_feed", "Feed" },   { "m_matter", "Matter" }, { "m_ebb", "Ebb" },   { "m_flow", "Flow" },  { "m_rend", "Rend" },
        { "m_bind", "Bind" },   { "m_melt", "Melt" },     { "m_seep", "Seep" }, { "m_etch", "Etch" },  { "m_q", "Q" },
        { "m_leech", "Leech" }, { "m_orbit", "Orbit" },   { "m_pitch", "Pitch" }, { "modrange", "Range" }
    };

    // Was Ebb/Flow beim jeweiligen Kamm und Rend/Bind bei der jeweiligen Mutation bedeuten
    const char* ebbHint[9]  = { "Dispersion", "Damping", "Speed", "Tuning", "Extremity", "Formant shift", "Rule / speed", "Chirp", "Tap spread" };
    const char* flowHint[9] = { "Spread", "Anchor", "Knee", "Coupling", "Syrup", "Grain length", "Noise", "Dispersion mix", "Diffusion" };
    const char* rendHint[9] = { "Drive", "Sag", "Interval", "Strike rate", "Rectify + fold", "Drive", "Ring band", "Rate / direction", "Voice" };
    const char* bindHint[9] = { "Asymmetry", "Drive / bias", "Intensity", "Resistance", "Fold threshold", "Octave mix", "Compression", "Density", "Formants" };

    // Clock-Modus: Teilungen des Pitch-Reglers 0..9 (4/4 angenommen)
    const char* clockNames[10] = { "8 bars", "6 bars", "4 bars", "3 bars", "2 bars", "1 bar", "1/2", "1/4", "1/4T", "1/8" };
    const char* noteNames[12]  = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    const char* roman[9] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX" };

    // Leuchtdiode: dunkler Sockel, bei level > 0 Glut und Hof in der Farbe
    void drawLed (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, float level)
    {
        g.setColour (juce::Colour (0xff1c2026));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        level = juce::jlimit (0.0f, 1.0f, level);
        if (level > 0.03f)
        {
            g.setColour (col.withAlpha (0.28f * level));
            g.fillEllipse (c.x - r * 2.0f, c.y - r * 2.0f, r * 4.0f, r * 4.0f);
            g.setColour (col.withAlpha (0.25f + 0.75f * level));
            g.fillEllipse (c.x - r * 0.85f, c.y - r * 0.85f, r * 1.7f, r * 1.7f);
        }
        g.setColour (juce::Colour (0xff3a424d));
        g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 1.0f);
    }

    void styleSlider (juce::Slider& s, juce::Colour col, int boxW, int boxH)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, boxW, boxH);
        s.setColour (juce::Slider::rotarySliderFillColourId, col);
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
}

CombMutateEditor::CombMutateEditor (CombMutateProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];
        const auto& sp = knobSpecs[i];
        const auto col = secCol[sp.sec];

        const int boxW = (i == 13 || i == 14) ? 72 : (i == 15 || i == 16) ? 50 : 84;
        styleSlider (k.slider, col, boxW, 16);
        k.slider.getProperties().set ("bipolar", sp.bipolar);
        k.slider.setTooltip (sp.tip);
        addAndMakeVisible (k.slider);

        k.label.setText (sp.name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        k.label.setColour (juce::Label::textColourId, juce::Colours::white);
        k.label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.label);

        k.hint.setJustificationType (juce::Justification::centred);
        k.hint.setFont (juce::FontOptions (10.5f));
        k.hint.setColour (juce::Label::textColourId, col.withAlpha (0.85f));
        k.hint.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.hint);

        k.attachment = std::make_unique<Apvts::SliderAttachment> (proc.apvts, sp.id, k.slider);
    }

    for (size_t i = 0; i < modKnobs.size(); ++i)
    {
        auto& k = modKnobs[i];

        styleSlider (k.slider, secCol[7], 46, 13);
        k.slider.getProperties().set ("bipolar", i < 13);
        k.slider.setTooltip (i == 13 ? juce::String ("Mod Range: Gesamtstaerke aller Mod-Bus-Regler. Klein stellen fuer feine Modulation, ganz rechts voller Hub.")
                                     : juce::String ("Mod-Bus: Huellkurve des Ausgangs wirkt auf ") + modSpecs[i].name
                                           + ". Mitte = aus, links negativ, rechts positiv, um die Mitte besonders fein.");
        addAndMakeVisible (k.slider);

        k.label.setText (modSpecs[i].name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (juce::FontOptions (11.0f));
        k.label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        k.label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<Apvts::SliderAttachment> (proc.apvts, modSpecs[i].id, k.slider);
    }

    for (size_t i = 0; i < toggles.size(); ++i)
    {
        auto& t = toggles[i];
        t.button.setButtonText (toggleSpecs[i].name);
        t.button.setClickingTogglesState (true);
        t.button.setTooltip (toggleSpecs[i].tip);
        const auto col = i == 2 || i == 3 ? secCol[6] : (i < 2 ? secCol[0] : secCol[5]);
        t.button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a1e24));
        t.button.setColour (juce::TextButton::buttonOnColourId, col);
        t.button.setColour (juce::TextButton::textColourOffId, juce::Colours::lightgrey);
        t.button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff101317));
        addAndMakeVisible (t.button);
        t.attachment = std::make_unique<Apvts::ButtonAttachment> (proc.apvts, toggleSpecs[i].id, t.button);
    }

    // Clock BPM (nur im Clock-Modus ohne Host Sync wirksam)
    bpmSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    bpmSlider.setColour (juce::Slider::trackColourId, secCol[0]);
    bpmSlider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    bpmSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    bpmSlider.setTooltip ("Tempo fuer den Clock-Modus, wenn Host Sync aus ist.");
    addAndMakeVisible (bpmSlider);
    bpmAttachment = std::make_unique<Apvts::SliderAttachment> (proc.apvts, "bpm", bpmSlider);
    bpmLabel.setText ("BPM", juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    bpmLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (bpmLabel);

    auto makeSeg = [this] (std::unique_ptr<Segmented>& seg, const char* id, juce::StringArray names, int sec, const char* tip)
    {
        seg = std::make_unique<Segmented> (*proc.apvts.getParameter (id), std::move (names), secCol[sec]);
        seg->setTooltip (tip);
        addAndMakeVisible (*seg);
    };
    makeSeg (pitchModeSeg, "clockmode", { "Pitched", "Clocked" }, 0, "Pitched: der Kamm ist eine Note. Clocked: der Kamm folgt einer Teilung der Taktperiode.");
    makeSeg (quantSeg, "quant", { "Free", "Semi", "Oct" }, 0, "Pitch Quantize: frei, auf Halbtoene (im Clock-Modus: alle Teilungen) oder auf Oktaven (nur binaere Teilungen).");
    makeSeg (routeMutSeg, "routemut", { "PRE", "MID", "POST" }, 1, "Position der Mutation im Signalweg: PRE vor dem Kamm, MID in der Rueckkopplung, POST nach dem Kamm.");
    makeSeg (etchModeSeg, "etchmode", { "DJ", "Bank" }, 2, "Etch Mode: DJ-Filter oder 16-Band-Filterbank.");
    makeSeg (routeEtchSeg, "routeetch", { "PRE", "MID", "POST" }, 2, "Position von Etch im Signalweg: PRE, MID (in der Schleife) oder POST.");
    makeSeg (routeRevSeg, "routerev", { "PRE", "MID", "POST" }, 3, "Position des Halls im Signalweg: PRE, MID (in der Schleife) oder POST.");
    makeSeg (modModeSeg, "modmode", { "Regular", "Slewed", "Ping", "Gate", "Sidechain" }, 7, "Form der Huellkurve des Mod-Busses.");

    // Pitch-Regler: Anzeige haengt von Clock-Modus und Pitch Quantize ab (nach den Attachments setzen, sonst ueberschreiben sie es)
    knobs[0].slider.textFromValueFunction = [this] (double v) { return pitchText ((float) v); };
    knobs[0].slider.valueFromTextFunction = [this] (const juce::String& t) { return pitchFromText (t); };
    knobs[0].slider.updateText();

    knobs[17].hint.setText ("Target", juce::dontSendNotification);
    knobs[18].hint.setText ("Target", juce::dontSendNotification);
    knobs[19].hint.setText ("Output", juce::dontSendNotification);
    knobs[20].hint.setText ("All paths", juce::dontSendNotification);
    knobs[21].hint.setText ("All paths", juce::dontSendNotification);
    knobs[22].hint.setText ("Trigger", juce::dontSendNotification);
    knobs[23].hint.setText ("Target", juce::dontSendNotification);
    knobs[24].hint.setText ("All paths", juce::dontSendNotification);

    // Naturdaten: Quelle und Ziel als Auswahlfelder, eigene Aufnahme ueber "Load..."
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter ("natsrc")))
        natSrcBox.addItemList (c->choices, 1);
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter ("natdest")))
        natDestBox.addItemList (c->choices, 1);
    natSrcBox.setTooltip ("Quelle: zehn feste Naturdaten (rechnerisch nachgebildet und hoerbar gemacht) oder eine eigene Aufnahme.");
    natDestBox.setTooltip ("Ziel: Excite = Daten speisen den Kamm. Tune = Kamm folgt der Tonhoehe der Daten. Alle uebrigen Eintraege (Comb, Mutation, Pitch, Feed, Orbit, Matter, Ebb, Flow, Rend, Bind, Etch, Q, Melt, Seep, Leech, Mix, In Lvl, Out Lvl, Bank Clip, Rend + Bind, Ebb + Flow) = Huellkurve der Daten moduliert diesen Parameter; Amount und Range bestimmen den Hub. Trigger = jedes erkannte Ereignis (Blitz, Beben, Anschlag) loest einen Impuls im Kamm aus. Off = Daten nur beimischen.");
    addAndMakeVisible (natSrcBox);
    addAndMakeVisible (natDestBox);
    natSrcAtt = std::make_unique<Apvts::ComboBoxAttachment> (proc.apvts, "natsrc", natSrcBox);
    natDestAtt = std::make_unique<Apvts::ComboBoxAttachment> (proc.apvts, "natdest", natDestBox);

    // Ueberblendtiefe der Matrix: 0 % = harte Stufen, 100 % = stufenlos (wirkt nur bei eingeschaltetem Morph)
    auto setupFade = [this] (juce::Slider& s, std::unique_ptr<Apvts::SliderAttachment>& att, const char* id, const char* name, juce::Colour col)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 100, 20);
        s.setColour (juce::Slider::trackColourId, col.withAlpha (0.55f));
        s.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff1a1e24));
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setTooltip ("Ueberblendtiefe: 100 % = stufenlos ueberblenden, 0 % = harte Stufen, dazwischen eine schmale Ueberblendzone um die Mitte zwischen zwei Positionen. Wirkt nur, wenn der Morph-Schalter darueber an ist.");
        addAndMakeVisible (s);
        att = std::make_unique<Apvts::SliderAttachment> (proc.apvts, id, s);
        const juce::String label (name);
        s.textFromValueFunction = [label] (double v) { return label + "  " + juce::String (juce::roundToInt ((float) v * 100.0f)) + " %"; };
        s.updateText();
    };
    setupFade (combFadeSlider, combFadeAtt, "combfade", "Comb Fade", secCol[0]);
    setupFade (mutFadeSlider, mutFadeAtt, "mutfade", "Mutation Fade", secCol[1]);

    natLoadButton.setTooltip ("Eigene Aufnahme laden: Audiodatei (wav, aiff, flac, mp3, ogg) oder Textdatei mit Zahlenwerten (csv, txt, dat).");
    natLoadButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1a1e24));
    natLoadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load natural data (audio, CSV or TXT)", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.csv;*.txt;*.dat;*.tsv");
        juce::Component::SafePointer<CombMutateEditor> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            const auto err = safe->proc.loadNatureFile (f);
            safe->natFileLabel.setText (err.isEmpty() ? f.getFileName() : err, juce::dontSendNotification);
            if (err.isEmpty()) safe->setParam ("natsrc", (float) nd::numSources);   // auf "Own Recording" umschalten
        });
    };
    addAndMakeVisible (natLoadButton);

    natFileLabel.setFont (juce::FontOptions (11.5f));
    natFileLabel.setColour (juce::Label::textColourId, secCol[8]);
    natInfoLabel.setFont (juce::FontOptions (11.0f));
    natInfoLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
    natInfoLabel.setMinimumHorizontalScale (0.75f);
    addAndMakeVisible (natFileLabel);
    addAndMakeVisible (natInfoLabel);
    makeSeg (natPitchModeSeg, "natpitchmode", { "Varispeed", "Shifter" }, 8,
             "Pitch-Art fuer beide Naturdaten-Pitchregler. Varispeed: Tonhoehe und Tempo aendern sich zusammen (wie ein Band, exakte Tonhoehe). Shifter: Tonhoehe aendert sich, das Tempo bleibt; sehr reine Toene koennen um einige Hz abweichen.");

    // MIDI-Learn: jedem Bedienelement seinen Parameter zuordnen; Rechtsklick oeffnet das Menue
    for (size_t i = 0; i < knobs.size(); ++i)    learnTargets.push_back ({ &knobs[i].slider, knobSpecs[i].id });
    for (size_t i = 0; i < modKnobs.size(); ++i) learnTargets.push_back ({ &modKnobs[i].slider, modSpecs[i].id });
    for (size_t i = 0; i < toggles.size(); ++i)  learnTargets.push_back ({ &toggles[i].button, toggleSpecs[i].id });
    learnTargets.push_back ({ &bpmSlider, "bpm" });
    learnTargets.push_back ({ &combFadeSlider, "combfade" });
    learnTargets.push_back ({ &mutFadeSlider, "mutfade" });
    learnTargets.push_back ({ pitchModeSeg.get(), "clockmode" });
    learnTargets.push_back ({ quantSeg.get(), "quant" });
    learnTargets.push_back ({ routeMutSeg.get(), "routemut" });
    learnTargets.push_back ({ etchModeSeg.get(), "etchmode" });
    learnTargets.push_back ({ routeEtchSeg.get(), "routeetch" });
    learnTargets.push_back ({ routeRevSeg.get(), "routerev" });
    learnTargets.push_back ({ modModeSeg.get(), "modmode" });
    learnTargets.push_back ({ natPitchModeSeg.get(), "natpitchmode" });
    learnTargets.push_back ({ &natSrcBox, "natsrc" });
    learnTargets.push_back ({ &natDestBox, "natdest" });

    watcher.onDown = [this] (const juce::MouseEvent& e)
    {
        if (e.mods.isPopupMenu()) showLearnMenu (e);
        else if (proc.getLearnIndex() >= 0) proc.cancelMidiLearn();     // ein Klick bricht MIDI-Learn ab
    };
    addMouseListener (&watcher, true);

    setSize (1120, 854);
    startTimerHz (30);
}

CombMutateEditor::~CombMutateEditor()
{
    removeMouseListener (&watcher);
    setLookAndFeel (nullptr);
}

void CombMutateEditor::resized()
{
    frames.clear();
    matrixBounds = { 64, 98, 351, 351 };

    // Anordnung wie auf dem Serratus-Panel, fuenf Spalten:
    //   Etch/Q | Matter, Ebb, Flow (COMB) | In Lvl, Mix, Pitch, Feed, Orbit | Leech, Rend, Bind (DIST) | Melt/Seep
    const int colX[5] = { 440, 558, 694, 862, 998 };
    const int colW[5] = { 118, 136, 168, 136, 118 };
    const int rowY[5] = { 16, 120, 272, 390, 512 };

    auto cellOf = [&] (int c, int r, int pad)
    {
        return juce::Rectangle<int> (colX[c] + 6, rowY[r] + pad, colW[c] - 12, rowY[r + 1] - rowY[r] - pad - 2);
    };
    auto frameOf = [&] (int c, int r0, int r1)
    {
        return juce::Rectangle<int> (colX[c] + 2, rowY[r0] + 2, colW[c] - 4, rowY[r1 + 1] - rowY[r0] - 4);
    };
    auto placeKnob = [] (Knob& k, juce::Rectangle<int> cell)
    {
        k.label.setBounds (cell.removeFromTop (16));
        k.hint.setBounds (cell.removeFromTop (13));
        k.slider.setBounds (cell);
    };

    frames.push_back ({ frameOf (0, 0, 2), "ETCH", 2 });
    frames.push_back ({ frameOf (1, 0, 3), "COMB", 0 });
    frames.push_back ({ frameOf (2, 0, 3), "PITCH / FEED / ORBIT", 0 });
    frames.push_back ({ frameOf (3, 0, 0), "LEECH", 4 });
    frames.push_back ({ frameOf (3, 1, 3), "DIST  -  Mutation", 1 });
    frames.push_back ({ frameOf (4, 0, 2), "REVERB", 3 });
    frames.push_back ({ frameOf (0, 3, 3), "FREEZE", 6 });
    frames.push_back ({ frameOf (4, 3, 3), "OUT", 5 });

    // Spalte 0: Etch (Routing und Modus oben, dann Etch und Q)
    routeEtchSeg->setBounds (colX[0] + 6, rowY[0] + 22, colW[0] - 12, 22);
    etchModeSeg->setBounds (colX[0] + 6, rowY[0] + 50, colW[0] - 12, 22);
    placeKnob (knobs[8], cellOf (0, 1, 0));
    placeKnob (knobs[9], cellOf (0, 2, 0));

    // Spalte 1: Matter, Ebb, Flow
    placeKnob (knobs[3], cellOf (1, 0, 18));
    placeKnob (knobs[4], cellOf (1, 1, 0));
    placeKnob (knobs[5], cellOf (1, 3, 0));
    combTitleArea = { colX[1] + 6, rowY[2] + 40, colW[1] - 12, 30 };

    // Spalte 2: In Lvl und Mix oben, Pitch gross, darunter Feed und Orbit
    {
        auto top = cellOf (2, 0, 18);
        placeKnob (knobs[13], top.removeFromLeft (top.getWidth() / 2));
        placeKnob (knobs[14], top);
    }
    placeKnob (knobs[0], cellOf (2, 1, 0));
    placeKnob (knobs[1], cellOf (2, 2, 0));
    placeKnob (knobs[2], cellOf (2, 3, 0));

    // Spalte 3: Leech, Rend, Bind (DIST) mit Routing der Mutation zwischen Rend und Bind
    placeKnob (knobs[12], cellOf (3, 0, 18));
    placeKnob (knobs[6], cellOf (3, 1, 0));
    placeKnob (knobs[7], cellOf (3, 3, 0));
    distTitleArea = { colX[3] + 6, rowY[2] + 18, colW[3] - 12, 30 };
    routeMutSeg->setBounds (colX[3] + 6, rowY[2] + 62, colW[3] - 12, 22);

    // Spalte 4: Melt, Seep mit Routing des Halls; unten Out Lvl und Bank Clip
    routeRevSeg->setBounds (colX[4] + 6, rowY[0] + 22, colW[4] - 12, 22);
    placeKnob (knobs[10], cellOf (4, 1, 0));
    placeKnob (knobs[11], cellOf (4, 2, 0));
    {
        auto out = cellOf (4, 3, 18);
        placeKnob (knobs[15], out.removeFromLeft (out.getWidth() / 2));
        placeKnob (knobs[16], out);
    }

    // Freeze
    toggles[2].button.setBounds (colX[0] + 6, rowY[3] + 22, colW[0] - 12, 34);
    toggles[3].button.setBounds (colX[0] + 6, rowY[3] + 60, colW[0] - 12, 24);
    toggles[4].button.setBounds (colX[0] + 6, rowY[3] + 88, colW[0] - 12, 24);

    // LED-Anzeigen: In, Out, Mod-Huellkurve, Leech, Freeze, Takt (Beschriftung links neben der LED)
    leds.clear();
    leds.push_back ({ { (float) (colX[2] + colW[2] - 18), (float) (rowY[0] + 11) }, 0, "IN" });
    leds.push_back ({ { (float) (colX[4] + colW[4] - 18), (float) (rowY[3] + 11) }, 1, "OUT" });
    leds.push_back ({ { 790.0f, 536.0f }, 2, "ENV" });
    leds.push_back ({ { (float) (colX[3] + colW[3] - 18), (float) (rowY[0] + 11) }, 3, "ACT" });
    leds.push_back ({ { (float) (colX[0] + colW[0] - 18), (float) (rowY[3] + 11) }, 4, "ON" });
    leds.push_back ({ { 24.0f + 392.0f - 18.0f, 566.0f + 11.0f }, 5, "CLK" });

    // Mod-Bus
    {
        const juce::Rectangle<int> f (440, 522, 676, 134);
        frames.push_back ({ f, "MOD BUS  -  Huellkurve des Ausgangs, Range = Gesamtstaerke", 7 });
        modModeSeg->setBounds (f.getRight() - 8 - 300, f.getY() + 4, 300, 20);
        for (size_t i = 0; i < modKnobs.size(); ++i)
        {
            juce::Rectangle<int> m (f.getX() + 8 + (int) i * 47, f.getY() + 30, 47, 98);
            modKnobs[i].label.setBounds (m.removeFromTop (14));
            modKnobs[i].slider.setBounds (m);
        }
    }

    // Naturdaten: Quelle, Ziel, Laden und fuenf Regler (Ziel: Amount, Drive Pitch; Ausgang: Mix, Mix Pitch, Mix Shift)
    {
        const juce::Rectangle<int> f (24, 666, 1092, 178);
        frames.push_back ({ f, "NATURE  -  Naturdaten als Anregung, Modulation oder Beimischung", 8 });
        natCaptionSrc = { f.getX() + 12, f.getY() + 22 };
        natCaptionDst = { f.getX() + 12, f.getY() + 66 };
        natSrcBox.setBounds (f.getX() + 12, f.getY() + 36, 232, 26);
        natLoadButton.setBounds (f.getX() + 252, f.getY() + 36, 84, 26);
        natDestBox.setBounds (f.getX() + 12, f.getY() + 80, 232, 26);
        natPitchModeSeg->setBounds (f.getX() + 12, f.getY() + 112, 232, 22);
        natFileLabel.setBounds (f.getX() + 12, f.getY() + 138, 324, 16);
        natInfoLabel.setBounds (f.getX() + 12, f.getY() + 154, 324, 18);
        // Reihenfolge: Ziel (Amount, Range, Drive Pitch, Sens), alle Wege (Pitch, Shift, Speed), Ausgang (Nat Mix)
        const size_t order[8] = { 17, 23, 18, 22, 20, 21, 24, 19 };
        for (size_t i = 0; i < 8; ++i)
            placeKnob (knobs[order[i]], { f.getX() + 348 + (int) i * 92, f.getY() + 20, 92, 150 });
    }

    // Links unter der Matrix: Morph-Schalter, darunter Pitch-Modus und Clock
    toggles[0].button.setBounds (64, 506, 170, 24);
    toggles[1].button.setBounds (245, 506, 170, 24);
    combFadeSlider.setBounds (64, 534, 170, 22);
    mutFadeSlider.setBounds (245, 534, 170, 22);
    {
        const juce::Rectangle<int> f (24, 566, 392, 90);
        frames.push_back ({ f, "PITCH MODE  -  CLOCK", 0 });
        pitchModeSeg->setBounds (f.getX() + 12, f.getY() + 20, 170, 24);
        quantSeg->setBounds (f.getX() + 190, f.getY() + 20, 190, 24);
        toggles[5].button.setBounds (f.getX() + 12, f.getY() + 54, 100, 28);
        bpmLabel.setBounds (f.getX() + 122, f.getY() + 54, 34, 28);
        bpmSlider.setBounds (f.getX() + 156, f.getY() + 54, 228, 28);
    }
}

void CombMutateEditor::timerCallback()
{
    updateLabels();
    repaint (juce::Rectangle<int> (matrixBounds).expanded (60, 70));
    if (proc.getMidiEventCount() != lastMidiShown) { lastMidiShown = proc.getMidiEventCount(); repaint (24, 58, 400, 14); }

    // LED-Anzeigen aktualisieren
    {
        auto getp = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        auto peak = [] (float& s, float v) { s = std::max (std::min (1.0f, v * 1.4f), s * 0.88f); if (s < 0.01f) s = 0.0f; };
        peak (ledLevel[0], proc.getLedIn());
        peak (ledLevel[1], proc.getLedOut());
        ledLevel[2] += 0.4f * (proc.getLedMod() - ledLevel[2]);
        ledLevel[3] += 0.3f * (proc.getLedLeech() - ledLevel[3]);
        ledLevel[4] = getp ("freeze") >= 0.5f ? 1.0f : 0.0f;
        const int ct = proc.getClockTicks();
        if (ct != lastClockTicks) { lastClockTicks = ct; ledLevel[5] = getp ("clockmode") >= 0.5f ? 1.0f : 0.0f; }
        else ledLevel[5] *= 0.8f;
        combShown = proc.getCombPosShown();
        mutShown = proc.getMutPosShown();
        for (const auto& l : leds)
            repaint ((int) l.pos.x - 40, (int) l.pos.y - 10, 56, 20);
        if (proc.getLearnIndex() >= 0)
            repaint();
    }

    // Anzeige fuer erkannte Ereignisse der Naturdaten: leuchtet beim Ereignis auf und klingt aus
    const int ec = proc.getNatureEventCount();
    const float before = eventGlow;
    if (ec != lastEventCount) { lastEventCount = ec; eventGlow = 1.0f; }
    else eventGlow *= 0.82f;
    if (eventGlow < 0.02f) eventGlow = 0.0f;
    const float mvBefore = modShown;
    modShown += 0.4f * (proc.getNatureModValue() - modShown);
    if (std::abs (modShown) < 0.01f) modShown = 0.0f;
    if (eventGlow != before || modShown != mvBefore)
        repaint (natCaptionDst.x + 84, natCaptionDst.y - 2, 230, 18);
}

// Bei eingefrorener Schleife mit sichtbarer Edit-Seite steuern fuenf Regler die Schleife;
// Ebb/Flow und Rend/Bind zeigen darunter, was sie beim gerade gewaehlten Kamm bzw. der Mutation bewirken
void CombMutateEditor::updateLabels()
{
    auto get = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const bool edit  = get ("freeze") >= 0.5f && get ("freezeedit") >= 0.5f;
    const bool clock = get ("clockmode") >= 0.5f;
    const bool host  = get ("hostsync") >= 0.5f;
    const int quant  = (int) get ("quant");
    const int ci = juce::jlimit (0, 8, (int) std::lround (get ("comb")));
    const int mi = juce::jlimit (0, 8, (int) std::lround (get ("mutation")));

    // Naturdaten: Beschreibung der Quelle und Dateiname der eigenen Aufnahme
    {
        const int src = juce::jlimit (0, nd::numSources, (int) get ("natsrc"));
        const bool ready = src >= nd::numSources || proc.isNatureSourceReady (src);
        const juce::String file = proc.getNatureFileName();
        if (src != lastNatSrc || ready != lastNatReady || file != lastNatFile)
        {
            lastNatSrc = src;
            lastNatReady = ready;
            lastNatFile = file;
            if (src < nd::numSources)
            {
                natInfoLabel.setText (ready ? juce::String (nd::sourceInfo (src)) : juce::String ("Wird berechnet ..."), juce::dontSendNotification);
                natFileLabel.setText ("Feste Quelle, hoerbar gemacht (Pitch 0 = Grundlage)", juce::dontSendNotification);
            }
            else
            {
                natInfoLabel.setText ("Eigene Aufnahme: Audio oder Zahlenwerte (csv/txt). Wird als Loop abgespielt.", juce::dontSendNotification);
                natFileLabel.setText (file.isEmpty() ? juce::String ("Noch keine Datei geladen - 'Load...' druecken") : file, juce::dontSendNotification);
            }
        }
    }

    if (edit == lastEdit && clock == lastClock && host == lastHost && quant == lastQuant && ci == lastCombIdx && mi == lastMutIdx)
        return;

    lastEdit = edit;
    lastClock = clock;
    lastHost = host;
    lastQuant = quant;
    lastCombIdx = ci;
    lastMutIdx = mi;

    knobs[0].slider.updateText();
    quantSeg->setLabels (clock ? juce::StringArray { "Free", "Div", "Oct" } : juce::StringArray { "Free", "Semi", "Oct" });
    bpmSlider.setEnabled (clock && ! host);
    bpmLabel.setEnabled (clock && ! host);

    knobs[0].label.setText (edit ? "Jog" : (clock ? "Clock Ratio" : "Pitch"), juce::dontSendNotification);
    knobs[4].label.setText (edit ? "Varispeed" : "Ebb", juce::dontSendNotification);
    knobs[5].label.setText (edit ? "Detune" : "Flow", juce::dontSendNotification);
    knobs[6].label.setText (edit ? "Wander / Mosaic" : "Rend", juce::dontSendNotification);
    knobs[7].label.setText (edit ? "Rot / Sustain" : "Bind", juce::dontSendNotification);

    knobs[4].hint.setText (edit ? "" : ebbHint[ci], juce::dontSendNotification);
    knobs[5].hint.setText (edit ? "" : flowHint[ci], juce::dontSendNotification);
    knobs[6].hint.setText (edit ? "" : rendHint[mi], juce::dontSendNotification);
    knobs[7].hint.setText (edit ? "" : bindHint[mi], juce::dontSendNotification);
}

juce::String CombMutateEditor::pitchText (float v) const
{
    auto get = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };

    // Freeze-Edit: der Regler ist Jog (Position in der Schleife)
    if (get ("freeze") >= 0.5f && get ("freezeedit") >= 0.5f)
        return juce::String (juce::roundToInt (v * 10.0f)) + " %";

    const int q = (int) get ("quant");
    const bool clock = get ("clockmode") >= 0.5f;
    const float x = CombMutateProcessor::quantisePitch (v, q, clock);

    if (clock)   // Teilung der Taktperiode
    {
        const int i = juce::roundToInt (x);
        if (i >= 0 && i <= 9 && std::abs (x - (float) i) < 0.06f)
            return clockNames[i];
        const float beats = CombMutateProcessor::clockBeats (x);   // zwischen den Rasterpunkten: Laenge in Vierteln bzw. Takten
        return beats >= 4.0f ? juce::String (beats / 4.0f, 2) + " bars" : juce::String (beats, 2) + " beat";
    }

    const float hz = cm::pitchToHz (x);
    if (q == 0)
        return hz < 100.0f ? juce::String (hz, 2) + " Hz" : juce::String (hz, 1) + " Hz";

    const juce::String hzText = (hz < 10.0f ? juce::String (hz, 2) : hz < 100.0f ? juce::String (hz, 1) : juce::String (juce::roundToInt (hz))) + " Hz";

    // Pitch 0 entspricht C-3 (MIDI -36), jede Oktave 12 Halbtoene; 7 = C3 (130,8 Hz)
    const int midi = juce::roundToInt (-36.0f + 12.0f * x);
    const juce::String note = juce::String (noteNames[((midi % 12) + 12) % 12]) + juce::String ((int) std::floor ((double) midi / 12.0) - 1);
    if (q == 2)
        return "Oct " + juce::String (juce::roundToInt (x)) + " (" + note + ")";
    return note + "  " + hzText;
}

double CombMutateEditor::pitchFromText (const juce::String& t) const
{
    auto get = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const juce::String s = t.trim().toLowerCase();
    if (s.isEmpty()) return 0.0;

    if (get ("freeze") >= 0.5f && get ("freezeedit") >= 0.5f)
        return juce::jlimit (0.0, 10.0, s.getDoubleValue() / 10.0);

    for (int i = 0; i < 10; ++i)
        if (s.startsWith (juce::String (clockNames[i]).toLowerCase())) return (double) i;

    if (s.endsWith ("hz"))
        return juce::jlimit (0.0, 10.0, std::log2 (juce::jmax (0.01, s.getDoubleValue()) / 1.0219));

    if (s.startsWith ("oct"))
        return juce::jlimit (0.0, 10.0, s.substring (3).getDoubleValue());

    // Notenname, z. B. c3, f#4, bb2
    if (s[0] >= 'a' && s[0] <= 'g')
    {
        static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };   // a b c d e f g
        int semi = base[s[0] - 'a'];
        int p = 1;
        if (p < s.length() && s[p] == '#') { ++semi; ++p; }
        else if (p < s.length() && s[p] == 'b' && p + 1 < s.length()) { --semi; ++p; }
        if (p < s.length() && (s[p] == '-' || juce::CharacterFunctions::isDigit (s[p])))
        {
            const int midi = (s.substring (p).getIntValue() + 1) * 12 + semi;
            return juce::jlimit (0.0, 10.0, ((double) midi + 36.0) / 12.0);
        }
    }
    return juce::jlimit (0.0, 10.0, s.getDoubleValue());
}

void CombMutateEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("COMB MUTATE", 24, 16, 300, 30, juce::Justification::centredLeft);

    g.setColour (juce::Colours::grey);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Matrix: klicken und ziehen (Kamm waagerecht, Mutation senkrecht)", 24, 40, 400, 14, juce::Justification::centredLeft);

    // Gruppen
    for (const auto& f : frames)
    {
        const auto r = f.r.toFloat();
        g.setColour (juce::Colour (0x0dffffff));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (secCol[f.sec].withAlpha (0.35f));
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        g.setColour (secCol[f.sec]);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (f.title, f.r.getX() + 10, f.r.getY() + 3, f.r.getWidth() - 20, 14, juce::Justification::centredLeft);
    }

    // Pegel-, Huellkurven-, Freeze- und Takt-LEDs
    for (const auto& l : leds)
    {
        juce::Colour col = secCol[5];
        float lv = ledLevel[(size_t) l.kind];
        if (l.kind == 0 || l.kind == 1)    // gruen, ab etwa -3 dB gelb, an der Grenze rot
            col = lv > 0.95f ? juce::Colour (0xffff4d4d) : lv > 0.7f ? juce::Colour (0xffe8d03d) : juce::Colour (0xff6fbf73);
        else if (l.kind == 2) col = secCol[7];
        else if (l.kind == 3) col = secCol[4];
        else if (l.kind == 4) col = secCol[6];
        else col = secCol[0];
        g.setColour (juce::Colours::grey);
        g.setFont (juce::FontOptions (9.5f));
        g.drawText (l.caption, (int) l.pos.x - 38, (int) l.pos.y - 6, 30, 12, juce::Justification::centredRight);
        drawLed (g, l.pos, 4.5f, col, lv);
    }

    g.setColour (secCol[8]);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText ("SOURCE", natCaptionSrc.x, natCaptionSrc.y, 120, 14, juce::Justification::centredLeft);
    g.drawText ("TARGET", natCaptionDst.x, natCaptionDst.y, 120, 14, juce::Justification::centredLeft);
    g.setColour (juce::Colours::grey);
    g.drawText ("EVENT", natCaptionDst.x + 92, natCaptionDst.y, 40, 14, juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff2a3038));
    g.fillEllipse ((float) (natCaptionDst.x + 140), (float) (natCaptionDst.y + 2), 10.0f, 10.0f);
    if (eventGlow > 0.0f)
    {
        g.setColour (secCol[8].withAlpha (eventGlow));
        g.fillEllipse ((float) (natCaptionDst.x + 140), (float) (natCaptionDst.y + 2), 10.0f, 10.0f);
    }

    // Anzeige der wirksamen Modulation (Mitte = 0): zeigt, ob und wie stark die Daten das gewaehlte Ziel gerade bewegen
    {
        const float bx2 = (float) (natCaptionDst.x + 190), by2 = (float) (natCaptionDst.y + 2), bw = 70.0f, bh = 10.0f;
        g.setColour (juce::Colours::grey);
        g.drawText ("MOD", natCaptionDst.x + 160, natCaptionDst.y, 30, 14, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff2a3038));
        g.fillRect (bx2, by2, bw, bh);
        g.setColour (secCol[8]);
        const float mid = bx2 + bw * 0.5f, len = modShown * bw * 0.5f;
        g.fillRect (juce::jmin (mid, mid + len), by2, std::abs (len), bh);
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillRect (mid - 0.5f, by2, 1.0f, bh);
    }

    // Grosse Beschriftung wie auf dem Panel
    g.setFont (juce::FontOptions (24.0f, juce::Font::bold | juce::Font::italic));
    g.setColour (secCol[0].withAlpha (0.55f));
    g.drawText ("COMB", combTitleArea, juce::Justification::centred);
    g.setColour (secCol[1].withAlpha (0.55f));
    g.drawText ("DIST", distTitleArea, juce::Justification::centred);

    // Matrix
    const float comb = proc.apvts.getRawParameterValue ("comb")->load();
    const float mut  = proc.apvts.getRawParameterValue ("mutation")->load();
    const int ci = juce::jlimit (0, 8, (int) std::lround (comb));
    const int mi = juce::jlimit (0, 8, (int) std::lround (mut));

    const float cell = (float) matrixBounds.getWidth() / 9.0f;
    const float bx = (float) matrixBounds.getX(), by = (float) matrixBounds.getY();

    // Achsentitel: oben Comb (X), links Mutation (Y)
    g.setColour (secCol[0]);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("COMB  ->", matrixBounds.getX(), matrixBounds.getY() - 40, matrixBounds.getWidth(), 14, juce::Justification::centred);

    g.setColour (secCol[1]);
    {
        const float tx = (float) matrixBounds.getX() - 50.0f, ty = (float) matrixBounds.getCentreY();
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, tx, ty));
        g.drawText ("MUTATION  ->", (int) tx - 70, (int) ty - 7, 140, 14, juce::Justification::centred);
        g.restoreState();
    }

    // Roemische Zahlen an beiden Achsen, aktive Zeile und Spalte hervorgehoben
    for (int i = 0; i < 9; ++i)
    {
        g.setColour (i == ci ? secCol[0] : juce::Colours::grey);
        g.setFont (juce::FontOptions (12.0f, i == ci ? juce::Font::bold : juce::Font::plain));
        g.drawText (roman[i], (int) (bx + (float) i * cell), matrixBounds.getY() - 22, (int) cell, 16, juce::Justification::centred);

        g.setColour (i == mi ? secCol[1] : juce::Colours::grey);
        g.setFont (juce::FontOptions (12.0f, i == mi ? juce::Font::bold : juce::Font::plain));
        g.drawText (roman[i], matrixBounds.getX() - 34, (int) (by + (float) i * cell), 28, (int) cell, juce::Justification::centredRight);
    }

    // Ring-LEDs wie am Original: die aktiven Kaemme und Mutationen leuchten, beim Ueberblenden anteilig
    for (int i = 0; i < 9; ++i)
    {
        drawLed (g, { bx + ((float) i + 0.5f) * cell, (float) matrixBounds.getY() - 2.5f }, 3.0f, secCol[0], std::max (0.0f, 1.0f - std::abs (combShown - (float) i)));
        drawLed (g, { (float) matrixBounds.getX() - 3.5f, by + ((float) i + 0.5f) * cell }, 3.0f, secCol[1], std::max (0.0f, 1.0f - std::abs (mutShown - (float) i)));
    }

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

    g.setColour (secCol[0]);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText (juce::String ("Comb:  ") + cm::combName (ci), matrixBounds.getX(), matrixBounds.getBottom() + 10,
                matrixBounds.getWidth(), 20, juce::Justification::centred);
    g.setColour (secCol[1]);
    g.drawText (juce::String ("Mutation:  ") + cm::mutationName (mi), matrixBounds.getX(), matrixBounds.getBottom() + 32,
                matrixBounds.getWidth(), 20, juce::Justification::centred);


    // MIDI-Monitor: zeigt die zuletzt im Plugin angekommene MIDI-Nachricht (kommt nichts an, muss der Host MIDI zum Plugin leiten)
    {
        const int n = proc.getMidiEventCount();
        const int p = proc.getLastMidiPacked();
        juce::String t = "MIDI-Eingang: ";
        if (n == 0) t << "noch nichts empfangen";
        else
        {
            const int type = (p >> 24) & 0xff, ch = (p >> 16) & 0xff, num = (p >> 8) & 0xff, val = p & 0xff;
            if (type == 1)      t << "CC " << num << " = " << val << "  (Kanal " << ch << ")";
            else if (type == 2) t << "Note " << num << " an  (Kanal " << ch << ")";
            else if (type == 5) t << "Note " << num << " aus  (Kanal " << ch << ")";
            else if (type == 3) t << "Pitchbend  (Kanal " << ch << ")";
            else                t << "andere Nachricht";
            t << "   [" << n << "]";
        }
        g.setColour (n == 0 ? juce::Colour (0xff7a828c) : juce::Colour (0xff7bd88f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (t, 24, 58, 400, 14, juce::Justification::centredLeft);
    }

    // MIDI-Learn aktiv: Ziel rot umrahmen und Hinweis zeigen
    const auto learnId = proc.getLearnParamId();
    if (learnId.isNotEmpty())
    {
        const float pulse = 0.5f + 0.5f * std::sin ((float) juce::Time::getMillisecondCounter() * 0.012f);
        juce::Rectangle<int> r;
        for (const auto& t : learnTargets)
            if (t.second == learnId) r = t.first->getBounds();
        if (r.isEmpty() && (learnId == "comb" || learnId == "mutation")) r = matrixBounds;
        g.setColour (juce::Colour (0xffff4d4d).withAlpha (0.4f + 0.6f * pulse));
        g.drawRoundedRectangle (r.toFloat().expanded (3.0f), 6.0f, 2.0f);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText ("MIDI LEARN: Controller bewegen (Klick = Abbruch)", 190, 20, 240, 14, juce::Justification::centredLeft);
    }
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

void CombMutateEditor::showLearnMenu (const juce::MouseEvent& e)
{
    juce::String id;
    for (const auto& t : learnTargets)
        if (t.first == e.originalComponent || t.first->isParentOf (e.originalComponent))
        {
            id = t.second;
            break;
        }

    const bool inMatrix = id.isEmpty() && e.originalComponent == this && matrixBounds.contains (e.getPosition());
    if (id.isEmpty() && ! inMatrix)
        return;

    juce::PopupMenu m;
    if (inMatrix)
    {
        const int ccX = proc.getMidiCcFor ("comb"), ccY = proc.getMidiCcFor ("mutation");
        m.addItem (1, "MIDI Learn: Comb (Matrix X)" + (ccX >= 0 ? juce::String ("   [CC ") + juce::String (ccX) + "]" : juce::String()));
        m.addItem (2, "MIDI Learn: Mutation (Matrix Y)" + (ccY >= 0 ? juce::String ("   [CC ") + juce::String (ccY) + "]" : juce::String()));
        m.addItem (3, "Clear mapping: Comb", ccX >= 0);
        m.addItem (4, "Clear mapping: Mutation", ccY >= 0);
    }
    else
    {
        const int cc = proc.getMidiCcFor (id);
        m.addItem (1, "MIDI Learn" + (cc >= 0 ? juce::String ("   [CC ") + juce::String (cc) + "]" : juce::String()));
        m.addItem (3, "Clear MIDI mapping", cc >= 0);
    }
    m.addSeparator();
    m.addItem (9, "Clear all MIDI mappings");

    juce::Component::SafePointer<CombMutateEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, id, inMatrix] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (r == 9) { p.clearAllMidiMappings(); return; }
        if (inMatrix)
        {
            if (r == 1) p.startMidiLearn ("comb");
            else if (r == 2) p.startMidiLearn ("mutation");
            else if (r == 3) p.clearMidiMapping ("comb");
            else if (r == 4) p.clearMidiMapping ("mutation");
        }
        else
        {
            if (r == 1) p.startMidiLearn (id);
            else if (r == 3) p.clearMidiMapping (id);
        }
    });
}

void CombMutateEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! matrixBounds.contains (e.getPosition()))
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
