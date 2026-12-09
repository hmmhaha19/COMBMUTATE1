#pragma once
// CombMutateDSP.h (v2) - reine C++17-DSP-Engine, keine JUCE-Abhaengigkeit.
//
// Eigene Implementierung nach der oeffentlichen Beschreibung im Serratus-Handbuch.
// Es wurde kein Originalcode verwendet; der Klang ist daher aehnlich gedacht, nicht identisch.
//
// Umgesetzt:   Signalweg (Mutation / Reverb / Etch je PRE, MID oder POST), Kaemme I-IX,
//              Feed (bipolar), Matter, Ebb, Flow, Orbit (Stereo-Crossfeed), Etch (DJ-Filter),
//              Reverb Ore/Aer, Pitch ueber 10 Oktaven, Mutationen I-IX (Rend/Bind).
// Platzhalter: Etch-Filterbank, Freeze, Leech, Mod-Bus,
//              Clock-Modus, Aeolian Self-Exciter.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace cm
{
constexpr int numCombs = 9;
constexpr int numMutations = 9;
constexpr double maxDelaySeconds = 22.5;   // laengste Verzoegerung (Clock-Modus bis 21,8 s)
constexpr int numLoops = numCombs + 7;   // Kamm VII nutzt acht eigene Schleifen (eine pro Abgriff)
constexpr float pi = 3.14159265358979f;

enum Route { PRE = 0, MID = 1, POST = 2 };

inline const char* combName (int i)
{
    static const char* n[9] = { "I Fractured Prism", "II Filamentum", "III Perpetuum",
                                "IV Empyrean Cascade", "V Oiler", "VI Pneuma",
                                "VII Stochastic Automaton", "VIII Cataract", "IX Gravity Warp" };
    return n[std::clamp (i, 0, 8)];
}

inline const char* mutationName (int i)
{
    static const char* n[9] = { "I Transformer Sat", "II Starved Tube", "III Heterodyne",
                                "IV Plasma Arc", "V Strata Fold", "VI Octave Fuzz",
                                "VII JPEG Codec", "VIII Waveset", "IX Glossa" };
    return n[std::clamp (i, 0, 8)];
}

// 0 = 1,0219 Hz (Delay 978 ms) ... 10 = 1046,5 Hz, C-verankert (Oktavgrenzen sind Cs)
inline float pitchToHz (float oct) { return 1.0219f * std::exp2 (oct); }

struct Params
{
    float comb = 0.0f, mut = 0.0f;      // 0..8 (Morph-Position)
    float pitchOct = 7.0f;              // 0..10
    float feed = 0.3f;                  // -1..1
    float orbit = 0.0f;                 // 0..1 (eine volle Drehung)
    float matter = 0.0f;                // -1..1
    float ebb = 0.5f, flow = 0.5f;      // 0..1
    float rend = 0.3f, bind = 0.5f;     // 0..1
    float etch = 0.0f, q = 0.0f;        // -1..1, 0..1
    float melt = 0.0f, seep = 0.5f;     // -1..1, 0..1
    float mix = 0.8f;                   // 0..1
    int routeMut = POST, routeRev = POST, routeEtch = POST;
    // Freeze und seine Bearbeitungsfunktionen (Jog, Varispeed, Detune, Wander/Mosaic, Rot/Sustain)
    bool freeze = false;
    float fzJog = 0.0f;       // 0..1 Position in der Schleife
    float fzSpeed = 0.0f;     // -1..1: 0 = normal, -0,5 = Stillstand, -1 = rueckwaerts, +1 = 3x
    float fzDetune = 0.0f;    // 0..1
    float fzMosaic = 0.0f;    // -1..1: negativ = Wander, positiv = Mosaic
    float fzRot = 0.0f;       // -1..1: negativ = Rot, positiv = Sustain
    bool etchBank = false;    // Etch: false = DJ-Filter, true = Filterbank
    float delaySeconds = 0.0f; // > 0: feste Verzoegerung (Clock-Modus), sonst bestimmt Pitch die Verzoegerung
    float bankClip = 0.0f;    // 0..1: Clipper am Ausgang der Filterbank (0 = aus, 1 = schwelle bei -20 dB)
    bool aeolian = false;     // Self-Exciter bei stillem Eingang
};

// ---------------------------------------------------------------------------------------------
// Hilfsfunktionen
// ---------------------------------------------------------------------------------------------
inline float phaseDelayLP (float a, float w)   // Einpol-Tiefpass y += a (x - y), Phasenlaufzeit in Samples
{
    if (a >= 1.0f) return 0.0f;
    if (w < 1e-3f) return (1.0f - a) / a;   // Gleichspannungsgrenzwert bei sehr langen Verzoegerungen
    const float b = 1.0f - a;
    return std::atan2 (b * std::sin (w), 1.0f - b * std::cos (w)) / w;
}

inline float phaseDelayAP (float c, float w)   // Allpass (-c + z^-1) / (1 - c z^-1)
{
    if (w < 1e-3f) return (1.0f + c) / (1.0f - c);   // Gleichspannungsgrenzwert
    const float num = std::atan2 (-std::sin (w), std::cos (w) - c);
    const float den = std::atan2 (c * std::sin (w), 1.0f - c * std::cos (w));
    return -(num - den) / w;
}

// DC-Blocker im Loop: hp = x - lp(x), lp: y += a (x - y); Rueckgabe: Phasenlaufzeit in Samples (negativ = Voreilung)
inline float phaseDelayHP (float a, float w)
{
    const double b = 1.0 - (double) a, ww = (double) w;
    const double lead = (3.14159265358979323846 - ww) * 0.5 - std::atan2 (b * std::sin (ww), 1.0 - b * std::cos (ww));
    return (float) (-lead / ww);
}

// ---------------------------------------------------------------------------------------------
// Frame: pro Sample einmal berechnete Werte
// ---------------------------------------------------------------------------------------------
struct Frame
{
    Params p;
    double sr = 48000.0;
    float f0 = 130.8f, d0 = 367.0f;
    float g = 0.45f, gmax = 0.9f;
    float aMat = 1.0f, kMat = 0.0f;
    float dcCoef = 0.001f;
    float dispC[4] {};
    float dG = 300.0f, dI = 300.0f, dII = 300.0f;
    float aE = 1.0f, pickup = 0.3f;
    float agcRate = 0.001f, agcDepth = 0.75f, kneeK = 2.0f, kneeOff = 0.0f, kneeNorm = 0.5f;
    float orbitCos = 1.0f, orbitSin = 0.0f;
    bool orbitOn = false;
    float inv[numMutations] {};          // Kleinsignal-Normierung fuer MID
    float envAtt = 0.01f, envRel = 0.0002f;
    float hetInc = 0.003f, hetFb = 0.0f, hetDepth = 0.0f, hetRing = 0.0f;       // III
    float plasmaInc = 0.0005f, plasmaDecay = 0.99f;                              // IV
    float jA1 = 0.5f, jA2 = 0.1f, jA3 = 0.01f, jGain = 0.3f;                                   // VII
    float wsRate = 1.0f; int wsDensity = 1;                                      // VIII
    float glossaF = 150.0f, glossaSub = 0.0f;                                    // IX
    float dCat = 300.0f, catC = 0.0f;                                            // Kamm VIII
    float empTau = 0.5f, empCpl = 0.0f, empCrash = 0.0f, empAtt = 0.01f, empRel = 0.0001f, empGateRel = 0.00001f;   // Kamm IV
    float oilGain = 1.0f, oilDrift = 0.0f, oilRev = 0.0f, oilSpeed = 1.0f,
          oilDepth = 0.5f, oilRegen = 0.5f;                                      // Kamm V
    int autRule = 90;
    float autInterval = 4800.0f, autAtt = 0.02f, autRel = 0.001f, autLag[8] {};  // Kamm VII
    float gravSub = 0.3f, gravDiff = 0.0f;                                       // Kamm IX
    int mi = 0;
    float mf = 0.0f;
    float mwA = 1.0f, mwB = 0.0f;       // Ueberblend-Gewichte der Mutationen (leistungsnah)
    float lvlK = 0.0005f, lvlDown = 0.01f, lvlUp = 0.0005f;   // Pegelanpassung der Mutationen
    // Etch
    int etchType = 0;       // -1 Tiefpass, +1 Hochpass, 0 aus
    float etchBlend = 0.0f, eg = 0.0f, ek = 1.0f, ea1 = 0.0f, ea2 = 0.0f, ea3 = 0.0f;
    // Reverb
    float rt60 = 2.0f, revWet = 0.0f;
    bool shimmerOn = false;
};

inline Frame makeFrame (double sr, const Params& in)
{
    Frame F;
    F.sr = sr;
    F.p = in;
    Params& p = F.p;

    p.comb = std::clamp (p.comb, 0.0f, 8.0f);
    p.mut = std::clamp (p.mut, 0.0f, 8.0f);
    p.pitchOct = std::clamp (p.pitchOct, 0.0f, 10.0f);
    p.feed = std::clamp (p.feed, -1.0f, 1.0f);
    p.orbit = std::clamp (p.orbit, 0.0f, 1.0f);
    p.matter = std::clamp (p.matter, -1.0f, 1.0f);
    p.ebb = std::clamp (p.ebb, 0.0f, 1.0f);
    p.flow = std::clamp (p.flow, 0.0f, 1.0f);
    p.rend = std::clamp (p.rend, 0.0f, 1.0f);
    p.bind = std::clamp (p.bind, 0.0f, 1.0f);
    p.etch = std::clamp (p.etch, -1.0f, 1.0f);
    p.q = std::clamp (p.q, 0.0f, 1.0f);
    p.melt = std::clamp (p.melt, -1.0f, 1.0f);
    p.seep = std::clamp (p.seep, 0.0f, 1.0f);
    p.mix = std::clamp (p.mix, 0.0f, 1.0f);

    if (p.delaySeconds > 0.0f)
    {
        const float ds = std::clamp (p.delaySeconds, 0.001f, (float) maxDelaySeconds - 0.5f);
        F.d0 = ds * (float) sr;
        F.f0 = 1.0f / ds;
    }
    else
    {
        F.f0 = pitchToHz (p.pitchOct);
        F.d0 = (float) sr / F.f0;
    }
    const float omega = 2.0f * pi * F.f0 / (float) sr;

    // Feed: ab etwa |0,6| (9 bzw. 15 Uhr) schwingt die Schleife selbst
    F.g = 1.5f * p.feed;
    F.gmax = 0.9f + 0.5f * std::max (0.0f, (std::abs (p.feed) - 0.6f) / 0.4f);

    // DC-Blocker im Loop (verhindert Einrasten auf Gleichspannung). Pitched: Grenze bei 5 % der Grundfrequenz, mit Laufzeitkompensation,
    // damit die Resonanz auf der Tonhoehe liegt. Getaktet: Grenze bei 0,5 %, ohne Kompensation, damit das Echo exakt nach der Taktzeit kommt.
    const bool clocked = p.delaySeconds > 0.0f;
    F.dcCoef = std::clamp (2.0f * pi * (clocked ? 0.005f : 0.05f) * F.f0 / (float) sr, 1e-7f, 0.003f);
    const float dcComp = clocked ? 0.0f : phaseDelayHP (F.dcCoef, omega);

    // Matter: negativ = dunkel (Tiefpass), positiv = hell (Bass wird aus dem Loop genommen)
    float compM = 0.0f;
    if (p.matter < 0.0f)
    {
        const float t = 1.0f + p.matter;
        F.aMat = 0.03f + 0.97f * t * t;
        F.kMat = 0.0f;
        compM = phaseDelayLP (F.aMat, omega);
    }
    else
    {
        F.aMat = 1.0f;
        F.kMat = 0.9f * p.matter;
    }

    // I Fractured Prism: vier Allpass-Stufen
    {
        const float depth = 0.8f * p.ebb;
        const float spread = (p.flow - 0.5f) * 2.0f;
        const float u[4] = { -1.0f, -1.0f / 3.0f, 1.0f / 3.0f, 1.0f };
        float comp = compM;
        for (int i = 0; i < 4; ++i)
        {
            F.dispC[i] = std::clamp (depth * (1.0f + 0.9f * spread * u[i]), 0.0f, 0.9f);
            comp += phaseDelayAP (F.dispC[i], omega);
        }
        F.dI = std::max (2.0f, F.d0 - comp - dcComp);
    }

    // II Filamentum: Daempfung am Saitenende (hoher Ebb = staerker), Abnehmerposition
    {
        F.aE = 1.0f - 0.93f * p.ebb;
        F.dII = std::max (2.0f, F.d0 - compM - dcComp - phaseDelayLP (F.aE, omega));
        F.pickup = 0.5f - 0.38f * p.flow;
    }

    F.dG = std::max (2.0f, F.d0 - compM - dcComp);

    // IV Empyrean Cascade
    F.empTau = 0.02f * std::pow (300.0f, std::abs (p.feed));
    F.empCpl = 0.95f * std::clamp (p.flow / 0.7f, 0.0f, 1.0f);
    F.empCrash = std::max (0.0f, (p.flow - 0.7f) / 0.3f);
    F.empAtt = 1.0f - std::exp (-1.0f / (0.003f * (float) sr));
    F.empRel = 1.0f - std::exp (-1.0f / (0.3f * (float) sr));
    F.empGateRel = 1.0f - std::exp (-1.0f / (1.5f * (float) sr));

    // V Oiler
    F.oilGain = 1.0f + 0.12f * (1.0f - p.ebb);
    F.oilDrift = 0.6f * p.ebb;
    F.oilRev = 0.5f * p.ebb;
    F.oilSpeed = 1.0f - 0.75f * p.flow;
    F.oilDepth = 0.2f + 0.8f * p.ebb;
    F.oilRegen = 0.2f + 0.7f * p.flow;

    // VII Stochastic Automaton
    {
        static const int rules[8] = { 51, 90, 150, 60, 54, 110, 22, 30 };
        F.autRule = rules[std::min (7, (int) (p.ebb * 8.0f))];
        F.autInterval = std::clamp (F.d0 * (6.0f - 5.0f * p.ebb), 0.01f * (float) sr, 0.4f * (float) sr);
        F.autAtt = 1.0f - std::exp (-1.0f / (0.001f * (float) sr));
        F.autRel = 1.0f - std::exp (-1.0f / (0.005f * std::pow (100.0f, p.flow) * (float) sr));
        F.autLag[0] = F.dG;
        for (int i = 1; i < 8; ++i)
            F.autLag[i] = std::max (2.0f, F.d0 * std::exp2 (-(float) i * 5.0f / 7.0f));
    }

    // VIII Cataract: Links vom Mittelpunkt faellt der Chirp, rechts steigt er
    {
        const float e = (p.ebb - 0.5f) * 2.0f;
        F.catC = std::clamp (-e * 0.8f, -0.8f, 0.8f);
        F.dCat = std::max (2.0f, F.d0 - compM - dcComp - 32.0f * phaseDelayAP (F.catC, omega));
    }

    // IX Gravity Warp
    F.gravSub = 0.15f + 0.7f * p.ebb;
    F.gravDiff = p.flow;

    // III Perpetuum: Regelung im Loop
    F.agcRate = 0.0004f + 0.02f * p.ebb * p.ebb;
    F.agcDepth = 1.0f - 0.5f * p.ebb;
    F.kneeK = 3.0f - 1.8f * p.flow;
    F.kneeOff = 0.4f * p.flow;
    {
        const float th = std::tanh (F.kneeOff);
        F.kneeNorm = 1.0f / (F.kneeK * (1.0f - th * th));
    }

    // Orbit
    {
        const float th = 2.0f * pi * p.orbit;
        F.orbitCos = std::cos (th);
        F.orbitSin = std::sin (th);
        F.orbitOn = p.orbit > 1e-4f && p.orbit < 1.0f - 1e-4f;
    }

    // Mutationen
    F.mi = std::min ((int) p.mut, numMutations - 2);
    F.mf = p.mut - (float) F.mi;
    {
        // Leistungsnahe Ueberblendung: Mittelweg zwischen linear (korreliert) und cos/sin (unkorreliert) -> kein Pegeleinbruch/-buckel
        const float th = 0.5f * pi * F.mf;
        F.mwA = 0.5f * (1.0f - F.mf) + 0.5f * std::cos (th);
        F.mwB = 0.5f * F.mf + 0.5f * std::sin (th);
        F.lvlK = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
        F.lvlDown = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
        F.lvlUp = 1.0f - std::exp (-1.0f / (0.06f * (float) sr));
    }
    F.envAtt = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
    F.envRel = 1.0f - std::exp (-1.0f / (0.12f * (float) sr));
    {
        const float r = p.rend, b = p.bind;

        // III Heterodyne: Traeger +-30 Halbtoene um die Kamm-Tonhoehe
        const float fc = std::min (F.f0 * std::exp2 ((r - 0.5f) * 60.0f / 12.0f), 0.45f * (float) sr);
        F.hetInc = fc / (float) sr;
        F.hetFb = std::max (0.0f, b - 0.5f) * 2.0f * 1.6f;
        F.hetDepth = std::min (1.0f, b * 2.0f);
        F.hetRing = std::max (0.0f, b - 0.5f) * 2.0f;

        // IV Plasma Arc: 20 Zuendungen/s ... ca. 3 kHz
        const float rate = 20.0f * std::pow (150.0f, r);
        F.plasmaInc = std::min (rate, 0.45f * (float) sr) / (float) sr;
        F.plasmaDecay = std::exp (-1.0f / (std::max (2.0f, 0.35f / rate * (float) sr)));

        // VII JPEG Codec: Kantenring-Band 300 Hz ... 6 kHz
        const float jc = std::min (300.0f * std::pow (20.0f, r), 0.45f * (float) sr);
        const float jg = std::tan (pi * jc / (float) sr);
        F.jA1 = 1.0f / (1.0f + jg * (jg + 0.25f));
        F.jA2 = jg * F.jA1;
        F.jA3 = jg * F.jA2;
        F.jGain = 3.5f * (1.0f + 1.2f * r);   // haelt den Ring-Anteil ueber das Band etwa konstant

        // VIII Waveset: halbe Geschwindigkeit ... doppelt ... rueckwaerts; Dichte jeder ... jeder achte
        F.wsRate = r <= 0.66f ? 0.5f * std::pow (4.0f, r / 0.66f) : -(1.0f + (r - 0.66f) / 0.34f);
        F.wsDensity = 1 + (int) std::lround (7.0f * b);

        // IX Glossa: Grundton in Stimmlage (ca. 106-212 Hz) gefaltet
        F.glossaF = F.f0 * std::exp2 (std::round (std::log2 (150.0f / F.f0)));
        F.glossaSub = std::max (0.0f, b - 0.5f) * 2.0f;

        // Normierung fuer die Mutation im Loop (kleinsignal-seitig etwa Verstaerkung 1)
        const float amountI = std::min (1.0f, r * 8.0f), kLow = 1.0f + 11.0f * r;
        const float gF = 1.0f + 7.0f * r, T = 1.0f - 0.75f * b, gj = 1.0f + 3.0f * b;
        F.inv[0] = 1.0f / (1.0f + amountI * (kLow - 1.0f));
        F.inv[1] = F.inv[2] = F.inv[3] = 1.0f;
        F.inv[4] = T / gF;
        F.inv[5] = 1.0f / (0.8f * (1.0f + 30.0f * r));
        F.inv[6] = 1.0f / (gj * 3.5f);
        F.inv[7] = F.inv[8] = 1.0f;
    }

    // Etch (DJ-Filter)
    {
        const float ae = std::abs (p.etch);
        if (ae < 0.005f)
            F.etchType = 0;
        else
        {
            F.etchType = p.etch < 0.0f ? -1 : 1;
            float fc = p.etch < 0.0f ? 20000.0f * std::pow (0.005f, ae) : 20.0f * std::pow (300.0f, ae);
            fc = std::min (fc, 0.45f * (float) sr);
            const float g = std::tan (pi * fc / (float) sr);
            const float Q = 0.707f + 9.0f * p.q * p.q;
            F.ek = 1.0f / Q;
            F.eg = g;
            F.ea1 = 1.0f / (1.0f + g * (g + F.ek));
            F.ea2 = g * F.ea1;
            F.ea3 = g * F.ea2;
            F.etchBlend = std::min (1.0f, ae * 10.0f);
        }
    }

    // Reverb
    // Seep lehnt sich an das Feedback des Kamms an: mehr Feed, laengerer Tail (so atmet der Tail mit dem Ring)
    F.rt60 = 0.3f * std::pow (30.0f, p.seep) * (0.6f + 0.8f * std::min (1.0f, std::abs (p.feed) / 0.6f));
    F.revWet = std::min (1.0f, std::abs (p.melt) * 1.25f);
    F.shimmerOn = p.melt > 0.02f;
    return F;
}

// ---------------------------------------------------------------------------------------------
// Bausteine
// ---------------------------------------------------------------------------------------------
class DelayLine
{
public:
    void prepare (int n) { buf.assign ((size_t) n, 0.0f); w = 0; }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }

    // Kubische Hermite-Interpolation, d in Samples (min. 2)
    float read (float d) const
    {
        const int size = (int) buf.size();
        d = std::clamp (d, 2.0f, (float) (size - 4));
        float rp = (float) w - d;
        if (rp < 0.0f) rp += (float) size;
        const int i0 = std::min ((int) rp, size - 1);
        const float f = rp - (float) i0;

        const float ym1 = at (i0 - 1, size), y0 = at (i0, size);
        const float y1 = at (i0 + 1, size), y2 = at (i0 + 2, size);

        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

    void write (float v)
    {
        buf[(size_t) w] = v;
        if (++w >= (int) buf.size()) w = 0;
    }

private:
    float at (int i, int size) const
    {
        if (i >= size) i -= size;
        if (i < 0) i += size;
        return buf[(size_t) i];
    }

    std::vector<float> buf;
    int w = 0;
};

struct Svf
{
    float ic1 = 0.0f, ic2 = 0.0f;

    float process (float x, const Frame& F)
    {
        if (F.etchType == 0) { ic1 = ic2 = 0.0f; return x; }
        const float v3 = x - ic2;
        const float v1 = F.ea1 * ic1 + F.ea2 * v3;
        const float v2 = ic2 + F.ea2 * ic1 + F.ea3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        const float y = F.etchType < 0 ? v2 : x - F.ek * v1 - v2;
        return x + F.etchBlend * (y - x);
    }
};

// ---------------------------------------------------------------------------------------------
// Mutationen I-IX (eigene Implementierungen nach der Beschreibung im Handbuch)
// ---------------------------------------------------------------------------------------------
inline float tri (float x)   // Dreieck-Faltung, Periode 4, Steigung 1 bei 0
{
    return (2.0f / pi) * std::asin (std::sin (0.5f * pi * x));
}

inline float lcgNoise (uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return (float) (int32_t) s * (1.0f / 2147483648.0f);
}

struct MutState
{
    // I Transformer Sat
    float lpLow = 0.0f, lpTop = 0.0f;
    // II Starved Tube
    float env2 = 0.0f;
    // III Heterodyne
    float ph3 = 0.0f, osc3 = 0.0f;
    // IV Plasma Arc
    float ph4 = 0.0f, pulse4 = 0.0f, amp4 = 1.0f, env4 = 0.0f;
    uint32_t rng4 = 12345u;
    int strikes = 0;
    // VI Octave Fuzz
    float dcLp6 = 0.0f;
    // VII JPEG Codec
    float prevq7 = 0.0f, ic1_7 = 0.0f, ic2_7 = 0.0f, env7 = 0.0f, held7 = 0.0f, cnt7 = 0.0f;
    // VIII Waveset
    std::vector<float> rec8, play8;
    int recLen8 = 0, playLen8 = 0, count8 = 0;
    float playPos8 = 0.0f, prev8 = 0.0f;
    bool playing8 = false, affected8 = false;
    // IX Glossa
    float env9 = 0.0f, ph9 = 0.0f, sub9 = 0.0f, jit9 = 0.0f;
    float ic1_9[3] {}, ic2_9[3] {}, g9[3] {}, k9 = 0.1f;
    uint32_t rng9 = 777u;
    int upd9 = 0;
    // Morph: aktive Typen und Pegelanpassung (Ausgang folgt dem Eingangspegel)
    int actA = -1, actB = -1;
    float lmIn = 0.0f, lmOut = 0.0f, lmGain = 1.0f;

    void reset()
    {
        *this = MutState();
        rec8.assign (4096, 0.0f);
        play8.assign (4096, 0.0f);
    }

    void clearState()   // Zustand zuruecksetzen, ohne Speicher neu zuzuteilen (Audio-Thread)
    {
        auto r = std::move (rec8), p = std::move (play8);
        *this = MutState();
        rec8 = std::move (r);
        play8 = std::move (p);
        std::fill (rec8.begin(), rec8.end(), 0.0f);
        std::fill (play8.begin(), play8.end(), 0.0f);
    }
};

inline float mutateType (int type, float s, MutState& m, const Frame& F)
{
    const float r = F.p.rend, b = F.p.bind;
    const float sr = (float) F.sr;

    switch (type)
    {
        case 0: // I Transformer Sat: Tiefen werden haerter gesaettigt, die Hoehen separat weich
        {
            const float amount = std::min (1.0f, r * 8.0f);
            m.lpLow += std::min (0.5f, 2.0f * pi * 250.0f / sr) * (s - m.lpLow);
            const float low = m.lpLow, high = s - low;
            const float kLow = 1.0f + 11.0f * r, kHigh = 1.0f + 2.0f * r;
            const float off = 0.6f * b;
            const float th = std::tanh (kLow * off);
            const float lowS = (std::tanh (kLow * (low + off)) - th) / std::tanh (kLow);
            const float highS = std::tanh (kHigh * high) / std::tanh (kHigh);
            float y = lowS + highS;
            m.lpTop += (0.95f - 0.6f * r) * (y - m.lpTop);
            return s + amount * (m.lpTop - s);
        }

        case 1: // II Starved Tube: Vorspannung sackt unter Last ab
        {
            const float a = std::abs (s);
            m.env2 += (a > m.env2 ? F.envAtt : F.envRel) * (a - m.env2);
            const float g = 1.0f + 3.0f * b;
            const float sag = r * m.env2;
            const float geff = g / (1.0f + 3.0f * sag);
            const float off = 0.4f * b + 0.5f * sag;
            const float th = std::tanh (geff * off);
            const float y = (std::tanh (geff * (s + off)) - th) / (geff * (1.0f - th * th));
            return y / (1.0f + 1.5f * sag);
        }

        case 2: // III Heterodyne: Ringmodulation mit Traeger, der auf die Kamm-Tonhoehe gelockt ist
        {
            m.ph3 += F.hetInc;
            if (m.ph3 >= 1.0f) m.ph3 -= 1.0f;
            const float osc = std::sin (2.0f * pi * m.ph3 + F.hetFb * m.osc3);
            m.osc3 = osc;
            const float am = s * (1.0f - F.hetDepth + F.hetDepth * (0.5f + 0.5f * osc));
            return am + F.hetRing * (s * osc - am);
        }

        case 3: // IV Plasma Arc: selbsttaktende Entladung (relaxation oscillator)
        {
            m.ph4 += F.plasmaInc;
            if (m.ph4 >= 1.0f)
            {
                m.ph4 -= 1.0f;
                m.pulse4 = 1.0f;
                m.amp4 = 0.6f + 0.4f * std::abs (lcgNoise (m.rng4));
                ++m.strikes;
            }
            m.pulse4 *= F.plasmaDecay;
            const float raw = m.amp4 * m.pulse4 * lcgNoise (m.rng4);

            const float a = std::abs (s);
            m.env4 += (a > m.env4 ? F.envAtt : F.envRel) * (a - m.env4);

            const float c = (b - 0.5f) * 2.0f;
            if (c < 0.0f) return (1.0f + c) * raw + (-c) * 0.6f * s;
            return raw * std::max (0.0f, 1.0f - c * 3.0f * m.env4);
        }

        case 4: // V Strata Fold: Gleichrichter-Morph, dann Wavefolder
        {
            const float x1 = s * (1.0f - r) + std::abs (s) * r;
            const float gF = 1.0f + 7.0f * r;
            const float T = 1.0f - 0.75f * b;
            return tri (gF * x1 / T);
        }

        case 5: // VI Octave Fuzz
        {
            const float rect = 2.0f * std::abs (s);
            m.dcLp6 += 0.0006f * (rect - m.dcLp6);
            const float oct = rect - m.dcLp6;
            const float x = s * (1.0f - 0.7f * b) + oct * b;
            const float g = 1.0f + 30.0f * r;
            return 0.8f * std::tanh (g * x);
        }

        case 6: // VII JPEG Codec: Faltung, Quantisierung, Kantenringen, Quadrat-Oktave
        {
            const float gj = 1.0f + 3.0f * b;
            const float x1 = tri (gj * s);
            const float L = 64.0f - 61.0f * b;
            float q = std::round (x1 * L) / L;

            const float fac = 1.0f + 3.0f * b;
            m.cnt7 += 1.0f;
            if (m.cnt7 >= fac) { m.cnt7 -= fac; m.held7 = q; }
            q = 0.5f * (q + m.held7);

            const float edge = q - m.prevq7;   // Stufen der Quantisierung regen den Ring breitbandig an
            m.prevq7 = q;
            const float v3 = edge - m.ic2_7;
            const float v1 = F.jA1 * m.ic1_7 + F.jA2 * v3;
            const float v2 = m.ic2_7 + F.jA2 * m.ic1_7 + F.jA3 * v3;
            m.ic1_7 = 2.0f * v1 - m.ic1_7;
            m.ic2_7 = 2.0f * v2 - m.ic2_7;

            const float a = std::abs (s);
            m.env7 += (a > m.env7 ? F.envAtt : F.envRel) * (a - m.env7);
            const float sq = m.env7 > 0.02f ? (a > 0.5f * m.env7 ? 0.1f : -0.1f) : 0.0f;
            return q + 0.4f * std::tanh (2.5f * F.jGain * v1) + sq;   // Ring weich begrenzt: Gesamtpegel bleibt unter ca. 1,5
        }

        case 7: // VIII Waveset: Einzelzyklen zwischen Nulldurchgaengen umordnen
        {
            const bool cross = (m.prev8 <= 0.0f && s > 0.0f);
            m.prev8 = s;
            const int maxLen = (int) m.rec8.size();

            if (cross || m.recLen8 >= maxLen)
            {
                if (m.recLen8 > 8)
                {
                    std::swap (m.rec8, m.play8);
                    m.playLen8 = m.recLen8;
                    m.affected8 = (m.count8 % F.wsDensity) == 0;
                    ++m.count8;
                    m.playPos8 = F.wsRate >= 0.0f ? 0.0f : (float) (m.playLen8 - 1);
                    m.playing8 = true;
                }
                m.recLen8 = 0;
            }
            if (m.recLen8 < maxLen) m.rec8[(size_t) m.recLen8++] = s;

            if (! m.affected8) return s;

            float out = 0.0f;
            if (m.playing8)
            {
                const int i0 = std::clamp ((int) m.playPos8, 0, m.playLen8 - 1);
                const int i1 = std::min (i0 + 1, m.playLen8 - 1);
                const float f = m.playPos8 - (float) i0;
                out = m.play8[(size_t) i0] * (1.0f - f) + m.play8[(size_t) i1] * f;
                m.playPos8 += F.wsRate;
                if (m.playPos8 >= (float) m.playLen8 || m.playPos8 < 0.0f) m.playing8 = false;
            }
            return out;
        }

        case 8: // IX Glossa: Stimme aus Puls und Rauschen, vom Eingang gesteuert, durch Formanten geformt
        {
            const float a = std::abs (s);
            m.env9 += (a > m.env9 ? F.envAtt : F.envRel) * (a - m.env9);
            const float gate = std::min (1.0f, std::sqrt (std::max (0.0f, m.env9 - 0.003f) * 8.0f));
            const float open = std::clamp (m.env9 * 3.0f, 0.0f, 1.0f);   // leise "ee", laut Richtung "ah"

            // Grundton, Jitter und Subharmonische
            m.jit9 += 0.001f * (lcgNoise (m.rng9) - m.jit9);
            const float inc = F.glossaF / sr * (1.0f + F.glossaSub * 0.4f * m.jit9);
            m.ph9 += inc;
            if (m.ph9 >= 1.0f) m.ph9 -= 1.0f;
            m.sub9 += 0.5f * inc;
            if (m.sub9 >= 1.0f) m.sub9 -= 1.0f;
            auto glottis = [] (float p) { return p < 0.4f ? 0.5f * (1.0f - std::cos (2.0f * pi * p / 0.4f)) : 0.0f; };
            const float pulse = glottis (m.ph9) + F.glossaSub * glottis (m.sub9);
            const float noise = (0.15f + 0.6f * open) * lcgNoise (m.rng9);
            const float voice = (pulse + noise) * gate;

            // Formantkoeffizienten alle 32 Samples neu berechnen
            if ((m.upd9++ & 31) == 0)
            {
                const float f1 = 270.0f + (730.0f - 270.0f) * open;
                const float f2 = 2290.0f + (1090.0f - 2290.0f) * open;
                const float f3 = 3010.0f + (2440.0f - 3010.0f) * open;
                const float fs[3] = { f1, f2, f3 };
                const float rot = std::max (0.0f, b - 0.5f) * 2.0f;
                const float Q = 2.0f + 23.0f * std::min (1.0f, b * 2.0f);
                m.k9 = 1.0f / Q;
                for (int i = 0; i < 3; ++i)
                {
                    float lf = std::log2 (fs[i] / 200.0f) + 4.0f * rot;
                    lf -= 4.0f * std::floor (lf / 4.0f);
                    const float fc = std::min (200.0f * std::exp2 (lf), 0.45f * sr);
                    m.g9[i] = std::tan (pi * fc / sr);
                }
            }

            const float bankIn = (1.0f - r) * s + r * voice;
            const float w[3] = { 1.0f, 0.7f, 0.4f };
            float bank = 0.0f;
            for (int i = 0; i < 3; ++i)
            {
                const float g = m.g9[i], k = m.k9;
                const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                const float v3 = bankIn - m.ic2_9[i];
                const float v1 = a1 * m.ic1_9[i] + a2 * v3;
                const float v2 = m.ic2_9[i] + a2 * m.ic1_9[i] + a3 * v3;
                m.ic1_9[i] = 2.0f * v1 - m.ic1_9[i];
                m.ic2_9[i] = 2.0f * v2 - m.ic2_9[i];
                bank += w[i] * k * v1;
            }
            bank *= 1.2f;
            return (1.0f - r) * (0.5f * s + 0.5f * bank) + r * bank;
        }

        default:
            return s;
    }
}

// Setzt den Zustand eines einzelnen Typs zurueck, ohne Speicher neu zuzuteilen (Audio-Thread).
// Wird beim Eintreten in den Morph aufgerufen: ein Typ, der lange nicht lief, hat sonst veraltete Filter-/Phasenzustaende
// und knackt beim Wiedereinblenden.
inline void resetMutType (MutState& m, int type)
{
    switch (type)
    {
        case 0: m.lpLow = m.lpTop = 0.0f; break;
        case 1: m.env2 = 0.0f; break;
        case 2: m.ph3 = 0.0f; m.osc3 = 0.0f; break;
        case 3: m.ph4 = 0.0f; m.pulse4 = 0.0f; m.amp4 = 1.0f; m.env4 = 0.0f; break;
        case 5: m.dcLp6 = 0.0f; break;
        case 6: m.prevq7 = m.ic1_7 = m.ic2_7 = m.env7 = m.held7 = m.cnt7 = 0.0f; break;
        case 7:
            std::fill (m.rec8.begin(), m.rec8.end(), 0.0f);
            std::fill (m.play8.begin(), m.play8.end(), 0.0f);
            m.recLen8 = m.playLen8 = m.count8 = 0;
            m.playPos8 = m.prev8 = 0.0f; m.playing8 = m.affected8 = false;
            break;
        case 8:
            m.env9 = m.ph9 = m.sub9 = m.jit9 = 0.0f;
            for (int i = 0; i < 3; ++i) m.ic1_9[i] = m.ic2_9[i] = 0.0f;
            m.upd9 = 0;
            break;
        default: break;
    }
}

inline float mutateMorph (float s, MutState& st, const Frame& F, bool loop)
{
    const int A = F.mi, B = F.mf > 1e-4f ? F.mi + 1 : -1;
    if (st.actA != A || st.actB != B)
    {
        if (A != st.actA && A != st.actB) resetMutType (st, A);
        if (B >= 0 && B != st.actA && B != st.actB) resetMutType (st, B);
        st.actA = A;
        st.actB = B;
    }

    float m = mutateType (A, s, st, F);
    if (loop) m *= F.inv[A];
    float m2 = 0.0f;
    if (B >= 0)
    {
        m2 = mutateType (B, s, st, F);
        if (loop) m2 *= F.inv[B];
    }

    if (loop)   // im Loop bleibt die lineare Ueberblendung (Schleifenverstaerkung darf nicht ansteigen)
        return B >= 0 ? m * (1.0f - F.mf) + m2 * F.mf : m;

    const float out = B >= 0 ? m * F.mwA + m2 * F.mwB : m;

    // Pegelanpassung: der Ausgang soll etwa so laut sein wie der Eingang, egal welche Mutation (und welche Mischung) gerade klingt.
    // Gewinn sinkt schnell (kein Ueberschiessen bei neuem Anschlag), steigt langsam. Bei stillem Eingang geht er zurueck auf 1.
    st.lmIn += F.lvlK * (s * s - st.lmIn);
    st.lmOut += F.lvlK * (out * out - st.lmOut);
    float target = 1.0f;
    if (st.lmIn > 1e-8f && st.lmOut > 1e-12f)
        target = std::clamp (std::sqrt (st.lmIn / st.lmOut), 0.01f, 16.0f);
    st.lmGain += (target < st.lmGain ? F.lvlDown : F.lvlUp) * (target - st.lmGain);
    return out * st.lmGain;
}

// Oktav-Pitchshifter (zwei ueberblendete Abgriffe), fuer Aer
class PitchUp
{
public:
    void prepare (double sr)
    {
        W = std::max (64, (int) (0.032 * sr));
        dl.prepare (W + 16);
        phase = 0.0f;
    }

    void clear() { dl.clear(); phase = 0.0f; }

    float process (float x)
    {
        dl.write (x);
        phase += 1.0f / (float) W;
        if (phase >= 1.0f) phase -= 1.0f;
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;
        const float s1 = std::sin (pi * phase), s2 = std::sin (pi * p2);
        const float a = dl.read (2.0f + (1.0f - phase) * (float) W);
        const float b = dl.read (2.0f + (1.0f - p2) * (float) W);
        return s1 * s1 * a + s2 * s2 * b;
    }

private:
    DelayLine dl;
    int W = 1536;
    float phase = 0.0f;
};

// Stereo-Feedback-Delay-Network (8 Leitungen, Hadamard), Ore = dunkel, Aer = Oktav-Shimmer
class Reverb
{
public:
    static constexpr int N = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const int base[N] = { 1087, 1283, 1471, 1693, 1901, 2143, 2381, 2617 };
        for (int i = 0; i < N; ++i)
        {
            len[i] = std::max (16, (int) std::lround (base[i] * sr / 48000.0));
            line[i].prepare (len[i] + 8);
        }
        shifter[0].prepare (sr);
        shifter[1].prepare (sr);
        reset();
    }

    void reset()
    {
        for (int i = 0; i < N; ++i) { lp[i] = 0.0f; gain[i] = 0.9f; }
        lastRt = -1.0f;
        shim = 0.0f;
    }

    // Beim Durchqueren von Melt = Mitte: nichts bleibt von der vorigen Stimme uebrig (ohne Speicherzuteilung)
    void clear()
    {
        for (int i = 0; i < N; ++i) { line[i].clear(); lp[i] = 0.0f; }
        shim = 0.0f;
        shifter[0].clear();
        shifter[1].clear();
    }

    void process (float inL, float inR, const Frame& F, float& outL, float& outR)
    {
        if (lastRt < 0.0f || std::abs (F.rt60 - lastRt) > 1e-3f * lastRt)
        {
            lastRt = F.rt60;
            for (int i = 0; i < N; ++i)
                gain[i] = std::pow (10.0f, -3.0f * (float) len[i] / ((float) sr * F.rt60));
        }
        shim += 0.002f * ((F.shimmerOn ? 0.10f : 0.0f) - shim);
        // Matter biegt die Helligkeit des Tails: Rubber (dunkel) daempft die Hoehen im Tank staerker, Crystal (hell) laesst sie stehen
        const float da = std::clamp (0.3f + 0.3f * (shim / 0.10f) + 0.4f * F.p.matter, 0.05f, 0.95f);
        const float fdnScale = 1.0f - 2.2f * shim;   // haelt die Gesamtschleife (FDN + Shimmer) unter 1

        float s[N], raw[N];
        for (int i = 0; i < N; ++i)
        {
            lp[i] += da * (line[i].read ((float) len[i]) - lp[i]);
            raw[i] = lp[i];
            s[i] = lp[i] * gain[i] * fdnScale;
        }

        for (int h = 1; h < N; h *= 2)
            for (int i = 0; i < N; i += 2 * h)
                for (int j = i; j < i + h; ++j)
                {
                    const float a = s[j], b = s[j + h];
                    s[j] = a + b;
                    s[j + h] = a - b;
                }

        const float oL = 0.5f * (raw[0] + raw[2] + raw[4] + raw[6]);
        const float oR = 0.5f * (raw[1] + raw[3] + raw[5] + raw[7]);
        const float shL = shifter[0].process (oL) * shim;
        const float shR = shifter[1].process (oR) * shim;

        for (int i = 0; i < N; ++i)
        {
            const bool even = (i % 2) == 0;
            const float in = 0.35f * (even ? inL : inR) + (even ? shL : shR);
            line[i].write (s[i] * 0.35355339f + in);
        }
        outL = oL;
        outR = oR;
    }

private:
    double sr = 48000.0;
    int len[N] {};
    DelayLine line[N];
    float lp[N] {};
    float gain[N] {};
    float lastRt = -1.0f, shim = 0.0f;
    PitchUp shifter[2];
};

