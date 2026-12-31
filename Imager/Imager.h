#pragma once
#include <juce_dsp/juce_dsp.h>

// Four-band stereo width. Mid and side are split by the same Linkwitz-Riley tree, so the bands add
// back up to a flat response and only the side level of each band changes. The mono sum is therefore
// the same at any width.
class Imager {
public:
    static constexpr int numBands = 4, numSplits = 3;
    static constexpr float lowestSplit = 40.0f, highestSplit = 11000.0f, splitRatio = 1.8f;
    using Splits = std::array<float, numSplits>;

    struct Settings {
        Splits split{};
        std::array<float, numBands> width{}; // -1 mono, 0 unchanged, 1 twice the side level
        std::array<bool, numBands> on{}, solo{};
        float amount = 1;   // scales every width
        bool delta = false; // hear only what is added or removed
    };

    // Automation can move the splits past each other: keep them in order and apart.
    static Splits ordered(Splits f) {
        float low = lowestSplit, high = highestSplit / (splitRatio * splitRatio);
        for (auto& x : f) {
            x = juce::jlimit(low, high, x);
            low = x * splitRatio;
            high *= splitRatio;
        }
        return f;
    }

    void prepare(double rate, int block, const Settings& s) {
        sampleRate = (float) rate;
        const juce::dsp::ProcessSpec spec{rate, (juce::uint32) block, 2};
        for (auto& f : filters) { f.prepare(spec); f.reset(); }
        for (auto* set : {&midGain, &sideGain})
            for (auto& g : *set) g.reset(rate, 0.02);
        update(s);
        for (auto* set : {&midGain, &sideGain})
            for (auto& g : *set) g.setCurrentAndTargetValue(g.getTargetValue());
        current = target;
        for (int i = 0; i < numSplits; ++i) tune(i);
    }

    void update(const Settings& s) {
        target = ordered(s.split);
        bool anySolo = false;
        for (bool b : s.solo) anySolo |= b;
        for (size_t b = 0; b < numBands; ++b) {
            const float audible = ! anySolo || s.solo[b] ? 1.0f : 0.0f;
            const float gain = s.on[b] ? 1.0f + s.width[b] * s.amount : 1.0f;
            midGain[b].setTargetValue(s.delta ? 0.0f : audible);
            sideGain[b].setTargetValue(audible * (s.delta ? gain - 1.0f : gain));
        }
    }

    void process(float* left, float* right, int numSamples) {
        for (int n = 0; n < numSamples; ++n) {
            if (n % 16 == 0) glide();
            std::array<float, numBands> band;
            split(0, 0.5f * (left[n] + right[n]), band);
            float mid = 0, side = 0;
            for (size_t b = 0; b < numBands; ++b) mid += band[b] * midGain[b].getNextValue();
            split(1, 0.5f * (left[n] - right[n]), band);
            for (size_t b = 0; b < numBands; ++b) side += band[b] * sideGain[b].getNextValue();
            left[n] = mid + side;
            right[n] = mid - side;
        }
    }

private:
    using Filter = juce::dsp::LinkwitzRileyFilter<float>;
    using Gains = std::array<juce::SmoothedValue<float>, numBands>;
    enum { split1, split2, split3, phase1, phase3 };
    std::array<Filter, 5> filters;
    Gains midGain, sideGain;
    Splits target{100, 1000, 5000}, current = target;
    float sampleRate = 44100;

    // Each half also goes through the phase of the split that only the other half has.
    void split(int channel, float x, std::array<float, numBands>& band) {
        float low, high, a, b;
        filters[split2].processSample(channel, x, low, high);
        filters[phase3].processSample(channel, low, a, b);
        filters[split1].processSample(channel, a + b, band[0], band[1]);
        filters[phase1].processSample(channel, high, a, b);
        filters[split3].processSample(channel, a + b, band[2], band[3]);
    }

    void tune(int i) {
        const float f = juce::jmin(current[(size_t) i], sampleRate * 0.45f);
        filters[(size_t) (split1 + i)].setCutoffFrequency(f);
        if (i == 0) filters[phase1].setCutoffFrequency(f);
        if (i == 2) filters[phase3].setCutoffFrequency(f);
    }

    void glide() {
        for (int i = 0; i < numSplits; ++i) {
            auto& now = current[(size_t) i];
            const float to = target[(size_t) i];
            if (juce::approximatelyEqual(now, to)) continue;
            now *= std::pow(to / now, juce::jmin(1.0f, 16.0f / (0.015f * sampleRate)));
            if (std::abs(now / to - 1.0f) < 0.0005f) now = to;
            tune(i);
        }
    }
};
