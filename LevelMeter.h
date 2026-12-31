#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// Output level, measured on the audio thread with VU ballistics and read by the needle.
// It only looks at the signal and never changes it.
struct LevelMeter {
    std::atomic<float> average{0}, peak{0};
    std::atomic<juce::uint32> blocks{0};

    void prepare(double sampleRate) {
        rise = 1.0f - (float) std::exp(-1.0 / (0.065 * sampleRate)); // 99 % of a step in 300 ms
        envelope = 0;
        average = 0;
    }

    void process(const juce::AudioBuffer<float>& buffer, int channels) {
        channels = juce::jmin(channels, buffer.getNumChannels());
        float top = 0;
        for (int n = 0; n < buffer.getNumSamples() && channels > 0; ++n) {
            float sum = 0;
            for (int c = 0; c < channels; ++c) {
                const float x = std::abs(buffer.getReadPointer(c)[n]);
                sum += x;
                top = juce::jmax(top, x);
            }
            envelope += rise * (sum / (float) channels - envelope);
        }
        if (! std::isfinite(envelope)) envelope = 0;
        average = envelope;
        peak = juce::jmax(peak.load(), top);
        ++blocks;
    }

    // Voltage relative to 0 VU, which is a sine wave at -18 dBFS.
    float getVu() const { return average.load() * juce::MathConstants<float>::halfPi / 0.12589f; }

private:
    float rise = 0, envelope = 0;
};