// ---------------------------------------------------------------------------------------------
// Zustaende fuer die Kaemme IV-IX (eigene Implementierungen nach der Beschreibung im Handbuch)
// ---------------------------------------------------------------------------------------------
struct Bp   // TPT-Zustandsvariablenfilter: Bandpass mit Spitzenverstaerkung 1, dazu Tief- und Hochpass
{
    float ic1 = 0.0f, ic2 = 0.0f, a1 = 0.5f, a2 = 0.1f, a3 = 0.01f, k = 1.0f, g = 0.1f;

    void setup (float fc, float Q, float sr)
    {
        g = std::tan (pi * std::min (fc, 0.45f * sr) / sr);
        k = 1.0f / Q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void process (float x, float& bp, float& lp, float& hp)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        bp = k * v1;
        lp = v2;
        hp = x - k * v1 - v2;
    }
};

// IV Empyrean Cascade: acht abgestimmte Resonatoren, vom Kamm angeregt, ringfoermig gekoppelt
struct EmpState
{
    std::array<Bp, 8> res;
    std::array<float, 8> y {}, wgt {}, gq {};
    float hit = 0.0f, envB = 0.0f, gateEnv = 0.0f;
    int upd = 0;

    float process (float e, const Frame& F)
    {
        const float a = std::abs (e);
        hit += (a > hit ? F.envAtt : F.envRel) * (a - hit);

        if ((upd++ & 15) == 0)
        {
            static const float bell[8] = { 1.0f, 2.756f, 5.404f, 8.933f, 13.34f, 18.64f, 24.8f, 31.9f };
            const float bend = 1.0f + 0.03f * F.p.flow * std::min (1.0f, hit * 2.0f);   // harte Anschlaege biegen die Tonhoehe
            for (int i = 0; i < 8; ++i)
            {
                const float harm = (float) (i + 1);
                const float f = F.f0 * (harm + F.p.ebb * (bell[i] - harm)) * bend;
                const float tau = F.empTau / (1.0f + 0.35f * (float) i);
                const float Q = std::clamp (pi * f * tau, 0.7f, 4000.0f);
                res[(size_t) i].setup (f, Q, (float) F.sr);
                gq[(size_t) i] = 100.0f * std::sqrt (1.0f / res[(size_t) i].k);   // selektiv: Flanken bleiben leise, Pegel kommt aus der Resonanz
                wgt[(size_t) i] = f < 0.45f * (float) F.sr ? 0.25f / (1.0f + 0.3f * (float) i) : 0.0f;
            }
        }

        float sum = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            const float prev = y[(size_t) ((i + 7) & 7)];
            const float shaped = std::tanh (prev + 8.0f * F.empCrash * prev * prev * prev);
            float bp, lp, hp;
            res[(size_t) i].process (e + F.empCpl * shaped, bp, lp, hp);
            y[(size_t) i] = bp;
            sum += bp * wgt[(size_t) i] * gq[(size_t) i];
        }
        // Pegelregelung: starke Resonanzen werden auf einen sinnvollen Pegel begrenzt, schwache bleiben unberuehrt
        const float as = std::abs (sum);
        envB += (as > envB ? F.empAtt : F.empRel) * (as - envB);
        // Gate: sehr leise Anregung (Rauschboden) wird nicht auf Ringpegel hochverstaerkt; langer Nachlauf haelt den Ausklang
        gateEnv += (a > gateEnv ? F.envAtt : F.empGateRel) * (a - gateEnv);
        return sum / (1.0f + 3.0f * envB) * std::min (1.0f, gateEnv * 500.0f);
    }
};

