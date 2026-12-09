// Build: g++ -O2 -std=c++17 -I../Source dsp_test.cpp -o dsp_test && ./dsp_test
#include "CombMutateDSP.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <xmmintrin.h>
#include <pmmintrin.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf ("  FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static const double SR = 48000.0;

struct Result { std::vector<float> l, r; };

// Laeuft die Engine mit festen Parametern; input(i) liefert die Eingangssamples
template <typename In>
static Result run (const cm::Params& p, int n, In input, int warm = 0)
{
    cm::Engine e; e.prepare (SR);
    const auto F = cm::makeFrame (SR, p);
    Result o; o.l.resize ((size_t) n); o.r.resize ((size_t) n);
    for (int i = 0; i < n + warm; ++i)
    {
        float l, r;
        const auto in = input (i);
        e.process (in.first, in.second, F, l, r);
        if (i >= warm) { o.l[(size_t) (i - warm)] = l; o.r[(size_t) (i - warm)] = r; }
    }
    return o;
}

static double rms (const std::vector<float>& v, size_t from, size_t to)
{
    double s = 0; for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) (to - from));
}

static double goertzel (const std::vector<float>& v, size_t from, size_t to, double f)
{
    const double w = 2.0 * 3.14159265358979 * f / SR, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < to; ++i) { const double s = v[i] + c * s1 - s2; s2 = s1; s1 = s; }
    const double re = s1 - s2 * std::cos (w), im = s2 * std::sin (w);
    return std::sqrt (re * re + im * im) / (double) (to - from) * 2.0;
}

// 1) Stabilitaet: alle Kaemme x Mutationen x Routen, Extremwerte
static void testStability()
{
    std::printf ("[1] Stabilitaet\n");
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> uni (-1.0f, 1.0f);
    int bad = 0, runs = 0;

    for (int c = 0; c < 9; ++c)
        for (int m = 0; m < 9; m += 2)
            for (int route = 0; route < 3; ++route)
                for (int cfg = 0; cfg < 4; ++cfg)
                {
                    cm::Params p;
                    p.comb = (float) c; p.mut = (float) m;
                    p.routeMut = route; p.routeRev = (route + 1) % 3; p.routeEtch = (route + 2) % 3;
                    p.pitchOct = cfg == 0 ? 0.0f : cfg == 1 ? 7.0f : cfg == 2 ? 9.0f : 10.0f;
                    p.feed = cfg == 3 ? 1.0f : cfg == 1 ? -0.9f : 0.6f;
                    p.rend = cfg == 3 ? 1.0f : 0.6f; p.bind = cfg == 2 ? 1.0f : 0.2f;
                    p.ebb = cfg == 0 ? 1.0f : 0.5f; p.flow = cfg == 1 ? 0.0f : 1.0f;
                    p.matter = cfg == 2 ? -1.0f : 1.0f;
                    p.orbit = 0.25f + 0.1f * (float) cfg;
                    p.etch = cfg % 2 ? 0.8f : -0.8f; p.q = 1.0f;
                    p.melt = cfg % 2 ? 1.0f : -1.0f; p.seep = 1.0f;
                    p.mix = 1.0f;
                    const int N = (int) (SR * 1.5);
                    cm::Engine e; e.prepare (SR);
                    const auto F = cm::makeFrame (SR, p);
                    float peak = 0; bool nan = false;
                    for (int i = 0; i < N; ++i)
                    {
                        const float x = i < (int) (SR * 0.5) ? 0.8f * uni (rng) : 0.0f;
                        float l, r; e.process (x, 0.8f * x, F, l, r);
                        if (! std::isfinite (l) || ! std::isfinite (r)) nan = true;
                        peak = std::max ({ peak, std::abs (l), std::abs (r) });
                    }
                    ++runs;
                    if (nan || peak > 1.0001f)
                    {
                        ++bad;
                        if (bad < 12) std::printf ("  comb %d mut %d route %d cfg %d: nan=%d peak=%.3f\n", c, m, route, cfg, (int) nan, peak);
                    }
                }
    std::printf ("  %d Konfigurationen geprueft\n", runs);
    CHECK (bad == 0, "%d Konfigurationen instabil oder ueber 0 dBFS", bad);

    // Stille bleibt still, winzige Stoerung klingt ab (ausser III Perpetuum: hat gewollt eine Spur Rauschen)
    int bad2 = 0;
    for (int c = 0; c < 9; ++c)
        for (int m = 0; m < 9; ++m)
            for (int route = 0; route < 3; ++route)
            {
                if (c == 2 || m == 3) continue;   // III Perpetuum und IV Plasma Arc erzeugen gewollt eigenen Klang
                cm::Params p;
                p.comb = (float) c; p.mut = (float) m;
                p.routeMut = route; p.routeRev = route; p.routeEtch = route;
                p.feed = 0.55f; p.rend = 1.0f; p.melt = 0.5f; p.etch = 0.3f; p.mix = 1.0f; p.orbit = 0.3f;
                const auto o = run (p, (int) (SR * 5), [] (int i) { return std::make_pair (i == 0 ? 1e-6f : 0.0f, 0.0f); });
                if (rms (o.l, (size_t) (SR * 4), (size_t) (SR * 5)) > 1e-4) ++bad2;
            }
    CHECK (bad2 == 0, "%d Konfigurationen klingen bei g<1 nicht ab", bad2);

    cm::Params p; p.feed = 0.55f; p.comb = 0;
    const auto o = run (p, 48000, [] (int) { return std::make_pair (0.0f, 0.0f); });
    float mx = 0; for (float v : o.l) mx = std::max (mx, std::abs (v));
    CHECK (mx == 0.0f, "Stille erzeugt Ausgang %.9f", mx);

    // Perpetuum: bei Feed ueber 3 Uhr haelt es sich selbst, unter 3 Uhr klingt es aus
    auto tail = [] (float feed)
    {
        cm::Params q; q.comb = 2.0f; q.feed = feed; q.mix = 1.0f; q.pitchOct = 7.0f; q.ebb = 0.3f;
        std::mt19937 rr (3); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        const auto r = run (q, (int) (SR * 8), [&] (int i) { return std::make_pair (i < 4800 ? u (rr) : 0.0f, 0.0f); });
        return rms (r.l, (size_t) (SR * 7), (size_t) (SR * 8));
    };
    const double tLow = tail (0.3f), tHigh = tail (0.8f);
    std::printf ("  Perpetuum Rest-Pegel nach 7 s: Feed 0,3 -> %.5f, Feed 0,8 -> %.5f\n", tLow, tHigh);
    CHECK (tLow < 0.01, "Perpetuum klingt bei kleinem Feed nicht aus");
    CHECK (tHigh > 0.02, "Perpetuum haelt bei grossem Feed nicht von selbst");
}

// 2) Stimmung: Peak-Frequenz der Kaemme
static double peakFreq (int comb, float oct, float matter, float ebb, float flow)
{
    const double f0 = cm::pitchToHz (oct);
    double best = 0, bestF = 0;
    for (double f = f0 * 0.9; f <= f0 * 1.1; f += f0 * 0.002)
    {
        cm::Params p; p.comb = (float) comb; p.pitchOct = oct; p.matter = matter; p.ebb = ebb; p.flow = flow;
        p.feed = 0.4f; p.mix = 1.0f; p.rend = 0.0f; p.melt = 0.0f;
        cm::Engine e; e.prepare (SR);
        const auto F = cm::makeFrame (SR, p);
        const int N = (int) (SR * 0.6);
        std::vector<float> o ((size_t) N);
        for (int i = 0; i < N; ++i)
        {
            float l, r;
            e.process (0.01f * std::sin (2.0f * cm::pi * (float) f * (float) i / (float) SR), 0.0f, F, l, r);
            o[(size_t) i] = l;
        }
        const double g = rms (o, (size_t) (N / 2), (size_t) N);
        if (g > best) { best = g; bestF = f; }
    }
    return bestF / f0;
}

static void testTuning()
{
    std::printf ("[2] Stimmung (gemessener Peak / Soll-Frequenz)\n");
    struct Case { const char* name; int comb; float oct, matter, ebb, flow; double tol; };
    const Case cases[] = {
        { "Prism rein, C3",             0, 7.0f,  0.0f, 0.0f, 0.5f, 0.01 },
        { "Prism rein, C5",             0, 9.0f,  0.0f, 0.0f, 0.5f, 0.01 },
        { "Prism rein, C1",             0, 5.0f,  0.0f, 0.0f, 0.5f, 0.01 },
        { "Prism, Matter dunkel",       0, 7.0f, -0.6f, 0.0f, 0.5f, 0.02 },
        { "Prism, Dispersion mittel",   0, 7.0f,  0.0f, 0.4f, 0.5f, 0.03 },
        { "Filamentum, C3",             1, 7.0f,  0.0f, 0.3f, 1.0f, 0.02 },
        { "Perpetuum, C3",              2, 7.0f,  0.0f, 0.3f, 0.0f, 0.02 },
        { "Empyrean, C3 (harmonisch)",   3, 7.0f,  0.0f, 0.0f, 0.3f, 0.02 },
        { "Cataract ohne Chirp, C3",     7, 7.0f,  0.0f, 0.5f, 0.0f, 0.02 },
        { "Gravity, Cluster eng, C3",    8, 7.0f,  0.0f, 0.0f, 0.0f, 0.02 },
    };
    for (const auto& c : cases)
    {
        const double r = peakFreq (c.comb, c.oct, c.matter, c.ebb, c.flow);
        std::printf ("  %-26s %.4f\n", c.name, r);
        CHECK (std::abs (r - 1.0) < c.tol, "%s: Abweichung %.2f %%", c.name, 100.0 * (r - 1.0));
    }
}

