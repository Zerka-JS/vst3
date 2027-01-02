#pragma once
#include <optional>
#include "Bands.h"
#include "Convolver.h"

// The sound of Reka Curve. Without delay, each band is a chain of digital filters. With natural phase a
// short response after them gives back what analogue filters do at the top. With linear phase one long
// response does it all. Responses are worked out on a thread of their own, or in step when a host renders.
class Equaliser : private juce::Thread {
public:
    Equaliser(std::function<Settings()> reader) : Thread("Reka Curve"), read(std::move(reader)) {}
    ~Equaliser() override { stopThread(2000); }

    void prepare(double sampleRate) {
        stopThread(2000);
        rate = sampleRate;
        const int order = rate > 200000 ? 3 : rate > 100000 ? 2 : rate > 50000 ? 1 : 0;
        naturalSize = 1024 << order;
        linearSize = 16384 << order;
        natural.prepare(7 + order, naturalSize);
        linear.prepare(9 + order, linearSize);
        dry.setSize(2, getLatency(Phase::linear) + 1);
        dry.clear();
        dryAt = 0;
        const auto s = read();
        designed.reset();
        design(s);
        start(s);
        fade = 1;
        startThread();
    }
    void release() { stopThread(2000); }

    int getLatency(Phase p) const {
        return p == Phase::none ? 0 : p == Phase::natural ? naturalSize / 4 + natural.getLatency() : linearSize / 2 + linear.getLatency();
    }

    void process(float* left, float* right, int n, bool live) {
        const auto s = read();
        if (! live) design(s);
        for (int from = 0; from < n;) {
            const int count = juce::jmin(n - from, step - stepAt);
            float* l = left + from;
            float* r = right + from;
            if (running != Phase::linear)
                for (size_t i = 0; i < runners.size(); ++i) {
                    if (stepAt == 0) runners[i].follow(s.bands[i], rate);
                    runners[i].process(l, r, count);
                }
            if (running == Phase::natural) natural.process(l, r, count);
            if (running == Phase::linear) linear.process(l, r, count);

            // another phase comes with another delay: the sound dips for an instant between the two
            const float move = (s.phase == running ? 1.0f : -1.0f) / (float) (0.005 * rate);
            if (move < 0 || fade < 1)
                for (int i = 0; i < count; ++i) {
                    fade = juce::jlimit(0.0f, 1.0f, fade + move);
                    l[i] *= fade;
                    r[i] *= fade;
                }
            if (s.phase != running && fade <= 0) start(s);
            else stepAt = (stepAt + count) % step;
            from += count;
        }
    }

    // Keeps the untouched sound and, when the host bypasses the plugin, plays it just as late.
    void passDry(float* left, float* right, int n, bool play) {
        const int size = dry.getNumSamples(), late = getLatency(running);
        for (int i = 0; i < n; ++i) {
            dry.setSample(0, dryAt, left[i]);
            dry.setSample(1, dryAt, right[i]);
            if (play) {
                const int from = (dryAt - late + size) % size;
                left[i] = dry.getSample(0, from);
                right[i] = dry.getSample(1, from);
            }
            dryAt = (dryAt + 1) % size;
        }
    }

private:
    static constexpr int step = 32; // samples between two looks at the settings of a moving band