// V Oiler: Tonhoehen-Drift, rueckwaerts gelesene Abschnitte im Loop, Phaser mit Regeneration danach
struct OilState
{
    float dev = 0.0f, revPh = 0.0f, env = 0.0f, lfo = 0.0f, fbPrev = 0.0f;
    uint32_t rng = 4242u;
    float apX[6] {}, apY[6] {};

    float read (const DelayLine& dl, const Frame& F)
    {
        dev += 0.002f * (lcgNoise (rng) * F.oilDrift - dev);
        dev = std::clamp (dev, -0.03f, 0.03f);
        const float d1 = F.dG * (1.0f + dev);
        const float normal = dl.read (d1);
        if (F.oilRev < 1e-3f) return normal;

        const float L = std::max (64.0f, std::min (0.5f * d1, 4000.0f));
        const float rate = 1.0f + F.oilSpeed;   // Leseposition laeuft mit Tempo -oilSpeed rueckwaerts
        revPh += 1.0f / L;
        if (revPh >= 1.0f) revPh -= 1.0f;
        float p2 = revPh + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;
        const float s1 = std::sin (pi * revPh), s2 = std::sin (pi * p2);
        const float rev = s1 * s1 * dl.read (d1 + rate * L * revPh) + s2 * s2 * dl.read (d1 + rate * L * p2);
        return normal * (1.0f - F.oilRev) + rev * F.oilRev;
    }

