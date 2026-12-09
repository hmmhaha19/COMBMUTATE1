// Naturdaten-Modul (ohne JUCE, header-only)
//
//  - DataSource: langsame Modulationskurven nach Vorbildern aus Natur und Weltraum (Blockrate).
//                Es sind synthetische Modelle, keine echten Messreihen:
//                Schumann-Drift, Whistler-Sweep, Sferics, Sonnen-p-Moden ("Solar Comb"), Seismik.
//  - Exciter:    Anregungssignale fuer den Synth-Modus (Audiorate): Rauschen, Impuls, Sferics, Whistler, Seismik.
//  - NoteStack:  einstimmiger Notenspeicher (letzte Note hat Vorrang).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace cm
{
constexpr float kTwoPi = 6.28318530717959f;

inline float natNoise (uint32_t& s)   // gleichverteilt -1..1
{
    s = s * 1664525u + 1013904223u;
    return (float) (int32_t) s * (1.0f / 2147483648.0f);
}

// ---------------------------------------------------------------------------------------------
// Datenquellen (Modulation)
// ---------------------------------------------------------------------------------------------
enum DataSrc { dsOff = 0, dsSchumann, dsWhistler, dsSferics, dsSolar, dsSeismic, dsFile, numDataSrc };

inline const char* dataSrcName (int i)
{
    static const char* n[numDataSrc] = { "Off", "Schumann Drift", "Whistler Sweep", "Sferics", "Solar Comb", "Seismic Walk", "User File" };
    return n[std::clamp (i, 0, (int) numDataSrc - 1)];
}

// ---------------------------------------------------------------------------------------------
// Eigene Aufnahmen als Datenquelle: Audio (z. B. ELF/VLF-Aufnahme, Seismometer) oder Zahlenreihen (CSV/TXT)
// werden auf eine Kontrollrate (Standard 100 Werte/s) verdichtet.
//   wave: Verlauf der Aufnahme (Gleichanteil entfernt, auf +-1 normiert)
//   env:  Huellkurve (Effektivwert je Wert, auf 0..1 normiert) - zeigt Ereignisse wie Blitze oder Beben
//   evt:  1 an Stellen, wo die Huellkurve die Schwelle 0,6 von unten kreuzt (Trigger)
// ---------------------------------------------------------------------------------------------
struct DataTrack
{
    std::vector<float> wave, env;
    std::vector<uint8_t> evt;
    float rate = 100.0f;                // Werte pro Sekunde
    size_t size() const { return wave.size(); }
    float seconds() const { return rate > 0.0f ? (float) wave.size() / rate : 0.0f; }
};

class DataTrackBuilder
{
public:
    // sampleRate: Abtastrate der Eingangswerte; valuesPerSecond: Kontrollrate des Ergebnisses
    // adaptiveDc: Gleichanteil mit einem 0,5-Hz-Hochpass verfolgen (Audio); sonst wird am Ende der Mittelwert abgezogen
    void begin (double sampleRate, float valuesPerSecond = 100.0f, bool adaptiveDc = true)
    {
        sr = std::max (sampleRate, 1.0);
        outRate = std::clamp (valuesPerSecond, 1.0f, 1000.0f);
        blockLen = std::max (1.0, sr / (double) outRate);
        adaptive = adaptiveDc;
        dcCoef = 1.0 - std::exp (-6.283185307 * 0.5 / sr);
        first = true; dc = 0.0; phase = 0.0; sum = sumsq = 0.0; count = 0;
        wave.clear(); env.clear();
    }

    void push (const float* x, size_t n)
    {
        for (size_t i = 0; i < n; ++i)
        {
            double v = std::isfinite (x[i]) ? (double) x[i] : 0.0;
            if (adaptive)
            {
                if (first) { dc = v; first = false; }
                dc += dcCoef * (v - dc);
                v -= dc;
            }
            sum += v; sumsq += v * v; ++count;
            phase += 1.0;
            if (phase >= blockLen)
            {
                phase -= blockLen;
                wave.push_back ((float) (sum / (double) count));
                env.push_back ((float) std::sqrt (sumsq / (double) count));
                sum = sumsq = 0.0; count = 0;
            }
        }
    }

    // Zahlenreihe aus Text: je Zeile die letzte Zahl (so geht "Zeit,Wert" wie "Wert"), Kopfzeilen werden uebersprungen
    bool fromText (const std::string& text, float valuesPerSecond = 20.0f)
    {
        std::vector<float> vals;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t eol = text.find ('\n', pos);
            if (eol == std::string::npos) eol = text.size();
            const std::string line = text.substr (pos, eol - pos);
            pos = eol + 1;

            double last = 0.0; bool got = false;
            size_t i = 0;
            while (i < line.size())
            {
                while (i < line.size() && (line[i] == ',' || line[i] == ';' || line[i] == '\t' || line[i] == ' ' || line[i] == '\r')) ++i;
                if (i >= line.size()) break;
                char* end = nullptr;
                const double d = std::strtod (line.c_str() + i, &end);
                const size_t used = (size_t) (end - (line.c_str() + i));
                if (used == 0)   // keine Zahl: bis zum naechsten Trennzeichen ueberspringen
                {
                    while (i < line.size() && line[i] != ',' && line[i] != ';' && line[i] != '\t' && line[i] != ' ') ++i;
                    continue;
                }
                if (std::isfinite (d)) { last = d; got = true; }
                i += used;
            }
            if (got) vals.push_back ((float) last);
        }
        if (vals.size() < 8) return false;
        begin ((double) valuesPerSecond, valuesPerSecond, false);
        push (vals.data(), vals.size());
        return true;
    }

    // liefert nullptr, wenn zu kurz (< 8 Werte) oder still
    std::shared_ptr<const DataTrack> finish()
    {
        if (wave.size() < 8) return nullptr;
        auto t = std::make_shared<DataTrack>();
        t->rate = outRate;
        t->wave = wave;
        t->env = env;

        if (! adaptive)
        {
            double m = 0.0; for (float v : t->wave) m += v;
            m /= (double) t->wave.size();
            for (size_t i = 0; i < t->wave.size(); ++i)
            {
                t->wave[i] -= (float) m;
                t->env[i] = std::abs (t->wave[i]);
            }
        }

        float mx = 0.0f;
        for (float v : t->wave) mx = std::max (mx, std::abs (v));
        if (mx < 1e-12f) return nullptr;
        for (float& v : t->wave) v /= mx;

        std::vector<float> sorted (t->env);
        const size_t k = std::min (sorted.size() - 1, (size_t) ((double) sorted.size() * 0.995));
        std::nth_element (sorted.begin(), sorted.begin() + (long) k, sorted.end());
        const float p = sorted[k];
        if (p < 1e-12f) return nullptr;
        for (float& v : t->env) v = std::min (1.0f, v / p);

        t->evt.assign (t->env.size(), 0);
        bool armed = true;
        for (size_t i = 0; i < t->env.size(); ++i)
        {
            if (armed && t->env[i] > 0.6f) { t->evt[i] = 1; armed = false; }
            else if (t->env[i] < 0.3f) armed = true;
        }
        return t;
    }

private:
    double sr = 48000.0, blockLen = 480.0, dcCoef = 1e-4, dc = 0.0, phase = 0.0, sum = 0.0, sumsq = 0.0;
    float outRate = 100.0f;
    size_t count = 0;
    bool adaptive = true, first = true;
    std::vector<float> wave, env;
};

