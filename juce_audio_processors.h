// Minimaler Nachbau der JUCE-Schnittstellen, die PluginProcessor.* benutzt (nur fuer Syntax- und Funktionstests ohne JUCE)
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#define JUCE_CALLTYPE
#define JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(X) X (const X&) = delete; X& operator= (const X&) = delete;

namespace juce
{
template <typename T> T jlimit (T lo, T hi, T v) { return v < lo ? lo : (v > hi ? hi : v); }
template <typename T> T jmin (T a, T b) { return a < b ? a : b; }
template <typename T> T jmax (T a, T b) { return a > b ? a : b; }
inline int roundToInt (float v) { return (int) std::lround (v); }

struct String
{
    std::string s;
    String() = default;
    String (const char* c) : s (c) {}
    String (const std::string& c) : s (c) {}
    String (int v) : s (std::to_string (v)) {}
    String (float v, int dec) { char b[64]; std::snprintf (b, 64, "%.*f", dec, v); s = b; }
    static String fromUTF8 (const char* c) { return String (c); }
    String operator+ (const String& o) const { return String (s + o.s); }
    bool operator== (const String& o) const { return s == o.s; }
};

struct StringArray
{
    std::vector<String> items;
    StringArray() = default;
    StringArray (std::initializer_list<const char*> l) { for (auto* c : l) items.push_back (String (c)); }
    int size() const { return (int) items.size(); }
};

struct Decibels { static float decibelsToGain (float db) { return std::pow (10.0f, db / 20.0f); } };

template <typename T> struct NormalisableRange
{
    T lo, hi, step, skew;
    NormalisableRange (T l, T h, T st = 0, T sk = 1) : lo (l), hi (h), step (st), skew (sk) {}
};

struct ParameterID { std::string id; int version; ParameterID (const char* i, int v) : id (i), version (v) {} };

struct AudioParameterFloatAttributes
{
    std::function<String (float, int)> textFn;
    String label;
    AudioParameterFloatAttributes withLabel (const char* l) const { auto c = *this; c.label = String (l); return c; }
    AudioParameterFloatAttributes withStringFromValueFunction (std::function<String (float, int)> f) const { auto c = *this; c.textFn = f; return c; }
};

struct RangedAudioParameter
{
    std::string id;
    float defaultValue = 0.0f, lo = 0.0f, hi = 1.0f;
    virtual ~RangedAudioParameter() = default;
    float convertTo0to1 (float v) const { return (v - lo) / (hi - lo); }
    float convertFrom0to1 (float v) const { return lo + v * (hi - lo); }
    std::atomic<float>* value = nullptr;
    void setValueNotifyingHost (float n) { if (value) value->store (convertFrom0to1 (n)); }
    void beginChangeGesture() {}
    void endChangeGesture() {}
};

struct AudioParameterFloat : RangedAudioParameter
{
    AudioParameterFloat (const ParameterID& pid, const String&, NormalisableRange<float> r, float def, AudioParameterFloatAttributes attr = {})
    {
        id = pid.id; defaultValue = def; lo = r.lo; hi = r.hi;
        if (attr.textFn) { (void) attr.textFn (def, 0); }   // Text-Funktionen werden dabei einmal ausgefuehrt, um Tippfehler zu erkennen
    }
};

struct AudioParameterChoice : RangedAudioParameter
{
    StringArray choices;
    AudioParameterChoice (const ParameterID& pid, const String&, const StringArray& c, int def) : choices (c)
    { id = pid.id; defaultValue = (float) def; lo = 0.0f; hi = (float) (c.size() - 1); }
};

struct AudioParameterBool : RangedAudioParameter
{
    AudioParameterBool (const ParameterID& pid, const String&, bool def) { id = pid.id; defaultValue = def ? 1.0f : 0.0f; lo = 0; hi = 1; }
};

template <typename T> struct SmoothedValue
{
    T cur = 0, target = 0, step = 0; int steps = 0, left = 0;
    void reset (double sr, double secs) { steps = std::max (1, (int) (sr * secs)); }
    void setCurrentAndTargetValue (T v) { cur = target = v; left = 0; }
    void setTargetValue (T v) { if (v == target) return; target = v; left = steps; step = (target - cur) / (T) steps; }
    T getNextValue() { if (left > 0) { cur += step; if (--left == 0) cur = target; } return cur; }
};

template <typename T> struct Optional
{
    bool has = false; T v {};
    Optional() = default;
    Optional (T x) : has (true), v (x) {}
    explicit operator bool() const { return has; }
    const T& operator*() const { return v; }
    const T* operator->() const { return &v; }
    bool hasValue() const { return has; }
};

class AudioPlayHead
{
public:
    struct PositionInfo
    {
        Optional<double> bpm;
        Optional<double> getBpm() const { return bpm; }
    };
    virtual ~AudioPlayHead() = default;
    virtual Optional<PositionInfo> getPosition() const = 0;
};

struct ScopedNoDenormals {};
struct MidiBuffer {};
struct MemoryBlock { std::string data; };

struct XmlElement { std::string tag; bool hasTagName (const std::string& t) const { return tag == t; } };
struct ValueTree
{
    std::string type = "STATE";
    std::string getType() const { return type; }
    std::unique_ptr<XmlElement> createXml() const { auto x = std::make_unique<XmlElement>(); x->tag = type; return x; }
    static ValueTree fromXml (const XmlElement& x) { ValueTree v; v.type = x.tag; return v; }
};

template <typename T> struct AudioBuffer
{
    std::vector<std::vector<T>> ch;
    AudioBuffer (int nch, int n) : ch ((size_t) nch, std::vector<T> ((size_t) n, 0)) {}
    int getNumSamples() const { return (int) ch[0].size(); }
    T* getWritePointer (int c) { return ch[(size_t) c].data(); }
    void clear (int c, int start, int n) { std::fill (ch[(size_t) c].begin() + start, ch[(size_t) c].begin() + start + n, T (0)); }
    float getRMSLevel (int c, int start, int n) const { double s = 0; for (int i = 0; i < n; ++i) s += (double) ch[(size_t) c][(size_t) (start + i)] * ch[(size_t) c][(size_t) (start + i)]; return (float) std::sqrt (s / n); }
};

struct AudioChannelSet
{
    int n = 0;
    static AudioChannelSet stereo() { return { 2 }; }
    static AudioChannelSet mono() { return { 1 }; }
    bool operator== (const AudioChannelSet& o) const { return n == o.n; }
    bool operator!= (const AudioChannelSet& o) const { return n != o.n; }
};

struct AudioProcessorEditor { virtual ~AudioProcessorEditor() = default; };

class AudioProcessor
{
public:
    struct BusesProperties
    {
        BusesProperties withInput (const char*, AudioChannelSet, bool) const { return *this; }
        BusesProperties withOutput (const char*, AudioChannelSet, bool) const { return *this; }
    };
    struct BusesLayout
    {
        AudioChannelSet in { 2 }, out { 2 };
        AudioChannelSet getMainInputChannelSet() const { return in; }
        AudioChannelSet getMainOutputChannelSet() const { return out; }
    };