    float phaser (float w, const Frame& F)
    {
        const float a = std::abs (w);
        env += (a > env ? F.envAtt : F.envRel) * (a - env);
        lfo += (0.1f + 3.0f * F.p.ebb) / (float) F.sr;
        if (lfo >= 1.0f) lfo -= 1.0f;
        const float sweep = F.oilDepth * (4.0f * std::min (1.0f, env * 3.0f) + 0.7f * std::sin (2.0f * pi * lfo));
        const float fc = std::clamp (250.0f * std::exp2 (sweep), 40.0f, 0.45f * (float) F.sr);
        const float t = std::tan (pi * fc / (float) F.sr);
        const float c = (t - 1.0f) / (t + 1.0f);

        float x = w + F.oilRegen * fbPrev;
        for (int i = 0; i < 6; ++i)
        {
            const float y = c * x + apX[i] - c * apY[i];
            apX[i] = x;
            apY[i] = y;
            x = y;
        }
        fbPrev = std::clamp (x, -4.0f, 4.0f);
        return 0.5f * (w + x);
    }
};

// VI Pneuma: Formant-Tracker (gemeinsam) und vier Grain-Strom-Abgriffe pro Kanal
struct PneumaTracker
{
    static constexpr int NB = 24;
    std::array<Bp, NB> band;
    std::array<float, NB> env {};
    std::array<float, 4> freq { 400.0f, 1200.0f, 2400.0f, 3600.0f };
    int cnt = 0;

    static float bandFreq (float idx) { return 150.0f * std::pow (6500.0f / 150.0f, idx / (float) (NB - 1)); }

    void prepare (float sr)
    {
        for (int i = 0; i < NB; ++i) band[(size_t) i].setup (bandFreq ((float) i), 6.0f, sr);
    }

    void analyse (float x)
    {
        for (int i = 0; i < NB; ++i)
        {
            float bp, lp, hp;
            band[(size_t) i].process (x, bp, lp, hp);
            env[(size_t) i] += 0.01f * (std::abs (bp) - env[(size_t) i]);
        }
        if (++cnt >= 256) { cnt = 0; pick(); }
    }