// 3) Orbit: ohne Drehung bleiben die Kanaele getrennt, bei Vierteldrehung kreuzen sie
static void testOrbit()
{
    std::printf ("[3] Orbit\n");
    auto leak = [] (float orbit)
    {
        cm::Params p; p.comb = 0; p.feed = 0.5f; p.mix = 1.0f; p.orbit = orbit; p.ebb = 0.0f;
        std::mt19937 rr (5); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        const auto o = run (p, (int) SR, [&] (int i) { return std::make_pair (i < 2000 ? u (rr) : 0.0f, 0.0f); });
        return rms (o.r, 12000, 48000) / (rms (o.l, 12000, 48000) + 1e-12);
    };
    const double a = leak (0.0f), b = leak (0.25f);
    std::printf ("  Verhaeltnis R/L: Orbit 0 -> %.4f, Orbit 0,25 -> %.4f\n", a, b);
    CHECK (a < 1e-3, "Kanaele nicht getrennt bei Orbit 0");
    CHECK (b > 0.2, "kein Crossfeed bei Orbit 0,25");
}

// 4) Reverb und Etch
static void testReverbEtch()
{
    std::printf ("[4] Reverb und Etch\n");
    auto sine = [] (double f) { return [f] (int i) { return std::make_pair (0.3f * (float) std::sin (2.0 * 3.14159265358979 * f * i / SR), 0.0f); }; };

    // Reverb: Impulsantwort muss abklingen; Aer hat Energie bei der Oktave, Ore nicht
    cm::Params p; p.feed = 0.0f; p.mix = 1.0f; p.melt = -1.0f; p.seep = 0.4f; p.routeRev = cm::POST; p.rend = 0.0f;
    auto ore = run (p, (int) (SR * 4), [] (int i) { return std::make_pair (i == 0 ? 1.0f : 0.0f, 0.0f); });
    const double e1 = rms (ore.l, 4800, 14400), e2 = rms (ore.l, (size_t) (SR * 3), (size_t) (SR * 4));
    std::printf ("  Ore: Pegel 0,1-0,3 s = %.5f, 3-4 s = %.7f\n", e1, e2);
    CHECK (e1 > 1e-4 && e2 < 0.2 * e1, "Ore-Tail klingt nicht plausibel ab");

    auto octave = [&] (float melt)
    {
        cm::Params q = p; q.melt = melt; q.seep = 0.7f;
        auto o = run (q, (int) (SR * 3), sine (440.0));
        // Nach dem Ende des Tons laeuft nur noch der Tail: Eingang abschalten
        cm::Engine e; e.prepare (SR);
        const auto F = cm::makeFrame (SR, q);
        std::vector<float> t ((size_t) (SR * 3));
        for (int i = 0; i < (int) (SR * 3); ++i)
        {
            float l, r;
            const float x = i < 24000 ? 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 440.0 * i / SR) : 0.0f;
            e.process (x, x, F, l, r);
            t[(size_t) i] = l;
        }
        return std::make_pair (goertzel (t, 36000, 100000, 440.0), goertzel (t, 36000, 100000, 880.0));
    };
    const auto ao = octave (-1.0f), ae = octave (1.0f);
    std::printf ("  Tail-Energie 440 Hz / 880 Hz:  Ore %.5f / %.5f   Aer %.5f / %.5f\n", ao.first, ao.second, ae.first, ae.second);
    CHECK (ae.second > 4.0 * ao.second, "Aer erzeugt keine Oktave nach oben");

    // Etch DJ-Filter
    auto gainDb = [&] (float etch, double f)
    {
        cm::Params q; q.feed = 0.0f; q.mix = 1.0f; q.etch = etch; q.rend = 0.0f; q.comb = 3;
        q.routeMut = cm::PRE; q.routeEtch = cm::POST;
        const auto o = run (q, 24000, sine (f), 24000);
        return 20.0 * std::log10 (rms (o.l, 0, 24000) / (0.3 / std::sqrt (2.0)) + 1e-12);
    };
    const double flat = gainDb (0.0f, 1000.0), lpHi = gainDb (-1.0f, 5000.0), hpLo = gainDb (1.0f, 100.0);
    std::printf ("  Etch 0 @1k: %.1f dB (Soll ~ +2,5 dB wegen Kamm/Limiter)   LP @5k: %.1f dB   HP @100 Hz: %.1f dB\n", flat, lpHi, hpLo);
    CHECK (lpHi < flat - 25.0, "Etch-Tiefpass daempft 5 kHz nur um %.1f dB", flat - lpHi);
    CHECK (hpLo < flat - 15.0, "Etch-Hochpass daempft 100 Hz nur um %.1f dB", flat - hpLo);
}

// 5) Morph
static void testMorph()
{
    std::printf ("[5] Morph-Kontinuitaet\n");
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> uni (-0.5f, 0.5f);
    std::vector<float> in (4800); for (auto& v : in) v = uni (rng);
    double worst = 0;
    for (int axis = 0; axis < 2; ++axis)
        for (float pos = 0.0f; pos < 7.99f; pos += 0.25f)
        {
            double diff = 0, ref = 0;
            cm::Engine a, b; a.prepare (SR); b.prepare (SR);
            auto mk = [&] (float v) { cm::Params p; p.comb = axis == 0 ? v : 2.0f; p.mut = axis == 1 ? v : 2.0f;
                                      p.feed = 0.5f; p.mix = 1.0f; return cm::makeFrame (SR, p); };
            const auto Fa = mk (pos), Fb = mk (pos + 0.001f);
            for (float x : in)
            {
                float la, ra, lb, rb; a.process (x, x, Fa, la, ra); b.process (x, x, Fb, lb, rb);
                diff += (double) (la - lb) * (la - lb); ref += (double) la * la;
            }
            worst = std::max (worst, std::sqrt (diff / (ref + 1e-12)));
        }
    std::printf ("  Groesste relative Abweichung bei Positionsschritt 0,001: %.4f\n", worst);
    CHECK (worst < 0.05, "Morph unstetig (%.4f)", worst);
}

// 6) CPU
static void testSpeed()
{
    std::printf ("[6] Rechenlast (Worst Case: alles MID, beide Morphs, Reverb Aer, Etch)\n");
    cm::Engine e; e.prepare (SR);
    cm::Params p; p.comb = 3.5f; p.mut = 4.5f; p.routeMut = p.routeRev = p.routeEtch = cm::MID;
    p.melt = 0.8f; p.etch = 0.5f; p.orbit = 0.3f; p.feed = 0.5f;
    const int N = (int) (SR * 10);
    volatile float sink = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const auto F = cm::makeFrame (SR, p);
    for (int i = 0; i < N; ++i)
    {
        float l, r; e.process (0.3f * std::sin (0.05f * (float) i), 0.2f, F, l, r);
        sink = sink + l + r;
    }
    const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    // makeFrame pro Sample dazu messen
    const auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < N; ++i) { auto f = cm::makeFrame (SR, p); sink = sink + f.g; }
    const double sec2 = std::chrono::duration<double> (std::chrono::steady_clock::now() - t1).count();
    std::printf ("  Engine: %.0fx Echtzeit (%.1f %% eines Kerns), Frame pro Sample: %.1f %% eines Kerns\n",
                 10.0 / sec, 100.0 * sec / 10.0, 100.0 * sec2 / 10.0);
    CHECK ((sec + sec2) < 10.0 / 4.0, "zu langsam");
}


// 7) Mutationen einzeln
template <typename In>
static std::vector<float> runType (int type, float r, float b, int n, In input, float oct = 7.75f)
{
    cm::Params p; p.rend = r; p.bind = b; p.pitchOct = oct;
    const auto F = cm::makeFrame (SR, p);
    cm::MutState st; st.reset();
    std::vector<float> o ((size_t) n);
    for (int i = 0; i < n; ++i) o[(size_t) i] = cm::mutateType (type, input (i), st, F);
    return o;
}

static auto sineIn (double f, float amp) { return [=] (int i) { return amp * (float) std::sin (2.0 * 3.14159265358979 * f * i / SR); }; }

