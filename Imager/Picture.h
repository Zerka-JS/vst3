#pragma once
#include <juce_dsp/juce_dsp.h>

// Turns the sound into what the window shows: a cloud of where it sits between left and right, its
// spectrum over the last half second, and how well it survives in mono. Runs on the message thread;
// the OpenGL thread collects the result with getFrame().
class Picture {
public:
    enum View { polar, level, lissajous };
    static constexpr int cloudW = 160, cloudH = 84, bins = 128, history = 24, maxPoints = 4096;
    static constexpr float margin = 1.06f; // the cloud reaches a little beyond the scope
    static constexpr float lowest = 20.0f, octaves = 1000.0f; // the bar runs from 20 Hz to 20 kHz

    struct Frame {
        std::array<juce::uint16, cloudW * cloudH> cloud{};
        std::array<juce::uint8, bins * history> spectrum{}; // newest row first
        std::vector<float> points;                          // x, y, age
    };

    static float position(float f) { return std::log(f / lowest) / std::log(octaves); } // 0 to 1 along the bar
    static float frequency(float x) { return lowest * std::pow(octaves, x); }

    void setView(View v) {
        view = v;
        cloud.fill(0); lobes.fill(0); points.clear();
    }
    View getView() const { return view; }

    void add(float left, float right) {
        if (std::isfinite(left) && std::isfinite(right)) waiting.push_back({left, right});
    }

    // 60 times a second. Hosts deliver sound in bursts: it is shown at an even pace.
    void advance(double rate) {
        const float pace = (float) rate / 60.0f;
        const int ready = (int) waiting.size();
        const int n = juce::jmin(ready, (int) std::ceil(juce::jmax(pace, (float) ready * 0.15f)));
        starved = n > 0 ? 0 : starved + 1;
        ++tick;
        measure(n);
        for (auto& c : cloud) c *= 0.9f;
        spread(n, pace);
        if (view == level) fillLobes();
        for (int i = 0; i < n; ++i) { past[(size_t) at] = waiting[(size_t) i]; at = (at + 1) % (int) past.size(); }
        waiting.erase(waiting.begin(), waiting.begin() + n);
        analyse(rate);
        publish();
    }

    bool hasSignal() const { return starved < 30 && leftPower + rightPower > 1.0e-7f; }
    float getCorrelation() const { return both / std::sqrt(leftPower * rightPower + 1.0e-12f); }

    void getFrame(Frame& copy) const {
        const juce::ScopedLock sl(lock);
        copy = frame;
    }

private:
    using Cloud = std::array<float, cloudW * cloudH>;
    struct Dot { float x, y; int born; };
    static constexpr int numLobes = 90, lifetime = 26;

    std::atomic<View> view{polar};
    std::vector<std::array<float, 2>> waiting;
    std::array<std::array<float, 2>, 16384> past{};
    int at = 0, starved = 1000, tick = 0;
    float peak = 0.1f, leftPower = 0, rightPower = 0, both = 0, ceiling = -40;
    Cloud cloud{}, soft{}, spare{};
    std::array<float, numLobes> lobes{}, heard{};
    std::deque<Dot> points;
    std::array<float, bins> spectrum{}, raw{};
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<juce::dsp::Complex<float>> in, out;
    std::vector<float> window, decibels;
    juce::CriticalSection lock;
    Frame frame;

    void measure(int n) {
        if (n == 0) return;
        float a = 0, b = 0, c = 0, top = 0;
        for (int i = 0; i < n; ++i) {
            const auto [l, r] = waiting[(size_t) i];
            a += l * l; b += r * r; c += l * r;
            top = juce::jmax(top, std::sqrt(0.5f * (l * l + r * r)));
        }
        leftPower += (a / (float) n - leftPower) * 0.05f;
        rightPower += (b / (float) n - rightPower) * 0.05f;
        both += (c / (float) n - both) * 0.05f;
        peak = juce::jmax(top, peak * 0.996f, 0.01f);
    }

    void spread(int n, float pace) {
        const float weight = 0.13f * 735.0f / pace;
        const int every = juce::jmax(1, juce::roundToInt(pace / 147));
        heard.fill(0);
        for (int i = 0; i < n; ++i) {
            const auto [l, r] = waiting[(size_t) i];
            float m = (l + r) * 0.5f, s = (r - l) * 0.5f;
            const float size = std::sqrt(m * m + s * s);
            if (size < 0.00005f) continue; // silence is not a place
            float x, y;
            if (view == lissajous) {
                x = s * 0.5f / peak;
                y = 0.5f + m * 0.5f / peak;
                if (std::abs(x) + std::abs(y - 0.5f) > 0.5f) continue;
            } else {
                if (m < 0) { m = -m; s = -s; } // opposite polarity is the same place in the stereo field
                // one side alone leans 45 degrees; further out, left and right work against each other
                const float angle = std::atan2(s, m), reach = juce::jmin(1.0f, std::pow(size / peak, 0.75f));
                if (view == level) {
                    auto& h = heard[(size_t) juce::jlimit(0, numLobes - 1, juce::roundToInt(toLobe(angle)))];
                    h = juce::jmax(h, reach);
                    continue;
                }
                x = std::sin(angle) * reach;
                y = std::cos(angle) * reach;
            }
            deposit(x, y, weight);
            if (i % every == 0) points.push_back({x, y, tick});
        }
        while (! points.empty() && (tick - points.front().born >= lifetime || (int) points.size() > maxPoints)) points.pop_front();
    }

