#pragma once

// ---------------------------------------------------------------------------------------------
// Naturdaten fuer CombMutate: zehn feste, rechnerisch nachgebildete Naturphaenomene (hoerbar gemacht,
// "audified"), dazu Hilfen zum Abspielen, zur Tonhoehenverfolgung und ein Frequenzschieber.
// Reiner C++-Code ohne JUCE. Alle Clips sind nahtlos loopbar: Ereignisse laufen zirkulaer ueber die Loopgrenze.
// Die Clips sind keine Messdaten, sondern Modelle der bekannten Spektren und Zeitverlaeufe.
// ---------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace nd
{
constexpr double clipRate = 24000.0;        // Abtastrate der festen Clips
constexpr int clipLen = 1 << 19;            // 524288 Abtastwerte = 21,85 s
constexpr int numSources = 10;
constexpr double twoPi = 6.283185307179586;

inline const char* sourceName (int i)
{
    static const char* n[numSources] = {
        "Schumann Resonance", "Whistlers (VLF)", "Dawn Chorus (VLF)", "Tweeks / Sferics", "Pc1 Pearls",
        "Ocean Microseism", "Earthquake P/S", "Earth Free Oscillations", "Solar p-Modes", "Solar Wind Turbulence" };
    return n[std::clamp (i, 0, numSources - 1)];
}

// Kurzbeschreibung (ASCII, hoechstens etwa 60 Zeichen) und um wie viele Oktaven die Daten hoerbar gemacht wurden
inline const char* sourceInfo (int i)
{
    static const char* n[numSources] = {
        "Erde-Ionosphaere-Hohlraum 7,8 / 14,3 / 20,8 Hz (x16)",
        "Absteigende Pfeiftoene, Blitze im Magnetfeld",
        "Aufsteigende Zwitscher-Elemente in Schueben",
        "Blitzknacken mit klingelnden Wellenleiter-Toenen",
        "Erdmagnetische Pulsationen, Perlenketten (x128)",
        "Meeresdeckwellen 0,07 und 0,16 Hz (x1024)",
        "P-Welle, S-Welle, Oberflaechenwellen und Coda",
        "Erde als Glocke: Moden 0S2 bis 0S8 (ca. x350000)",
        "5-Minuten-Oszillation der Sonne, Linienkamm",
        "Magnetische Turbulenz, Spektrum -5/3, Stromschichten" };
    return n[std::clamp (i, 0, numSources - 1)];
}

// ----- Hilfen -------------------------------------------------------------------------------------

struct Rng
{
    uint64_t s;
    explicit Rng (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL) { for (int i = 0; i < 4; ++i) next(); }
    uint64_t next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return s * 2685821657736338717ULL; }
    double uni() { return (double) (next() >> 11) * (1.0 / 9007199254740992.0); }
    double range (double a, double b) { return a + (b - a) * uni(); }
    double gauss() { const double u1 = std::max (uni(), 1e-12), u2 = uni(); return std::sqrt (-2.0 * std::log (u1)) * std::cos (twoPi * u2); }
    double logn (double sigma) { return std::exp (sigma * gauss() - 0.5 * sigma * sigma); }
    long long index() { return (long long) (next() % (uint64_t) clipLen); }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void set (double nb0, double nb1, double nb2, double a0, double na1, double na2)
    {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void bandpass (double f, double Q, double sr)
    {
        const double w = twoPi * f / sr, al = std::sin (w) / (2.0 * Q);
        set (al, 0.0, -al, 1.0 + al, -2.0 * std::cos (w), 1.0 - al);
    }
    void lowpass (double f, double Q, double sr)
    {
        const double w = twoPi * f / sr, al = std::sin (w) / (2.0 * Q), c = std::cos (w);
        set ((1.0 - c) * 0.5, 1.0 - c, (1.0 - c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    void highpass (double f, double Q, double sr)
    {
        const double w = twoPi * f / sr, al = std::sin (w) / (2.0 * Q), c = std::cos (w);
        set ((1.0 + c) * 0.5, -(1.0 + c), (1.0 + c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
    }
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// Verstaerkung, damit weisses Rauschen mit Varianz 1 nach dem Bandpass etwa Varianz 1 hat
inline double bandGain (double f, double Q) { return std::sqrt ((clipRate * 0.5) / (1.5708 * f / Q)); }

inline void addAt (std::vector<float>& b, long long i, double v) { b[(size_t) (i & (clipLen - 1))] += (float) v; }

// Filter ueber den Loop zweimal laufen lassen, nur der zweite Durchgang wird addiert: Anschluss an die Loopgrenze ist nahtlos
template <class F>
inline void twice (std::vector<float>& out, const std::vector<double>& in, F fn)
{
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < clipLen; ++i)
        {
            const double y = fn (in[(size_t) i]);
            if (pass == 1) out[(size_t) i] += (float) y;
        }
}

inline std::vector<double> whiteNoise (uint64_t seed)
{
    Rng r (seed);
    std::vector<double> x ((size_t) clipLen);
    for (auto& v : x) v = r.gauss();
    return x;
}

struct Phasor
{
    double c = 1, s = 0, cr = 1, sr = 0;
    Phasor (double w, double phi) : c (std::cos (phi)), s (std::sin (phi)), cr (std::cos (w)), sr (std::sin (w)) {}
    void step() { const double c2 = c * cr - s * sr; s = s * cr + c * sr; c = c2; }
    void renorm() { const double m = 1.0 / std::sqrt (c * c + s * s); c *= m; s *= m; }
};

// Gedaempfte Schwingung (Kreisfrequenz w, Abklingzeit tau in Abtastwerten) zirkulaer in den Loop schreiben
inline void damped (std::vector<float>& b, long long t0, int n, double w, double tauSamples, double amp, double phase)
{
    double c = std::cos (phase) * amp, s = std::sin (phase) * amp;
    const double r = std::exp (-1.0 / tauSamples), cr = r * std::cos (w), sr = r * std::sin (w);
    for (int i = 0; i < n; ++i)
    {
        addAt (b, t0 + i, c);
        const double c2 = c * cr - s * sr;
        s = s * cr + c * sr;
        c = c2;
    }
}

// Rauschburst in einem Band mit Anstiegs- und Abklingzeit (Sekunden)
inline void noiseBurst (std::vector<float>& b, Rng& r, long long t0, double seconds, double f, double Q, double amp, double rise, double decay)
{
    Biquad bp;
    bp.bandpass (f, Q, clipRate);
    const double g = bandGain (f, Q);
    const int n = (int) (seconds * clipRate);
    for (int i = 0; i < n; ++i)
    {
        const double tau = (double) i / clipRate;
        const double env = (1.0 - std::exp (-tau / rise)) * std::exp (-tau / decay);
        addAt (b, t0 + i, amp * g * env * bp.process (r.gauss()));
    }
}

inline void fft (std::vector<std::complex<double>>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = twoPi / (double) len * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k];
                const auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// ----- Die zehn Quellen -----------------------------------------------------------------------------

// 1. Schumann-Resonanzen: Moden der Erde-Ionosphaere-Hohlraumresonanz, angeregt durch Blitze weltweit
inline void genSchumann (std::vector<float>& b)
{
    Rng r (101);
    const double K = 16.0;
    const double fm[5] = { 7.83, 14.3, 20.8, 27.3, 33.8 }, am[5] = { 1.0, 0.8, 0.6, 0.45, 0.33 };
    std::vector<double> x ((size_t) clipLen);
    for (auto& v : x) v = 0.02 * r.gauss();
    for (int k = 0; k < 900; ++k) x[(size_t) r.index()] += r.gauss() * r.logn (1.0);                 // ferne Blitze
    for (int k = 0; k < 14; ++k)  x[(size_t) r.index()] += 14.0 * r.gauss() * r.logn (0.5);          // grosse Q-Bursts
    for (int m = 0; m < 5; ++m)
    {
        Biquad bp;
        bp.bandpass (fm[m] * K, 5.0, clipRate);
        twice (b, x, [&] (double v) { return am[m] * bp.process (v); });
    }
    for (int i = 0; i < clipLen; ++i)   // langsame Pegelschwankung (ganze Zyklen pro Loop)
    {
        const double t = (double) i / clipLen;
        b[(size_t) i] *= (float) (1.0 + 0.30 * std::sin (twoPi * 2.0 * t + 1.0) + 0.15 * std::sin (twoPi * 5.0 * t + 2.0));
    }
}

// 2. Whistler: Blitzenergie wandert durch das Magnetfeld, hohe Frequenzen kommen zuerst (f ~ 1/t^2)
inline void genWhistlers (std::vector<float>& b)
{
    Rng r (202);
    const int events = 11;
    for (int e = 0; e < events; ++e)
    {
        const long long t0 = (long long) (((double) e + r.range (0.0, 0.8)) * clipLen / events);
        const double fh = r.range (4500, 8000), fl = r.range (500, 900), tau0 = r.range (0.05, 0.11);
        const double dur = r.range (0.9, 1.6), amp = r.range (0.5, 1.0);
        const int n = (int) (dur * clipRate);
        double ph = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double tau = (double) i / clipRate, q = tau0 / (tau + tau0);
            const double f = fl + fh * q * q;
            ph += twoPi * f / clipRate;
            const double h2 = (2.0 * f < 10800.0) ? 0.25 : 0.0;
            const double env = (1.0 - std::exp (-tau / 0.02)) * std::exp (-tau / (0.5 * dur));
            addAt (b, t0 + i, amp * env * (std::sin (ph) + h2 * std::sin (2.0 * ph + 0.7)));
        }
        for (int i = 0; i < 90; ++i)   // Sferic-Knack vorneweg
            addAt (b, t0 - 40 + i, amp * 1.5 * r.gauss() * std::exp (-(double) i / 12.0));
    }
    const auto x = whiteNoise (203);
    Biquad lp, hp;
    lp.lowpass (3200.0, 0.7, clipRate);
    hp.highpass (400.0, 0.7, clipRate);
    twice (b, x, [&] (double v) { return 0.05 * hp.process (lp.process (v)); });
}

// 3. Dawn Chorus: aufsteigende Zwitscherelemente in unregelmaessigen Schueben
inline void genChorus (std::vector<float>& b)
{
    Rng r (303);
    const int bursts = 7;
    for (int k = 0; k < bursts; ++k)
    {
        long long t = (long long) (((double) k + r.range (0.0, 0.6)) * clipLen / bursts);
        const int elems = 4 + (int) (r.uni() * 7.0);
        double f0 = r.range (1300, 2600);
        for (int e = 0; e < elems; ++e)
        {
            const double T = r.range (0.12, 0.34), df = r.range (350, 1100), amp = r.range (0.5, 1.0);
            const int n = (int) (T * clipRate);
            double ph = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double u = (double) i / n;
                const double f = f0 + df * std::pow (u, 0.7);
                ph += twoPi * f / clipRate;
                const double env = std::pow (std::sin (3.14159265358979 * u), 1.4);
                addAt (b, t + i, amp * env * (std::sin (ph) + 0.3 * std::sin (2.0 * ph)));
            }
            t += (long long) ((T * 0.55 + r.range (0.03, 0.25)) * clipRate);
            f0 = std::clamp (f0 + r.range (-120, 220), 1000.0, 3200.0);
        }
    }
    const auto x = whiteNoise (304);
    Biquad bp;
    bp.bandpass (2800.0, 1.2, clipRate);
    const double g = bandGain (2800.0, 1.2);
    twice (b, x, [&] (double v) { return 0.06 * g * bp.process (v); });
}

// 4. Tweeks und Sferics: Blitzknacken, im Wellenleiter Erde-Ionosphaere klingeln Toene knapp ueber 1,8 kHz aus
inline void genTweeks (std::vector<float>& b)
{
    Rng r (404);
    for (int e = 0; e < 190; ++e)
    {
        const long long t0 = r.index();
        const double amp = r.logn (0.9), fc = r.range (1750, 2150), fh = fc + r.range (800, 1700), td = r.range (0.008, 0.03);
        const double len = r.range (0.05, 0.13);
        const int n = (int) (len * clipRate);
        double ph = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double tau = (double) i / clipRate;
            const double f = fc + (fh - fc) * std::exp (-tau / td);
            ph += twoPi * f / clipRate;
            const double h2 = (2.0 * f < 10800.0) ? 0.4 : 0.0, h3 = (3.0 * f < 10800.0) ? 0.2 : 0.0;
            const double env = (1.0 - std::exp (-tau / 0.002)) * std::exp (-tau / (0.35 * len));
            addAt (b, t0 + i, 0.5 * amp * env * (std::sin (ph) + h2 * std::sin (2.0 * ph) + h3 * std::sin (3.0 * ph)));
        }
        for (int i = 0; i < 30; ++i) addAt (b, t0 - 5 + i, 0.8 * amp * r.gauss() * std::exp (-(double) i / 6.0));
    }
    std::vector<double> x ((size_t) clipLen, 0.0);
    Rng r2 (405);
    for (int k = 0; k < 3000; ++k) x[(size_t) r2.index()] += 0.15 * r2.gauss() * r2.logn (1.2);
    Biquad lp;
    lp.lowpass (5000.0, 0.7, clipRate);
    twice (b, x, [&] (double v) { return lp.process (v); });
}

// 5. Pc1-Pulsationen: Perlenketten, Wellenpakete mit steigender Frequenz, im Takt der Magnetosphaere
inline void genPearls (std::vector<float>& b)
{
    Rng r (505);
    double t = 0.0, f0 = 105.0;
    while (t < (double) clipLen)
    {
        const int n = (int) (r.range (0.11, 0.17) * clipRate);
        f0 = std::clamp (f0 + r.range (-4, 4), 92.0, 124.0);
        const double amp = r.logn (0.3);
        double ph = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double u = (double) i / n, f = f0 * (0.92 + 0.22 * u);
            ph += twoPi * f / clipRate;
            const double env = std::pow (std::sin (3.14159265358979 * u), 2.0);
            addAt (b, (long long) t + i, amp * env * (std::sin (ph) + 0.25 * std::sin (2.0 * ph) + 0.08 * std::sin (3.0 * ph)));
        }
        t += r.range (0.21, 0.29) * clipRate;
    }
    const auto x = whiteNoise (506);
    Biquad bp;
    bp.bandpass (100.0, 2.0, clipRate);
    const double g = bandGain (100.0, 2.0);
    twice (b, x, [&] (double v) { return 0.08 * g * bp.process (v); });
}

// 6. Mikroseismik: Ozeanwellen als Dauerrauschen um 0,07 Hz und 0,16 Hz, Wellengruppen als langsame Pegelschwankung
inline void genMicroseism (std::vector<float>& b)
{
    const auto x = whiteNoise (606);
    std::vector<float> env ((size_t) clipLen, 0.0f), tmp ((size_t) clipLen, 0.0f);
    {
        double y = 0.0;
        const double a = 1.0 - std::exp (-1.0 / (0.4 * clipRate));
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < clipLen; ++i)
            {
                y += a * (std::abs (x[(size_t) i]) - y);
                if (pass == 1) env[(size_t) i] = (float) y;
            }
    }
    double mean = 0.0;
    for (float v : env) mean += v;
    mean /= clipLen;

    const auto n2 = whiteNoise (607);
    Biquad b1, b2, lp;
    b1.bandpass (164.0, 7.0, clipRate);
    b2.bandpass (72.0, 6.0, clipRate);
    lp.lowpass (600.0, 0.7, clipRate);
    const double g1 = bandGain (164.0, 7.0), g2 = bandGain (72.0, 6.0);
    twice (tmp, n2, [&] (double v) { return g1 * b1.process (v) + 0.8 * g2 * b2.process (v) + 0.15 * lp.process (v); });
    for (int i = 0; i < clipLen; ++i)
        b[(size_t) i] += tmp[(size_t) i] * (float) (0.3 + 0.7 * env[(size_t) i] / mean);
}

// 7. Erdbeben: P-Welle (schnell, hoeher), S-Welle (laenger, tiefer), Oberflaechenwellen mit absteigendem Ton, Coda
inline void genQuakes (std::vector<float>& b)
{
    Rng r (707);
    struct Q { double t, mag, dSP; };
    const Q quakes[3] = { { 0.5, 1.0, 1.7 }, { 8.2, 0.35, 1.2 }, { 14.9, 0.7, 1.5 } };
    for (const auto& q : quakes)
    {
        const long long tP = (long long) (q.t * clipRate), tS = tP + (long long) (q.dSP * clipRate);
        noiseBurst (b, r, tP, 2.4, 235.0, 1.6, 0.5 * q.mag, 0.03, 0.7);
        noiseBurst (b, r, tS, 5.0, 70.0, 1.2, 1.0 * q.mag, 0.15, 2.2);
        noiseBurst (b, r, tS, 9.0, 120.0, 0.6, 0.35 * q.mag, 0.3, 4.5);      // Coda
        const long long tR = tP + (long long) (2.5 * q.dSP * clipRate);
        const int n = (int) (6.0 * clipRate);
        double ph = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double u = (double) i / n, f = 75.0 - 45.0 * u;
            ph += twoPi * f / clipRate;
            addAt (b, tR + i, 0.7 * q.mag * std::pow (std::sin (3.14159265358979 * u), 2.0) * std::sin (ph));
        }
    }
}

