#pragma once
#include "../Common/Spectrum.h"
#include "Bands.h"

// Turns the settings and the sound into what the window shows: the curve, the part of the selected band
// and the spectrum below. Runs on the message thread; the OpenGL thread collects the result with getFrame().
class Picture {
public:
    static constexpr int steps = 512, points = steps + 1;
    static constexpr float deepest = 128.0f; // dB from the lowest to the highest level of a curve

    struct Frame {
        std::array<juce::uint16, points * 2> curves{}; // all bands, then the selected one; half way up is 0 dB
        Spectrum::Levels spectrum{};
        float chosen = 0; // 1 while a band is selected
    };

    void add(float left, float right) { flow.add(left, right); }

    // 60 times a second. selected is a band, or -1.
    void advance(const Settings& s, int selected, double rate) {
        const auto& sound = flow.next(rate);
        spectrum.advance(sound, rate, flow.getStarved() < 8);

        const bool first = lastRate <= 0;
        if (first || ! (s == last) || selected != lastSelected || ! juce::exactlyEqual(rate, lastRate)) {
            if (selected >= 0 || first) draw(s, selected, rate, target.data() + points);
            draw(s, -1, rate, target.data());
            last = s;
            lastSelected = selected;
            lastRate = rate;
        }
        for (size_t i = 0; i < target.size(); ++i) shown[i] += (target[i] - shown[i]) * (first ? 1.0f : 0.4f);
        chosen += ((selected >= 0 ? 1.0f : 0.0f) - chosen) * (first ? 1.0f : 0.2f);

        const juce::ScopedLock sl(lock);
        for (size_t i = 0; i < shown.size(); ++i)
            frame.curves[i] = (juce::uint16) juce::roundToInt((shown[i] / deepest + 0.5f) * 65535.0f);
        frame.spectrum = spectrum.getLevels();
        frame.chosen = chosen;
    }

    // What the sound goes through at a frequency, in dB. Without delay the filters are the digital ones.
    static double getDecibels(const Band& b, double f, Phase phase, double rate) {
        const Filters filters(b);
        double v = filters.level;
        for (int k = 0; k < filters.size; ++k) {
            const auto& s = filters.sections[(size_t) k];
            v *= std::abs(phase == Phase::none ? s.digital(rate).at(juce::MathConstants<double>::twoPi * f / rate) : s.at(f));
        }
        return juce::Decibels::gainToDecibels(v, -200.0);
    }

    void getFrame(Frame& copy) const {
        const juce::ScopedLock sl(lock);
        copy = frame;
    }

private:
    Flow flow;
    Spectrum spectrum;
    Settings last;
    int lastSelected = -1;
    double lastRate = 0;
    float chosen = 0;
    std::array<float, points * 2> target{}, shown{};
    juce::CriticalSection lock;
    Frame frame;

    // one band, or all of them for -1
    static void draw(const Settings& s, int band, double rate, float* to) {
        std::array<double, points> sum{};
        for (int i = 0; i < bandCount; ++i) {
            const auto& b = s.bands[(size_t) i];
            if (! b.on || (band >= 0 && i != band)) continue;
            const Filters filters(b);
            std::array<Biquad, Filters::most> digital;
            for (size_t k = 0; k < (size_t) filters.size; ++k) digital[k] = filters.sections[k].digital(rate);
            for (size_t x = 0; x < sum.size(); ++x) {
                const double f = Spectrum::frequency((float) x / steps);
                double v = filters.level;
                for (size_t k = 0; k < (size_t) filters.size; ++k)
                    v *= std::abs(s.phase == Phase::none ? digital[k].at(juce::MathConstants<double>::twoPi * f / rate) : filters.sections[k].at(f));
                sum[x] += juce::Decibels::gainToDecibels(v, -200.0);
            }
        }
        for (size_t x = 0; x < sum.size(); ++x) to[x] = (float) juce::jlimit(-deepest / 2, deepest / 2, (float) sum[x]);
    }
};
