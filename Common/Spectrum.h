#pragma once
#include <juce_dsp/juce_dsp.h>

// Hosts deliver sound in bursts: this hands it over at an even pace, 60 times a second.
class Flow {
public:
    using Sample = std::array<float, 2>; // left, right

    void add(float left, float right) {
        if (std::isfinite(left) && std::isfinite(right)) waiting.push_back({left, right});
    }
    const std::vector<Sample>& next(double rate) {
        const int ready = (int) waiting.size();
        const int n = juce::jmin(ready, (int) std::ceil(juce::jmax((float) rate / 60.0f, (float) ready * 0.15f)));
        starved = n > 0 ? 0 : starved + 1;
        now.assign(waiting.begin(), waiting.begin() + n);
        waiting.erase(waiting.begin(), waiting.begin() + n);
        return now;
    }
    int getStarved() const { return starved; } // how many times in a row there was nothing to hand over

private:
    std::vector<Sample> waiting, now;
    int starved = 1000;
};

// The spectrum from 20 Hz to 20 kHz over the last half second, as grey levels for a texture.
class Spectrum {
public:
    static constexpr int bins = 128, history = 24;
    using Levels = std::array<juce::uint8, bins * history>; // newest row first

    static float position(float f) { return std::log(f / lowest) / std::log(span); } // 0 to 1 from left to right
    static float frequency(float x) { return lowest * std::pow(span, x); }
    const Levels& getLevels() const { return levels; }

    void advance(const std::vector<Flow::Sample>& sound, double rate, bool playing) {
        for (const auto& s : sound) { past[(size_t) at] = s; at = (at + 1) % (int) past.size(); }
        raw.fill(0);
        if (playing) analyse(rate);
        std::copy_backward(levels.begin(), levels.end() - bins, levels.end());
        for (int i = 0; i < bins; ++i) {
            const float v = (raw[(size_t) juce::jmax(0, i - 1)] + 2 * raw[(size_t) i] + raw[(size_t) juce::jmin(bins - 1, i + 1)]) * 0.25f;
            auto& s = smooth[(size_t) i];
            s += (v - s) * (v > s ? 0.35f : 0.1f);
            levels[(size_t) i] = (juce::uint8) juce::roundToInt(juce::jlimit(0.0f, 1.0f, s) * 255.0f);
        }
    }

private:
    static constexpr float lowest = 20.0f, span = 1000.0f;
    std::array<Flow::Sample, 16384> past{};
    int at = 0;
    float ceiling = -40;
    std::array<float, bins> smooth{}, raw{};
    Levels levels{};
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<juce::dsp::Complex<float>> in, out;
    std::vector<float> window, decibels;

    void analyse(double rate) {
        const int order = rate > 128000 ? 14 : rate > 64000 ? 13 : 12, size = 1 << order;
        if (fft == nullptr || fft->getSize() != size) {
            fft = std::make_unique<juce::dsp::FFT>(order);
            in.resize((size_t) size); out.resize((size_t) size); window.resize((size_t) size); decibels.resize((size_t) size / 2 + 1);
            juce::dsp::WindowingFunction<float>::fillWindowingTables(window.data(), (size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        }
        // mid and side go through one transform, as its real and imaginary parts
        for (int i = 0; i < size; ++i) {
            const auto [l, r] = past[(size_t) ((at - size + i + (int) past.size()) % (int) past.size())];
            in[(size_t) i] = {0.5f * (l + r) * window[(size_t) i], 0.5f * (l - r) * window[(size_t) i]};
        }
        fft->perform(in.data(), out.data(), false);
        for (int k = 1; k < size / 2; ++k)
            decibels[(size_t) k] = 10 * std::log10((std::norm(out[(size_t) k]) + std::norm(out[(size_t) (size - k)])) * 4 / ((float) size * (float) size) + 1.0e-20f);
        decibels[0] = decibels[1];
        const float bin = (float) rate / (float) size;
        float top = -200;
        for (int i = 0; i < bins; ++i) {
            const float from = frequency((float) i / bins), a = from / bin, b = frequency((float) (i + 1) / bins) / bin;
            const int first = juce::jmin((int) a, size / 2 - 2);
            float v = decibels[(size_t) first] + (decibels[(size_t) first + 1] - decibels[(size_t) first]) * juce::jlimit(0.0f, 1.0f, a - (float) first);
            for (int k = first + 1; (float) k < b && k < size / 2; ++k) v = juce::jmax(v, decibels[(size_t) k]);
            v += std::log2(from / 1000) * 3.5f; // music falls off towards the top
            raw[(size_t) i] = v;
            top = juce::jmax(top, v);
        }
        ceiling = juce::jmax(top, ceiling - 0.12f, -75.0f);
        for (auto& v : raw) v = std::pow(juce::jlimit(0.0f, 1.0f, (v - ceiling + 38) / 38), 1.8f);
    }
};