// 8. Freie Eigenschwingungen der Erde (0S2 bis 0S8, 0T2, 0T3): grosse Beben lassen die Erde wie eine Glocke klingen
inline void genEarthHum (std::vector<float>& b)
{
    Rng r (808);
    const double mHz[9] = { 0.309, 0.468, 0.647, 0.840, 1.038, 1.230, 1.412, 0.379, 0.587 };
    const double scale = 110.0 / 0.309;       // 0S2 liegt hoerbar bei 110 Hz
    double Q[9];
    for (auto& q : Q) q = r.range (180.0, 420.0);
    for (int e = 0; e < 7; ++e)
    {
        const long long t0 = r.index();
        const double strength = r.logn (0.7);
        for (int k = 0; k < 9; ++k)
        {
            const double f = mHz[k] * scale, tau = Q[k] / (3.14159265358979 * f);
            const int n = (int) (6.0 * tau * clipRate);
            const double a = strength * r.range (0.4, 1.0) / (1.0 + 0.15 * k);
            for (int s = -1; s <= 1; ++s)      // Multiplett-Aufspaltung
                damped (b, t0, n, twoPi * f * (1.0 + 0.004 * s) / clipRate, tau * clipRate, a * (s == 0 ? 1.0 : 0.6), r.range (0.0, twoPi));
        }
    }
    const auto x = whiteNoise (809);
    Biquad lp;
    lp.lowpass (400.0, 0.7, clipRate);
    twice (b, x, [&] (double v) { return 0.01 * lp.process (v); });
}

