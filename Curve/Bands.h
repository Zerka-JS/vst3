#pragma once
#include <juce_dsp/juce_dsp.h>

// What a band is, and the filters it is made of.
enum class Shape { bell, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tilt };
enum class Phase { none, natural, linear };
constexpr int bandCount = 24;
constexpr std::array<int, 8> slopes{6, 12, 18, 24, 36, 48, 72, 96}; // dB per octave

struct Band {
    bool on = false;
    Shape shape = Shape::bell;
    float freq = 1000, gain = 0, q = 1.2f;
    int slope = 24;

    static bool isCut(Shape s) { return s == Shape::lowCut || s == Shape::highCut; }
    static bool isShelf(Shape s) { return s == Shape::lowShelf || s == Shape::highShelf; }
    // a notch has no gain: its height sets how narrow it is
    static float notchQ(float gain) { return 2 * std::pow(10.0f, gain / 24); }

    auto tied() const { return std::tie(on, shape, freq, gain, q, slope); }
    bool operator==(const Band& o) const { return tied() == o.tied(); }
};

struct Settings {
    std::array<Band, bandCount> bands;
    Phase phase = Phase::none;
    bool operator==(const Settings& o) const { return phase == o.phase && bands == o.bands; }
};

using Complex = std::complex<double>;

struct Biquad { // a0 is 1
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    Complex at(double w) const {
        const Complex z = std::polar(1.0, -w);
        return (b0 + z * (b1 + z * b2)) / (1.0 + z * (a1 + z * a2));
    }
};

// One analogue filter of the second order, or of the first when the squares are 0.
struct Section {
    using Poly = std::array<double, 3>; // the factors of s², s and 1, with s = jf / freq
    Poly num{0, 0, 1}, den{0, 0, 1};
    double freq = 1000;

    static Complex value(const Poly& p, double x) { return {p[2] - p[0] * x * x, p[1] * x}; }
    Complex at(double f) const { return value(num, f / freq) / value(den, f / freq); }

    // The digital filter with the same poles, and the same level at 0 Hz, around freq and at the very
    // top, where the usual bilinear transform would squeeze the curve. After M. Vicanek, "Matched
    // second order digital filters".
    Biquad digital(double rate) const {
        const double pi = juce::MathConstants<double>::pi;
        const double w0 = juce::jmin(2 * pi * freq / rate, 0.98 * pi), wm = juce::jmin(w0, 0.93 * pi);
        auto power = [w0](const Poly& n, const Poly& d, double w) { return std::norm(value(n, w / w0) / value(d, w / w0)); };
        if (juce::exactlyEqual(den[0], 0.0)) {
            const double p = std::exp(-w0);
            if (num[1] > 0) {
                const double k = std::sqrt(power(num, den, wm)) * std::abs(1.0 - std::polar(p, -wm)) / std::abs(1.0 - std::polar(1.0, -wm));
                return {k, -k, 0, -p, 0};
            }
            const double sum = 1 - p, difference = (1 + p) * std::sqrt(power(num, den, pi));
            return {(sum + difference) / 2, (sum - difference) / 2, 0, -p, 0};
        }

        if (num[0] > 0 && num[2] > 0 && num[1] > 0) { // bells and shelves
            // the calmer way round is matched, then turned over if it was the inverse
            auto height = [](const Poly& p) { return std::sqrt(p[2] / p[0]); };
            auto width = [](const Poly& p) { return p[1] / std::sqrt(p[0] * p[2]); };
            const double ratio = height(num) / height(den);
            const bool over = std::abs(ratio - 1) < 1.0e-6 ? width(num) < width(den) : ratio < 1;
            const Poly &n = over ? den : num, &d = over ? num : den;
            const auto a = poles(d, w0);
            const double low = std::sqrt(a.power(0) * power(n, d, 0)), high = std::sqrt(a.power(pi) * power(n, d, pi));
            const auto b = a.withLevel(low, high, a.power(wm) * power(n, d, wm), wm);
            if (over) return {1 / b.b0, a.a1 / b.b0, a.a2 / b.b0, b.b1 / b.b0, b.b2 / b.b0};
            return {b.b0, b.b1, b.b2, a.a1, a.a2};
        }
        const auto a = poles(den, w0);
        const double middle = a.power(wm) * power(num, den, wm);
        if (num[0] > 0 && num[2] > 0) { // notch: silent at freq, unchanged at 0 Hz
            const double c = -2 * std::cos(w0), k = (1 + a.a1 + a.a2) / (2 + c);
            return {k, k * c, k, a.a1, a.a2};
        }
        if (num[0] > 0) { // low cut
            const double k = std::sqrt(middle) / (4 * std::pow(std::sin(wm / 2), 2));
            return {k, -2 * k, k, a.a1, a.a2};
        }
        if (num[2] > 0) { // high cut
            const double low = std::sqrt(a.power(0)), s = std::pow(std::sin(wm / 2), 2);
            const double high = std::sqrt(juce::jmax(0.0, (middle - a.power(0) * (1 - s)) / s));
            return {(low + high) / 2, (low - high) / 2, 0, a.a1, a.a2};
        }
        const auto b = a.withLevel(0, std::sqrt(a.power(pi) * power(num, den, pi)), middle, wm); // band pass
        return {b.b0, b.b1, b.b2, a.a1, a.a2};
    }

private:
    struct Poles {
        double a1, a2;
        double power(double w) const { const Complex z = std::polar(1.0, -w); return std::norm(1.0 + z * (a1 + z * a2)); }
        struct Zeros { double b0, b1, b2; };
        // low and high: levels at 0 Hz and half the sample rate; middle: the power at w
        Zeros withLevel(double low, double high, double middle, double w) const {
            const double s = std::pow(std::sin(w / 2), 2), c = 1 - s, half = (low + high) / 2;
            const double bend = (middle - low * low * c - high * high * s) / (4 * s * c);
            const double root = std::sqrt(juce::jmax(half * half * 1.0e-10, half * half + bend)); // never on the unit circle
            return {(half + root) / 2, (low - high) / 2, (half - root) / 2};
        }
    };
    static Poles poles(const Poly& d, double w0) {
        const double w = w0 * std::sqrt(d[2] / d[0]), z = d[1] / (2 * std::sqrt(d[0] * d[2])), r = std::exp(-z * w);
        return {-2 * r * (z < 1 ? std::cos(w * std::sqrt(1 - z * z)) : std::cosh(w * std::sqrt(z * z - 1))), r * r};
    }
};