static void testMutations()
{
    std::printf ("[7] Mutationen\n");
    const int N = 48000;

    // Alle: endlich und begrenzt ueber ein Raster von Rend/Bind, mit Rauschen
    {
        std::mt19937 rng (9); std::uniform_real_distribution<float> u (-0.8f, 0.8f);
        std::vector<float> noise (96000); for (auto& v : noise) v = u (rng);
        int bad = 0;
        for (int t = 0; t < 9; ++t)
            for (float r = 0.0f; r <= 1.0f; r += 0.25f)
                for (float b = 0.0f; b <= 1.0f; b += 0.25f)
                {
                    const auto o = runType (t, r, b, 96000, [&] (int i) { return noise[(size_t) i]; });
                    for (float v : o) if (! std::isfinite (v) || std::abs (v) > 6.0f) { ++bad; break; }
                }
        CHECK (bad == 0, "%d Mutations-Einstellungen mit NaN oder Pegel > 6", bad);
    }

    // I Transformer Sat: Rend 0 ist transparent; Bind erzeugt gerade Obertoene
    {
        const auto in = sineIn (220.0, 0.6f);
        const auto o0 = runType (0, 0.0f, 0.0f, N, in);
        double md = 0; for (int i = 0; i < N; ++i) md = std::max (md, (double) std::abs (o0[(size_t) i] - in (i)));
        const auto oa = runType (0, 0.6f, 0.0f, N, in), ob = runType (0, 0.6f, 1.0f, N, in);
        const double h2a = goertzel (oa, 4800, N, 440.0), h2b = goertzel (ob, 4800, N, 440.0);
        std::printf ("  I: max. Abweichung bei Rend 0 = %.2e;  2. Harmonische Bind 0 / Bind 1 = %.4f / %.4f\n", md, h2a, h2b);
        CHECK (md < 1e-6, "I ist bei Rend 0 nicht transparent");
        CHECK (h2b > 5.0 * h2a + 0.01, "I: Bind erzeugt keine geraden Obertoene");
    }

    // II Starved Tube: leise sauber, laut komprimiert
    {
        auto gain = [&] (float amp)
        {
            const auto o = runType (1, 0.7f, 0.5f, N, sineIn (220.0, amp));
            return rms (o, 12000, N) / (amp / std::sqrt (2.0));
        };
        const double gq = gain (0.01f), gl = gain (0.9f);
        std::printf ("  II: Gain leise %.3f, laut %.3f\n", gq, gl);
        CHECK (std::abs (gq - 1.0) < 0.1, "II: leise Signale nicht sauber (%.3f)", gq);
        CHECK (gl < 0.8 * gq, "II: laute Signale werden nicht komprimiert");
    }

    // III Heterodyne: Seitenbaender im Tonhoehen-Raster
    {
        const auto in = sineIn (220.0, 0.5f);                          // Kamm-Tonhoehe = 220 Hz (Oktave 7,75)
        const auto am = runType (2, 0.5f, 0.5f, N, in, 7.75f);         // Unisono, tiefe AM
        const double a440 = goertzel (am, 4800, N, 440.0), a220 = goertzel (am, 4800, N, 220.0);
        std::printf ("  III Unisono, AM: 220 Hz = %.3f (Soll 0,25), 440 Hz = %.3f (Soll 0,125)\n", a220, a440);
        CHECK (std::abs (a440 - 0.125) < 0.02 && std::abs (a220 - 0.25) < 0.03, "III: Seitenbaender liegen falsch");
        const auto up = runType (2, 0.7f, 0.5f, N, in, 7.75f);         // Traeger eine Oktave hoeher (440 Hz)
        const double a660 = goertzel (up, 4800, N, 660.0);
        std::printf ("  III +12 Halbtoene: 660 Hz = %.3f (Soll 0,125)\n", a660);
        CHECK (std::abs (a660 - 0.125) < 0.02, "III: +12 Halbtoene liegt nicht auf 660 Hz");
        const auto clean = runType (2, 0.5f, 0.0f, N, in, 7.75f);
        double md = 0; for (int i = 0; i < N; ++i) md = std::max (md, (double) std::abs (clean[(size_t) i] - in (i)));
        CHECK (md < 1e-6, "III: Bind 0 ist nicht sauber");
    }

    // IV Plasma Arc: Zuendrate, Eigenklang bei Stille, Abwuergen bei lautem Eingang
    {
        cm::Params p; p.bind = 0.5f;
        auto strikes = [&] (float r)
        {
            p.rend = r;
            const auto F = cm::makeFrame (SR, p);
            cm::MutState st; st.reset();
            for (int i = 0; i < 96000; ++i) cm::mutateType (3, 0.0f, st, F);
            return st.strikes / 2.0;
        };
        const double lo = strikes (0.0f), mid = strikes (0.5f), hi = strikes (1.0f);
        std::printf ("  IV: Zuendungen/s bei Rend 0 / 0,5 / 1 = %.0f / %.0f / %.0f (Soll 20 / 245 / 3000)\n", lo, mid, hi);
        CHECK (std::abs (lo - 20.0) < 2.0 && std::abs (mid - 245.0) < 20.0 && std::abs (hi - 3000.0) < 150.0, "IV: Zuendrate stimmt nicht");

        const auto quiet = runType (3, 0.5f, 1.0f, N, [] (int) { return 0.0f; });
        const auto loud  = runType (3, 0.5f, 1.0f, N, sineIn (220.0, 0.9f));
        const auto idle  = runType (3, 0.5f, 0.5f, N, [] (int) { return 0.0f; });
        std::printf ("  IV: Eigenklang bei Stille (Bind mittig) rms = %.4f; Bind hoch: leise %.4f, laut %.4f\n",
                     rms (idle, 4800, N), rms (quiet, 4800, N), rms (loud, 4800, N));
        CHECK (rms (idle, 4800, N) > 0.01, "IV: kein Eigenklang bei Stille");
        CHECK (rms (loud, 4800, N) < 0.5 * rms (quiet, 4800, N), "IV: lauter Eingang wuergt die Entladung nicht ab");
    }

    // V Strata Fold: Pegel bleibt ungefaehr konstant, Obertoene wachsen mit Rend
    {
        double mn = 1e9, mx = 0, peak = 0;
        for (float r : { 0.2f, 0.5f, 0.8f, 1.0f })
        {
            const auto o = runType (4, r, 0.5f, N, sineIn (220.0, 0.5f));
            const double v = rms (o, 4800, N); mn = std::min (mn, v); mx = std::max (mx, v);
            for (float x : o) peak = std::max (peak, (double) std::abs (x));
        }
        std::printf ("  V: Pegel-Spreizung ueber Rend %.1f dB, Spitze %.3f\n", 20.0 * std::log10 (mx / mn), peak);
        CHECK (mx / mn < 3.0, "V: Pegel schwankt zu stark mit dem Drive");
        CHECK (peak <= 1.0001, "V: Spitze ueber 1,0");
    }

    // VI Octave Fuzz: Oktave nach oben dominiert bei hohem Bind
    {
        const auto o = runType (5, 0.2f, 1.0f, N, sineIn (220.0, 0.5f));
        const double f1 = goertzel (o, 4800, N, 220.0), f2 = goertzel (o, 4800, N, 440.0);
        std::printf ("  VI: 220 Hz = %.3f, 440 Hz = %.3f\n", f1, f2);
        CHECK (f2 > f1, "VI: Oktave dominiert nicht");
    }

    // VII JPEG Codec: Bind grob quantisiert und lauter Ring-Anteil, Rend verschiebt das Ringing-Band
    {
        auto spectralCentroid = [&] (float r)
        {
            const auto o = runType (6, r, 0.6f, N, sineIn (330.0, 0.6f));
            double num = 0, den = 0;
            for (int k = 2; k <= 36; ++k) { const double f = 330.0 * k, a = goertzel (o, 4800, N, f); num += f * a * a; den += a * a; }
            return num / (den + 1e-12);
        };
        const double c0 = spectralCentroid (0.0f), c1 = spectralCentroid (1.0f);
        std::printf ("  VII: Spektralschwerpunkt Rend 0 / Rend 1 = %.0f / %.0f Hz\n", c0, c1);
        CHECK (c1 > c0 * 1.2, "VII: Rend verschiebt das Ringing-Band nicht");
    }

    // VIII Waveset: Grundton bleibt erhalten, Rueckwaerts- und Halbtempo veraendern das Timbre
    {
        const auto in = sineIn (220.0, 0.5f);
        const auto same = runType (7, 0.33f, 0.0f, N, in);   // Rate ca. 1
        double err = 0, ref = 0;
        for (int i = 4800; i < N; ++i) { err += std::pow ((double) same[(size_t) i] - in (i), 2); ref += std::pow ((double) in (i), 2); }
        const auto slow = runType (7, 0.0f, 0.0f, N, in);    // halbe Geschwindigkeit
        const double s220 = goertzel (slow, 4800, N, 220.0), s110 = goertzel (slow, 4800, N, 110.0);
        std::printf ("  VIII: Rate 1 -> relativer Fehler %.3f;  halbes Tempo: 220 Hz = %.3f, 110 Hz = %.3f\n", std::sqrt (err / ref), s220, s110);
        CHECK (std::sqrt (err / ref) < 0.25, "VIII: Rate 1 gibt das Signal nicht wieder");
        CHECK (s220 > 2.0 * s110 && s220 > 0.05, "VIII: Grundton nicht erhalten");
    }

    // IX Glossa: still bei Stille, Stimme bei Eingang
    {
        const auto silent = runType (8, 1.0f, 0.5f, N, [] (int) { return 0.0f; });
        const auto played = runType (8, 1.0f, 0.5f, N, sineIn (220.0, 0.5f));
        std::printf ("  IX: Stille rms = %.6f, mit Eingang rms = %.4f\n", rms (silent, 0, N), rms (played, 4800, N));
        CHECK (rms (silent, 0, N) < 1e-6, "IX macht Geraeusche bei Stille");
        CHECK (rms (played, 4800, N) > 0.02, "IX bleibt bei Eingang stumm");
    }
}