// Ausgang: Schumann, Solar, Seismic bipolar (-1..1); Whistler und Sferics unipolar (0..1);
// User File je nach Modus bipolar (Verlauf) oder unipolar (Huellkurve).
// Zeit laeuft in "Modellsekunden" = echte Sekunden * rate. trig wird wahr, wenn im Block ein Ereignis begann
// (Sferic, Whistler-Start, Sonnen-Puls, Beben).
class DataSource
{
public:
    DataSource() { reset(); }

    void reset()
    {
        t = 0.0; fpos = 0.0; lastTrack = nullptr; rw = 0.0f; env = 0.0f; out = 0.0f; rng = 12345u;
        evT = 1e9f; evPeriod = 4.0f; quakeIn = 15.0f; burst = 0.0f; burstPh = 0.0; prevSolar = 0.0f;
    }

    // trk/fileMode nur fuer dsFile: fileMode 0 = Verlauf (bipolar), 1 = Huellkurve (0..1); Ereignisse aus DataTrack::evt
    float step (int src, float dt, float rate, bool& trig, const DataTrack* trk = nullptr, int fileMode = 1)
    {
        trig = false;
        dt = std::max (dt, 0.0f);
        const float sdt = dt * std::clamp (rate, 0.01f, 64.0f);
        t += (double) sdt;

        float v = 0.0f;
        switch (src)
        {
            case dsSchumann:
            {
                // Tagesgang (gestaucht) plus zwei kuerzere Schwebungen und ein langsames Rauschen
                rw += (1.0f - std::exp (-sdt / 4.0f)) * (natNoise (rng) - rw);
                v = 0.55f * (float) std::sin (kTwoPi * std::fmod (t / 60.0, 1.0))
                  + 0.25f * (float) std::sin (kTwoPi * std::fmod (t / 17.3, 1.0) + 1.3)
                  + 0.12f * (float) std::sin (kTwoPi * std::fmod (t / 5.1, 1.0) + 0.4)
                  + 0.8f * rw;
                break;
            }
            case dsWhistler:
            {
                // Dispersion im Plasma: Frequenz ~ 1 / t^2, schneller Fall, dann langer Auslauf
                evT += sdt;
                if (evT >= evPeriod)
                {
                    evT = 0.0f;
                    evPeriod = 5.0f + 4.0f * (0.5f + 0.5f * natNoise (rng));
                    trig = true;
                }
                const float x = evT / 4.0f;
                if (x < 1.0f)
                {
                    const float tp = 0.15f + x * 0.85f;
                    const float f = (0.15f / tp) * (0.15f / tp);
                    v = f;
                }
                break;
            }
            case dsSferics:
            {
                // Zufaellige Blitzimpulse (Poisson, im Mittel 3 pro Modellsekunde) mit exponentiellem Abklingen
                if (0.5f * (1.0f + natNoise (rng)) < 1.0f - std::exp (-3.0f * sdt))
                {
                    env = 1.0f;
                    trig = true;
                }
                env *= std::exp (-sdt / 0.35f);
                v = env;
                break;
            }
            case dsSolar:
            {
                // p-Moden: fuenf gleichabstaendige Linien (1,0 bis 2,0 Hz). Ihre Schwebung ist ein Kamm im Zeitbereich: Puls alle 4 Modellsekunden
                float s = 0.0f, a = 0.0f;
                for (int n = 0; n < 5; ++n)
                {
                    const float amp = std::exp (-0.5f * ((float) n - 2.0f) * ((float) n - 2.0f) / (1.3f * 1.3f));
                    const double ph = kTwoPi * std::fmod ((1.0 + 0.25 * (double) n) * t, 1.0) + 0.0;
                    s += amp * (float) std::cos (ph);
                    a += amp;
                }
                v = s / a;
                if (v > 0.85f && prevSolar <= 0.85f) trig = true;
                prevSolar = v;
                break;
            }
            case dsSeismic:
            {
                // Braunes Rauschen (Random Walk mit Leck) plus gelegentliche Beben mit abklingender Schwingung
                rw += natNoise (rng) * std::sqrt (sdt) * 0.9f;
                rw *= std::exp (-sdt / 6.0f);
                rw = std::clamp (rw, -1.0f, 1.0f);
                quakeIn -= sdt;
                if (quakeIn <= 0.0f)
                {
                    quakeIn = 12.0f + 18.0f * (0.5f + 0.5f * natNoise (rng));
                    burst = 1.0f; burstPh = 0.0;
                    trig = true;
                }
                burst *= std::exp (-sdt / 2.0f);
                burstPh += (double) sdt * 1.7;
                v = 0.5f * rw + 0.9f * burst * (float) std::sin (kTwoPi * std::fmod (burstPh, 1.0));
                break;
            }
            case dsFile:
            {
                if (trk == nullptr || trk->size() < 2) break;
                if (trk != lastTrack) { lastTrack = trk; fpos = 0.0; }
                const long n = (long) trk->size();
                const double adv = (double) sdt * (double) trk->rate;
                const long a = (long) std::floor (fpos);
                const long b = std::min ((long) std::floor (fpos + adv), a + n);
                for (long i = a + 1; i <= b; ++i)
                    if (trk->evt[(size_t) (i % n)]) { trig = true; break; }
                fpos = std::fmod (fpos + adv, (double) n);
                const long i0 = (long) std::floor (fpos);
                const float fr = (float) (fpos - (double) i0);
                const auto& arr = fileMode == 0 ? trk->wave : trk->env;
                v = arr[(size_t) (i0 % n)] + fr * (arr[(size_t) ((i0 + 1) % n)] - arr[(size_t) (i0 % n)]);
                break;
            }
            default: break;
        }

        v = std::clamp (v, -1.0f, 1.0f);
        const float k = 1.0f - std::exp (-dt / 0.03f);      // leichtes Gleiten gegen Spruenge
        out += k * (v - out);
        if (src == dsOff && std::abs (out) < 1e-5f) out = 0.0f;
        return out;
    }

private:
    double t = 0.0, burstPh = 0.0, fpos = 0.0;
    const DataTrack* lastTrack = nullptr;
    float rw = 0.0f, env = 0.0f, out = 0.0f;
    uint32_t rng = 12345u;
    float evT = 1e9f, evPeriod = 4.0f, quakeIn = 15.0f, burst = 0.0f, prevSolar = 0.0f;
};