// 9. Sonnen-p-Moden: Schallwellen im Inneren der Sonne, Linienkamm um 3 mHz mit Abstand 135 uHz, hoerbar gemacht
inline void genSolar (std::vector<float>& b)
{
    Rng r (909);
    const double delta = 14.85, T = (double) clipLen / clipRate;
    for (int n = 17; n <= 28; ++n)
        for (int l = 0; l < 3; ++l)
        {
            const double f0 = ((double) n + 1.5 + 0.5 * l) * delta;
            const double fq = std::round (f0 * T) / T;       // ganze Zyklen pro Loop
            const double amp = std::exp (-0.5 * std::pow (((double) n - 22.5) / 4.2, 2.0)) * (l == 0 ? 1.0 : l == 1 ? 0.8 : 0.55) * r.range (0.6, 1.4);
            const int m = 1 + (int) (r.uni() * 23.0);
            Phasor car (twoPi * fq / clipRate, r.range (0.0, twoPi));
            Phasor mod (twoPi * (double) m / clipLen, r.range (0.0, twoPi));
            for (int i = 0; i < clipLen; ++i)
            {
                b[(size_t) i] += (float) (amp * (0.6 + 0.35 * mod.s) * car.s);
                car.step();
                mod.step();
                if ((i & 8191) == 8191) { car.renorm(); mod.renorm(); }
            }
        }
}