// 8) Kaemme IV-IX einzeln
static void testCombs()
{
    std::printf("[8] Kaemme IV-IX\n");
    const double f0 = cm::pitchToHz (7.0f);
    const int N = (int) (SR * 1.0);

    // IV Empyrean: Ebb 0 = harmonische Reihe, Ebb 1 = Balken-Obertoene (2,756 f0)
    {
        auto lines = [&] (float ebb)
        {
            cm::Params p; p.comb = 3; p.feed = 0.5f; p.ebb = ebb; p.flow = 0.2f; p.mix = 1.0f; p.pitchOct = 7.0f;
            const auto o = run (p, N, [] (int i) { return std::make_pair (i == 0 ? 1.0f : 0.0f, 0.0f); });
            return std::make_pair (goertzel (o.l, 4800, N, 2.0 * f0), goertzel (o.l, 4800, N, 2.756 * f0));
        };
        const auto h = lines (0.0f), b = lines (1.0f);
        std::printf("  IV: Ebb 0: 2f0 = %.4f, 2,756 f0 = %.4f;   Ebb 1: 2f0 = %.4f, 2,756 f0 = %.4f\n", h.first, h.second, b.first, b.second);
        CHECK (h.first > 3.0 * h.second, "IV: Ebb 0 ist nicht harmonisch");
        CHECK (b.second > 3.0 * b.first, "IV: Ebb 1 hat keine Balken-Obertoene");

        cm::Params p; p.comb = 3; p.feed = 0.5f; p.mix = 1.0f;
        const auto o = run (p, N, [] (int i) { return std::make_pair (i == 0 ? 1.0f : 0.0f, 0.0f); });
        CHECK (rms (o.l, 2400, 24000) > 0.005, "IV: Impuls ruft keinen Ring hervor");
    }

    // V Oiler: stabil und endlich mit allen Extremen; Rueckwaerts und Drift veraendern das Signal
    {
        std::mt19937 rng (11); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> in ((size_t) N); for (auto& v : in) v = u (rng);
        auto go = [&] (float ebb, float flow)
        {
            cm::Params p; p.comb = 4; p.feed = 0.5f; p.ebb = ebb; p.flow = flow; p.mix = 1.0f;
            return run (p, N, [&] (int i) { return std::make_pair (in[(size_t) i], in[(size_t) i]); });
        };
        const auto a = go (0.0f, 0.0f), b = go (1.0f, 1.0f);
        double diff = 0, ref = 0;
        bool finite = true;
        for (size_t i = 0; i < a.l.size(); ++i) { diff += std::pow ((double) a.l[i] - b.l[i], 2); ref += std::pow ((double) a.l[i], 2); finite = finite && std::isfinite (b.l[i]); }
        std::printf("  V: relative Abweichung Ebb/Flow 0 gegen 1 = %.3f\n", std::sqrt (diff / ref));
        CHECK (finite && rms (b.l, 4800, N) > 0.01, "V: Ausgang ungueltig oder stumm");
        CHECK (std::sqrt (diff / ref) > 0.3, "V: Ebb und Flow veraendern den Klang kaum");
    }

    // VI Pneuma: Formant-Tracker findet Formanten in einem vokalaehnlichen Signal
    {
        cm::PneumaTracker T; T.prepare ((float) SR);
        const double fs[4] = { 700.0, 1800.0, 2900.0, 3800.0 };
        const double am[4] = { 1.0, 0.8, 0.6, 0.5 };
        for (int i = 0; i < (int) (SR * 1.0); ++i)
        {
            double x = 0; for (int j = 0; j < 4; ++j) x += 0.2 * am[j] * std::sin (2.0 * 3.14159265358979 * fs[j] * i / SR);
            T.analyse ((float) x);
        }
        std::printf("  VI: Formanten gefunden: %.0f / %.0f / %.0f / %.0f Hz (Soll 700 / 1800 / 2900 / 3800)\n", T.freq[0], T.freq[1], T.freq[2], T.freq[3]);
        for (int j = 0; j < 4; ++j) CHECK (std::abs (T.freq[(size_t) j] / fs[j] - 1.0) < 0.1, "VI: Formant %d liegt bei %.0f statt %.0f Hz", j + 1, T.freq[(size_t) j], fs[j]);

        // Ausgabe: still bei Stille, Klang bei Eingang
        cm::Params p; p.comb = 5; p.feed = 0.5f; p.mix = 1.0f;
        const auto sil = run (p, N, [] (int) { return std::make_pair (0.0f, 0.0f); });
        std::mt19937 rng (5); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        const auto snd = run (p, N, [&] (int) { const float x = u (rng); return std::make_pair (x, x); });
        std::printf("  VI: Stille rms = %.6f, Rauschen rms = %.4f\n", rms (sil.l, 0, N), rms (snd.l, 4800, N));
        CHECK (rms (sil.l, 0, N) == 0.0, "VI erzeugt Ausgang bei Stille");
        CHECK (rms (snd.l, 4800, N) > 0.02, "VI bleibt bei Eingang stumm");
    }

    // VII Automat: Regel 90 aus einer einzelnen Zelle ergibt das bekannte Muster; Taps werden geschaltet
    {
        cm::AutoState A; A.cell = { 0, 0, 0, 1, 0, 0, 0, 0 };
        cm::Params p; p.ebb = 0.15f;                     // Regel 90
        auto F = cm::makeFrame (SR, p); F.autInterval = 10.0f;
        CHECK (F.autRule == 90, "VII: Regel fuer Ebb 0,15 ist %d statt 90", F.autRule);
        for (int i = 0; i < 10; ++i) A.step (F);
        const std::array<int, 8> expect1 { 0, 0, 1, 0, 1, 0, 0, 0 };
        std::printf("  VII: Regel 90 nach einem Schritt: ");
        for (int c : A.cell) std::printf("%d", c);
        std::printf("\n");
        CHECK (A.cell == expect1, "VII: Regel 90 ergibt nicht das erwartete Muster");

        auto activity = [&] (float ebb)
        {
            cm::Params q; q.comb = 6; q.feed = 0.6f; q.ebb = ebb; q.flow = 0.2f; q.mix = 1.0f;
            std::mt19937 rng (21); std::uniform_real_distribution<float> u (-0.3f, 0.3f);
            const auto o = run (q, (int) (SR * 3), [&] (int) { const float x = u (rng); return std::make_pair (x, x); });
            // Variation der Huellkurve ueber 5-ms-Fenster
            std::vector<double> e; for (size_t i = 24000; i + 240 < o.l.size(); i += 240) e.push_back (rms (o.l, i, i + 240));
            double mean = 0; for (double v : e) mean += v; mean /= (double) e.size();
            double var = 0; for (double v : e) var += (v - mean) * (v - mean);
            return std::make_pair (mean, std::sqrt (var / (double) e.size()) / (mean + 1e-12));
        };
        const auto lo = activity (0.9f);   // Regel 30: chaotisch
        std::printf("  VII: Regel 30, Hüllkurven-Pegel %.4f, relative Schwankung %.2f\n", lo.first, lo.second);
        CHECK (lo.first > 0.002, "VII: stumm");
    }

    // VIII Cataract: links faellt der Chirp (hohe Frequenzen zuerst), rechts steigt er
    {
        auto zcrEarlyLate = [&] (float ebb)
        {
            cm::Params p; p.comb = 7; p.feed = 0.1f; p.ebb = ebb; p.flow = 1.0f; p.mix = 1.0f; p.pitchOct = 7.0f;
            const auto o = run (p, 4000, [] (int i) { return std::make_pair (i == 0 ? 1.0f : 0.0f, 0.0f); });
            const int d0 = (int) (SR / f0);
            // Erste Differenz: entfernt den langsamen Ausschwinger des DC-Blockers hinter dem trockenen Impuls
            std::vector<float> d (o.l.size(), 0.0f);
            for (size_t i = 1; i < d.size(); ++i) d[i] = o.l[i] - o.l[i - 1];
            double pk = 0; for (int i = 10; i < 4000; ++i) pk = std::max (pk, (double) std::abs (d[(size_t) i]));
            int a = 10; while (a < 4000 && std::abs (d[(size_t) a]) < 0.1 * pk) ++a;
            const int b = a + (int) (0.5 * d0);
            double tot = 0; for (int i = a; i < b; ++i) tot += (double) d[(size_t) i] * d[(size_t) i];
            double acc = 0; int split = a;
            for (int i = a; i < b; ++i) { acc += (double) d[(size_t) i] * d[(size_t) i]; if (acc >= 0.5 * tot) { split = i; break; } }
            auto zcr = [&] (int from, int to) { int z = 0; for (int i = from + 1; i < to; ++i) if ((d[(size_t) i] > 0) != (d[(size_t) i - 1] > 0)) ++z; return (double) z / (double) std::max (1, to - from); };
            return std::make_pair (zcr (a, split), zcr (split, b));
        };
        const auto left = zcrEarlyLate (0.1f), right = zcrEarlyLate (0.9f);
        std::printf("  VIII: Nulldurchgangsrate frueh/spaet:  links %.3f / %.3f,  rechts %.3f / %.3f\n", left.first, left.second, right.first, right.second);
        CHECK (left.first > left.second, "VIII: linker Chirp faellt nicht");
        CHECK (right.second > right.first, "VIII: rechter Chirp steigt nicht");
    }

    // IX Gravity: Sub-Oktave nimmt mit Ebb zu
    {
        auto sub = [&] (float ebb)
        {
            cm::Params p; p.comb = 8; p.feed = 0.4f; p.ebb = ebb; p.flow = 0.0f; p.mix = 1.0f; p.pitchOct = 7.0f;
            const auto o = run (p, N, [&] (int i) { return std::make_pair (0.4f * (float) std::sin (2.0 * 3.14159265358979 * f0 * i / SR), 0.0f); });
            return goertzel (o.l, 4800, N, 0.5 * f0);
        };
        const double lo = sub (0.0f), hi = sub (1.0f);
        std::printf("  IX: Sub-Oktave bei Ebb 0 / 1 = %.4f / %.4f\n", lo, hi);
        CHECK (hi > 2.0 * lo && hi > 0.01, "IX: Sub-Oktave waechst nicht mit Ebb");
    }
}

