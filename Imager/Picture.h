#pragma once
#include "../Common/Spectrum.h"

// Turns the sound into what the window shows: a cloud of where it sits between left and right, its
// spectrum over the last half second, and how well it survives in mono. Runs on the message thread;
// the OpenGL thread collects the result with getFrame().
class Picture {
public:
    enum View { polar, level, lissajous };
    static constexpr int cloudW = 160, cloudH = 84, maxPoints = 4096;
    static constexpr float margin = 1.06f; // the cloud reaches a little beyond the scope

    struct Frame {
        std::array<juce::uint16, cloudW * cloudH> cloud{};
        Spectrum::Levels spectrum{};
        std::vector<float> points; // x, y, age
    };

    void setView(View v) {
        view = v;
        cloud.fill(0); lobes.fill(0); points.clear();
    }
    View getView() const { return view; }

    void add(float left, float right) { flow.add(left, right); }

    // 60 times a second
    void advance(double rate) {
        const auto& sound = flow.next(rate);
        ++tick;
        measure(sound);
        for (auto& c : cloud) c *= 0.9f;
        spread(sound, (float) rate / 60.0f);
        if (view == level) fillLobes();
        spectrum.advance(sound, rate, flow.getStarved() < 8);
        publish();
    }

    bool hasSignal() const { return flow.getStarved() < 30 && leftPower + rightPower > 1.0e-7f; }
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
    Flow flow;
    Spectrum spectrum;
    int tick = 0;
    float peak = 0.1f, leftPower = 0, rightPower = 0, both = 0;
    Cloud cloud{}, soft{}, spare{};
    std::array<float, numLobes> lobes{}, heard{};
    std::deque<Dot> points;
    juce::CriticalSection lock;
    Frame frame;

    void measure(const std::vector<Flow::Sample>& sound) {
        if (sound.empty()) return;
        const auto n = (float) sound.size();
        float a = 0, b = 0, c = 0, top = 0;
        for (const auto [l, r] : sound) {
            a += l * l; b += r * r; c += l * r;
            top = juce::jmax(top, std::sqrt(0.5f * (l * l + r * r)));
        }
        leftPower += (a / n - leftPower) * 0.05f;
        rightPower += (b / n - rightPower) * 0.05f;
        both += (c / n - both) * 0.05f;
        peak = juce::jmax(top, peak * 0.996f, 0.01f);
    }

    void spread(const std::vector<Flow::Sample>& sound, float pace) {
        const float weight = 0.13f * 735.0f / pace;
        const int every = juce::jmax(1, juce::roundToInt(pace / 147));
        heard.fill(0);
        int i = 0;
        for (const auto [l, r] : sound) {
            const bool shown = i++ % every == 0;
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
            if (shown) points.push_back({x, y, tick});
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
        frame.spectrum = spectrum.getLevels();
        frame.points.clear();
        for (const auto& p : points) frame.points.insert(frame.points.end(), {p.x, p.y, (float) (tick - p.born) / lifetime});
    }
};
