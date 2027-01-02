#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Bands.h"

// The settings as parameters of the host. Every band exists from the start, and is off until it is used.
class Bank {
public:
    using APVTS = juce::AudioProcessorValueTreeState;
    enum Knob { on, shape, freq, gain, q, slope, knobs };
    static constexpr float highest = 24, narrowest = 18, widest = 0.2f; // dB, then Q

    static const juce::StringArray& getShapes() {
        static const auto names = list({"Cloche", "Plateau bas", "Plateau haut", "Coupe-bas", "Coupe-haut", "Creux", "Passe-bande", "Bascule"});
        return names;
    }
    static const juce::StringArray& getPhases() {
        static const auto names = list({"sans retard", "naturelle", "linéaire"});
        return names;
    }

    static APVTS::ParameterLayout getLayout() {
        using namespace juce;
        APVTS::ParameterLayout l;
        auto log = [](float from, float to) {
            return NormalisableRange<float>(from, to, [](float a, float b, float v) { return a * std::pow(b / a, v); },
                                            [](float a, float b, float v) { return std::log(v / a) / std::log(b / a); });
        };
        auto shown = [](const char* unit, int figures) {
            return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([figures](float v, int) { return String(v, figures); });
        };
        StringArray steps;
        for (int s : slopes) steps.add(String(s) + " dB/oct");
        l.add(std::make_unique<AudioParameterBool>(ParameterID{"pad", 1}, "PAD -20 dB", false));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID{"phase", 1}, "Phase", getPhases(), 0));
        const Band b;
        for (int i = 0; i < bandCount; ++i) {
            auto name = [i](const char* what) { return "Bande " + String(i + 1) + " " + String(CharPointer_UTF8(what)); };
            auto id = [i](Knob k) { return ParameterID{getId(i, k), 1}; };
            l.add(std::make_unique<AudioParameterBool>(id(on), name("active"), false),
                  std::make_unique<AudioParameterChoice>(id(shape), name("forme"), getShapes(), 0),
                  std::make_unique<AudioParameterFloat>(id(freq), name("fréquence"), log(20, 20000), b.freq, shown("Hz", 0)),
                  std::make_unique<AudioParameterFloat>(id(gain), name("gain"), NormalisableRange<float>(-highest, highest), b.gain, shown("dB", 1)),
                  std::make_unique<AudioParameterFloat>(id(q), name("largeur (Q)"), log(widest, narrowest), b.q, shown("", 2)),
                  std::make_unique<AudioParameterChoice>(id(slope), name("pente"), steps, 3));
        }
        return l;
    }

    explicit Bank(APVTS& state) : phase(get(state, "phase")), pad(get(state, "pad")) {
        for (int i = 0; i < bandCount; ++i)
            for (int k = 0; k < knobs; ++k) bands[(size_t) i][(size_t) k] = get(state, getId(i, (Knob) k));
    }

    Settings read() const { // from any thread
        Settings s;
        s.phase = (Phase) juce::roundToInt(phase.value->load());
        for (size_t i = 0; i < bands.size(); ++i) {
            auto value = [&](Knob k) { return bands[i][(size_t) k].value->load(); };
            s.bands[i] = {value(on) > 0.5f, (Shape) juce::roundToInt(value(shape)), value(freq), value(gain), value(q),
                          slopes[(size_t) juce::roundToInt(value(slope))]};
        }
        return s;
    }
    bool isPadOn() const { return pad.value->load() > 0.5f; }

    // From the window. A gesture tells the host that a hand holds the setting.
    void begin(int band, Knob k) const { at(band, k).parameter->beginChangeGesture(); }
    void move(int band, Knob k, float v) const { set(at(band, k), v); }
    void end(int band, Knob k) const { at(band, k).parameter->endChangeGesture(); }
    void put(int band, Knob k, float v) const { putIn(at(band, k), v); }
    void setPhase(Phase p) const { putIn(phase, (float) p); }

private:
    struct Entry { juce::RangedAudioParameter* parameter = nullptr; std::atomic<float>* value = nullptr; };
    std::array<std::array<Entry, knobs>, bandCount> bands;
    Entry phase, pad;

    static Entry get(APVTS& s, const juce::String& id) { return {s.getParameter(id), s.getRawParameterValue(id)}; }
    static juce::String getId(int band, Knob k) { // never changes: sessions are saved with it
        return std::array<const char*, knobs>{"on", "shape", "freq", "gain", "q", "slope"}[(size_t) k] + juce::String(band + 1);
    }
    const Entry& at(int band, Knob k) const { return bands[(size_t) band][(size_t) k]; }
    static void set(const Entry& e, float v) { e.parameter->setValueNotifyingHost(e.parameter->convertTo0to1(v)); }
    static void putIn(const Entry& e, float v) {
        if (std::abs(e.value->load() - v) < 1.0e-6f) return;
        e.parameter->beginChangeGesture();
        set(e, v);
        e.parameter->endChangeGesture();
    }
    static juce::StringArray list(std::initializer_list<const char*> words) {
        juce::StringArray a;
        for (auto* w : words) a.add(juce::String(juce::CharPointer_UTF8(w)));
        return a;
    }
};