// 9) Freeze
struct FzRun { std::vector<float> l, r; };

// Eingang: first(i) bis zum Einfrieren bei sample freezeAt, danach after(i); Parameter pro Lauf
template <typename In1, typename In2>
static FzRun runFreeze (cm::Params p, int n, int freezeAt, In1 before, In2 after, int unfreezeAt = -1)
{
    p.comb = 0; p.feed = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.melt = 0.0f; p.etch = 0.0f;
    cm::Engine e; e.prepare (SR);
    FzRun o; o.l.resize ((size_t) n); o.r.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        p.freeze = i >= freezeAt && (unfreezeAt < 0 || i < unfreezeAt);
        const auto F = cm::makeFrame (SR, p);
        const auto in = (i < freezeAt || (unfreezeAt >= 0 && i >= unfreezeAt)) ? before (i) : after (i);
        float l, r; e.process (in.first, in.second, F, l, r);
        o.l[(size_t) i] = l; o.r[(size_t) i] = r;
    }
    return o;
}

static void testFreeze()
{
    std::printf ("[9] Freeze\n");
    const double f0 = cm::pitchToHz (7.0f);
    auto sine = [&] (int i) { const float v = 0.5f * (float) std::sin (2.0 * 3.14159265358979 * f0 * i / SR); return std::make_pair (v, v); };
    auto silence = [] (int) { return std::make_pair (0.0f, 0.0f); };
    const int fz = 24000, N = fz + 96000;

    // Halten: der Ton laeuft nach dem Einfrieren weiter, obwohl der Eingang still ist
    {
        cm::Params p; p.pitchOct = 7.0f;
        const auto o = runFreeze (p, N, fz, sine, silence);
        const double held = rms (o.l, fz + 24000, N), a0 = goertzel (o.l, fz + 24000, N, f0);
        std::printf ("  Halten: rms %.3f (Eingang 0,354), Linie bei f0 = %.3f\n", held, a0);
        CHECK (held > 0.25 && a0 > 0.4, "Freeze haelt den Ton nicht");
    }

    // Varispeed: Tonhoehe folgt der Geschwindigkeit wie bei Band
    {
        auto go = [&] (float speed)
        {
            cm::Params p; p.pitchOct = 7.0f; p.fzSpeed = speed;
            return runFreeze (p, N, fz, sine, silence);
        };
        const auto fast = go (0.5f), still = go (-0.5f), rev = go (-1.0f), norm = go (0.0f);
        const double a2 = goertzel (fast.l, fz + 24000, N, 2.0 * f0), a1 = goertzel (fast.l, fz + 24000, N, f0);
        std::printf ("  Varispeed +0,5: Linie 2 f0 = %.3f, f0 = %.3f;  Stillstand rms = %.4f;  rueckwaerts: f0 = %.3f (normal %.3f)\n",
                     a2, a1, rms (still.l, N - 24000, N), goertzel (rev.l, fz + 24000, N, f0), goertzel (norm.l, fz + 24000, N, f0));
        CHECK (a2 > 3.0 * a1 && a2 > 0.3, "Varispeed verdoppelt die Tonhoehe nicht");
        CHECK (rms (still.l, N - 24000, N) < 0.05, "Stillstand haelt nicht still");
        CHECK (goertzel (rev.l, fz + 24000, N, f0) > 0.6 * goertzel (norm.l, fz + 24000, N, f0), "rueckwaerts verliert die Tonhoehe");
    }

    // Detune: beide Seiten laufen leicht auseinander
    {
        auto corr = [&] (float det)
        {
            cm::Params p; p.pitchOct = 7.0f; p.fzDetune = det;
            const auto o = runFreeze (p, N, fz, sine, silence);
            double ll = 0, rr = 0, lr = 0;
            for (int i = N - 24000; i < N; ++i) { ll += (double) o.l[(size_t) i] * o.l[(size_t) i]; rr += (double) o.r[(size_t) i] * o.r[(size_t) i]; lr += (double) o.l[(size_t) i] * o.r[(size_t) i]; }
            return lr / std::sqrt (ll * rr + 1e-12);
        };
        const double c0 = corr (0.0f), c1 = corr (1.0f);
        std::printf ("  Detune: Korrelation L/R bei 0 = %.4f, bei 1 = %.4f\n", c0, c1);
        CHECK (c0 > 0.9999 && c1 < 0.9, "Detune trennt die Seiten nicht");
    }

    // Jog: verschiebt die Wiedergabe um den eingestellten Anteil der Schleife
    {
        std::mt19937 rng (3); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> noise (fz); for (auto& v : noise) v = u (rng);
        auto nz = [&] (int i) { const float v = noise[(size_t) i]; return std::make_pair (v, v); };
        cm::Params p; p.pitchOct = 7.0f;
        const auto a = runFreeze (p, N, fz, nz, silence);
        p.fzJog = 100.0f / 367.0f;
        const auto b = runFreeze (p, N, fz, nz, silence);
        double err = 0, ref = 0;
        for (int i = fz + 3000; i < fz + 6000; ++i) { err += std::pow ((double) b.l[(size_t) i] - a.l[(size_t) i + 100], 2); ref += std::pow ((double) a.l[(size_t) i], 2); }
        std::printf ("  Jog: relative Abweichung gegen eine um 100 Samples versetzte Wiedergabe = %.3f\n", std::sqrt (err / ref));
        CHECK (std::sqrt (err / ref) < 0.1, "Jog verschiebt nicht wie erwartet");
    }

    // Rot: die gespeicherte Aufnahme verliert nach und nach Hoehen
    {
        std::mt19937 rng (4); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> noise (fz); for (auto& v : noise) v = u (rng);
        auto nz = [&] (int i) { const float v = noise[(size_t) i]; return std::make_pair (v, v); };
        auto zcr = [&] (float rot)
        {
            cm::Params p; p.pitchOct = 7.0f; p.fzRot = rot;
            const auto o = runFreeze (p, fz + 192000, fz, nz, silence);
            int z = 0; const int a = fz + 192000 - 9600, b = fz + 192000;
            for (int i = a + 1; i < b; ++i) if ((o.l[(size_t) i] > 0) != (o.l[(size_t) i - 1] > 0)) ++z;
            return std::make_pair ((double) z / (b - a), rms (o.l, (size_t) a, (size_t) b));
        };
        const auto still = zcr (0.0f), rotted = zcr (-1.0f), thick = zcr (1.0f);
        std::printf ("  Rot: Nulldurchgangsrate nach 4 s: statisch %.3f, Rot %.3f; Pegel statisch %.3f / Rot %.3f / Sustain %.3f\n", still.first, rotted.first, still.second, rotted.second, thick.second);
        CHECK (rotted.first < 0.5 * still.first, "Rot nimmt keine Hoehen weg");
        CHECK (thick.second > 0.0 && std::abs (still.first - zcr (0.0f).first) < 1e-9, "Static ist nicht reproduzierbar");
    }

    // Mosaic: springt zur aehnlichsten Scheibe (laute Eingabe -> laute Scheibe, leise -> leise)
    {
        std::mt19937 rng (5); std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        const int L = 367;
        std::vector<float> pat ((size_t) fz);
        for (int i = 0; i < fz; ++i)
        {
            const int phase = (i + (L - fz % L) % L) % L;           // Ende der Aufnahme = Ende der Schleife
            pat[(size_t) i] = u (rng) * (phase < L / 2 ? 0.8f : 0.05f);
        }
        auto prog = [&] (int i) { const float v = pat[(size_t) i]; return std::make_pair (v, v); };
        auto live = [&] (float amp) { return [&rng, &u, amp] (int) { const float v = u (rng) * amp; return std::make_pair (v, v); }; };
        auto level = [&] (float mosaic, float liveAmp)
        {
            cm::Params p; p.pitchOct = 7.0f; p.fzMosaic = mosaic;
            const auto o = runFreeze (p, fz + 192000, fz, prog, live (liveAmp));
            return rms (o.l, fz + 48000, (size_t) (fz + 192000));
        };
        const double base = level (0.0f, 0.8f), loud = level (1.0f, 0.8f), quiet = level (1.0f, 0.05f);
        std::printf ("  Mosaic: Pegel ohne = %.3f, mit lautem Eingang = %.3f, mit leisem Eingang = %.3f\n", base, loud, quiet);
        CHECK (loud > 1.3 * base && quiet < 0.5 * base, "Mosaic folgt dem Eingang nicht");
    }

    // Loslassen: der Eingang kommt nach kurzer Ueberblendung zurueck
    {
        cm::Params p; p.pitchOct = 7.0f;
        auto other = [&] (int i) { const float v = 0.4f * (float) std::sin (2.0 * 3.14159265358979 * 300.0 * i / SR); return std::make_pair (v, v); };
        const int un = fz + 48000;
        const auto o = runFreeze (p, un + 48000, fz, sine, silence, un);
        // vor dem Einfrieren Sinus f0, danach Freeze, nach dem Loslassen laeuft wieder der Eingang (hier: die Funktion "before")
        const double a = goertzel (o.l, un + 9600, un + 48000, f0);
        std::printf ("  Loslassen: Linie bei f0 nach 0,2 s = %.3f\n", a);
        CHECK (a > 0.4, "nach dem Loslassen ist der Eingang nicht wieder da");
        (void) other;
    }
}

