// Tests fuer Source/NatureData.h (ohne JUCE): Datenquellen, Exciter, Notenspeicher
#include "NatureData.h"
#include <cstdio>
#include <vector>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static const float SR = 48000.0f;

struct Run { std::vector<float> v; int trigs = 0; float mn = 1e9f, mx = -1e9f; bool finite = true; double mean = 0, var = 0; };

static Run runSource (int src, float seconds, float rate, float dt = 0.0107f)
{
    cm::DataSource d;
    Run r;
    const int n = (int) (seconds / dt);
    for (int i = 0; i < n; ++i)
    {
        bool t = false;
        const float x = d.step (src, dt, rate, t);
        r.trigs += t ? 1 : 0;
        r.finite = r.finite && std::isfinite (x);
        r.mn = std::min (r.mn, x); r.mx = std::max (r.mx, x);
        r.v.push_back (x);
    }
    for (float x : r.v) r.mean += x;
    r.mean /= (double) r.v.size();
    for (float x : r.v) r.var += (x - r.mean) * (x - r.mean);
    r.var /= (double) r.v.size();
    return r;
}

static double goertzel (const std::vector<float>& v, size_t a, size_t b, double f)
{
    const double w = 2.0 * 3.14159265358979 * f / SR, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = a; i < b; ++i) { const double s = v[i] + c * s1 - s2; s2 = s1; s1 = s; }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return std::sqrt (re * re + im * im) / (double) (b - a) * 2.0;
}
static double rms (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) (b - a)); }

static std::vector<float> runExc (cm::Exciter& e, int type, float rel, bool drone, int samples)
{
    std::vector<float> o;
    o.reserve ((size_t) samples);
    for (int i = 0; i < samples; ++i) { float l, r; e.process (type, rel, drone, l, r); o.push_back (l); }
    return o;
}

