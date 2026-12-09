#include "PluginProcessor.h"
#include <cstdio>
#include <xmmintrin.h>
#include <pmmintrin.h>

#if ! COMBMUTATE_SYNTH
 #error "Dieser Test gehoert zur Synth-Variante (-DCOMBMUTATE_SYNTH=1)"
#endif

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static const double SR = 48000.0;
static const int BS = 512;

static void setP (CombMutateProcessor& p, const char* id, float v) { auto* a = p.apvts.getRawParameterValue (id); if (!a) { std::printf ("unbekannter Parameter %s\n", id); std::exit (2); } a->store (v); }

static double goertzel (const std::vector<float>& v, size_t a, size_t b, double f)
{
    const double w = 2.0 * 3.14159265358979 * f / SR, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = a; i < b; ++i) { const double s = v[i] + c * s1 - s2; s2 = s1; s1 = s; }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return std::sqrt (re * re + im * im) / (double) (b - a) * 2.0;
}
static double rms (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) (b - a)); }

// Laeuft 'blocks' Bloecke ohne Eingang; midiAt (block) darf Ereignisse einfuegen
template <typename Midi>
static std::vector<float> run (CombMutateProcessor& p, int blocks, Midi midiAt, int firstBlock = 0)
{
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        midiAt (firstBlock + b, midi);
        juce::AudioBuffer<float> buf (2, BS);
        p.processBlock (buf, midi);
        out.insert (out.end(), buf.ch[0].begin(), buf.ch[0].end());
    }
    return out;
}
static auto noMidi = [] (int, juce::MidiBuffer&) {};

static double noteHz (int n) { return 440.0 * std::pow (2.0, (n - 69) / 12.0); }