// 10) Leech
static void testLeech()
{
    std::printf("[10] Leech\n");
    const int ticks = 100;                    // 10-ms-Schritte
    auto runL = [&] (float amount, float seconds, auto env, auto act)
    {
        cm::Leech L; L.reset();
        std::vector<std::array<float, cm::Leech::N>> out;
        for (int i = 0; i < (int) (seconds * ticks); ++i) { L.step (1.0f / ticks, amount, env (i), act (i)); out.push_back (L.mod); }
        return out;
    };
    auto env0 = [] (int) { return 0.0f; };
    auto act0 = [] (int) { return 0.0f; };
    auto amp = [] (const std::vector<std::array<float, cm::Leech::N>>& v, int from, int to)
    {
        double m = 0; for (int i = from; i < to; ++i) for (float x : v[(size_t) i]) m = std::max (m, (double) std::abs (x));
        return m;
    };
    auto sd = [] (const std::vector<std::array<float, cm::Leech::N>>& v, int from, int to, size_t j)
    {
        double m = 0; for (int i = from; i < to; ++i) m += v[(size_t) i][j]; m /= (to - from);
        double s = 0; for (int i = from; i < to; ++i) s += (v[(size_t) i][j] - m) * (v[(size_t) i][j] - m);
        return std::sqrt (s / (to - from));
    };

    // Aus bei Mittelstellung
    {
        const auto o = runL (0.0f, 20.0f, [] (int i) { return 0.5f * (float) std::sin (0.1 * i) + 0.5f; }, [] (int i) { return i % 50 == 0 ? 1.0f : 0.0f; });
        std::printf ("  Mittelstellung: groesste Modulation = %.6f\n", amp (o, 0, (int) o.size()));
        CHECK (amp (o, 0, (int) o.size()) < 1e-6, "Leech moduliert bei Mittelstellung");
    }

    // Einblenden ueber einige Sekunden, ohne Sprung
    for (float side : { -1.0f, 1.0f })
    {
        const auto o = runL (side, 30.0f, [] (int i) { return 0.5f + 0.4f * (float) std::sin (0.03 * i); }, [] (int i) { return (i % 400) < 8 ? 1.0f : 0.0f; });
        double jump = 0; for (size_t i = 1; i < o.size(); ++i) for (size_t j = 0; j < o[i].size(); ++j) jump = std::max (jump, (double) std::abs (o[i][j] - o[i - 1][j]));
        const double early = amp (o, 0, 30), late = amp (o, 1500, 3000);
        std::printf ("  %s: Pegel in den ersten 0,3 s = %.3f, nach 15-30 s = %.3f, groesster Sprung pro 10 ms = %.3f\n", side < 0 ? "Chaotisch" : "Organismisch", early, late, jump);
        CHECK (early < 0.3 * std::max (late, 0.1), "Modulation blendet nicht langsam ein");
        CHECK (late > 0.3 && late <= 1.0, "Modulation hat keinen sinnvollen Hub (%.3f)", late);
        CHECK (jump < (side < 0 ? 0.05 : 0.4), "Modulation springt (%.3f)", jump);
    }

    // Chaotisch: reproduzierbar, aber ohne Wiederholung, und alle Ziele bewegen sich unterschiedlich
    {
        const auto a = runL (-1.0f, 120.0f, env0, act0), b = runL (-1.0f, 120.0f, env0, act0);
        bool same = true; for (size_t i = 0; i < a.size() && same; ++i) same = a[i] == b[i];
        double corr = 0, na = 0, nb = 0;
        for (size_t i = 6000; i < a.size(); ++i) { corr += (double) a[i][0] * a[i][1]; na += (double) a[i][0] * a[i][0]; nb += (double) a[i][1] * a[i][1]; }
        corr /= std::sqrt (na * nb + 1e-12);
        std::printf ("  Chaotisch: reproduzierbar = %d, Korrelation Ziel 0 und 1 = %.2f, Streuung Ziel 0 = %.3f\n", (int) same, corr, sd (a, 6000, (int) a.size(), 0));
        CHECK (same, "Chaotisch ist nicht reproduzierbar");
        CHECK (std::abs (corr) < 0.9 && sd (a, 6000, (int) a.size(), 0) > 0.05, "Chaotisch bewegt sich nicht genug oder alles gleich");
    }

    // Organismisch: reagiert auf den Pegel des Eingangs und auf Reglerbewegungen
    {
        auto lean = [] (int i) { return (i / 300) % 2 ? 0.8f : 0.05f; };       // wechselnde Lautstaerke
        const auto quiet = runL (1.0f, 60.0f, [] (int) { return 0.3f; }, act0);
        const auto loud = runL (1.0f, 60.0f, lean, act0);
        const auto knobs = runL (1.0f, 60.0f, [] (int) { return 0.3f; }, [] (int i) { return (i % 700) < 5 ? 1.0f : 0.0f; });
        auto var = [&] (const std::vector<std::array<float, cm::Leech::N>>& v) { double t = 0; for (size_t j = 0; j < cm::Leech::N; ++j) t += sd (v, 3000, (int) v.size(), j); return t / cm::Leech::N; };
        std::printf ("  Organismisch: mittlere Streuung bei konstantem Pegel %.3f, wechselndem Pegel %.3f, mit Reglerbewegung %.3f\n", var (quiet), var (loud), var (knobs));
        CHECK (var (loud) > 1.3 * var (quiet), "Organismisch reagiert nicht auf Eingangsdynamik");
        CHECK (var (knobs) > 1.3 * var (quiet), "Organismisch reagiert nicht auf Reglerbewegungen");
    }

    // Beschraenkt ueber lange Laeufe mit wilden Eingaben
    {
        std::mt19937 rng (8); std::uniform_real_distribution<float> u (0.0f, 1.0f);
        cm::Leech L; L.reset(); double mx = 0; bool fin = true;
        for (int i = 0; i < 100 * 600; ++i)
        {
            L.step (0.01f, (i / 6000) % 2 ? 1.0f : -1.0f, u (rng), u (rng) > 0.9f ? 1.0f : 0.0f);
            for (float v : L.mod) { fin = fin && std::isfinite (v); mx = std::max (mx, (double) std::abs (v)); }
        }
        CHECK (fin && mx <= 1.0 + 1e-6, "Leech ueberschreitet den Bereich (%.3f)", mx);
    }
}

// 11) Etch-Filterbank und Aeolian
static cm::Params bankParams (float etch, float q)
{
    cm::Params p; p.comb = 0; p.feed = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.melt = 0.0f;
    p.routeEtch = cm::POST; p.etchBank = true; p.etch = etch; p.q = q;
    return p;
}