// ---------------------------------------------------------------------------------------------
// Exciter (Synth-Modus)
// ---------------------------------------------------------------------------------------------
enum ExcType { exNoise = 0, exImpulse, exSferics, exWhistler, exSeismic, numExc };

inline const char* excName (int i)
{
    static const char* n[numExc] = { "Noise", "Impulse", "Sferics", "Whistler", "Seismic" };
    return n[std::clamp (i, 0, (int) numExc - 1)];
}

class Exciter
{
public:
    void prepare (double sampleRate) { sr = (float) sampleRate; reset(); }

    void reset()
    {
        env = 0.0f; gate = false; vel = 1.0f; pending = false;
        rngL = 1234567u; rngR = 7654321u; rngE = 424242u;
        brL = brR = 0.0f; hpXL = hpYL = hpXR = hpYR = 0.0f;
        sfL = sfR = 0.0f; whT = 1e9f; whPhase = 0.0f; droneClock = 0.0f; lastRel = -1.0f; relCoef = 0.001f;
    }

    void noteOn (float velocity) { gate = true; vel = std::clamp (velocity, 0.05f, 1.0f); pending = true; }
    void noteOff() { gate = false; }
    void fire (float velocity)   // Einzelereignis ohne Halten (z. B. Sferic aus dem Datenmodul)
    {
        vel = std::clamp (velocity, 0.05f, 1.0f);
        pending = true;
        env = 1.0f;
    }