    void pick()
    {
        float total = 0.0f;
        for (float e : env) total += e;
        if (total < 1e-4f) return;

        std::array<int, NB> idx {};
        int n = 0;
        for (int i = 0; i < NB; ++i)
        {
            const float l = i > 0 ? env[(size_t) i - 1] : 0.0f, r = i < NB - 1 ? env[(size_t) i + 1] : 0.0f;
            if (env[(size_t) i] > l && env[(size_t) i] >= r) idx[(size_t) n++] = i;
        }
        std::sort (idx.begin(), idx.begin() + n, [this] (int a, int b) { return env[(size_t) a] > env[(size_t) b]; });
        n = std::min (n, 4);
        std::sort (idx.begin(), idx.begin() + n);

        for (int j = 0; j < n; ++j)
        {
            const int i = idx[(size_t) j];
            float pos = (float) i;
            if (i > 0 && i < NB - 1)
            {
                const float a = env[(size_t) i - 1], b = env[(size_t) i], c = env[(size_t) i + 1];
                const float den = a - 2.0f * b + c;
                if (std::abs (den) > 1e-9f) pos += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
            }
            freq[(size_t) j] += 0.3f * (bandFreq (pos) - freq[(size_t) j]);
        }
    }
};

struct PneumaCh
{
    std::array<Bp, 4> filt;
    std::array<float, 4> ph {}, fF { 400.0f, 1200.0f, 2400.0f, 3600.0f };
    int upd = 0;

    float process (const DelayLine& dl, const Frame& F, const PneumaTracker& T)
    {
        const float sr = (float) F.sr;
        if ((upd++ & 31) == 0)
        {
            // Ebb: Verschiebung und Spreizung der erkannten Formanten
            const float shift = (F.p.ebb - 0.5f) * 2.0f;
            float lg = 0.0f;
            for (float f : T.freq) lg += std::log (f);
            lg *= 0.25f;
            for (size_t i = 0; i < 4; ++i)
            {
                const float l = lg + (1.0f + shift) * (std::log (T.freq[i]) - lg) + 1.5f * shift * 0.693147f;
                fF[i] = std::clamp (std::exp (l), 100.0f, 0.45f * sr);
                filt[i].setup (fF[i], (i == 0 || i == 3) ? 0.8f : 6.0f, sr);
            }
        }

        const float lenFrac = 0.15f + 0.85f * F.p.flow;
        const float wB = std::clamp ((F.p.flow - 0.4f) * 2.5f, 0.0f, 1.0f);
        auto hann = [] (float u, float len) { return u < len ? 0.5f * (1.0f - std::cos (2.0f * pi * u / len)) : 0.0f; };

        float sum = 0.0f;
        for (size_t i = 0; i < 4; ++i)
        {
            const float tap = dl.read (F.dG * (1.0f + 0.9f * (float) i));
            float bp, lp, hp;
            filt[i].process (tap, bp, lp, hp);
            const float sig = i == 0 ? lp : (i == 3 ? hp : bp);

            ph[i] += std::clamp (4.0f + fF[i] / 50.0f, 4.0f, 200.0f) / sr;   // tiefe Formanten: langsame, lange Grains
            if (ph[i] >= 1.0f) ph[i] -= 1.0f;
            float p2 = ph[i] + 0.5f;
            if (p2 >= 1.0f) p2 -= 1.0f;
            sum += 1.8f * sig * (hann (ph[i], lenFrac) + wB * hann (p2, lenFrac));
        }
        return sum;
    }
};

// VII Stochastic Automaton: acht Abgriffe ueber fuenf Oktaven, von einem 1D-Zellularautomaten geschaltet
struct AutoState
{
    std::array<int, 8> cell { 0, 0, 0, 1, 0, 1, 1, 0 };
    std::array<float, 8> env {}, strength {};
    float count = 0.0f;
    uint32_t rng = 99u;

    void step (const Frame& F)
    {
        count += 1.0f;
        if (count >= F.autInterval)
        {
            count -= F.autInterval;
            std::array<int, 8> nc {};
            int sum = 0;
            for (size_t i = 0; i < 8; ++i)
            {
                const int l = cell[(i + 7) & 7], c = cell[i], r = cell[(i + 1) & 7];
                nc[i] = (F.autRule >> (l * 4 + c * 2 + r)) & 1;
                sum += nc[i];
            }
            cell = nc;
            if (sum == 0 || sum == 8) cell[(size_t) (std::abs (lcgNoise (rng)) * 7.99f)] ^= 1;   // tote Muster neu zuenden

            for (size_t i = 0; i < 8; ++i)
            {
                float u = cell[i] ? 1.0f : 0.35f;
                u += F.p.flow * 0.5f * (0.5f + 0.5f * lcgNoise (rng));   // Rauschen hebt schwache Abgriffe ueber die Schwelle
                strength[i] = std::clamp ((u - 0.6f) / 0.4f, 0.0f, 1.0f);
            }
        }
        for (size_t i = 0; i < 8; ++i)
            env[i] += (strength[i] > env[i] ? F.autAtt : F.autRel) * (strength[i] - env[i]);
    }
};

// VIII Cataract: lange Allpass-Kaskade mit frequenzabhaengiger Gruppenlaufzeit
struct CataCh
{
    float apX[32] {}, apY[32] {};

    float read (const DelayLine& dl, const Frame& F)
    {
        const float clean = dl.read (F.dG);
        float x = dl.read (F.dCat);
        const float c = F.catC;
        for (int i = 0; i < 32; ++i)
        {
            const float y = -c * x + apX[i] + c * apY[i];
            apX[i] = x;
            apY[i] = y;
            x = y;
        }
        return clean + F.p.flow * (x - clean);
    }
};

// IX Gravity Warp: vier gestauchte/gedehnte Abgriffe, Sub-Oktave (Oktavteiler), Diffusionskette
struct GravCh
{
    std::array<DelayLine, 4> dif;
    int len[4] {};
    float lpS = 0.0f, prev = 0.0f, flip = 1.0f;

    void clear()   // ohne neue Speicherzuteilung
    {
        for (auto& d : dif) d.clear();
        lpS = 0.0f; prev = 0.0f; flip = 1.0f;
    }

    void prepare (float sr)
    {
        const int base[4] = { 113, 163, 241, 367 };
        for (size_t i = 0; i < 4; ++i)
        {
            len[i] = std::max (8, (int) std::lround (base[i] * sr / 48000.0f));
            dif[i].prepare (len[i] + 8);
        }
    }

    float process (const DelayLine& dl, const Frame& F)
    {
        static const float bell[4] = { 1.0f, 2.756f, 5.404f, 8.933f };
        const float e = F.p.ebb;
        float sum = 0.0f;
        for (int j = 0; j < 4; ++j)
        {
            const float q = 1.0f + e * (bell[j] - 1.0f) + (1.0f - e) * 0.012f * ((float) j - 1.5f);
            sum += 0.25f * dl.read (F.dG / q);
        }

        const float a = std::clamp (2.0f * pi * 1.5f * F.f0 / (float) F.sr, 0.001f, 0.5f);
        lpS += a * (dl.read (F.dG) - lpS);
        if (prev <= 0.0f && lpS > 0.0f) flip = -flip;     // Oktavteiler: Vorzeichen kippt je Periode
        prev = lpS;
        const float sub = std::clamp (2.0f * lpS * flip, -1.0f, 1.0f);

        const float v = (1.0f - F.gravSub) * sum + F.gravSub * sub;

        const float ad = 0.7f * F.gravDiff;
        float x = v;
        for (size_t k = 0; k < 4; ++k)
        {
            const float vd = dif[k].read ((float) len[k]);
            const float w = x + ad * vd;
            dif[k].write (w);
            x = vd - ad * w;
        }
        return 2.5f * (v + F.gravDiff * (x - v));
    }
};

// ---------------------------------------------------------------------------------------------
// Etch-Filterbank: 16 Baender als Intervall-Leiter um eine feste Mitte (Tief- und Hochregal an den Enden)
// ---------------------------------------------------------------------------------------------
struct BankCoefs
{
    float a1[2][16] {}, a2[2][16] {}, a3[2][16] {};
    float k[16] {}, w[16] {};
    float norm = 1.0f, blend = 0.0f, clipT = 0.0f;
    bool on = false;
};

struct BankState { float ic1[16] {}, ic2[16] {}; };

class EtchBank
{
public:
    BankCoefs c;

    // Etch bestimmt den Abstand der Baender ueber den ganzen Regelweg: Ganzton am unteren Ende, Quinte knapp hinter der Mitte,
    // kleine Septime am oberen Ende. Q geht von breiter Neigung bis zu 16 abgestimmten Resonatoren.
    void update (double sr, float etch, float q, float clip)
    {
        c.clipT = clip > 0.001f ? std::pow (10.0f, -std::clamp (clip, 0.0f, 1.0f)) : 0.0f;   // Schwelle 1,0 ... 0,1
        const float t = 0.5f * (std::clamp (etch, -1.0f, 1.0f) + 1.0f);   // 0 = ganz links, 1 = ganz rechts
        c.on = true;
        c.blend = 1.0f;

        const float semis = 2.0f + 8.0f * t;
        const float Qb = 0.4f * std::pow (100.0f, std::clamp (q, 0.0f, 1.0f));

        for (int b = 0; b < 16; ++b)
        {
            c.k[b] = 1.0f / ((b == 0 || b == 15) ? std::clamp (0.5f + 0.15f * Qb, 0.5f, 4.0f) : Qb);
            c.w[b] = 1.0f;
            for (int ch = 0; ch < 2; ++ch)
            {
                float fb = 600.0f * std::exp2 (((float) b - 7.5f) * semis / 12.0f);
                const float split = b < 12 ? 0.015f : 0.0f;            // tiefe und mittlere Baender leicht links/rechts gespreizt
                fb *= 1.0f + (ch == 0 ? split : -split);
                fb = std::clamp (fb, 25.0f, 0.45f * (float) sr);
                const float g = std::tan (pi * fb / (float) sr);
                c.a1[ch][b] = 1.0f / (1.0f + g * (g + c.k[b]));
                c.a2[ch][b] = g * c.a1[ch][b];
                c.a3[ch][b] = g * c.a2[ch][b];
                if (ch == 0) gTab[b] = g;
            }
        }

        // Normierung: weisses Rauschen soll mit etwa dem gleichen Pegel herauskommen (konstanter Pegel ueber Q)
        double P = 0.0, W = 0.0;
        const int Np = 96;
        for (int i = 0; i < Np; ++i)
        {
            const double fq = 20.0 * std::pow (1000.0, ((double) i + 0.5) / Np);
            if (fq > 0.45 * sr) break;
            const double om = std::tan (3.14159265358979 * fq / sr);
            std::complex<double> sum (0.0, 0.0);
            for (int b = 0; b < 16; ++b)
            {
                const double Om = om / (double) gTab[b], k = (double) c.k[b];
                const std::complex<double> den (1.0 - Om * Om, k * Om);
                std::complex<double> H;
                if (b == 0)       H = 1.0 / den;
                else if (b == 15) H = std::complex<double> (-Om * Om, 0.0) / den;
                else              H = std::complex<double> (0.0, k * Om) / den;
                sum += (double) c.w[b] * H;
            }
            P += std::norm (sum) * fq;
            W += fq;
        }
        c.norm = (float) std::min (12.0, 1.0 / std::sqrt (std::max (P / std::max (W, 1.0), 1e-6)));
    }

    float process (float x, BankState& st, size_t ch) const
    {
        if (! c.on) return x;
        float sum = 0.0f;
        for (int b = 0; b < 16; ++b)
        {
            const float v3 = x - st.ic2[b];
            const float v1 = c.a1[ch][b] * st.ic1[b] + c.a2[ch][b] * v3;
            const float v2 = st.ic2[b] + c.a2[ch][b] * st.ic1[b] + c.a3[ch][b] * v3;
            st.ic1[b] = 2.0f * v1 - st.ic1[b];
            st.ic2[b] = 2.0f * v2 - st.ic2[b];
            float y;
            if (b == 0)       y = v2;                              // Tiefpass-Regal
            else if (b == 15) y = x - c.k[b] * v1 - v2;            // Hochpass-Regal
            else              y = c.k[b] * v1;                     // Bandpass mit Spitzenverstaerkung 1
            sum += c.w[b] * y;
        }
        float wet = sum * c.norm;
        if (c.clipT > 0.0f)   // Spitzen abrasieren: linear bis 60 % der Schwelle, danach weiche Kante bis zur Schwelle
        {
            const float T = c.clipT, a = std::abs (wet), knee = 0.6f * T;
            if (a > knee) wet = std::copysign (knee + 0.4f * T * std::tanh ((a - knee) / (0.4f * T)), wet);
        }
        return x + c.blend * (wet - x);
    }

private:
    float gTab[16] {};
};