static void testBankAeolian()
{
    std::printf ("[11] Etch-Filterbank und Aeolian\n");
    const int N = 48000;
    std::mt19937 rng (6); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    std::vector<float> noise ((size_t) N * 2); for (auto& v : noise) v = u (rng);
    auto nz = [&] (int i) { const float v = noise[(size_t) i]; return std::make_pair (v, v); };
    auto sineAt = [&] (double f) { return [f] (int i) { const float v = 0.1f * (float) std::sin (2.0 * 3.14159265358979 * f * i / SR); return std::make_pair (v, v); }; };
    auto sineGain = [&] (const cm::Params& p, double f)
    {
        const auto o = run (p, N, sineAt (f));
        return rms (o.l, 24000, N) / (0.1 / std::sqrt (2.0));
    };

    // Abstand der Baender waechst ueber den ganzen Regelweg: Ganzton links, Quinte knapp hinter der Mitte, kleine Septime rechts
    {
        struct Case { const char* name; float etch; double semis; };
        const Case cases[] = { { "Ganzton (ganz links)", -1.0f, 2.0 }, { "Quinte (knapp hinter der Mitte)", 0.25f, 7.0 }, { "kleine Septime (ganz rechts)", 1.0f, 10.0 } };
        for (const auto& c : cases)
        {
            const auto p = bankParams (c.etch, 1.0f);
            const double fRes = 600.0 * std::pow (2.0, 0.5 * c.semis / 12.0) * 1.015;   // Band 8, linker Kanal
            // Frequenzdurchlauf um die vorhergesagte Bandfrequenz: die Spitze muss dort liegen
            double best = 0, bestF = 0;
            for (double f = fRes * 0.97; f <= fRes * 1.03; f += fRes * 0.005)
            {
                const double g = sineGain (p, f);
                if (g > best) { best = g; bestF = f; }
            }
            std::printf ("  %-32s vorhergesagte Spitze %5.0f Hz, gemessen %5.0f Hz (Gain %.2f)\n", c.name, fRes, bestF, best);
            CHECK (std::abs (bestF / fRes - 1.0) < 0.012, "%s: Spitze liegt bei %.0f Hz statt %.0f Hz", c.name, bestF, fRes);
        }
    }

    // Clipper: Spitzen werden abrasiert, leise Signale bleiben unberuehrt
    {
        const float e = 1.0f;                                    // kleine Septime: lauteste Spitzen
        const double fRes = 600.0 * std::pow (2.0, 0.5 * 10.0 / 12.0) * 1.015;
        auto peakOf = [&] (float clip, float amp)
        {
            auto p = bankParams (e, 1.0f); p.bankClip = clip;
            const auto o = run (p, N, [&] (int i) { const float v = amp * (float) std::sin (2.0 * 3.14159265358979 * fRes * i / SR); return std::make_pair (v, v); });
            float pk = 0; for (int i = 24000; i < N; ++i) pk = std::max (pk, std::abs (o.l[(size_t) i]));
            return (double) pk;
        };
        const double loud0 = peakOf (0.0f, 0.1f), loud1 = peakOf (1.0f, 0.1f), quiet0 = peakOf (0.0f, 0.005f), quiet1 = peakOf (1.0f, 0.005f);
        std::printf ("  Clipper: laut ohne %.3f, mit (Schwelle 0,1) %.3f;  leise ohne %.4f, mit %.4f\n", loud0, loud1, quiet0, quiet1);
        CHECK (loud0 > 0.2 && loud1 <= 0.105 && loud1 > 0.05, "Clipper begrenzt die Spitzen nicht auf die Schwelle");
        CHECK (std::abs (quiet1 / quiet0 - 1.0) < 0.03, "Clipper veraendert leise Signale");
        // Aus (0) = identisch zu vorher
        CHECK (std::abs (peakOf (0.0f, 0.1f) - loud0) < 1e-9, "Clipper 0 veraendert das Signal");
    }

    // Konstanter Pegel ueber Q
    for (float e : { 0.5f, -0.7f })
    {
        double mn = 1e9, mx = 0;
        for (float q : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            const auto o = run (bankParams (e, q), N, nz);
            const double r = rms (o.l, 4800, N) / rms (std::vector<float> (noise.begin(), noise.begin() + N), 4800, N);
            mn = std::min (mn, r); mx = std::max (mx, r);
        }
        std::printf ("  Etch %.1f: Pegel ueber Q: %.2f ... %.2f (%.1f dB Spreizung)\n", e, mn, mx, 20.0 * std::log10 (mx / mn));
        CHECK (mx / mn < 2.0, "Pegel schwankt ueber Q zu stark");
    }

    // Stereo-Spreizung: tiefe und mittlere Baender (unter ca. 2 kHz) sind links/rechts versetzt, die hohen bleiben gleich
    {
        const auto o = run (bankParams (0.6f, 1.0f), N, nz);
        auto lowpass = [] (const std::vector<float>& v)
        {
            std::vector<float> y (v.size()); float s1 = 0, s2 = 0;
            for (size_t i = 0; i < v.size(); ++i) { s1 += 0.25f * (v[i] - s1); s2 += 0.25f * (s1 - s2); y[i] = s2; }
            return y;
        };
        auto corr = [&] (const std::vector<float>& l, const std::vector<float>& r)
        {
            double ll = 0, rr = 0, lr = 0;
            for (int i = 4800; i < N; ++i) { ll += (double) l[(size_t) i] * l[(size_t) i]; rr += (double) r[(size_t) i] * r[(size_t) i]; lr += (double) l[(size_t) i] * r[(size_t) i]; }
            return lr / std::sqrt (ll * rr);
        };
        const double cAll = corr (o.l, o.r), cLow = corr (lowpass (o.l), lowpass (o.r));
        std::printf ("  Stereo: Korrelation L/R gesamt = %.3f, unter ca. 2 kHz = %.3f\n", cAll, cLow);
        CHECK (cLow < 0.9, "Filterbank spreizt tiefe und mittlere Baender nicht");
    }

    // Stabilitaet in allen Routen bei Extremwerten
    {
        int bad = 0;
        for (int c = 0; c < 9; c += 2)
            for (int route = 0; route < 3; ++route)
                for (float e : { -1.0f, 0.3f, 1.0f })
                {
                    auto p = bankParams (e, 1.0f);
                    p.comb = (float) c; p.routeEtch = route; p.feed = 0.9f;
                    const auto o = run (p, N, [&] (int i) { return std::make_pair (i < 12000 ? noise[(size_t) i] : 0.0f, 0.0f); });
                    for (float v : o.l) if (! std::isfinite (v) || std::abs (v) > 1.0001f) { ++bad; break; }
                }
        CHECK (bad == 0, "%d Filterbank-Konfigurationen instabil oder ueber 0 dBFS", bad);
    }

    // Aeolian: aus = still; an = nach einer halben Sekunde Stille spielt sich der Kamm selbst, auf der Kamm-Tonhoehe
    {
        const double f0 = cm::pitchToHz (7.0f);
        auto go = [&] (bool on)
        {
            cm::Params p; p.comb = 0; p.feed = 0.5f; p.mix = 1.0f; p.rend = 0.0f; p.aeolian = on; p.pitchOct = 7.0f;
            return run (p, 3 * N, [] (int) { return std::make_pair (0.0f, 0.0f); });
        };
        const auto off = go (false), on = go (true);
        const double early = rms (on.l, 0, 19200), late = rms (on.l, 2 * N, 3 * N);
        const double a1 = goertzel (on.l, 2 * N, 3 * N, f0), a2 = goertzel (on.l, 2 * N, 3 * N, 1.37 * f0);
        std::printf ("  Aeolian: aus rms %.6f; an: erste 0,4 s %.6f, letzte Sekunde %.4f, Linie f0 %.4f gegen 1,37 f0 %.4f\n", rms (off.l, 0, 3 * N), early, late, a1, a2);
        CHECK (rms (off.l, 0, 3 * N) == 0.0, "Aeolian aus erzeugt Klang");
        CHECK (early == 0.0, "Aeolian beginnt vor der halben Sekunde Stille");
        CHECK (late > 0.01 && a1 > 3.0 * a2, "Aeolian spielt sich nicht auf der Kamm-Tonhoehe");

        // Kommt Eingang zurueck, blendet es aus
        auto both = [&] (bool aeo)
        {
            cm::Params p; p.comb = 0; p.feed = 0.5f; p.mix = 1.0f; p.rend = 0.0f; p.aeolian = aeo; p.pitchOct = 7.0f;
            return run (p, 4 * N, [&] (int i) { const float v = i < 2 * N ? 0.0f : 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 300.0 * i / SR); return std::make_pair (v, v); });
        };
        const auto A = both (true), B = both (false);
        double d = 0, ref = 0; for (int i = 3 * N; i < 4 * N; ++i) { d += std::pow ((double) A.l[(size_t) i] - B.l[(size_t) i], 2); ref += (double) B.l[(size_t) i] * B.l[(size_t) i]; }
        std::printf ("  Aeolian blendet bei Eingang aus: relative Abweichung nach 1 s = %.4f\n", std::sqrt (d / ref));
        CHECK (std::sqrt (d / ref) < 0.05, "Aeolian bleibt bei Eingang hoerbar");
    }
}

// 12) Lange Verzoegerungen (Clock-Modus) und Aktivierung der Kaemme
static void testLongDelays()
{
    std::printf ("[12] Lange Verzoegerungen\n");
    // Impuls durch einen reinen Kamm: das erste Echo muss genau nach der eingestellten Verzoegerung kommen
    for (double sec : { 0.05, 0.5, 4.0, 16.0, 21.8 })
    {
        cm::Params p; p.comb = 0; p.feed = 0.5f; p.ebb = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.melt = 0.0f; p.delaySeconds = (float) sec;
        const int expect = (int) std::lround (sec * SR);
        const int N = expect + 2000;
        const auto o = run (p, N, [] (int i) { return std::make_pair (i == 0 ? 1.0f : 0.0f, 0.0f); });
        int best = expect - 1000; float pk = 0;
        for (int i = expect - 1000; i < N; ++i) if (std::abs (o.l[(size_t) i]) > pk) { pk = std::abs (o.l[(size_t) i]); best = i; }
        std::printf ("  Verzoegerung %.2f s: erstes Echo bei Sample %d (Soll %d), Hoehe %.3f\n", sec, best, expect, pk);
        CHECK (std::abs (best - expect) <= 3 && pk > 0.01f, "Echo bei %.2f s liegt falsch (%d statt %d)", sec, best, expect);
    }

    // Wechsel zwischen allen Kaemmen waehrend langer Verzoegerung: endlich und begrenzt
    {
        cm::Params p; p.feed = 0.6f; p.mix = 1.0f; p.delaySeconds = 3.0f;
        std::mt19937 rng (31); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        cm::Engine e; e.prepare (SR);
        bool fin = true; float pk = 0;
        for (int i = 0; i < (int) (SR * 12); ++i)
        {
            p.comb = 8.0f * (float) (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / (SR * 12.0)));    // einmal ueber alle Kaemme und zurueck
            p.mut = 8.0f * (float) (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / (SR * 7.0)));
            const auto F = cm::makeFrame (SR, p);
            const float x = u (rng) * (i < 48000 ? 1.0f : 0.1f);
            float l, r; e.process (x, x, F, l, r);
            fin = fin && std::isfinite (l) && std::isfinite (r); pk = std::max ({ pk, std::abs (l), std::abs (r) });
        }
        CHECK (fin && pk <= 1.0001f, "Kammwechsel bei langer Verzoegerung instabil (Spitze %.3f)", pk);
    }

    // Freeze mit langer Schleife: nach 2 s wiederholt sich der Inhalt
    {
        cm::Params p; p.comb = 0; p.feed = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.melt = 0.0f; p.delaySeconds = 2.0f;
        std::mt19937 rng (32); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> noise ((size_t) (SR * 5)); for (auto& v : noise) v = u (rng);
        cm::Engine e; e.prepare (SR);
        std::vector<float> out ((size_t) (SR * 9));
        const int fz = (int) (SR * 5);
        for (int i = 0; i < (int) out.size(); ++i)
        {
            p.freeze = i >= fz;
            const auto F = cm::makeFrame (SR, p);
            const float x = i < fz ? noise[(size_t) i] : 0.0f;
            float l, r; e.process (x, x, F, l, r); out[(size_t) i] = l;
        }
        double err = 0, ref = 0;
        for (int i = fz + 48000; i < fz + 48000 + 48000; ++i) { err += std::pow ((double) out[(size_t) i] - out[(size_t) i + 96000], 2); ref += (double) out[(size_t) i] * out[(size_t) i]; }
        std::printf ("  Freeze 2 s: relative Abweichung zwischen Durchlauf 1 und 2 = %.4f\n", std::sqrt (err / ref));
        CHECK (ref > 0 && std::sqrt (err / ref) < 0.05, "lange Freeze-Schleife wiederholt sich nicht");
    }

    // Speicher und Vorbereitung
    {
        const auto t0 = std::chrono::steady_clock::now();
        cm::Engine e; e.prepare (96000.0);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  prepare() bei 96 kHz mit 22,5 s Verzoegerung: %.0f ms\n", ms);
        CHECK (ms < 2000.0, "prepare dauert zu lange");
    }
}

