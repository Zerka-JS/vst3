#pragma once
#include <juce_dsp/juce_dsp.h>

// Runs the sound through a long impulse response, late by one block of its own. Another thread can
// hand over a new response at any time: the sound slides to it over one block.
class Convolver {
public:
    using Value = juce::dsp::Complex<float>;

    void prepare(int blockOrder, int length) {
        block = 1 << blockOrder;
        parts = length / block;
        fft = std::make_unique<juce::dsp::FFT>(blockOrder + 1);
        makerFft = std::make_unique<juce::dsp::FFT>(blockOrder + 1);
        const auto two = (size_t) block * 2;
        for (auto* v : {&input, &sum, &nextSum, &output, &part}) v->assign(two, {});
        for (auto* v : {&past, &now, &next, &waiting, &made}) v->assign(two * (size_t) parts, {});
        fresh = false;
        reset();
    }
    void reset() {
        for (auto* v : {&input, &output, &past}) std::fill(v->begin(), v->end(), Value{});
        at = head = 0;
        if (takeFresh()) std::swap(now, next);
    }
    int getLatency() const { return block; }

    // By one thread at a time, never the audio thread while it plays live.
    void setResponse(const std::vector<float>& response) {
        const auto two = (size_t) block * 2;
        for (size_t p = 0; p < (size_t) parts; ++p) {
            std::fill(part.begin(), part.end(), Value{});
            for (size_t i = 0; i < (size_t) block; ++i) part[i] = response[p * (size_t) block + i];
            makerFft->perform(part.data(), made.data() + p * two, false);
        }
        const juce::SpinLock::ScopedLockType sl(lock);
        std::swap(made, waiting);
        fresh = true;
    }

    void process(float* left, float* right, int n) {
        for (int i = 0; i < n; ++i) {
            const auto out = output[(size_t) (block + at)];
            input[(size_t) (block + at)] = {left[i], right[i]}; // the response is real: both sides go through at once
            left[i] = out.real();
            right[i] = out.imag();
            if (++at == block) turn();
        }
    }

private:
    int block = 0, parts = 0, at = 0, head = 0;
    std::unique_ptr<juce::dsp::FFT> fft, makerFft;
    std::vector<Value> input, sum, nextSum, output, past, now, next, waiting, made, part;
    juce::SpinLock lock;
    bool fresh = false;

    bool takeFresh() {
        const juce::SpinLock::ScopedTryLockType tl(lock);
        if (! tl.isLocked() || ! fresh) return false;
        std::swap(waiting, next);
        fresh = false;
        return true;
    }
    void multiply(const std::vector<Value>& response, std::vector<Value>& to) {
        std::fill(to.begin(), to.end(), Value{});
        const int two = block * 2;
        auto* o = reinterpret_cast<float*>(to.data());
        for (int p = 0; p < parts; ++p) {
            const auto* a = reinterpret_cast<const float*>(past.data() + ((head - p + parts) % parts) * two);
            const auto* b = reinterpret_cast<const float*>(response.data() + p * two);
            for (int i = 0; i < two * 2; i += 2) {
                o[i] += a[i] * b[i] - a[i + 1] * b[i + 1];
                o[i + 1] += a[i] * b[i + 1] + a[i + 1] * b[i];
            }
        }
    }
    void turn() {
        at = 0;
        head = (head + 1) % parts;
        fft->perform(input.data(), past.data() + head * block * 2, false);
        std::copy(input.begin() + block, input.end(), input.begin());
        multiply(now, sum);
        fft->perform(sum.data(), output.data(), true);
        if (! takeFresh()) return;
        multiply(next, nextSum);
        fft->perform(nextSum.data(), sum.data(), true);
        for (int i = 0; i < block; ++i) {
            auto& o = output[(size_t) (block + i)];
            o += (sum[(size_t) (block + i)] - o) * ((float) (i + 1) / (float) block);
        }
        std::swap(now, next);
    }
};