// ---------------------------------------------------------------------------------------------
// Aeolian Self-Exciter: spielt sich selbst, wenn der Eingang etwa eine halbe Sekunde still ist
// ---------------------------------------------------------------------------------------------
struct Aeolian
{
    float env = 0.0f, quiet = 0.0f, level = 0.0f, gust = 0.0f;
    std::array<Bp, 2> res;
    std::array<uint32_t, 2> rng { 777u, 4711u };
    float gain = 1.0f;
    int upd = 0;

    void reset() { *this = Aeolian(); }

    void process (float inL, float inR, const Frame& F, float& aL, float& aR)
    {
        const float a = std::max (std::abs (inL), std::abs (inR));
        env += (a > env ? 0.05f : 0.0005f) * (a - env);
        quiet = env < 0.001f ? quiet + 1.0f / (float) F.sr : 0.0f;
        const float target = (F.p.aeolian && quiet > 0.5f) ? 1.0f : 0.0f;
        level += (target > level ? 4e-5f : 2e-4f) * (target - level);     // ca. 0,5 s ein, 0,1 s aus

        if (level < 1e-4f && target == 0.0f) { aL = aR = 0.0f; return; }

        if ((upd++ & 63) == 0)
        {
            const float Q = 25.0f;
            for (auto& r : res) r.setup (F.f0, Q, (float) F.sr);
            // Rauschen durch ein schmales Band: Pegel so anheben, dass etwa 0,05 effektiv beim Kamm ankommen
            gain = 0.05f / (0.58f * std::sqrt (pi * F.f0 / (Q * (float) F.sr)));
            gain = std::min (gain, 300.0f);
        }
        gust += 0.0003f * (lcgNoise (rng[0]) - gust);
        const float amp = gain * level * (0.6f + 0.4f * (0.5f + 0.5f * std::clamp (gust * 8.0f, -1.0f, 1.0f)));
        float bp, lp, hp;
        res[0].process (lcgNoise (rng[0]), bp, lp, hp); aL = bp * amp;
        res[1].process (lcgNoise (rng[1]), bp, lp, hp); aR = bp * amp;
    }
};

// ---------------------------------------------------------------------------------------------
// Freeze: faengt eine Schleife von der Laenge der aktuellen Verzoegerung ein und spielt sie anstelle des Eingangs
// ---------------------------------------------------------------------------------------------
struct Freezer
{
    static constexpr int slices = 8;

    std::array<std::vector<float>, 2> buf;
    int L = 0;
    bool active = false;
    float mix = 0.0f;                                  // Ueberblendung live <-> eingefroren
    std::array<float, 2> pos {}, oldPos {}, xf { 1.0f, 1.0f }, drift {}, lpRot {}, winS {}, winL {};
    std::array<float, slices> sliceRms {}, sliceZcr {};
    int beat = 0;
    uint32_t rng = 31337u;

    void prepare (int maxLen)
    {
        for (auto& b : buf) b.assign ((size_t) maxLen, 0.0f);
        reset();
    }

    void reset()
    {
        L = 0; active = false; mix = 0.0f;
        pos = {}; oldPos = {}; xf = { 1.0f, 1.0f }; drift = {}; lpRot = {}; winS = {}; winL = {};
        sliceRms = {}; sliceZcr = {};
        beat = 0;
    }

    // Letzte L Samples aus dem Eingangsverlauf uebernehmen; der Rand wird zu einer nahtlosen Schleife ueberblendet
    void capture (const std::array<std::vector<float>, 2>& hist, int writePos, int loopLen)
    {
        const int hsize = (int) hist[0].size();
        L = std::clamp (loopLen, 16, (int) buf[0].size() - 80);
        L = std::min (L, hsize - 80);
        const int X = std::min (64, L / 4);
        const int N = L + X;
        for (size_t c = 0; c < 2; ++c)
        {
            for (int i = 0; i < N; ++i)
                buf[c][(size_t) i] = hist[c][(size_t) (((writePos - N + i) % hsize + hsize) % hsize)];
            for (int i = 0; i < X; ++i)
            {
                const float t = (float) i / (float) X;
                buf[c][(size_t) i] = buf[c][(size_t) i] * t + buf[c][(size_t) (L + i)] * (1.0f - t);
            }
        }
        // Merkmale der Scheiben (Pegel, Nulldurchgangsrate) fuer Mosaic
        const int sl = std::max (1, L / slices);
        for (int s = 0; s < slices; ++s)
        {
            float e = 0.0f; int z = 0;
            for (int i = 0; i < sl; ++i)
            {
                const float v = 0.5f * (buf[0][(size_t) (s * sl + i)] + buf[1][(size_t) (s * sl + i)]);
                e += v * v;
                if (i > 0) { const float pv = 0.5f * (buf[0][(size_t) (s * sl + i - 1)] + buf[1][(size_t) (s * sl + i - 1)]); if ((v > 0) != (pv > 0)) ++z; }
            }
            sliceRms[(size_t) s] = std::sqrt (e / (float) sl);
            sliceZcr[(size_t) s] = (float) z / (float) sl;
        }
        pos = {}; oldPos = {}; xf = { 1.0f, 1.0f };
        winS = { 0.0f, 0.0f }; winL = { (float) L, (float) L };
        beat = 0;
    }

    float rnd() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) * (1.0f / 16777216.0f); }   // 0..1

    float readLin (size_t c, float p) const
    {
        const int i0 = (int) p;
        const float f = p - (float) i0;
        const int i1 = i0 + 1 >= L ? 0 : i0 + 1;
        return buf[c][(size_t) i0] * (1.0f - f) + buf[c][(size_t) i1] * f;
    }

    static float wrap (float p, float len)
    {
        while (p >= len) p -= len;
        while (p < 0.0f) p += len;
        return p;
    }

    void process (const Frame& F, const std::array<std::vector<float>, 2>& hist, int writePos, float& outL, float& outR)
    {
        const Params& P = F.p;
        const float lenF = (float) L;
        const float e = std::clamp (P.fzSpeed, -1.0f, 1.0f);
        const float speed = 1.0f + 2.0f * e;                              // Stillstand bei -0,5, rueckwaerts darunter, bis 3x
        const float det = 0.01f * std::clamp (P.fzDetune, 0.0f, 1.0f);
        const float wander = std::max (0.0f, -P.fzMosaic);
        const float mosaic = std::max (0.0f, P.fzMosaic);
        const float rot = std::max (0.0f, -P.fzRot);
        const float sus = std::max (0.0f, P.fzRot);
        const float jog = std::clamp (P.fzJog, 0.0f, 1.0f) * lenF;

        // Mosaic: auf jedem Schlag zu der Scheibe springen, die dem Eingang am aehnlichsten ist
        const int sl = std::max (1, L / slices);
        const int beatLen = std::max (sl, (int) (0.1 * F.sr));
        if (mosaic > 0.0f && ++beat >= beatLen)
        {
            beat = 0;
            const int hsize = (int) hist[0].size();
            float e2 = 0.0f; int z = 0; float pv = 0.0f;
            const int n = std::min (sl, hsize - 8);
            for (int i = 0; i < n; ++i)
            {
                const size_t idx = (size_t) (((writePos - n + i) % hsize + hsize) % hsize);
                const float v = 0.5f * (hist[0][idx] + hist[1][idx]);
                e2 += v * v;
                if (i > 0 && (v > 0) != (pv > 0)) ++z;
                pv = v;
            }
            const float liveRms = std::sqrt (e2 / (float) n), liveZcr = (float) z / (float) n;
            int best = 0, second = 1; float bd = 1e9f, sd = 1e9f;
            for (int s = 0; s < slices; ++s)
            {
                const float r = sliceRms[(size_t) s];
                const float d = std::abs (r - liveRms) / (r + liveRms + 1e-6f) + 2.0f * std::abs (sliceZcr[(size_t) s] - liveZcr);
                if (d < bd) { sd = bd; second = best; bd = d; best = s; }
                else if (d < sd) { sd = d; second = s; }
            }
            // Je enger Mosaic gedreht ist, desto oefter wird nachgeahmt, sonst waehlt es eine beliebige Scheibe.
            // Die Wiedergabe bleibt danach bis zum naechsten Schlag innerhalb der gewaehlten Scheibe.
            const int pickL = rnd() < mosaic ? best : std::min (slices - 1, (int) (rnd() * slices));
            const int pickR = rnd() < mosaic ? second : std::min (slices - 1, (int) (rnd() * slices));
            oldPos[0] = pos[0]; oldPos[1] = pos[1];
            winS = { (float) (pickL * sl), (float) (pickR * sl) };
            winL = { (float) sl, (float) sl };
            pos = winS;
            xf = { 0.0f, 0.0f };
        }
        if (mosaic <= 0.0f && (winL[0] != lenF || winL[1] != lenF))
        {
            winS = { 0.0f, 0.0f };
            winL = { lenF, lenF };
        }

        float out[2];
        for (size_t c = 0; c < 2; ++c)
        {
            float sp = speed * (1.0f + (c == 0 ? det : -det));
            if (wander > 0.0f)
            {
                drift[c] += 0.0004f * ((rnd() - 0.5f) * 2.0f * wander * 0.5f - drift[c]);
                sp += drift[c];
            }
            pos[c] += sp;
            if (pos[c] >= winS[c] + winL[c]) pos[c] -= winL[c] * std::max (1.0f, std::floor ((pos[c] - winS[c]) / winL[c]));
            if (pos[c] < winS[c]) pos[c] += winL[c] * std::max (1.0f, std::ceil ((winS[c] - pos[c]) / winL[c]));
            pos[c] = std::clamp (pos[c], winS[c], winS[c] + winL[c] - 0.001f);
            oldPos[c] = wrap (oldPos[c] + sp, lenF);

            const float rp = wrap (pos[c] + jog, lenF);
            float s = readLin (c, rp);
            if (xf[c] < 1.0f)
            {
                const float so = readLin (c, wrap (oldPos[c] + jog, lenF));
                s = so + xf[c] * (s - so);
                xf[c] = std::min (1.0f, xf[c] + 1.0f / 128.0f);
            }

            if (rot > 0.0f)   // Rot: die gespeicherte Aufnahme selbst verliert bei jedem Durchlauf etwas Hoehen
            {
                const float a = 1.0f - 0.25f * rot;
                lpRot[c] += a * (s - lpRot[c]);
                buf[c][(size_t) std::min ((int) rp, L - 1)] = lpRot[c];
                s = lpRot[c];
            }
            if (sus > 0.0f)   // Sustain: verdickt die Schleife mit einer um die halbe Laenge versetzten Kopie
                s += 0.6f * sus * readLin (c, wrap (rp + 0.5f * lenF, lenF));
            out[c] = s;
        }
        outL = out[0];
        outR = out[1];
    }
};

// ---------------------------------------------------------------------------------------------
// Leech: zufaellige, glatte Selbstmodulation (chaotisch = links, organismisch = rechts)
// ---------------------------------------------------------------------------------------------
class Leech
{
public:
    static constexpr int N = 11;   // Feed, Matter, Ebb, Flow, Orbit, Rend, Bind, Melt, Seep, Etch, Q

    std::array<float, N> mod {};   // -1..1

    void reset()
    {
        mod = {}; depthC = depthO = 0.0f;
        lx = 1.0f; ly = 1.0f; lz = 1.05f;
        slow = {}; s = {}; breathe = {}; cSm = {};
        envSlow = actFast = 0.0f; reseed = 30.0f;
        rng = 424242u;
        for (int j = 0; j < N; ++j)
        {
            float a = rndS(), b = rndS(), c = rndS();
            const float n = std::sqrt (a * a + b * b + c * c) + 1e-6f;
            mixC[(size_t) j] = { a / n, b / n, c / n };
            wEnv[(size_t) j] = rndS(); wLvl[(size_t) j] = rndS(); wAct[(size_t) j] = rndS();
            tau[(size_t) j] = 0.3f + 1.2f * (0.5f + 0.5f * rndS());
            float sum = 0.0f;
            for (int k = 0; k < N; ++k) { W[(size_t) j][(size_t) k] = (j == k) ? 0.0f : rndS(); sum += std::abs (W[(size_t) j][(size_t) k]); }
            for (int k = 0; k < N; ++k) W[(size_t) j][(size_t) k] *= 0.8f / (sum + 1e-6f);   // Zeilensumme 0,8: stabil
        }
    }