// 13) Mod-Bus: Huellkurvenfolger
static void testModEnv()
{
    std::printf ("[13] Mod-Bus\n");
    // Eingang: 0,3 s still, 0,4 s Ton (Amplitude 0,3), 0,6 s still
    auto input = [&] (int i) { return (i >= 14400 && i < 33600) ? 0.3f * (float) std::sin (2.0 * 3.14159265358979 * 220.0 * i / SR) : 0.0f; };
    auto trace = [&] (int mode)
    {
        cm::ModEnv m; m.reset();
        std::vector<float> o ((size_t) (SR * 3.0));
        for (int i = 0; i < (int) o.size(); ++i) o[(size_t) i] = m.process (input (i), mode, SR);
        return o;
    };
    auto timeTo = [&] (const std::vector<float>& v, int from, float level, bool rising)
    {
        for (int i = from; i < (int) v.size(); ++i) if (rising ? v[(size_t) i] >= level : v[(size_t) i] <= level) return (i - from) / (float) SR;
        return 99.0f;
    };

    const auto reg = trace (0), slew = trace (1), ping = trace (2), gate = trace (3), side = trace (4);
    const float regRise = timeTo (reg, 14400, 0.5f, true), slewRise = timeTo (slew, 14400, 0.5f, true), pingRise = timeTo (ping, 14400, 0.5f, true);
    const float regFall = timeTo (reg, 33600, 0.1f, false), pingFall = timeTo (ping, 33600, 0.1f, false), slewFall = timeTo (slew, 33600, 0.1f, false);
    std::printf ("  Anstieg bis 50 %%: Regular %.1f ms, Slewed %.1f ms, Ping %.2f ms;  Abfall auf 10 %%: Regular %.0f ms, Slewed %.0f ms, Ping %.0f ms\n",
                 1000 * regRise, 1000 * slewRise, 1000 * pingRise, 1000 * regFall, 1000 * slewFall, 1000 * pingFall);
    CHECK (pingRise < regRise && regRise < slewRise, "Anstiegszeiten haben nicht die Reihenfolge Ping < Regular < Slewed");
    CHECK (pingFall < regFall && regFall < slewFall, "Abfallzeiten haben nicht die Reihenfolge Ping < Regular < Slewed");

    int between = 0, n = 0;
    for (int i = 0; i < (int) gate.size(); ++i) { if (gate[(size_t) i] > 0.1f && gate[(size_t) i] < 0.9f) ++between; ++n; }
    std::printf ("  Gate: Anteil der Samples zwischen Aus und Ein = %.3f; Sidechain: Wert in der Stille %.2f, im Ton %.2f\n", (double) between / n, side[7200], side[24000]);
    CHECK ((double) between / n < 0.01, "Gate ist nicht hart");
    CHECK (side[7200] > 0.95f && side[24000] < 0.3f && reg[24000] > 0.7f && reg[7200] < 0.01f, "Sidechain ist nicht die Umkehrung von Regular");
    double mx = 0; for (auto* v : { &reg, &slew, &ping, &gate, &side }) for (float x : *v) mx = std::max (mx, (double) std::abs (x));
    CHECK (mx <= 1.0001, "Folger ueberschreitet 1 (%.3f)", mx);
}

// 14) Reverb: Matter, Seep und sauberer Stimmwechsel
static void testReverbMatter()
{
    std::printf ("[14] Reverb: Matter, Seep, Stimmwechsel\n");
    const int N = (int) (SR * 1.6);
    std::mt19937 rng (14); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    std::vector<float> noise ((size_t) N); for (auto& v : noise) v = u (rng);

    // Matter faerbt die Helligkeit des Tails (Nulldurchgangsrate als Mass)
    {
        auto zcr = [&] (float matter)
        {
            cm::Params p; p.comb = 0; p.feed = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.etch = 0.0f; p.routeRev = cm::POST; p.melt = -1.0f; p.seep = 0.5f; p.matter = matter;
            const auto o = run (p, N, [&] (int i) { const float v = i < 9600 ? noise[(size_t) i] : 0.0f; return std::make_pair (v, v); });
            int z = 0; const int a = 28800, b = N;
            for (int i = a + 1; i < b; ++i) if ((o.l[(size_t) i] > 0) != (o.l[(size_t) i - 1] > 0)) ++z;
            return std::make_pair ((double) z / (b - a), rms (o.l, (size_t) a, (size_t) b));
        };
        const auto dark = zcr (-1.0f), neutral = zcr (0.0f), bright = zcr (1.0f);
        std::printf ("  Tail-Nulldurchgangsrate: Rubber %.3f, neutral %.3f, Crystal %.3f (Pegel %.4f / %.4f / %.4f)\n",
                     dark.first, neutral.first, bright.first, dark.second, neutral.second, bright.second);
        CHECK (dark.first < neutral.first && neutral.first < bright.first && bright.first > 1.3 * dark.first, "Matter faerbt den Tail nicht in der Reihenfolge dunkel < neutral < hell");
    }

    // Seep lehnt sich an das Feedback an: mehr Feed, laengerer Tail
    {
        auto tailRms = [&] (float feed)
        {
            cm::Params p; p.feed = feed; p.seep = 0.5f; p.melt = -1.0f;
            const auto F = cm::makeFrame (SR, p);
            cm::Reverb rv; rv.prepare (SR);
            std::vector<float> o ((size_t) (SR * 4.0));
            for (int i = 0; i < (int) o.size(); ++i) { float l, r; rv.process (i == 0 ? 1.0f : 0.0f, i == 0 ? 1.0f : 0.0f, F, l, r); o[(size_t) i] = l; }
            return std::make_pair (F.rt60, rms (o, (size_t) (SR * 1.0), (size_t) (SR * 2.0)));
        };
        const auto lo = tailRms (0.0f), mid = tailRms (0.3f), hi = tailRms (0.6f);
        std::printf ("  Seep bei Feed 0 / 0,3 / 0,6: RT60 %.2f / %.2f / %.2f s, Tail-Pegel 1-2 s %.6f / %.6f / %.6f\n", lo.first, mid.first, hi.first, lo.second, mid.second, hi.second);
        CHECK (lo.first < mid.first && mid.first < hi.first && hi.first > 2.0f * lo.first, "Seep waechst nicht mit Feed");
        CHECK (hi.second > 2.0 * lo.second, "langer Tail bei hohem Feed nicht messbar laenger");
    }

    // Stimmwechsel: Melt durch die Mitte laesst von Ore nichts uebrig, ein direkter Sprung schon
    {
        auto leftover = [&] (bool throughNoon)
        {
            cm::Params p; p.comb = 0; p.feed = 0.0f; p.mix = 1.0f; p.rend = 0.0f; p.etch = 0.0f; p.routeRev = cm::POST; p.seep = 0.8f;
            cm::Engine e; e.prepare (SR);
            std::vector<float> o ((size_t) (SR * 3.0));
            for (int i = 0; i < (int) o.size(); ++i)
            {
                p.melt = i < 48000 ? -1.0f : (throughNoon && i < 48100 ? 0.0f : 1.0f);
                const auto F = cm::makeFrame (SR, p);
                const float x = i < 9600 ? noise[(size_t) i] : 0.0f;
                float l, r; e.process (x, x, F, l, r); o[(size_t) i] = l;
            }
            return rms (o, 52000, 90000);   // erst nach dem Ausschwinger des DC-Blockers am Ausgang (Folge des sprunghaften Melt im Test)
        };
        const double clean = leftover (true), jump = leftover (false);
        std::printf ("  Rest nach dem Stimmwechsel: durch die Mitte %.8f, direkter Sprung %.6f\n", clean, jump);
        CHECK (clean < 1e-7 && jump > 1e-5, "Stimmwechsel durch die Mitte hinterlaesst einen Rest oder der Sprung ist nicht hoerbar");
    }
}

int main()
{
    _MM_SET_FLUSH_ZERO_MODE (_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE (_MM_DENORMALS_ZERO_ON);
    testStability();
    testTuning();
    testOrbit();
    testReverbEtch();
    testMorph();
    testMutations();
    testCombs();
    testFreeze();
    testLeech();
    testBankAeolian();
    testLongDelays();
    testModEnv();
    testReverbMatter();
    testSpeed();
    std::printf ("\n%s (%d Fehler)\n", failures == 0 ? "ALLE TESTS BESTANDEN" : "TESTS FEHLGESCHLAGEN", failures);
    return failures == 0 ? 0 : 1;
}