// 10. Sonnenwind-Turbulenz: Spektrum f^(-5/3) (Kolmogorov), dazu Stromschichten als Stufen mit Nachschwingen
inline void genWind (std::vector<float>& b)
{
    Rng r (1010);
    std::vector<std::complex<double>> X ((size_t) clipLen, std::complex<double> (0.0, 0.0));
    const double df = clipRate / clipLen;
    const int kLo = (int) (10.0 / df), kHi = (int) (8000.0 / df);
    for (int k = kLo; k < kHi; ++k)
    {
        const double amp = std::pow ((double) k, -5.0 / 6.0), ph = r.range (0.0, twoPi);
        X[(size_t) k] = std::polar (amp, ph);
        X[(size_t) (clipLen - k)] = std::conj (X[(size_t) k]);
    }
    fft (X, true);
    for (int i = 0; i < clipLen; ++i) b[(size_t) i] += (float) (X[(size_t) i].real() * 3000.0);
    // Stromschichten: Stufe mit gedaempfter Schwingung (Pegel relativ zum Rauschen spaeter durch die Normierung)
    double rms = 0.0;
    for (float v : b) rms += (double) v * v;
    rms = std::sqrt (rms / clipLen);
    for (int e = 0; e < 12; ++e)
        damped (b, r.index(), (int) (0.6 * clipRate), twoPi * r.range (35.0, 90.0) / clipRate, 0.12 * clipRate, 4.0 * rms * r.logn (0.5), r.range (0.0, twoPi));
}