    static float toLobe(float angle) { return (angle / juce::MathConstants<float>::pi + 0.5f) * (numLobes - 1); }

    void deposit(float x, float y, float w) {
        const float px = (x / margin + 1) * 0.5f * (cloudW - 1), py = y / margin * (cloudH - 3) + 1;
        if (px < 1 || px > cloudW - 3 || py < 0 || py > cloudH - 3) return;
        const int i = (int) px, j = (int) py;
        const float u = px - (float) i, v = py - (float) j;
        auto* c = cloud.data() + j * cloudW + i;
        c[0] += w * (1 - u) * (1 - v);      c[1] += w * u * (1 - v);
        c[cloudW] += w * (1 - u) * v;       c[cloudW + 1] += w * u * v;
    }

    // Level view: one solid shape, as far out in each direction as the sound is loud there.
    void fillLobes() {
        for (int i = 0; i < numLobes; ++i) {
            float v = 0;
            for (int j = -3; j <= 3; ++j)
                if (i + j >= 0 && i + j < numLobes) v = juce::jmax(v, heard[(size_t) (i + j)] * (1 - 0.045f * (float) (j * j)));
            auto& l = lobes[(size_t) i];
            l += (v - l) * (v > l ? 0.3f : 0.05f);
        }
        for (int pass = 0; pass < 2; ++pass)
            for (size_t i = 1; i + 1 < numLobes; ++i) lobes[i] = (lobes[i - 1] + 2 * lobes[i] + lobes[i + 1]) * 0.25f;
        for (int j = 0; j < cloudH; ++j)
            for (int i = 0; i < cloudW; ++i) {
                const float x = ((float) i / (cloudW - 1) * 2 - 1) * margin, y = juce::jmax(0.0f, (float) (j - 1) / (cloudH - 3) * margin);
                const float l = juce::jlimit(0.0f, numLobes - 1.001f, toLobe(std::atan2(x, juce::jmax(y, 1.0e-6f))));
                const auto k = (size_t) l;
                const float edge = lobes[k] + (lobes[k + 1] - lobes[k]) * (l - (float) k);
                cloud[(size_t) (j * cloudW + i)] = edge < 0.01f ? 0.0f : 0.9f * juce::jlimit(0.0f, 1.0f, (edge - std::sqrt(x * x + y * y)) * 14 + 0.5f);
            }
    }

    void analyse(double rate) {
        const int order = rate > 128000 ? 14 : rate > 64000 ? 13 : 12, size = 1 << order;
        if (fft == nullptr || fft->getSize() != size) {
            fft = std::make_unique<juce::dsp::FFT>(order);
            in.resize((size_t) size); out.resize((size_t) size); window.resize((size_t) size); decibels.resize((size_t) size / 2 + 1);
            juce::dsp::WindowingFunction<float>::fillWindowingTables(window.data(), (size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
        }
        raw.fill(0);
        if (starved < 8) {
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
            ceiling = juce::jmax(top, ceiling - 0.06f, -75.0f);
            for (auto& v : raw) v = std::pow(juce::jlimit(0.0f, 1.0f, (v - ceiling + 38) / 38), 1.8f);
        }
        for (int i = 0; i < bins; ++i) {
            const float v = (raw[(size_t) juce::jmax(0, i - 1)] + 2 * raw[(size_t) i] + raw[(size_t) juce::jmin(bins - 1, i + 1)]) * 0.25f;
            auto& s = spectrum[(size_t) i];
            s += (v - s) * (v > s ? 0.35f : 0.1f);
        }
    }

    static juce::uint8 toByte(float v) { return (juce::uint8) juce::roundToInt(juce::jlimit(0.0f, 1.0f, v) * 255.0f); }

    // Blurs the cloud until light can run over it as over a liquid.
    void publish() {
        soft = cloud;
        for (int pass = 0; pass < 6; ++pass) {
            const int s = pass < 3 ? 1 : 2;
            for (int j = 0; j < cloudH; ++j)
                for (int i = 0; i < cloudW; ++i) {
                    const int k = j * cloudW + i;
                    auto beside = [&](bool inside, int step) { return soft[(size_t) (inside ? k + step : k)]; };
                    spare[(size_t) k] = (2 * soft[(size_t) k] + beside(i >= s, -s) + beside(i < cloudW - s, s)
                                         + beside(j >= s, -s * cloudW) + beside(j < cloudH - s, s * cloudW)) / 6;
                }
            std::swap(soft, spare);
        }
        const juce::ScopedLock sl(lock);
        for (size_t i = 0; i < soft.size(); ++i) {
            const float d = 1 - std::exp(-soft[i] * 1.9f), e = juce::jlimit(0.0f, 1.0f, (d - 0.10f) / 0.34f);
            frame.cloud[i] = (juce::uint16) juce::roundToInt((d * 0.55f + e * e * (3 - 2 * e) * 0.45f) * 65535.0f);
        }
        std::copy_backward(frame.spectrum.begin(), frame.spectrum.end() - bins, frame.spectrum.end());
        for (size_t i = 0; i < bins; ++i) frame.spectrum[i] = toByte(spectrum[i]);
        frame.points.clear();
        for (const auto& p : points) frame.points.insert(frame.points.end(), {p.x, p.y, (float) (tick - p.born) / lifetime});
    }
};