    class Runner {
    public:
        void start(const Band& b, double rate) {
            now = b;
            mix = before = b.on ? 1.0f : 0.0f;
            make(rate);
            state = {};
        }
        void follow(const Band& to, double rate) {
            before = mix;
            const bool same = to.on && to.shape == now.shape && (to.slope == now.slope || ! Band::isCut(now.shape));
            if (! same && mix <= 0) {
                if (! to.on) return;
                start(to, rate);
                mix = before = 0;
                return;
            }
            // what cannot slide from one setting to the other fades out, changes and comes back
            mix = juce::jlimit(0.0f, 1.0f, mix + (same ? 1.0f : -1.0f) * (float) (step / (0.012 * rate)));
            if (! same || (juce::exactlyEqual(now.freq, to.freq) && juce::exactlyEqual(now.gain, to.gain) && juce::exactlyEqual(now.q, to.q))) return;
            const float part = 1 - std::exp(-(float) (step / (0.006 * rate)));
            auto slide = [part](float& v, float target, float enough) { v = std::abs(target - v) < enough ? target : v + (target - v) * part; };
            now.freq = std::abs(to.freq / now.freq - 1) < 0.0002f ? to.freq : now.freq * std::pow(to.freq / now.freq, part);
            slide(now.gain, to.gain, 0.002f);
            slide(now.q, to.q, 0.001f);
            make(rate);
        }
        void process(float* left, float* right, int n) {
            if (mix <= 0 && before <= 0) return;
            const float rise = (mix - before) / step;
            float* sides[] = {left, right};
            for (size_t c = 0; c < 2; ++c) {
                float m = before;
                for (int i = 0; i < n; ++i) {
                    double v = sides[c][i];
                    for (size_t k = 0; k < (size_t) size; ++k) {
                        const auto& f = filters[k];
                        auto& z = state[c][k];
                        const double y = f.b0 * v + z[0];
                        z[0] = f.b1 * v - f.a1 * y + z[1];
                        z[1] = f.b2 * v - f.a2 * y;
                        v = y;
                    }
                    m += rise;
                    sides[c][i] += m * ((float) (v * level) - sides[c][i]);
                }
            }
            before += rise * (float) n;
        }
    private:
        Band now;
        float mix = 0, before = 0;
        int size = 0;
        double level = 1;
        std::array<Biquad, Filters::most> filters;
        std::array<std::array<std::array<double, 2>, Filters::most>, 2> state{};
        void make(double rate) {
            const Filters f(now);
            if (f.size > size) // what joins in starts from rest
                for (auto& side : state) for (size_t k = (size_t) size; k < (size_t) f.size; ++k) side[k] = {};
            size = f.size;
            level = f.level;
            for (size_t k = 0; k < (size_t) size; ++k) filters[k] = f.sections[k].digital(rate);
        }
    };

    const std::function<Settings()> read;
    double rate = 44100;
    int naturalSize = 1024, linearSize = 16384, stepAt = 0, dryAt = 0;
    Phase running = Phase::none;
    float fade = 1;
    std::array<Runner, bandCount> runners;
    Convolver natural, linear;
    juce::AudioBuffer<float> dry{2, 1};
    juce::CriticalSection designing;
    std::optional<Settings> designed;

    void start(const Settings& s) {
        running = s.phase;
        stepAt = 0;
        for (size_t i = 0; i < runners.size(); ++i) runners[i].start(s.bands[i], rate);
        natural.reset();
        linear.reset();
    }
    void run() override {
        while (! threadShouldExit()) {
            const auto s = read();
            design(s);
            wait(s.phase == Phase::none ? 30 : 4);
        }
    }
    void design(const Settings& s) {
        if (s.phase == Phase::none) return;
        const juce::ScopedLock sl(designing);
        if (designed == s) return;
        designed = s;
        const bool all = s.phase == Phase::linear;
        const int size = all ? linearSize : naturalSize, late = all ? size / 2 : size / 4;
        std::vector<juce::dsp::Complex<float>> spectrum((size_t) size), response((size_t) size);
        std::vector<Complex> total((size_t) size / 2 + 1, 1.0);
        for (const auto& b : s.bands) {
            if (! b.on) continue;
            const Filters f(b);
            for (auto& v : total) v *= all ? f.level : 1.0;
            for (int k = 0; k < f.size; ++k) {
                const auto& section = f.sections[(size_t) k];
                const auto digital = section.digital(rate);
                for (size_t i = 1; i < total.size(); ++i) {
                    const double hz = (double) i * rate / size;
                    if (all) { total[i] *= std::abs(section.at(hz)); continue; }
                    const auto has = digital.at(juce::MathConstants<double>::twoPi * (double) i / size);
                    if (std::abs(has) > 1.0e-6) total[i] *= section.at(hz) / has;
                }
                if (all) total[0] *= std::abs(section.at(0));
            }
        }
        if (! all) total[0] = std::abs(total[1]);
        total.back() = std::abs(total.back());
        for (size_t i = 0; i < total.size(); ++i) {
            const auto v = total[i] * std::polar(1.0, -juce::MathConstants<double>::twoPi * (double) ((i * (size_t) late) % (size_t) size) / size);
            spectrum[i] = {(float) v.real(), (float) v.imag()};
            if (i > 0 && i < total.size() - 1) spectrum[(size_t) size - i] = std::conj(spectrum[i]);
        }
        juce::dsp::FFT(juce::roundToInt(std::log2(size))).perform(spectrum.data(), response.data(), true);
        std::vector<float> made((size_t) size);
        const int before = late / 4, after = (size - late) / 4; // both ends come down smoothly
        for (int i = 0; i < size; ++i) {
            const double edge = i < before ? (double) i / before : i > size - after ? (double) (size - i) / after : 1.0;
            made[(size_t) i] = response[(size_t) i].real() * (float) std::pow(std::sin(edge * juce::MathConstants<double>::halfPi), 2);
        }
        (all ? linear : natural).setResponse(made);
    }
};