// Nullpunkt entfernen, auf einheitlichen Pegel bringen (RMS 0,12 = etwa -18 dBFS), Spitzen weich begrenzen
inline void finalise (std::vector<float>& b, double targetRms = 0.12)
{
    if (b.empty()) return;
    double mean = 0.0;
    for (float v : b) mean += v;
    mean /= (double) b.size();
    double ss = 0.0;
    for (float v : b) { const double d = v - mean; ss += d * d; }
    const double g = targetRms / std::sqrt (ss / (double) b.size() + 1e-18);
    for (auto& v : b) v = (float) (0.95 * std::tanh ((v - mean) * g / 0.95));
}

inline void generate (int index, std::vector<float>& out)
{
    out.assign ((size_t) clipLen, 0.0f);
    switch (std::clamp (index, 0, numSources - 1))
    {
        case 0: genSchumann (out);   break;
        case 1: genWhistlers (out);  break;
        case 2: genChorus (out);     break;
        case 3: genTweeks (out);     break;
        case 4: genPearls (out);     break;
        case 5: genMicroseism (out); break;
        case 6: genQuakes (out);     break;
        case 7: genEarthHum (out);   break;
        case 8: genSolar (out);      break;
        default: genWind (out);      break;
    }
    finalise (out);
}

// ----- Wiedergabe -----------------------------------------------------------------------------------

