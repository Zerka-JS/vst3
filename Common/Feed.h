#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

// Carries the output signal from the audio thread to the editor. While no editor reads it, it fills
// up and drops the rest.
class Feed {
public:
    std::atomic<double> sampleRate{44100};

    void push(const float* left, const float* right, int numSamples) {
        const auto w = fifo.write(numSamples);
        int n = 0;
        w.forEach([&](int i) { data[(size_t) i] = {left[n], right[n]}; ++n; });
    }

    template <typename Use> // use(left, right) for every new sample
    void read(Use&& use) {
        const auto r = fifo.read(fifo.getNumReady());
        r.forEach([&](int i) { use(data[(size_t) i][0], data[(size_t) i][1]); });
    }

private:
    static constexpr int size = 1 << 14;
    juce::AbstractFifo fifo{size};
    std::vector<std::array<float, 2>> data{(size_t) size};
};