int main()
{
    _MM_SET_FLUSH_ZERO_MODE (_MM_FLUSH_ZERO_ON);

    std::printf ("[S1] Synth-Grundzustand\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        CHECK (p.acceptsMidi(), "Synth muss MIDI annehmen");
        CHECK (p.apvts.getRawParameterValue ("exctype") && p.apvts.getRawParameterValue ("drone") && p.apvts.getRawParameterValue ("datatrig"), "Synth-Parameter fehlen");
        CHECK (p.apvts.getRawParameterValue ("aeolian")->load() == 0.0f, "Aeolian soll im Synth standardmaessig aus sein");
        const auto o = run (p, 100, noMidi);
        CHECK (rms (o, 0, o.size()) < 1e-6, "ohne Note muss der Synth stumm sein (rms %.6f)", rms (o, 0, o.size()));
    }

    std::printf ("[S2] Note stimmt den Kamm\n");
    {
        // Rauschen-Exciter in den Kamm: der Kamm hat bei der Notenfrequenz (und ihren Vielfachen) Resonanzen
        auto measure = [&] (int note)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "feed", 0.8f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f); setP (p, "exclevel", -12.0f);
            setP (p, "exctype", (float) cm::exImpulse); setP (p, "pitch", 7.0f);
            auto o = run (p, 120, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::on (note, 1.0f)); });
            const double f = noteHz (note);
            const double on = goertzel (o, 12000, o.size(), f), off = goertzel (o, 12000, o.size(), f * 1.41);
            std::printf ("  Note %d (%.1f Hz): Linie %.4f, daneben %.4f, rms %.4f\n", note, f, on, off, rms (o, 12000, o.size()));
            return on / std::max (off, 1e-9);
        };
        const double r48 = measure (48), r60 = measure (60), r72 = measure (72);
        CHECK (r48 > 3.0 && r60 > 3.0 && r72 > 3.0, "Notenlinie nicht dominant (%.1f %.1f %.1f)", r48, r60, r72);
    }

    std::printf ("[S3] Halten, Loslassen, Ausklingen\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        setP (p, "feed", 0.3f); setP (p, "mix", 1.0f); setP (p, "excrel", 0.2f); setP (p, "exctype", (float) cm::exNoise);
        auto held = run (p, 100, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::on (60, 0.9f)); });
        auto rel = run (p, 400, [&] (int b, juce::MidiBuffer& m) { if (b == 100) m.addEvent (juce::MidiMessage::off (60)); }, 100);
        std::printf ("  gehalten rms %.4f, 3 s nach Loslassen rms %.6f\n", rms (held, 12000, held.size()), rms (rel, rel.size() - 24000, rel.size()));
        CHECK (rms (held, 12000, held.size()) > 0.005, "gehaltene Note zu leise");
        CHECK (rms (rel, rel.size() - 24000, rel.size()) < 0.0005, "Note klingt nicht aus");
        bool fin = true; float pk = 0; for (float x : held) { fin = fin && std::isfinite (x); pk = std::max (pk, std::abs (x)); }
        for (float x : rel) { fin = fin && std::isfinite (x); pk = std::max (pk, std::abs (x)); }
        CHECK (fin && pk <= 1.001f, "Ausgang ungueltig (Spitze %.3f)", pk);
    }

    std::printf ("[S4] Letzte Note hat Vorrang, Pitch-Regler ist ein Versatz\n");
    {
        auto lineRatio = [&] (float pitchKnob, int note)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "feed", 0.8f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f); setP (p, "exctype", (float) cm::exImpulse); setP (p, "pitch", pitchKnob);
            auto o = run (p, 120, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::on (note, 1.0f)); });
            const double f = noteHz (note) * std::pow (2.0, pitchKnob - 7.0);
            return goertzel (o, 12000, o.size(), f) / std::max (goertzel (o, 12000, o.size(), f * 1.41), 1e-9);
        };
        const double a = lineRatio (7.0f, 60), b = lineRatio (8.0f, 60), c = lineRatio (6.0f, 60);
        std::printf ("  Note 60: Linie/Nachbar %.1f; Pitch +1 Oktave (523 Hz) %.1f; Pitch -1 Oktave (131 Hz) %.1f\n", a, b, c);
        CHECK (a > 3.0 && b > 3.0 && c > 3.0, "Pitch-Versatz verschiebt die Kammlinie nicht");

        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        setP (p, "feed", 0.8f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f); setP (p, "exctype", (float) cm::exImpulse);
        auto o = run (p, 120, [&] (int bl, juce::MidiBuffer& m) { if (bl == 0) { m.addEvent (juce::MidiMessage::on (48, 1.0f)); m.addEvent (juce::MidiMessage::on (60, 1.0f)); } });
        const double l60 = goertzel (o, 12000, o.size(), noteHz (60)), l48 = goertzel (o, 12000, o.size(), noteHz (48) * 1.41);
        CHECK (l60 > 3.0 * l48, "zwei Noten: die letzte hat keinen Vorrang");
    }

    std::printf ("[S5] Naturdaten im Synth: Sferics als Ausloeser, Data Amount moduliert\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        setP (p, "exctype", (float) cm::exImpulse); setP (p, "exclevel", -6.0f);
        setP (p, "datasrc", (float) cm::dsSferics); setP (p, "datatrig", 1.0f); setP (p, "feed", 0.3f); setP (p, "mix", 1.0f);
        const auto o = run (p, 1000, noMidi);       // ca. 10 s ohne Note
        std::printf ("  ohne Note, Sferics-Trigger an: rms %.4f\n", rms (o, 0, o.size()));
        CHECK (rms (o, 0, o.size()) > 1e-4, "Daten-Trigger loest den Exciter nicht aus");

        CombMutateProcessor q; q.prepareToPlay (SR, BS);
        setP (q, "exctype", (float) cm::exImpulse); setP (q, "datasrc", (float) cm::dsSferics); setP (q, "datatrig", 0.0f);
        const auto o2 = run (q, 1000, noMidi);
        CHECK (rms (o2, 0, o2.size()) < 1e-6, "ohne Daten-Trigger darf nichts klingen");

        auto withAmt = [&] (float amt)
        {
            CombMutateProcessor r; r.prepareToPlay (SR, BS);
            setP (r, "feed", 0.6f); setP (r, "mix", 1.0f); setP (r, "exctype", (float) cm::exNoise);
            setP (r, "datasrc", (float) cm::dsSchumann); setP (r, "dataamt", amt); setP (r, "m_pitch", 0.4f);
            return run (r, 1500, [&] (int b, juce::MidiBuffer& m) { if (b == 0) m.addEvent (juce::MidiMessage::on (60, 1.0f)); });
        };
        const auto z = withAmt (0.0f), d = withAmt (1.0f);
        double diff = 0; for (size_t i = 0; i < z.size(); ++i) diff += std::pow ((double) z[i] - d[i], 2);
        std::printf ("  Schumann-Drift auf Pitch: Abweichung %.3f (rms Referenz %.3f)\n", std::sqrt (diff / z.size()), rms (z, 0, z.size()));
        CHECK (std::sqrt (diff / z.size()) > 0.5 * rms (z, 0, z.size()), "Data Amount wirkt nicht hoerbar");
    }

    std::printf ("[S6] Alle Exciter-Typen stabil, Drone klingt ohne Note\n");
    {
        for (int t = 0; t < cm::numExc; ++t)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "exctype", (float) t); setP (p, "feed", 0.7f); setP (p, "mix", 1.0f); setP (p, "drone", 1.0f); setP (p, "exclevel", 0.0f);
            const auto o = run (p, 400, noMidi);
            bool fin = true; float pk = 0; for (float x : o) { fin = fin && std::isfinite (x); pk = std::max (pk, std::abs (x)); }
            std::printf ("  %-9s Drone: rms %.4f, Spitze %.3f\n", cm::excName (t), rms (o, 24000, o.size()), pk);
            CHECK (fin && pk <= 1.001f, "%s: Ausgang ungueltig", cm::excName (t));
            CHECK (rms (o, 24000, o.size()) > 1e-4, "%s: Drone bleibt stumm", cm::excName (t));
        }
    }

    std::printf (failures ? "\n%d Fehler\n" : "\nalle Synth-Tests bestanden\n", failures);
    return failures ? 1 : 0;
}