// Vierpunkt-Hermite-Interpolation mit Umlauf
inline float readLoop (const float* d, int n, double pos)
{
    const int i1 = (int) pos;
    const float f = (float) (pos - (double) i1);
    int i0 = i1 - 1; if (i0 < 0) i0 += n;
    int i2 = i1 + 1; if (i2 >= n) i2 -= n;
    int i3 = i2 + 1; if (i3 >= n) i3 -= n;
    const float y0 = d[i0], y1 = d[i1], y2 = d[i2], y3 = d[i3];
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

struct Player
{
    double pos = 0.0;
    void advance (double inc, int n)
    {
        pos += inc;
        if (pos >= (double) n) pos -= (double) n * std::floor (pos / (double) n);
        if (pos < 0.0) pos = 0.0;
    }
    float left (const float* d, int n) const { return readLoop (d, n, std::min (pos, (double) n - 1e-6)); }
    float right (const float* d, int n) const
    {
        double p = pos + 0.37 * (double) n;
        if (p >= (double) n) p -= (double) n;
        return readLoop (d, n, std::min (p, (double) n - 1e-6));
    }
};

// Eigene Aufnahme loopbar machen: Ende weich in den Anfang ueberblenden, Nullpunkt entfernen, Pegel angleichen
inline std::vector<float> makeLoop (const std::vector<float>& in)
{
    const int n = (int) in.size();
    const int f = std::min (n / 8, (int) (0.05 * clipRate));
    std::vector<float> out (in.begin(), in.begin() + (n - f));
    for (int i = 0; i < f; ++i)
    {
        const double th = 1.5707963267948966 * (double) i / f;
        out[(size_t) i] = (float) (in[(size_t) i] * std::sin (th) + in[(size_t) (n - f + i)] * std::cos (th));
    }
    finalise (out);
    return out;
}

// Tonhoehenverfolgung ueber Nulldurchgaenge (fuer Tune): liefert die Oktavlage im Mass des Pitch-Reglers, in [4,10) gefaltet
struct PitchTracker
{
    double sr = 48000.0;
    float env = 0.0f;
    double lf = 7.0;            // log2 der Frequenz in Hz
    long long since = 0;
    bool high = false, haveLast = false;

    void prepare (double s) { sr = s; reset(); }
    void reset() { env = 0.0f; lf = std::log2 (130.0); since = 0; high = false; haveLast = false; }

    void process (float x)
    {
        const float ax = std::abs (x);
        env += (ax - env) * (ax > env ? 0.02f : 0.0005f);
        ++since;
        const float th = 0.2f * env;
        if (! high && x > th && env > 0.01f)
        {
            high = true;
            if (haveLast && since > (long long) (sr / 12000.0) && since < (long long) (sr / 20.0))
            {
                const double d = std::log2 (sr / (double) since) - lf;
                lf += (std::abs (d) > 1.5 ? 0.05 : 0.25) * d;
            }
            haveLast = true;
            since = 0;
        }
        else if (high && x < -th)
            high = false;
    }

    float octave() const
    {
        double o = lf - std::log2 (1.0219);
        while (o >= 10.0) o -= 1.0;
        while (o < 4.0) o += 1.0;
        return (float) o;
    }
};

// Ereigniserkennung: findet Anschlaege (Blitze, Beben, Whistler-Beginn) im Signal. Schnelle Huellkurve gegen langsame,
// Schwelle ueber "sens" (0 = nur starke Ereignisse, 1 = auch kleine). Nach der Erkennung wird 2 ms lang die Spitze
// gemessen und dann die Staerke (0,15 bis 1, relativ zum lauten Pegel der letzten Sekunden) zurueckgegeben, sonst 0.
struct EventDetector
{
    float fast = 0.0f, slow = 0.0f, peak = 0.001f, maxFast = 0.0f;
    float kfa = 0.1f, kfr = 0.01f, ks = 0.0001f, pd = 0.9999f;
    int refrac = 0, refracLen = 3840, pending = 0, pendingLen = 96;
    bool armed = true;

    void prepare (double sr)
    {
        kfa = 1.0f - std::exp (-1.0f / (0.001f * (float) sr));
        kfr = 1.0f - std::exp (-1.0f / (0.006f * (float) sr));
        ks = 1.0f - std::exp (-1.0f / (0.15f * (float) sr));
        pd = std::exp (-1.0f / (8.0f * (float) sr));
        refracLen = (int) (0.08 * sr);
        pendingLen = std::max (1, (int) (0.002 * sr));
        reset();
    }

    void reset() { fast = slow = maxFast = 0.0f; peak = 0.001f; refrac = pending = 0; armed = true; }

    float process (float x, float sens)
    {
        const float ax = std::abs (x);
        fast += (ax > fast ? kfa : kfr) * (ax - fast);
        slow += ks * (ax - slow);
        peak = std::max (fast, peak * pd);
        if (refrac > 0) --refrac;

        if (pending > 0)
        {
            maxFast = std::max (maxFast, fast);
            if (--pending == 0)
                return std::clamp (maxFast / (peak + 1.0e-6f), 0.15f, 1.0f);
            return 0.0f;
        }

        const float ratio = 1.4f + (1.0f - std::clamp (sens, 0.0f, 1.0f)) * 4.0f;
        if (armed && refrac == 0 && fast > slow * ratio && fast > 0.08f * peak && fast > 0.01f)
        {
            armed = false;
            refrac = refracLen;
            pending = pendingLen;
            maxFast = fast;
        }
        else if (! armed && fast < slow * 1.2f)
            armed = true;
        return 0.0f;
    }
};

// Tonhoehenschieber mit gleichbleibendem Tempo: zwei ueberblendete Lesezeiger auf einer Verzoegerungsleitung (Grain ca. 40 ms).
// ratio = Frequenzverhaeltnis (2 = eine Oktave hoeher). Mit ratio 1 ist das Signal nur um etwa 20 ms verzoegert.
struct PitchShifter
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    double phase = 0.0, grain = 2880.0;

    void prepare (double sr)
    {
        int n = 1;
        while (n < (int) (sr * 0.3)) n <<= 1;
        buf.assign ((size_t) n, 0.0f);
        mask = n - 1;
        w = 0;
        phase = 0.0;
        grain = 0.04 * sr;
    }

    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        w = 0;
        phase = 0.0;
    }

    float process (float x, double ratio)
    {
        if (buf.empty()) return x;
        buf[(size_t) w] = x;

        phase += (1.0 - ratio) / grain;
        phase -= std::floor (phase);
        double p2 = phase + 0.5;
        p2 -= std::floor (p2);

        const float y = (float) ((0.5 - 0.5 * std::cos (twoPi * phase)) * tap (phase * grain + 2.0)
                                 + (0.5 - 0.5 * std::cos (twoPi * p2)) * tap (p2 * grain + 2.0));
        w = (w + 1) & mask;
        return y;
    }