    void process (int type, float releaseSec, bool drone, float& l, float& r)
    {
        if (releaseSec != lastRel)
        {
            lastRel = releaseSec;
            relCoef = 1.0f - std::exp (-1.0f / (std::max (releaseSec, 0.005f) * sr));
        }
        const float target = (gate || drone) ? 1.0f : 0.0f;
        if (target > env) env = std::min (target, env + 1.0f / (0.002f * sr));
        else env += (target - env) * relCoef;
        if (target == 0.0f && env < 1e-6f) env = 0.0f;

        // Drone: Einzelereignis-Typen feuern von selbst weiter
        if (drone && ! gate)
        {
            droneClock += 1.0f / sr;
            const float period = (type == exWhistler) ? 3.0f : 0.5f;
            if (droneClock >= period) { droneClock = 0.0f; pending = true; if (vel < 0.5f) vel = 0.8f; }
        }

        l = r = 0.0f;
        switch (type)
        {
            case exNoise:
            {
                l = 0.5f * natNoise (rngL) * env * vel;
                r = 0.5f * natNoise (rngR) * env * vel;
                pending = false;
                break;
            }
            case exImpulse:
            {
                if (pending) { l = r = vel; pending = false; }
                break;
            }
            case exSferics:
            {
                if (pending) { startBurst(); pending = false; }
                if (env > 0.01f && 0.5f * (1.0f + natNoise (rngE)) < 8.0f / sr) startBurst();
                const float dec = std::exp (-1.0f / (0.003f * sr));
                l = natNoise (rngL) * sfL;
                r = natNoise (rngR) * sfR;
                sfL *= dec; sfR *= dec;
                break;
            }
            case exWhistler:
            {
                if (pending) { whT = 0.0f; whPhase = 0.0f; pending = false; }
                if (whT < 2.0f)
                {
                    const float t0 = 0.08f;
                    const float f = 6000.0f * (t0 / (t0 + whT)) * (t0 / (t0 + whT));
                    whPhase += f / sr;
                    whPhase -= std::floor (whPhase);
                    const float a = std::exp (-whT / 0.6f) * std::min (1.0f, whT / 0.01f);
                    l = r = 0.5f * vel * a * std::sin (kTwoPi * whPhase);
                    whT += 1.0f / sr;
                }
                break;
            }
            case exSeismic:
            {
                brL = (brL + 0.02f * natNoise (rngL)) * 0.9995f;
                brR = (brR + 0.02f * natNoise (rngR)) * 0.9995f;
                const float c = 0.99738f;     // Hochpass bei etwa 20 Hz
                hpYL = brL - hpXL + c * hpYL; hpXL = brL;
                hpYR = brR - hpXR + c * hpYR; hpXR = brR;
                l = 2.0f * hpYL * env * vel;
                r = 2.0f * hpYR * env * vel;
                pending = false;
                break;
            }
            default: pending = false; break;
        }
    }

private:
    void startBurst()
    {
        const float a = (0.3f + 0.7f * (0.5f + 0.5f * natNoise (rngE))) * vel;
        const float pan = 0.5f + 0.5f * natNoise (rngE);
        sfL = a * (1.0f - 0.7f * pan);
        sfR = a * (0.3f + 0.7f * pan);
    }

