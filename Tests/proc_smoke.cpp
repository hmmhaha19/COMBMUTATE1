#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <xmmintrin.h>
#include <pmmintrin.h>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static const double SR = 48000.0;
static const int BS = 512;
static const double F0 = 1.0219 * 128.0;

static void setP (CombMutateProcessor& p, const char* id, float v) { auto* a = p.apvts.getRawParameterValue (id); if (!a) { std::printf ("unbekannter Parameter %s\n", id); std::exit (2); } a->store (v); }

static double goertzel (const std::vector<float>& v, size_t a, size_t b, double f)
{
    const double w = 2.0 * 3.14159265358979 * f / SR, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = a; i < b; ++i) { const double s = v[i] + c * s1 - s2; s2 = s1; s1 = s; }
    return std::sqrt ((s1 - s2 * std::cos (w)) * (s1 - s2 * std::cos (w)) + (s2 * std::sin (w)) * (s2 * std::sin (w))) / (double) (b - a) * 2.0;
}
static double rms (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) (b - a)); }

// Laeuft 'blocks' Bloecke; input(sampleIndex) liefert den Eingang; gibt den linken Ausgang zurueck
template <typename In>
static std::vector<float> run (CombMutateProcessor& p, int blocks, In input, long start = 0)
{
    std::vector<float> out;
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> buf (2, BS);
        for (int i = 0; i < BS; ++i) { const float v = input (start + (long) b * BS + i); buf.ch[0][(size_t) i] = v; buf.ch[1][(size_t) i] = v; }
        p.processBlock (buf, midi);
        out.insert (out.end(), buf.ch[0].begin(), buf.ch[0].end());
    }
    return out;
}