private:
    float tap (double d) const
    {
        const double pos = (double) w - d;
        const long long i0 = (long long) std::floor (pos);
        const float f = (float) (pos - (double) i0);
        return buf[(size_t) (i0 & mask)] * (1.0f - f) + buf[(size_t) ((i0 + 1) & mask)] * f;
    }
};

// Frequenzschieber (Einseitenband) mit zwei Allpass-Ketten, die 90 Grad Phasenunterschied liefern
struct FreqShifter
{
    struct AP
    {
        double c = 0.0, x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        double process (double x)
        {
            const double y = c * (x + y2) - x2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };

    AP a[4], b[4];
    double delayed = 0.0, ph = 0.0;

    FreqShifter()
    {
        const double ca[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        const double cb[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        for (int i = 0; i < 4; ++i) { a[i].c = ca[i] * ca[i]; b[i].c = cb[i] * cb[i]; }
    }

    void reset() { *this = FreqShifter(); }

    // shiftHz > 0 schiebt nach oben
    float process (float in, double shiftHz, double sr)
    {
        double i = in, q = in;
        for (auto& s : a) i = s.process (i);
        for (auto& s : b) q = s.process (q);
        const double id = delayed;       // Zweig a um einen Abtastwert verzoegern (so stimmen die 90 Grad ueber das ganze Band)
        delayed = i;
        ph += twoPi * shiftHz / sr;
        if (ph > twoPi) ph -= twoPi;
        if (ph < -twoPi) ph += twoPi;
        return (float) (q * std::cos (ph) - id * std::sin (ph));
    }
};
} // namespace nd