    float sr = 48000.0f;
    float env = 0.0f, vel = 1.0f, lastRel = -1.0f, relCoef = 0.001f;
    bool gate = false, pending = false;
    uint32_t rngL = 1234567u, rngR = 7654321u, rngE = 424242u;
    float brL = 0.0f, brR = 0.0f, hpXL = 0.0f, hpYL = 0.0f, hpXR = 0.0f, hpYR = 0.0f;
    float sfL = 0.0f, sfR = 0.0f, whT = 1e9f, whPhase = 0.0f, droneClock = 0.0f;
};

// ---------------------------------------------------------------------------------------------
// Noten (einstimmig, letzte Note hat Vorrang)
// ---------------------------------------------------------------------------------------------
struct NoteStack
{
    std::array<int, 16> note {};
    std::array<float, 16> vel {};
    int count = 0;

    void off (int n)
    {
        for (int i = 0; i < count; ++i)
            if (note[(size_t) i] == n)
            {
                for (int j = i; j + 1 < count; ++j) { note[(size_t) j] = note[(size_t) j + 1]; vel[(size_t) j] = vel[(size_t) j + 1]; }
                --count;
                return;
            }
    }

    void on (int n, float v)
    {
        off (n);
        if (count == 16)
        {
            for (int j = 0; j + 1 < count; ++j) { note[(size_t) j] = note[(size_t) j + 1]; vel[(size_t) j] = vel[(size_t) j + 1]; }
            --count;
        }
        note[(size_t) count] = n;
        vel[(size_t) count] = v;
        ++count;
    }

    void clear() { count = 0; }
    bool active() const { return count > 0; }
    int top() const { return note[(size_t) (count - 1)]; }
    float topVel() const { return vel[(size_t) (count - 1)]; }
};

// MIDI-Note -> Pitch-Oktave des Kammes (pitchToHz (oct) = 1.0219 * 2^oct; C0 = 16,35 Hz = Oktave 4)
inline float midiNoteToOct (int note)
{
    const float hz = 440.0f * std::exp2 (((float) note - 69.0f) / 12.0f);
    return std::log2 (hz / 1.0219f);
}
} // namespace cm
