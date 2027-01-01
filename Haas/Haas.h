#pragma once
#include <juce_dsp/juce_dsp.h>

// Haas effect: one side is heard a few milliseconds after the other, which the ear takes for width
// and not for an echo. Below the bass split nothing is delayed.
class Haas {
public:
    static constexpr float maxDelayMs = 40.0f;

    struct Settings {
        float time = 0;   // ms; positive: the right side is heard first, the left one is late
        float bass = 120; // Hz
        float level = 0;  // dB, on the late side
        bool mono = false, on = true;
    };

    void prepare(double rate, int block, const Settings& s) {
        sampleRate = rate;
        split.prepare({rate, (juce::uint32) block, 2});
        split.reset();
        size = juce::nextPowerOfTwo((int) std::ceil(maxDelayMs * 0.001 * rate) + 2);
        for (auto& side : sides) {
            side.line.assign((size_t) size, 0.0f);
            side.gain.reset(rate, 0.02);
            side.fade = 1;
        }
        write = 0;
        for (auto* v : {&wet, &cross}) v->reset(rate, 0.02);
        update(s);
        cutoff = targetCutoff;
        split.setCutoffFrequency(cutoff);
        for (auto& side : sides) {
            side.from = side.to = side.wanted;
            side.gain.setCurrentAndTargetValue(side.gain.getTargetValue());
        }
        for (auto* v : {&wet, &cross}) v->setCurrentAndTargetValue(v->getTargetValue());
    }

    void update(const Settings& s) {
        for (int i = 0; i < 2; ++i) {
            const float late = juce::jmax(0.0f, i == 0 ? s.time : -s.time);
            sides[i].wanted = juce::jmin(size - 1, juce::roundToInt(late * 0.001 * sampleRate));
            sides[i].gain.setTargetValue(late > 0 ? juce::Decibels::decibelsToGain(s.level) : 1.0f);
        }
        targetCutoff = s.bass;
        wet.setTargetValue(s.on ? 1.0f : 0.0f);
        cross.setTargetValue(s.mono ? 0.5f : 0.0f);
    }

    void process(float* left, float* right, int numSamples) {
        const float step = (float) (1.0 / (0.015 * sampleRate));
        const float glide = (float) juce::jmin(1.0, 16.0 / (0.015 * sampleRate));
        for (int n = 0; n < numSamples; ++n) {
            if (n % 16 == 0 && ! juce::approximatelyEqual(cutoff, targetCutoff)) {
                cutoff += (targetCutoff - cutoff) * glide;
                if (std::abs(cutoff - targetCutoff) < 0.05f) cutoff = targetCutoff;
                split.setCutoffFrequency(cutoff);
            }
            const float amount = wet.getNextValue();
            float out[2];
            for (int i = 0; i < 2; ++i) {
                auto& side = sides[i];
                const float in = i == 0 ? left[n] : right[n];
                float low, high;
                split.processSample(i, in, low, high);
                side.line[(size_t) write] = high;
                // A new delay time fades in next to the old one: no click and no change of pitch.
                if (side.fade >= 1 && side.to != side.wanted) {
                    side.from = side.to;
                    side.to = side.wanted;
                    side.fade = 0;
                }
                float late = read(side, side.to);
                if (side.fade < 1) {
                    late = late * side.fade + read(side, side.from) * (1 - side.fade);
                    side.fade = juce::jmin(1.0f, side.fade + step);
                }
                out[i] = in + (low + late * side.gain.getNextValue() - in) * amount;
            }
            write = (write + 1) & (size - 1);
            const float c = cross.getNextValue();
            left[n] = out[0] + (out[1] - out[0]) * c;
            right[n] = out[1] + (out[0] - out[1]) * c;
        }
    }

private:
    struct Side {
        std::vector<float> line;
        int wanted = 0, from = 0, to = 0; // delays in samples
        float fade = 1;
        juce::SmoothedValue<float> gain;
    };
    Side sides[2];
    juce::dsp::LinkwitzRileyFilter<float> split;
    juce::SmoothedValue<float> wet, cross;
    double sampleRate = 44100;
    float cutoff = 120, targetCutoff = 120;
    int size = 2, write = 0;

    float read(const Side& side, int delay) const { return side.line[(size_t) ((write - delay) & (size - 1))]; }
};