    AudioProcessor (const BusesProperties&) {}
    virtual ~AudioProcessor() = default;
    virtual void prepareToPlay (double, int) = 0;
    virtual void releaseResources() = 0;
    virtual bool isBusesLayoutSupported (const BusesLayout&) const = 0;
    virtual void processBlock (AudioBuffer<float>&, MidiBuffer&) = 0;
    virtual AudioProcessorEditor* createEditor() = 0;
    virtual bool hasEditor() const = 0;
    virtual const String getName() const = 0;
    virtual bool acceptsMidi() const = 0;
    virtual bool producesMidi() const = 0;
    virtual double getTailLengthSeconds() const = 0;
    virtual int getNumPrograms() = 0;
    virtual int getCurrentProgram() = 0;
    virtual void setCurrentProgram (int) = 0;
    virtual const String getProgramName (int) = 0;
    virtual void changeProgramName (int, const String&) = 0;
    virtual void getStateInformation (MemoryBlock&) = 0;
    virtual void setStateInformation (const void*, int) = 0;
    // In echtem JUCE sind das statische Elemente von AudioProcessor
    static void copyXmlToBinary (const XmlElement&, MemoryBlock& m) { m.data = "x"; }
    static std::unique_ptr<XmlElement> getXmlFromBinary (const void*, int) { auto x = std::make_unique<XmlElement>(); x->tag = "STATE"; return x; }
    AudioPlayHead* getPlayHead() const { return playHead; }
    void setPlayHead (AudioPlayHead* p) { playHead = p; }
    int getTotalNumInputChannels() const { return 2; }
    int getTotalNumOutputChannels() const { return 2; }

private:
    AudioPlayHead* playHead = nullptr;
};

class AudioProcessorValueTreeState
{
public:
    struct ParameterLayout
    {
        std::vector<std::unique_ptr<RangedAudioParameter>> params;
        template <typename T> void add (std::unique_ptr<T> p) { params.push_back (std::move (p)); }
    };

    ValueTree state;

    AudioProcessorValueTreeState (AudioProcessor&, void*, const char*, ParameterLayout layout)
    {
        for (auto& p : layout.params)
        {
            auto* raw = p.get();
            values[raw->id] = std::make_unique<std::atomic<float>> (raw->defaultValue);
            raw->value = values[raw->id].get();
            params[raw->id] = std::move (p);
        }
    }

    std::atomic<float>* getRawParameterValue (const String& id) { auto it = values.find (id.s); return it == values.end() ? nullptr : it->second.get(); }
    RangedAudioParameter* getParameter (const String& id) { auto it = params.find (id.s); return it == params.end() ? nullptr : it->second.get(); }
    ValueTree copyState() { return state; }
    void replaceState (const ValueTree& v) { state = v; }

private:
    std::map<std::string, std::unique_ptr<RangedAudioParameter>> params;
    std::map<std::string, std::unique_ptr<std::atomic<float>>> values;
};
} // namespace juce
