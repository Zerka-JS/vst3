#pragma once
#include "../Common/Spectrum.h"
#include "Response.h"

// Turns the settings and the sound into what the window shows: the curve of the equaliser, the
// spectrum that runs along it and the level. Runs on the message thread; the OpenGL thread collects
// the result with getFrame().
class Picture {
public:
    static constexpr int steps = 256;
    static constexpr float deepest = 240.0f; // dB from the lowest to the highest level of the curve

    struct Frame {
        std::array<juce::uint16, steps + 1> curve{}; // half way up is 0 dB
        Spectrum::Levels spectrum{};
    };

    void add(float left, float right) { flow.add(left, right); }

    // 60 times a second. True while the curve is on its way to the settings.
    bool advance(const Response& target, double rate) {
        const auto& sound = flow.next(rate);
        spectrum.advance(sound, rate, flow.getStarved() < 8);
        float top = 0;
        for (const auto [l, r] : sound) top = juce::jmax(top, std::abs(l), std::abs(r));
        const float heard = juce::Decibels::gainToDecibels(top, -100.0f);
        level += (heard - level) * (heard > level ? 0.5f : 0.06f);
        overTicks = heard >= 0 ? 60 : juce::jmax(0, overTicks - 1);

        const bool moving = follow(target);
        if (moving || ! juce::exactlyEqual(rate, rateOfCurve)) {
            rateOfCurve = rate;
            for (size_t i = 0; i < curve.size(); ++i) curve[i] = now.getDecibels(Spectrum::frequency((float) i / steps), rate);
        }
        const juce::ScopedLock sl(lock);
        for (size_t i = 0; i < curve.size(); ++i)
            frame.curve[i] = (juce::uint16) juce::roundToInt(juce::jlimit(0.0f, 1.0f, curve[i] / deepest + 0.5f) * 65535.0f);
        frame.spectrum = spectrum.getLevels();
        return moving;
    }

    float getCurve(float x) const { // dB, x from 0 to 1 along the spectrum
        const float i = juce::jlimit(0.0f, steps - 0.001f, x * steps);
        const auto k = (size_t) i;
        return curve[k] + (curve[k + 1] - curve[k]) * (i - (float) k);
    }
    float getLevel() const { return level; }        // dBFS
    bool isTooLoud() const { return overTicks > 0; } // within the last second

    void getFrame(Frame& copy) const {
        const juce::ScopedLock sl(lock);
        copy = frame;
    }

private:
    Flow flow;
    Spectrum spectrum;
    Response now;
    double rateOfCurve = 0;
    float level = -100;
    int overTicks = 0;
    std::array<float, steps + 1> curve{};
    juce::CriticalSection lock;
    Frame frame;

    bool follow(const Response& target) {
        bool moving = false;
        auto ease = [&](float& v, float to) {
            if (juce::exactlyEqual(v, to)) return;
            moving = true;
            v = rateOfCurve <= 0 || std::abs(to - v) < 0.005f ? to : v + (to - v) * 0.26f; // at once when the window opens
        };
        ease(now.low, target.low);
        ease(now.mid, target.mid);
        ease(now.high, target.high);
        ease(now.cut, target.cut);
        return moving;
    }
};
