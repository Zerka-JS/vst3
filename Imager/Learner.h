#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Imager.h"

// Listens to a few seconds of music and puts each split where the spectrum is weakest, so that a
// split cuts through as little as possible.
class Learner {
public:
    bool isActive() const { return active; }
    float getProgress() const { return (float) frames / (float) wanted(); }
    void start(double rate) { sampleRate = rate; active = true; frames = filled = 0; power.fill(0); }
    void cancel() { active = false; }

    // Returns true when enough has been heard. Silence does not count.
    bool add(float left, float right) {
        if (! active) return false;
        mid[(size_t) filled] = left + right;
        side[(size_t) filled] = left - right;
        if (++filled < size) return false;
        filled = 0;
        float energy = 0;
        for (auto* x : {&mid, &side}) {
            for (int i = 0; i < size; ++i) energy += (*x)[(size_t) i] * (*x)[(size_t) i];
            window.multiplyWithWindowingTable(x->data(), size);
            fft.performFrequencyOnlyForwardTransform(x->data(), true);
        }
        if (energy / size > 1.0e-7f) {
            for (size_t i = 0; i < size / 2; ++i) power[i] += mid[i] * mid[i] + side[i] * side[i];
            ++frames;
        }
        mid.fill(0); side.fill(0);
        if (frames < wanted()) return false;
        active = false;
        return true;
    }

    Imager::Splits getSplits() const {
        const std::array<std::array<float, 2>, 3> ranges{{{70, 300}, {500, 2200}, {3000, 9000}}};
        Imager::Splits result{};
        for (size_t i = 0; i < ranges.size(); ++i) {
            float best = 1.0e9f;
            for (float f = ranges[i][0]; f <= ranges[i][1]; f *= 1.03f) {
                // a dip, compared with its surroundings: the slope of the spectrum must not count
                const float depth = level(f, 1.12f) - 0.5f * (level(f / 1.6f, 1.25f) + level(f * 1.6f, 1.25f));
                if (depth < best) { best = depth; result[i] = f; }
            }
        }
        return Imager::ordered(result);
    }

private:
    static constexpr int order = 13, size = 1 << order;
    juce::dsp::FFT fft{order};
    juce::dsp::WindowingFunction<float> window{(size_t) size, juce::dsp::WindowingFunction<float>::hann};
    std::array<float, size * 2> mid{}, side{};
    std::array<double, size / 2> power{};
    double sampleRate = 44100;
    int filled = 0, frames = 0;
    bool active = false;

    int wanted() const { return juce::roundToInt(5.0 * sampleRate / size); } // 5 seconds

    // mean power in dB between f / spread and f * spread
    float level(float f, float spread) const {
        const double bin = sampleRate / size;
        const int from = juce::jlimit(1, size / 2 - 1, (int) std::floor(f / spread / bin));
        const int to = juce::jlimit(from, size / 2 - 1, (int) std::ceil(f * spread / bin));
        double sum = 0;
        for (int i = from; i <= to; ++i) sum += power[(size_t) i];
        return (float) (10.0 * std::log10(sum / (to - from + 1) + 1.0e-12));
    }
};
