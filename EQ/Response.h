#pragma once
#include <juce_core/juce_core.h>

// The filters of Reka EQ: where they work, and what they do to each frequency.
struct Response {
    static constexpr float cutAt = 80.0f, lowAt = 100.0f, midAt = 1000.0f, highAt = 8000.0f;
    static constexpr float shelfQ = 0.707f, midQ = 0.8f;

    float low = 0, mid = 0, high = 0; // dB
    float cut = 0;                    // 0 without the low cut, 1 with it

    float getDecibels(double frequency, double rate) const {
        const double f = juce::jmin(frequency, rate * 0.499);
        // where a digital filter puts a frequency, relative to its own
        auto at = [&](double own) { return std::tan(juce::MathConstants<double>::pi * f / rate) / std::tan(juce::MathConstants<double>::pi * own / rate); };
        const double c = at(cutAt);
        return (float) (shelf(1 / at(lowAt), low) + peak(at(midAt), mid) + shelf(at(highAt), high)
                        + cut * 10 * std::log10(c * c * c * c / (1 + c * c * c * c)));
    }

private:
    // w is above 1 on the side that a shelf lifts
    static double shelf(double w, double decibels) {
        const double a = std::pow(10.0, decibels / 40), s = w * w, d = a * s / (shelfQ * shelfQ);
        return 20 * std::log10(a) + 10 * std::log10((square(1 - a * s) + d) / (square(a - s) + d));
    }
    static double peak(double w, double decibels) {
        const double a = std::pow(10.0, decibels / 40), s = w * w;
        return 10 * std::log10((square(1 - s) + s * square(a / midQ)) / (square(1 - s) + s * square(1 / (a * midQ))));
    }
    static double square(double x) { return x * x; }
};