int main()
{
    _MM_SET_FLUSH_ZERO_MODE (_MM_FLUSH_ZERO_ON);
    auto sine = [] (long i) { return 0.4f * (float) std::sin (2.0 * 3.14159265358979 * F0 * (double) i / SR); };
    auto silence = [] (long) { return 0.0f; };

    std::printf ("[P1] Grundfunktion und Standardwerte\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        const auto o = run (p, 100, sine);
        bool fin = true; float pk = 0; for (float v : o) { fin = fin && std::isfinite (v); pk = std::max (pk, std::abs (v)); }
        std::printf ("  rms %.3f, Spitze %.3f\n", rms (o, 24000, o.size()), pk);
        CHECK (fin && pk <= 1.001f && rms (o, 24000, o.size()) > 0.05, "Ausgang ungueltig oder stumm");
        CHECK (p.apvts.getRawParameterValue ("pitch")->load() == 7.0f && p.apvts.getRawParameterValue ("freezeedit")->load() == 1.0f, "Standardwerte falsch");
        CHECK (p.apvts.getRawParameterValue ("leech") != nullptr && p.apvts.getRawParameterValue ("freeze") != nullptr, "Parameter fehlen");
    }

    std::printf ("[P2] Freeze haelt den Ton\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        setP (p, "feed", 0.0f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f);
        auto a = run (p, 60, sine);
        setP (p, "freeze", 1.0f);
        auto b = run (p, 120, silence, 60L * BS);
        std::printf ("  vor Freeze rms %.3f; eingefroren (Eingang still) rms %.3f, f0-Linie %.3f\n", rms (a, 12000, a.size()), rms (b, 24000, b.size()), goertzel (b, 24000, b.size(), F0));
        CHECK (rms (b, 24000, b.size()) > 0.2 && goertzel (b, 24000, b.size(), F0) > 0.3, "Freeze haelt nicht");
        setP (p, "freeze", 0.0f);
        auto c = run (p, 60, silence, 180L * BS);
        CHECK (rms (c, 24000, c.size()) < 0.01, "nach dem Loslassen bleibt die Schleife haengen");
    }

    std::printf ("[P3] Freeze-Edit rastet die Kammwerte ein\n");
    {
        auto amp = [&] (bool editOn)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "feed", 0.3f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f); setP (p, "comb", 0.0f); setP (p, "ebb", 0.0f);
            setP (p, "freezeedit", editOn ? 1.0f : 0.0f);
            run (p, 60, sine);
            setP (p, "freeze", 1.0f);
            run (p, 10, silence, 60L * BS);
            setP (p, "pitch", 9.0f);                      // Regler weit bewegen
            const auto b = run (p, 100, silence, 70L * BS);
            return goertzel (b, 24000, b.size(), F0);
        };
        const double on = amp (true), off = amp (false);
        std::printf ("  f0-Linie nach Pitch-Bewegung: Edit an %.3f, Edit aus %.3f\n", on, off);
        CHECK (on > 1.5 * off, "Edit-Modus haelt die Kammtonhoehe nicht");
    }

    std::printf ("[P4] Leech veraendert den Klang und bleibt stabil\n");
    {
        auto go = [&] (float leech)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "leech", leech); setP (p, "feed", 0.5f); setP (p, "mix", 1.0f);
            return run (p, 2800, sine);                                   // ca. 30 s
        };
        const auto off = go (0.0f), chaos = go (-1.0f), organic = go (1.0f);
        bool fin = true; float pk = 0;
        for (auto* v : { &chaos, &organic }) for (float x : *v) { fin = fin && std::isfinite (x); pk = std::max (pk, std::abs (x)); }
        double d1 = 0, d2 = 0, ref = 0;
        for (size_t i = 960000; i < off.size(); ++i) { d1 += std::pow ((double) off[i] - chaos[i], 2); d2 += std::pow ((double) off[i] - organic[i], 2); ref += (double) off[i] * off[i]; }
        std::printf ("  relative Abweichung nach 20 s: chaotisch %.2f, organisch %.2f, Spitze %.3f\n", std::sqrt (d1 / ref), std::sqrt (d2 / ref), pk);
        CHECK (fin && pk <= 1.001f, "Leech macht den Ausgang ungueltig");
        CHECK (std::sqrt (d1 / ref) > 0.2 && std::sqrt (d2 / ref) > 0.2, "Leech veraendert den Klang nicht");
    }


    std::printf ("[P6] Etch-Filterbank und Aeolian ueber Parameter\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        CHECK (p.apvts.getRawParameterValue ("etchmode") != nullptr && p.apvts.getRawParameterValue ("aeolian") != nullptr, "Parameter etchmode/aeolian fehlen");
        CHECK (p.apvts.getRawParameterValue ("aeolian")->load() == 1.0f, "Aeolian ist nicht standardmaessig an");
        // Aeolian: bei Stille spielt sich der Kamm nach einer halben Sekunde selbst
        setP (p, "feed", 0.5f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f);
        const auto o = run (p, 250, silence);                       // ca. 2,7 s
        std::printf ("  Aeolian an: rms in der letzten Sekunde %.4f\n", rms (o, o.size() - 48000, o.size()));
        CHECK (rms (o, o.size() - 48000, o.size()) > 0.01, "Aeolian spielt sich nicht selbst");
        setP (p, "aeolian", 0.0f);
        const auto o2 = run (p, 250, silence, 250L * BS);
        CHECK (rms (o2, o2.size() - 24000, o2.size()) < 0.005, "Aeolian laesst sich nicht abschalten");

        // Filterbank: Etch-Modus schaltet das Filter um, Ausgang bleibt gueltig
        CombMutateProcessor q; q.prepareToPlay (SR, BS);
        setP (q, "etchmode", 1.0f); setP (q, "etch", 0.6f); setP (q, "q", 1.0f); setP (q, "aeolian", 0.0f); setP (q, "mix", 1.0f);
        std::mt19937 rngN (12); std::uniform_real_distribution<float> uN (-0.3f, 0.3f);
        const auto fb = run (q, 100, [&] (long) { return uN (rngN); });   // Breitband: eine Resonatorbank laesst Toene zwischen den Baendern bewusst nicht durch
        bool fin = true; float pk = 0; for (float v : fb) { fin = fin && std::isfinite (v); pk = std::max (pk, std::abs (v)); }
        CHECK (fin && pk <= 1.001f && rms (fb, 24000, fb.size()) > 0.01, "Filterbank-Ausgang ungueltig");
    }

    // Host-Tempo fuer den Clock-Modus
    struct FakeHost : juce::AudioPlayHead
    {
        double bpm = 120.0;
        juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.bpm = juce::Optional<double> (bpm); return juce::Optional<PositionInfo> (i); }
    };
    auto echoAt = [&] (CombMutateProcessor& p, int blocks, int expect)
    {
        auto o = run (p, blocks, [] (long i) { return i == 0 ? 1.0f : 0.0f; });
        int best = expect - 600; float pk = 0;
        for (int i = std::max (1, expect - 600); i < std::min ((int) o.size(), expect + 600); ++i) if (std::abs (o[(size_t) i]) > pk) { pk = std::abs (o[(size_t) i]); best = i; }
        return std::make_pair (best, pk);
    };
    auto clockProc = [&] (CombMutateProcessor& p, float pitch, int quant)
    {
        setP (p, "clockmode", 1.0f); setP (p, "pitch", pitch); setP (p, "quant", (float) quant);
        setP (p, "feed", 0.5f); setP (p, "mix", 1.0f); setP (p, "comb", 0.0f); setP (p, "ebb", 0.0f); setP (p, "rend", 0.0f);
        setP (p, "aeolian", 0.0f); setP (p, "matter", 0.0f); setP (p, "melt", 0.0f);
    };

    std::printf ("[P7] Clock-Modus mit Host-Tempo\n");
    {
        FakeHost host;
        {   // 120 BPM, Verhaeltnis x1 (Pitch 7): eine Viertelnote = 0,5 s
            CombMutateProcessor p; p.setPlayHead (&host); host.bpm = 120.0; p.prepareToPlay (SR, BS); clockProc (p, 7.0f, 0);
            const auto r = echoAt (p, 70, 24000);
            std::printf ("  120 BPM, x1: Echo bei Sample %d (Soll 24000), Hoehe %.3f\n", r.first, r.second);
            CHECK (std::abs (r.first - 24000) <= 4 && r.second > 0.05f, "Echo bei 120 BPM falsch");
        }
        {   // 90 BPM: 0,667 s
            CombMutateProcessor p; p.setPlayHead (&host); host.bpm = 90.0; p.prepareToPlay (SR, BS); clockProc (p, 7.0f, 0);
            const auto r = echoAt (p, 90, 32000);
            std::printf ("  90 BPM, x1: Echo bei Sample %d (Soll 32000)\n", r.first);
            CHECK (std::abs (r.first - 32000) <= 4 && r.second > 0.05f, "Echo bei 90 BPM falsch");
        }
        {   // x4 (Pitch 5) bei 120 BPM = 2 s
            CombMutateProcessor p; p.setPlayHead (&host); host.bpm = 120.0; p.prepareToPlay (SR, BS); clockProc (p, 5.0f, 0);
            const auto r = echoAt (p, 220, 96000);
            std::printf ("  120 BPM, x4: Echo bei Sample %d (Soll 96000)\n", r.first);
            CHECK (std::abs (r.first - 96000) <= 4 && r.second > 0.05f, "Echo bei x4 falsch");
        }
        {   // ohne Host: Parameter BPM
            CombMutateProcessor p; p.prepareToPlay (SR, BS); clockProc (p, 7.0f, 0); setP (p, "bpm", 100.0f);
            const auto r = echoAt (p, 70, 28800);
            std::printf ("  ohne Host, BPM-Parameter 100: Echo bei Sample %d (Soll 28800)\n", r.first);
            CHECK (std::abs (r.first - 28800) <= 4 && r.second > 0.05f, "Echo ohne Host falsch");
        }
        {   // Host Sync aus: der DAW-Wert (90 BPM) wird ignoriert, der Regler (100 BPM) gilt
            CombMutateProcessor p; p.setPlayHead (&host); host.bpm = 90.0; p.prepareToPlay (SR, BS); clockProc (p, 7.0f, 0);
            setP (p, "bpm", 100.0f); setP (p, "hostsync", 0.0f);
            const auto r = echoAt (p, 70, 28800);
            std::printf ("  Host Sync aus (Host 90, Regler 100 BPM): Echo bei Sample %d (Soll 28800)\n", r.first);
            CHECK (std::abs (r.first - 28800) <= 4 && r.second > 0.05f, "Host Sync aus ignoriert das Host-Tempo nicht");
            CombMutateProcessor q; q.setPlayHead (&host); host.bpm = 90.0; q.prepareToPlay (SR, BS); clockProc (q, 7.0f, 0);
            setP (q, "bpm", 100.0f);
            const auto r2 = echoAt (q, 90, 32000);
            CHECK (q.apvts.getRawParameterValue ("hostsync")->load() == 1.0f && std::abs (r2.first - 32000) <= 4, "Host Sync ist nicht standardmaessig an");
        }
        {   // Divisions rastet 7,4 auf x1 (24000), Free laesst es bei ca. 0,425 s
            CombMutateProcessor a, b; a.setPlayHead (&host); b.setPlayHead (&host); host.bpm = 120.0;
            a.prepareToPlay (SR, BS); b.prepareToPlay (SR, BS); clockProc (a, 7.4f, 1); clockProc (b, 7.4f, 0);
            const auto ra = echoAt (a, 70, 24000), rb = echoAt (b, 70, 20400);
            std::printf ("  Pitch 7,4: Divisions -> Echo bei %d (Soll 24000); Free -> Echo bei %d (Soll ca. 20400)\n", ra.first, rb.first);
            CHECK (std::abs (ra.first - 24000) <= 4, "Divisions rastet nicht auf das Verhaeltnis");
            CHECK (std::abs (rb.first - 20400) <= 300, "Free folgt dem Regler nicht stufenlos");
        }
    }

    std::printf ("[P8] Mod-Bus\n");
    {
        auto go = [&] (const char* dest, float amt, int mode)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "feed", 0.1f); setP (p, "mix", 1.0f); setP (p, "rend", 0.0f); setP (p, "aeolian", 0.0f);
            setP (p, "modmode", (float) mode); setP (p, dest, amt);
            return run (p, 200, sine);
        };
        const auto base = go ("m_feed", 0.0f, 0), withFeed = go ("m_feed", 0.6f, 0), withPitch = go ("m_pitch", 0.3f, 0), sidechain = go ("m_feed", 0.6f, 4);
        auto dev = [&] (const std::vector<float>& a, const std::vector<float>& b) { double d = 0, r = 0; for (size_t i = 24000; i < a.size(); ++i) { d += std::pow ((double) a[i] - b[i], 2); r += (double) a[i] * a[i]; } return std::sqrt (d / r); };
        bool fin = true; float pk = 0; for (auto* v : { &withFeed, &withPitch, &sidechain }) for (float x : *v) { fin = fin && std::isfinite (x); pk = std::max (pk, std::abs (x)); }
        std::printf ("  Abweichung zur Grundeinstellung: Mod>Feed %.2f, Mod>Pitch %.2f, Sidechain-Form %.2f, Spitze %.3f\n", dev (base, withFeed), dev (base, withPitch), dev (base, sidechain), pk);
        CHECK (fin && pk <= 1.001f, "Mod-Bus macht den Ausgang ungueltig");
        CHECK (dev (base, withFeed) > 0.1 && dev (base, withPitch) > 0.1, "Mod-Bus aendert den Klang nicht");
        CHECK (dev (withFeed, sidechain) > 0.1, "Formen Regular und Sidechain klingen gleich");
        const auto zero = go ("m_feed", 0.0f, 3);
        CHECK (dev (base, zero) < 1e-6, "Abschwaecher 0 veraendert den Klang");
    }

    std::printf ("[P9] Bank Clip ueber Parameter\n");
    {
        auto peak = [&] (float clip)
        {
            CombMutateProcessor p; p.prepareToPlay (SR, BS);
            setP (p, "etchmode", 1.0f); setP (p, "etch", 1.0f); setP (p, "q", 1.0f); setP (p, "feed", 0.0f); setP (p, "mix", 1.0f);
            setP (p, "rend", 0.0f); setP (p, "aeolian", 0.0f); setP (p, "bankclip", clip);
            const double fRes = 600.0 * std::pow (2.0, 0.5 * 10.0 / 12.0) * 1.015;
            const auto o = run (p, 120, [&] (long i) { return 0.1f * (float) std::sin (2.0 * 3.14159265358979 * fRes * (double) i / SR); });
            float pk = 0; for (size_t i = 24000; i < o.size(); ++i) pk = std::max (pk, std::abs (o[i]));
            return (double) pk;
        };
        const double a = peak (0.0f), b = peak (1.0f);
        std::printf ("  Spitze ohne Clip %.3f, mit Clip %.3f\n", a, b);
        CHECK (a > 0.2 && b < 0.11, "Bank Clip begrenzt nicht");
    }

    std::printf ("[P5] Rechenlast\n");
    {
        CombMutateProcessor p; p.prepareToPlay (SR, BS);
        setP (p, "comb", 4.5f); setP (p, "mutation", 4.5f); setP (p, "melt", 0.8f); setP (p, "etch", 0.5f); setP (p, "leech", 0.7f);
        setP (p, "routemut", 1.0f); setP (p, "routerev", 1.0f); setP (p, "routeetch", 1.0f);
        const auto t0 = std::chrono::steady_clock::now();
        run (p, 4700, sine);                                              // ca. 50 s
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  50 s Audio (alles MID, Leech an) in %.2f s -> %.1f %% eines Kerns\n", sec, 100.0 * sec / 50.0);
        CHECK (sec < 12.5, "zu langsam");
    }

    std::printf ("\n%s (%d Fehler)\n", failures == 0 ? "ALLE PROZESSOR-TESTS BESTANDEN" : "TESTS FEHLGESCHLAGEN", failures);
    return failures == 0 ? 0 : 1;
}