int main()
{
    std::printf ("[D1] Datenquellen: endlich, im Wertebereich, bewegt\n");
    {
        for (int s = cm::dsSchumann; s <= cm::dsSeismic; ++s)
        {
            const auto r = runSource (s, 600.0f, 1.0f);
            const bool uni = (s == cm::dsWhistler || s == cm::dsSferics);
            std::printf ("  %-16s min %.2f max %.2f Varianz %.3f Ereignisse %d\n", cm::dataSrcName (s), r.mn, r.mx, r.var, r.trigs);
            CHECK (r.finite, "%s: nicht endlich", cm::dataSrcName (s));
            CHECK (r.mx <= 1.0f && r.mn >= (uni ? 0.0f : -1.0f) - 1e-4f, "%s: Wertebereich verletzt", cm::dataSrcName (s));
            CHECK (r.var > 0.01, "%s: bewegt sich kaum", cm::dataSrcName (s));
        }
        const auto off = runSource (cm::dsOff, 20.0f, 1.0f);
        CHECK (off.mx == 0.0f && off.mn == 0.0f && off.trigs == 0, "Off muss still sein");
    }

    std::printf ("[D2] Ereignisraten\n");
    {
        const auto sf = runSource (cm::dsSferics, 600.0f, 1.0f);
        const auto sf2 = runSource (cm::dsSferics, 600.0f, 2.0f);
        std::printf ("  Sferics in 600 s: %d (Rate 1), %d (Rate 2)\n", sf.trigs, sf2.trigs);
        CHECK (sf.trigs > 1200 && sf.trigs < 2400, "Sferics-Rate falsch");
        CHECK (sf2.trigs > 1.6 * sf.trigs, "Rate-Faktor wirkt nicht auf die Ereignisse");

        const auto wh = runSource (cm::dsWhistler, 600.0f, 1.0f);
        std::printf ("  Whistler in 600 s: %d\n", wh.trigs);
        CHECK (wh.trigs >= 60 && wh.trigs <= 125, "Whistler-Rate falsch");

        const auto so = runSource (cm::dsSolar, 600.0f, 1.0f);
        std::printf ("  Solar-Pulse in 600 s: %d (erwartet etwa 150)\n", so.trigs);
        CHECK (so.trigs >= 120 && so.trigs <= 180, "Solar-Pulsabstand falsch");

        const auto se = runSource (cm::dsSeismic, 600.0f, 1.0f);
        std::printf ("  Beben in 600 s: %d\n", se.trigs);
        CHECK (se.trigs >= 20 && se.trigs <= 50, "Beben-Rate falsch");
    }

    std::printf ("[D3] Whistler faellt nach dem Start\n");
    {
        cm::DataSource d;
        bool t = false;
        float prev = 0.0f; int falling = 0, total = 0; bool started = false;
        for (int i = 0; i < 20000 && total < 100; ++i)
        {
            const float x = d.step (cm::dsWhistler, 0.0107f, 1.0f, t);
            if (t) { started = true; total = 0; falling = 0; prev = x; continue; }
            if (started) { ++total; if (x <= prev + 1e-5f) ++falling; prev = x; }
        }
        std::printf ("  fallende Schritte nach dem Start: %d von %d\n", falling, total);
        CHECK (started && falling > 90, "Whistler-Kurve faellt nicht monoton");
    }

    std::printf ("[D4] Exciter\n");
    {
        cm::Exciter e; e.prepare (SR);
        // Rauschen: haelt, solange die Taste liegt, und klingt danach aus
        e.noteOn (1.0f);
        auto a = runExc (e, cm::exNoise, 0.1f, false, 24000);
        e.noteOff();
        auto b = runExc (e, cm::exNoise, 0.1f, false, 72000);
        std::printf ("  Rauschen: gehalten rms %.3f, 1,5 s nach Loslassen rms %.5f\n", rms (a, 4800, a.size()), rms (b, 48000, b.size()));
        CHECK (rms (a, 4800, a.size()) > 0.05, "Rauschen zu leise");
        CHECK (rms (b, 48000, b.size()) < 1e-3, "Rauschen klingt nicht aus");

        // Impuls: genau ein Ausschlag je Note
        cm::Exciter ei; ei.prepare (SR);
        ei.noteOn (0.8f);
        auto im = runExc (ei, cm::exImpulse, 0.1f, false, 24000);
        int nz = 0; for (float x : im) nz += (x != 0.0f);
        CHECK (nz == 1, "Impuls: %d Ausschlaege statt 1", nz);
        // Drone: zwei Impulse pro Sekunde
        cm::Exciter ed; ed.prepare (SR);
        auto dr = runExc (ed, cm::exImpulse, 0.1f, true, 5 * 48000);
        nz = 0; for (float x : dr) nz += (x != 0.0f);
        std::printf ("  Drone-Impulse in 5 s: %d\n", nz);
        CHECK (nz >= 8 && nz <= 12, "Drone-Impulsrate falsch");

        // Sferics: kurze Knacker, danach Stille
        cm::Exciter es; es.prepare (SR);
        es.noteOn (1.0f);
        auto sf = runExc (es, cm::exSferics, 0.5f, false, 48000);
        double pk = 0; for (float x : sf) pk = std::max (pk, (double) std::abs (x));
        std::printf ("  Sferics: Spitze %.3f, rms %.4f\n", pk, rms (sf, 0, sf.size()));
        CHECK (pk > 0.1 && rms (sf, 0, sf.size()) < 0.1, "Sferics sollten knacksen, nicht rauschen");

        // Whistler: Frequenz faellt (Nulldurchgaenge frueh gegen spaet)
        cm::Exciter ew; ew.prepare (SR);
        ew.noteOn (1.0f);
        auto wh = runExc (ew, cm::exWhistler, 0.5f, false, 48000);
        auto zc = [&] (size_t a, size_t b) { int c = 0; for (size_t i = a + 1; i < b; ++i) c += ((wh[i - 1] < 0) != (wh[i] < 0)); return c; };
        const int early = zc (200, 2600), late = zc (24000, 26400);
        std::printf ("  Whistler: Nulldurchgaenge frueh %d, spaet %d\n", early, late);
        CHECK (early > 3 * late && late > 0, "Whistler faellt nicht");

        // Seismik: tieffrequent
        cm::Exciter eq; eq.prepare (SR);
        eq.noteOn (1.0f);
        auto sq = runExc (eq, cm::exSeismic, 0.5f, false, 96000);
        const double lo = goertzel (sq, 24000, 96000, 40.0), hi = goertzel (sq, 24000, 96000, 4000.0);
        std::printf ("  Seismik: 40 Hz %.4f, 4 kHz %.5f\n", lo, hi);
        CHECK (lo > 20.0 * hi, "Seismik nicht tieffrequent");

        bool fin = true; for (auto* v : { &a, &b, &im, &dr, &sf, &wh, &sq }) for (float x : *v) fin = fin && std::isfinite (x) && std::abs (x) <= 1.5f;
        CHECK (fin, "Exciter-Ausgang ungueltig");
    }

    std::printf ("[D5] Notenspeicher und Tonhoehe\n");
    {
        cm::NoteStack n;
        n.on (60, 0.5f); n.on (64, 0.7f);
        CHECK (n.top() == 64 && n.active(), "letzte Note hat keinen Vorrang");
        n.off (64);
        CHECK (n.top() == 60, "nach Loslassen springt die Note nicht zurueck");
        n.off (60);
        CHECK (! n.active(), "Speicher nicht leer");
        n.off (99);
        for (int i = 0; i < 40; ++i) n.on (30 + i, 1.0f);
        CHECK (n.count == 16 && n.top() == 69, "Ueberlauf falsch");
        CHECK (std::abs (cm::midiNoteToOct (12) - 4.0f) < 1e-3f, "C0 muss Oktave 4 sein");
        CHECK (std::abs (1.0219f * std::exp2 (cm::midiNoteToOct (69)) - 440.0f) < 0.1f, "A4 muss 440 Hz ergeben");
    }

    std::printf ("[D6] Eigene Aufnahmen: Audio, Gleichanteil, Ereignisse, Wiedergabe\n");
    {
        // 60 s bei 48 kHz: 10-Hz-Welle mit Gleichanteil, leises Rauschen, sechs Rauschausbrueche (je 100 ms) alle 10 s
        const double sr = 48000.0;
        std::vector<float> x ((size_t) (60 * sr));
        uint32_t rg = 99u;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / sr;
            float v = 0.5f + 0.05f * (float) std::sin (2.0 * 3.14159265358979 * 10.0 * t) + 0.01f * cm::natNoise (rg);
            const double ph = std::fmod (t, 10.0);
            if (t >= 5.0 && ph >= 0.0 && ph < 0.1) v += 0.6f * cm::natNoise (rg);
            x[i] = v;
        }
        cm::DataTrackBuilder b;
        b.begin (sr);
        for (size_t i = 0; i < x.size(); i += 65536) b.push (x.data() + i, std::min<size_t> (65536, x.size() - i));
        const auto tr = b.finish();
        CHECK (tr != nullptr, "Track fehlt");
        if (tr)
        {
            int ev = 0; double mean = 0; float mxw = 0, mxe = 0;
            for (size_t i = 0; i < tr->size(); ++i) { ev += tr->evt[i]; mean += tr->wave[i]; mxw = std::max (mxw, std::abs (tr->wave[i])); mxe = std::max (mxe, tr->env[i]); }
            mean /= (double) tr->size();
            std::printf ("  Werte %zu (%.1f s), Ereignisse %d, Mittelwert %.3f, max Verlauf %.2f, max Huelle %.2f\n", tr->size(), tr->seconds(), ev, mean, mxw, mxe);
            CHECK (tr->size() > 5900 && tr->size() <= 6000, "Laenge falsch");
            CHECK (ev == 5, "Ereignisse: %d statt 5 (Ausbrueche bei 10, 20, ..., 50 s; der bei 0 s liegt im Einschwingen)", ev);
            CHECK (std::abs (mean) < 0.1 && std::abs (mxw - 1.0f) < 1e-3f && mxe <= 1.0f, "Normalisierung oder Gleichanteil falsch");

            // Wiedergabe: Wertebereich, Schleife, Ereignisrate mit Rate-Faktor
            auto play = [&] (float rate, int fileMode, float secs)
            {
                cm::DataSource d; Run r;
                for (int i = 0; i < (int) (secs / 0.0107f); ++i)
                {
                    bool t = false;
                    const float v = d.step (cm::dsFile, 0.0107f, rate, t, tr.get(), fileMode);
                    r.trigs += t ? 1 : 0; r.finite = r.finite && std::isfinite (v); r.mn = std::min (r.mn, v); r.mx = std::max (r.mx, v);
                }
                return r;
            };
            const auto p1 = play (1.0f, 1, 600.0f), p2 = play (2.0f, 1, 600.0f), pw = play (1.0f, 0, 600.0f);
            std::printf ("  Wiedergabe 600 s: Ereignisse Rate 1: %d, Rate 2: %d; Verlauf min %.2f max %.2f\n", p1.trigs, p2.trigs, pw.mn, pw.mx);
            CHECK (p1.trigs >= 48 && p1.trigs <= 52, "Ereignisse in der Schleife: %d", p1.trigs);
            CHECK (p2.trigs >= 96 && p2.trigs <= 104, "Rate 2 verdoppelt die Ereignisse nicht: %d", p2.trigs);
            CHECK (p1.finite && p1.mn >= 0.0f && p1.mx <= 1.0f && pw.mn >= -1.0f && pw.mx <= 1.0f, "Wertebereich der Wiedergabe");
        }

        // Stille wird abgelehnt, zu kurz auch
        cm::DataTrackBuilder q;
        std::vector<float> silence ((size_t) (5 * sr), 0.25f);
        q.begin (sr); q.push (silence.data(), silence.size());
        CHECK (q.finish() == nullptr, "Stille (nur Gleichanteil) muss abgelehnt werden");
        q.begin (sr); q.push (silence.data(), 100);
        CHECK (q.finish() == nullptr, "zu kurze Datei muss abgelehnt werden");

        // ohne Track bleibt User File still
        cm::DataSource d0; bool t0 = false; float v0 = 0;
        for (int i = 0; i < 100; ++i) v0 = d0.step (cm::dsFile, 0.0107f, 1.0f, t0, nullptr, 1);
        CHECK (v0 == 0.0f && ! t0, "User File ohne Track muss still sein");
    }

    std::printf ("[D7] Zahlenreihen aus Text\n");
    {
        std::string csv = "time,value\n";
        for (int i = 0; i < 200; ++i) csv += std::to_string (i * 0.05) + "," + std::to_string (std::sin (i * 0.3)) + "\r\n";
        cm::DataTrackBuilder b;
        CHECK (b.fromText (csv, 20.0f), "CSV nicht gelesen");
        const auto tr = b.finish();
        CHECK (tr != nullptr && tr->size() == 200, "CSV: %zu Werte statt 200", tr ? tr->size() : (size_t) 0);
        cm::DataTrackBuilder b2;
        CHECK (b2.fromText ("0.1\n-0.2\n0.3\n0.0\n0.5\n-0.4\n0.2\n0.9\n0.1\n", 10.0f), "einspaltige Reihe nicht gelesen");
        cm::DataTrackBuilder b3;
        CHECK (! b3.fromText ("a,b,c\nhallo\n", 20.0f), "Text ohne Zahlen muss abgelehnt werden");
    }

    std::printf (failures ? "\n%d Fehler\n" : "\nalle Tests bestanden\n", failures);
    return failures ? 1 : 0;
}