    // dt in Sekunden; amount -1..1; env: Eingangspegel; activity: Bewegung der Regler seit dem letzten Aufruf
    void step (float dt, float amount, float env, float activity)
    {
        dt = std::clamp (dt, 1e-4f, 0.1f);
        const float tC = amount < -0.02f ? std::min (1.0f, -amount * 1.05f) : 0.0f;
        const float tO = amount > 0.02f ? std::min (1.0f, amount * 1.05f) : 0.0f;
        const float ramp = 1.0f - std::exp (-dt / 2.5f);   // wenige Sekunden Einblendzeit
        depthC += ramp * (tC - depthC);
        depthO += ramp * (tO - depthO);

        // --- chaotische Seite: Lorenz-System (schnell), langsame Drift, langsames Neu-Saeen
        const float ts = 1.4f * dt;
        const int sub = std::max (1, (int) std::ceil (ts / 0.01f));
        const float h = ts / (float) sub;
        for (int i = 0; i < sub; ++i)
        {
            const float dx = 10.0f * (ly - lx), dy = lx * (28.0f - lz) - ly, dz = lx * ly - (8.0f / 3.0f) * lz;
            const float mx = lx + 0.5f * h * dx, my = ly + 0.5f * h * dy, mz = lz + 0.5f * h * dz;
            lx += h * 10.0f * (my - mx);
            ly += h * (mx * (28.0f - mz) - my);
            lz += h * (mx * my - (8.0f / 3.0f) * mz);
        }
        reseed -= dt;
        if (reseed <= 0.0f) { reseed = 20.0f + 30.0f * rnd01(); lx += rndS(); ly += rndS(); lz += rndS(); }
        const float xn = std::clamp (lx / 20.0f, -1.0f, 1.0f), yn = std::clamp (ly / 25.0f, -1.0f, 1.0f), zn = std::clamp ((lz - 25.0f) / 20.0f, -1.0f, 1.0f);
        const float dk = dt / 90.0f;
        for (int j = 0; j < N; ++j)
        {
            slow[(size_t) j] += -dk * slow[(size_t) j] + std::sqrt (2.0f * dk) * 0.5f * rndS();
            slow[(size_t) j] = std::clamp (slow[(size_t) j], -1.0f, 1.0f);
        }

        // --- organismische Seite: reaktive, gekoppelte Integratoren
        envSlow += (1.0f - std::exp (-dt / 0.3f)) * (env - envSlow);
        const float lean = std::clamp ((env - envSlow) * 4.0f, -1.0f, 1.0f);
        actFast = std::max (actFast * std::exp (-dt / 1.2f), std::min (1.0f, activity * 3.0f));
        std::array<float, N> target {};
        for (int j = 0; j < N; ++j)
        {
            breathe[(size_t) j] += (1.0f - std::exp (-dt / 0.4f)) * (rndS() - breathe[(size_t) j]);
            float cross = 0.0f;
            for (int k = 0; k < N; ++k) cross += W[(size_t) j][(size_t) k] * s[(size_t) k];
            target[(size_t) j] = std::tanh (1.5f * wEnv[(size_t) j] * lean + 0.8f * wLvl[(size_t) j] * env + 1.2f * cross
                                            + 1.0f * breathe[(size_t) j] + 2.5f * wAct[(size_t) j] * actFast);
        }
        for (int j = 0; j < N; ++j)
            s[(size_t) j] += (1.0f - std::exp (-dt / tau[(size_t) j])) * (target[(size_t) j] - s[(size_t) j]);

        for (int j = 0; j < N; ++j)
        {
            const auto& m = mixC[(size_t) j];
            const float c = std::clamp (0.5f * (m[0] * xn + m[1] * yn + m[2] * zn) + 0.5f * slow[(size_t) j], -1.0f, 1.0f);
            cSm[(size_t) j] += (1.0f - std::exp (-dt / 0.3f)) * (c - cSm[(size_t) j]);   // glatt: kein Ruckeln der Chaos-Seite
            mod[(size_t) j] = std::clamp (depthC * cSm[(size_t) j] + depthO * s[(size_t) j], -1.0f, 1.0f);
        }
    }

private:
    float rnd01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) * (1.0f / 16777216.0f); }
    float rndS() { return 2.0f * rnd01() - 1.0f; }

    float depthC = 0.0f, depthO = 0.0f;
    float lx = 1.0f, ly = 1.0f, lz = 1.05f;
    std::array<float, N> slow {}, s {}, breathe {}, cSm {}, wEnv {}, wLvl {}, wAct {}, tau {};
    std::array<std::array<float, 3>, N> mixC {};
    std::array<std::array<float, N>, N> W {};
    float envSlow = 0.0f, actFast = 0.0f, reseed = 30.0f;
    uint32_t rng = 424242u;
};

// ---------------------------------------------------------------------------------------------
// Mod-Bus: Huellkurvenfolger mit fuenf Formen (0 Regular, 1 Slewed, 2 Ping, 3 Gate, 4 Sidechain), Ausgang 0..1
// ---------------------------------------------------------------------------------------------
class ModEnv
{
public:
    float process (float x, int mode, double sr)
    {
        if (mode != lastMode || sr != lastSr) setup (mode, sr);
        const float a = std::min (1.0f, std::abs (x) * 3.0f);    // typische Signale (ca. -10 dBFS) steuern den Folger voll aus
        env += (a > env ? ca : cr) * (a - env);

        if (mode == 3)                                            // Gate: hartes Ein/Aus an einer Schwelle mit Hysterese
        {
            if (env > 0.15f) gate = 1.0f; else if (env < 0.08f) gate = 0.0f;
            gsm += cg * (gate - gsm);
            return gsm;
        }
        if (mode == 4) return 1.0f - std::min (1.0f, env);        // Sidechain: dreht sich mit dem Signal nach unten
        return std::min (1.0f, env);
    }

    void reset() { env = gate = gsm = 0.0f; lastMode = -1; }

private:
    void setup (int mode, double sr)
    {
        lastMode = mode; lastSr = sr;
        float att = 0.005f, rel = 0.08f;                          // Regular
        if (mode == 1) { att = 0.15f;   rel = 0.6f; }             // Slewed: langsames, atmendes Folgen
        if (mode == 2) { att = 0.0003f; rel = 0.03f; }            // Ping: scharfer Anschlag, schneller Abfall
        ca = 1.0f - std::exp (-1.0f / (att * (float) sr));
        cr = 1.0f - std::exp (-1.0f / (rel * (float) sr));
        cg = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
    }

    float env = 0.0f, gate = 0.0f, gsm = 0.0f, ca = 0.01f, cr = 0.001f, cg = 0.01f;
    int lastMode = -1;
    double lastSr = 0.0;
};