// Everything one band does to the sound.
struct Filters {
    static constexpr int most = slopes.back() / 12 + 1;
    std::array<Section, most> sections;
    int size = 0;
    double level = 1;

    explicit Filters(const Band& b) {
        const double a = std::pow(10.0, b.gain / 40.0), q = b.q;
        auto add = [&](Section::Poly n, Section::Poly d) { sections[(size_t) size++] = {n, d, (double) b.freq}; };
        auto shelf = [&](double width, bool high) {
            const double middle = std::sqrt(a) / width;
            const Section::Poly up{a, middle, 1}, down{1, middle, a};
            add(high ? up : down, high ? down : up);
            for (auto& v : sections[0].num) v *= a;
        };
        switch (b.shape) {
            case Shape::bell: add({1, a / q, 1}, {1, 1 / (a * q), 1}); break;
            case Shape::lowShelf: shelf(juce::jmin(q, widestShelf), false); break;
            case Shape::highShelf: shelf(juce::jmin(q, widestShelf), true); break;
            case Shape::tilt: shelf(0.42, true); level = 1 / a; break;
            case Shape::notch: add({1, 0, 1}, {1, 1.0 / Band::notchQ(b.gain), 1}); break;
            case Shape::bandPass: add({0, 1 / q, 0}, {1, 1 / q, 1}); level = a * a; break;
            case Shape::lowCut:
            case Shape::highCut: {
                const int order = b.slope / 6;
                const bool low = b.shape == Shape::lowCut;
                for (int k = 0; k < order / 2; ++k) {
                    const double damping = 2 * std::sin(juce::MathConstants<double>::pi * (2 * k + 1) / (2.0 * order));
                    add(low ? Section::Poly{1, 0, 0} : Section::Poly{0, 0, 1}, {1, damping, 1});
                }
                if (order % 2) add(low ? Section::Poly{0, 1, 0} : Section::Poly{0, 0, 1}, {0, 1, 1});
                if (std::abs(b.gain) > 0.01f) { // a cut can rise, or dip, where it starts
                    const double root2 = juce::MathConstants<double>::sqrt2;
                    add({1, root2, 1}, {1, root2 / (a * a), 1});
                }
            }
        }
    }
    static constexpr double widestShelf = 1.5;
};