// ---------------------------------------------------------------------------------------------
// Engine (stereo)
// ---------------------------------------------------------------------------------------------
class Engine
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        // Verzoegerungsleitungen gehoeren zu zwei Slots (Kamm gerade/ungerade) und werden beim Aktivieren eines Kamms geleert:
        // nur die aktiven Kaemme laufen, so bleibt der Speicher trotz Verzoegerungen bis 22 s klein
        const int maxSamples = (int) (sampleRate * maxDelaySeconds) + 64;
        for (auto& s : slotLine) for (auto& l : s) l.prepare (maxSamples);
        for (size_t i = 0; i < tapLine.size(); ++i)
            for (auto& l : tapLine[i])
                l.prepare ((int) (sampleRate * maxDelaySeconds * std::exp2 (-(double) (i + 1) * 5.0 / 7.0)) + 64);
        reverb.prepare (sampleRate);
        const int hsize = maxSamples + 192;
        for (auto& h : hist) h.assign ((size_t) hsize, 0.0f);
        freezer.prepare (hsize);
        reset();
    }

    void reset()
    {
        for (auto& s : slotLine) for (auto& l : s) l.clear();
        for (auto& s : tapLine) for (auto& l : s) l.clear();
        for (size_t k = 0; k < (size_t) numLoops; ++k)
            for (size_t c = 0; c < 2; ++c)
            {
                comb[k][c] = CombCh();
                comb[k][c].dl = k < (size_t) numCombs ? &slotLine[k & 1][c] : &tapLine[k - (size_t) numCombs][c];
            }
        wasAct = {};
        reverb.reset();
        for (auto& slot : mutSt) for (auto& st : slot) st.reset();
        for (auto& r : etchMid) r = { Svf(), Svf() };
        etchOut = { Svf(), Svf() };
        dcX = dcY = { 0.0f, 0.0f };
        lfoPhase = 0.0f;
        noise = 22222u;
        for (auto& h : hist) std::fill (h.begin(), h.end(), 0.0f);
        hw = 0;
        bank = EtchBank(); bankOut = {}; bankMid = {}; bankCnt = 0; revCleared = false;
        aeolian.reset();
        freezer.reset();
        emp = {}; oil = {}; pneu = {}; cat = {}; grav = {};
        aut = AutoState();
        tracker = PneumaTracker();
        tracker.prepare ((float) sr);
        for (auto& g : grav) g.prepare ((float) sr);
    }

    void process (float inL, float inR, const Frame& F, float& outL, float& outR)
    {
        const Params& P = F.p;

        // gemeinsamer LFO (Filamentum-Flattern)
        lfoPhase += 5.3f / (float) sr;
        if (lfoPhase >= 1.0f) lfoPhase -= 1.0f;
        const float lfo = std::sin (2.0f * pi * lfoPhase);

        // Eingangsverlauf mitschreiben, dann Freeze: die Schleife ersetzt den Eingang (auch den trockenen Zweig)
        const int hsize = (int) hist[0].size();
        hist[0][(size_t) hw] = inL;
        hist[1][(size_t) hw] = inR;
        hw = hw + 1 >= hsize ? 0 : hw + 1;

        if (P.freeze && ! freezer.active)
        {
            freezer.capture (hist, hw, (int) std::lround (F.d0));
            freezer.active = true;
        }
        else if (! P.freeze && freezer.active)
            freezer.active = false;
        freezer.mix += 0.003f * ((freezer.active ? 1.0f : 0.0f) - freezer.mix);
        if (freezer.mix > 1e-4f || freezer.active)
        {
            float fl, fr;
            freezer.process (F, hist, hw, fl, fr);
            inL += freezer.mix * (fl - inL);
            inR += freezer.mix * (fr - inR);
        }

        // Melt in der Mitte: Reverb ist aus, der Tank wird geleert, sodass beim Stimmwechsel Ore/Aer nichts uebrig bleibt
        if (std::abs (P.melt) < 0.02f) { if (! revCleared) { reverb.clear(); revCleared = true; } }
        else revCleared = false;

        // Filterbank-Koeffizienten im Kontrollraster aktualisieren
        if ((bankCnt++ & 63) == 0 && P.etchBank) bank.update (sr, P.etch, P.q, P.bankClip);

        float xl = inL, xr = inR;
        const float dryL = inL, dryR = inR;

        // Aeolian Self-Exciter: haucht dem Kamm-Eingang einen Ton ein, wenn nichts anliegt
        {
            float al, ar;
            aeolian.process (inL, inR, F, al, ar);
            xl += al;
            xr += ar;
        }

        // PRE: Etch, dann Mutation, dann Reverb
        if (P.routeEtch == PRE) { xl = etchFx (xl, 0, etchOut[0], bankOut[0], F); xr = etchFx (xr, 1, etchOut[1], bankOut[1], F); }
        if (P.routeMut == PRE) mutatePair (xl, xr, F);
        if (P.routeRev == PRE) reverbPair (xl, xr, F);

        const int ci = std::min ((int) P.comb, numCombs - 2);
        const float cf = P.comb - (float) ci;
        const float x[2] = { xl, xr };

        bool act[numCombs] = {};
        act[ci] = cf < 0.999f;
        act[ci + 1] = cf > 0.001f;

        // Nur aktive Kaemme laufen; beim Aktivieren wird die Leitung geleert (wie bei der Hardware, die nur die gewaehlten Algorithmen rechnet)
        bool actLoop[numLoops] = {};
        for (int k = 0; k < numCombs; ++k) actLoop[k] = act[k];
        for (int k = numCombs; k < numLoops; ++k) actLoop[k] = act[6];
        for (int k = 0; k < numLoops; ++k)
        {
            if (actLoop[k] && ! wasAct[(size_t) k]) activateLoop (k);
            wasAct[(size_t) k] = actLoop[k];
        }

        aut.step (F);
        if (act[5]) tracker.analyse (0.5f * (xl + xr));

        float vL[numLoops] = {}, vR[numLoops] = {}, yL[numCombs] = {}, yR[numCombs] = {};

        // Phase 1 und 2: Abgriff, Matter, kammspezifische Formung, MID-Einschuebe
        // Schleifen 0-8 gehoeren zu den Kaemmen I-IX, Schleifen 9-15 sind die Abgriffe 2-8 des Kamms VII
        for (int k = 0; k < numLoops; ++k)
        {
            const int kind = k < numCombs ? k : 6;
            if (! actLoop[k]) { vL[k] = vR[k] = 0.0f; continue; }
            const int ti = k >= numCombs ? k - numCombs + 1 : 0;   // Abgriff-Nummer bei Kamm VII

            float v[2];
            for (int c = 0; c < 2; ++c)
            {
                CombCh& C = comb[(size_t) k][(size_t) c];
                float s;
                if (kind == 4)      s = oil[(size_t) c].read (*C.dl, F);
                else if (kind == 6) s = C.dl->read (F.autLag[ti]);
                else if (kind == 7) s = cat[(size_t) c].read (*C.dl, F);
                else if (kind == 0) s = C.dl->read (F.dI);
                else if (kind == 1) s = C.dl->read (F.dII * (1.0f + 0.004f * (1.0f - P.flow) * lfo));
                else                s = C.dl->read (F.dG);

                if (F.aMat < 1.0f) { C.lpM += F.aMat * (s - C.lpM); s = C.lpM; } else C.lpM = s;
                if (F.kMat > 0.0f) { C.lpS += 0.02f * (s - C.lpS); s -= F.kMat * C.lpS; } else C.lpS = s;

                C.dcLp += F.dcCoef * (s - C.dcLp);   // DC-Blocker im Loop
                s -= C.dcLp;

                if (kind == 0)
                {
                    for (int i = 0; i < 4; ++i)
                    {
                        const float cc = F.dispC[i];
                        const float y = -cc * s + C.apX[i] + cc * C.apY[i];
                        C.apX[i] = s;
                        C.apY[i] = y;
                        s = y;
                    }
                }
                else if (kind == 1)
                {
                    C.lpE += F.aE * (s - C.lpE);
                    s = C.lpE;
                }

                // Mutation im Loop nur auf den aktiven Kaemmen
                if (P.routeMut == MID && act[kind])
                    s = std::clamp (mutateMorph (s, mutSt[(size_t) k][(size_t) c], F, true), -4.0f, 4.0f);
                if (P.routeEtch == MID && (! P.etchBank || act[kind]))
                    s = etchFx (s, (size_t) c, etchMid[(size_t) k][(size_t) c], bankMid[(size_t) k][(size_t) c], F);

                v[c] = s;
            }
            vL[k] = v[0];
            vR[k] = v[1];
        }

        // Reverb im Loop: einmal auf die Mischung der beiden aktiven Kaemme
        if (P.routeRev == MID)
        {
            const float mL = vL[ci] * (1.0f - cf) + vL[ci + 1] * cf;
            const float mR = vR[ci] * (1.0f - cf) + vR[ci + 1] * cf;
            float rL = mL, rR = mR;
            reverbPair (rL, rR, F);
            const float dL = rL - mL, dR = rR - mR;
            const float wa = std::min (1.0f, 2.0f * (1.0f - cf)), wb = std::min (1.0f, 2.0f * cf);
            vL[ci] += dL * wa;      vR[ci] += dR * wa;
            vL[ci + 1] += dL * wb;  vR[ci + 1] += dR * wb;
        }

        // Phase 3: Orbit, Rueckfuehrung, Schreiben
        float sum6[2] = { 0.0f, 0.0f };   // Summe der acht Abgriff-Schleifen von Kamm VII

        for (int k = 0; k < numLoops; ++k)
        {
            const int kind = k < numCombs ? k : 6;
            if (! actLoop[k]) continue;
            const int ti = k >= numCombs ? k - numCombs + 1 : 0;

            float l = vL[k], r = vR[k];
            if (F.orbitOn)
            {
                const float nl = F.orbitCos * l - F.orbitSin * r;
                const float nr = F.orbitSin * l + F.orbitCos * r;
                l = nl; r = nr;
            }
            const float vv[2] = { l, r };
            float yy[2];

            for (int c = 0; c < 2; ++c)
            {
                CombCh& C = comb[(size_t) k][(size_t) c];
                float w;

                if (kind == 2)
                {
                    C.env += F.agcRate * (std::abs (vv[c]) - C.env);
                    const float agc = std::clamp (std::pow (0.3f / (C.env + 1e-5f), F.agcDepth), 0.2f, 8.0f);
                    const float gEff = std::min (std::abs (F.g) * agc, F.gmax) * (F.g < 0.0f ? -1.0f : 1.0f);
                    const float knee = (std::tanh (F.kneeK * vv[c] + F.kneeOff) - std::tanh (F.kneeOff)) * F.kneeNorm;
                    w = x[c] + gEff * knee + 3e-6f * nextNoise();
                }
                else if (kind == 6)
                {
                    // Jeder Abgriff ist ein eigener Kamm; der Automat oeffnet und schliesst ihn (Staerke = Eingang und Rueckfuehrung)
                    const float e = aut.env[(size_t) ti];
                    w = e * (x[c] + F.g * (vv[c] / (1.0f + 0.25f * std::abs (vv[c]))));
                    sum6[c] += w;
                }
                else
                {
                    const float gk = kind == 4 ? F.g * F.oilGain : F.g;
                    w = x[c] + gk * (vv[c] / (1.0f + 0.25f * std::abs (vv[c])));
                }

                C.dl->write (w);
                yy[c] = w;

                switch (kind)
                {
                    case 1:   // Abnehmer: beide Durchlaeufe der Welle an der Abnehmerposition
                        yy[c] = 0.5f * (C.dl->read (F.dII * F.pickup) + C.dl->read (F.dII * (1.0f - F.pickup)));
                        break;
                    case 3:   if (act[kind]) yy[c] = emp[(size_t) c].process (w, F); break;
                    case 4:   if (act[kind]) yy[c] = oil[(size_t) c].phaser (w, F); break;
                    case 5:   if (act[kind]) yy[c] = pneu[(size_t) c].process (*C.dl, F, tracker); break;
                    case 8:   if (act[kind]) yy[c] = grav[(size_t) c].process (*C.dl, F); break;
                    default:  break;
                }
            }
            if (k < numCombs) { yL[k] = yy[0]; yR[k] = yy[1]; }
        }
        if (act[6]) { yL[6] = 0.2f * sum6[0]; yR[6] = 0.2f * sum6[1]; }

        const float cg = 1.0f - 0.6f * std::min (std::abs (F.g), 1.0f);
        // Kaemme auf gleichen Pegel trimmen (gemessen mit Rauschen und Impulsen bei Feed 0,3) und leistungsnah ueberblenden
        static const float combTrim[numCombs] = { 0.99f, 1.44f, 0.81f, 0.85f, 1.23f, 1.43f, 0.88f, 0.99f, 0.93f };
        const float th = 0.5f * pi * cf;
        const float wA = (0.5f * (1.0f - cf) + 0.5f * std::cos (th)) * combTrim[ci];
        const float wB = (0.5f * cf + 0.5f * std::sin (th)) * combTrim[ci + 1];
        float wetL = (yL[ci] * wA + yL[ci + 1] * wB) * cg;
        float wetR = (yR[ci] * wA + yR[ci + 1] * wB) * cg;

        // POST: Mutation, dann Reverb (auf das Wet-Signal), dann Mix, dann Etch (auf alles)
        if (P.routeMut == POST) mutatePair (wetL, wetR, F);
        if (P.routeRev == POST) reverbPair (wetL, wetR, F);

        float oL = dryL * (1.0f - P.mix) + wetL * P.mix;
        float oR = dryR * (1.0f - P.mix) + wetR * P.mix;

        if (P.routeEtch == POST) { oL = etchFx (oL, 0, etchOut[0], bankOut[0], F); oR = etchFx (oR, 1, etchOut[1], bankOut[1], F); }

        // DC-Blocker, danach Sicherheits-Limiter
        const float cL = oL - dcX[0] + 0.995f * dcY[0];
        dcX[0] = oL; dcY[0] = cL;
        const float cR = oR - dcX[1] + 0.995f * dcY[1];
        dcX[1] = oR; dcY[1] = cR;
        outL = std::tanh (cL);
        outR = std::tanh (cR);
    }

private:
    struct CombCh
    {
        DelayLine* dl = nullptr;   // zeigt auf eine Leitung des Slots
        float lpM = 0.0f, lpS = 0.0f, dcLp = 0.0f;
        float apX[4] {}, apY[4] {};
        float lpE = 0.0f;
        float env = 0.0f;
    };

    // Eine Schleife wird aktiv: Leitung und alle Zustaende leeren (ohne Speicherzuteilung)
    void activateLoop (int k)
    {
        const int kind = k < numCombs ? k : 6;
        for (size_t c = 0; c < 2; ++c)
        {
            DelayLine* line = comb[(size_t) k][c].dl;
            comb[(size_t) k][c] = CombCh();
            comb[(size_t) k][c].dl = line;
            line->clear();
            mutSt[(size_t) k][c].clearState();
            etchMid[(size_t) k][c] = Svf();
            bankMid[(size_t) k][c] = BankState();
            if (k >= numCombs) continue;
            switch (kind)
            {
                case 3: emp[c] = EmpState(); break;
                case 4: oil[c] = OilState(); break;
                case 5: pneu[c] = PneumaCh(); break;
                case 7: cat[c] = CataCh(); break;
                case 8: grav[c].clear(); break;
                default: break;
            }
        }
        if (k < numCombs && kind == 5) { tracker = PneumaTracker(); tracker.prepare ((float) sr); }
    }

    float etchFx (float x, size_t ch, Svf& sv, BankState& bs, const Frame& F)
    {
        return F.p.etchBank ? bank.process (x, bs, ch) : sv.process (x, F);
    }

    void mutatePair (float& l, float& r, const Frame& F)
    {
        l = mutateMorph (l, mutSt[numLoops][0], F, false);
        r = mutateMorph (r, mutSt[numLoops][1], F, false);
    }

    void reverbPair (float& l, float& r, const Frame& F)
    {
        float rl, rr;
        reverb.process (l, r, F, rl, rr);
        l += F.revWet * (rl - l);
        r += F.revWet * (rr - r);
    }

    float nextNoise()
    {
        noise = noise * 1664525u + 1013904223u;
        return (float) (int32_t) noise * (1.0f / 2147483648.0f);
    }

    double sr = 48000.0;
    std::array<std::array<CombCh, 2>, numLoops> comb;
    std::array<std::array<DelayLine, 2>, 2> slotLine;   // Haupt-Leitungen, Slot = Kamm gerade/ungerade
    std::array<std::array<DelayLine, 2>, 7> tapLine;    // Abgriff-Leitungen des Kamms VII
    std::array<bool, numLoops> wasAct {};
    Reverb reverb;
    std::array<std::array<MutState, 2>, numLoops + 1> mutSt;   // letzter Slot = PRE/POST
    std::array<std::array<Svf, 2>, numLoops> etchMid {};
    std::array<Svf, 2> etchOut {};
    std::array<float, 2> dcX {}, dcY {};
    float lfoPhase = 0.0f;
    uint32_t noise = 22222u;

    std::array<EmpState, 2> emp {};
    std::array<OilState, 2> oil {};
    std::array<PneumaCh, 2> pneu {};
    std::array<CataCh, 2> cat {};
    std::array<GravCh, 2> grav {};
    PneumaTracker tracker;
    AutoState aut;
    std::array<std::vector<float>, 2> hist;
    int hw = 0;
    Freezer freezer;
    bool revCleared = false;
    EtchBank bank;
    std::array<BankState, 2> bankOut {};
    std::array<std::array<BankState, 2>, numLoops> bankMid {};
    int bankCnt = 0;
    Aeolian aeolian;
};
} // namespace cm
