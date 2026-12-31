#pragma once
#include "../Common/Hardware.h"
#include "Imager.h"

namespace ui {
// Tuning dial: the spectrum printed on lit paper and three needles that split it into bands.
// Drag a needle to move a split, drag a band up or down to set its width. The buttons under a
// band switch it on or solo it. A double-click resets.
class Dial : public Component {
public:
    explicit Dial(APVTS& state) {
        for (int i = 0; i < Imager::numSplits; ++i) attach(split[(size_t) i], state, "split" + String(i + 1));
        for (int i = 0; i < Imager::numBands; ++i) {
            attach(width[(size_t) i], state, "width" + String(i + 1));
            attach(on[(size_t) i], state, "on" + String(i + 1));
            attach(solo[(size_t) i], state, "solo" + String(i + 1));
        }
        attach(amount, state, "amount");
    }

    void setSplits(Imager::Splits f) {
        for (size_t i = 0; i < f.size(); ++i) split[i].link->setValueAsCompleteGesture(f[i]);
    }

    void paint(Graphics& g) override {
        case_.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { render(i, s); });
        const auto paper = getPaper();
        const auto splits = getSplits();
        bool anySolo = false;
        for (auto& s : solo) anySolo |= s.value > 0.5f;
        for (int b = 0; b < Imager::numBands; ++b) {
            const auto area = getBand(b);
            const float w = width[(size_t) b].value;
            const bool isOn = on[(size_t) b].value > 0.5f, audible = ! anySolo || solo[(size_t) b].value > 0.5f;
            const auto tone = isOn ? capBlue.darker(0.25f) : Colour(0xff6b5a40);
            if (! audible) {
                g.setColour(Colour(0xff2a1c0c).withAlpha(0.45f));
                g.fillRect(area.withTop(paper.getY()).withBottom(paper.getBottom()));
            }
            const float zero = area.getCentreY(), set = yFor(w), actual = yFor(w * amount.value * 0.01f);
            g.setColour(tone.withAlpha(isOn ? 0.30f : 0.12f));
            g.fillRect(Rectangle<float>::leftTopRightBottom(area.getX(), jmin(zero, actual), area.getRight(), jmax(zero, actual)));
            const bool hot = hover == Target{Target::band, b};
            g.setColour(tone);
            g.fillRect(area.getX(), set - (hot ? 1.5f : 1.0f), area.getWidth(), hot ? 3.0f : 2.0f);
            g.setFont(font(17.0f, true));
            centredText(g, isOn ? signedText(w, 0) + " %" : String("OFF"), {area.getCentreX(), w >= 0 ? zero + 14 : zero - 14});
        }
        for (int i = 0; i < Imager::numSplits; ++i) {
            const float x = xFor(splits[(size_t) i]);
            const bool hot = hover == Target{Target::split, i};
            const float top = paper.getY(), length = paper.getHeight() - 23; // the figures stay readable
            g.setColour(Colours::black.withAlpha(0.22f));
            g.fillRect(x + 1.5f, top, 3.0f, length);
            g.setColour(hot ? Colour(0xffe0301a) : Colour(0xffb3200f));
            g.fillRect(x - 1.2f, top, 2.4f, length);
            const auto grip = Rectangle<float>(14, 22).withCentre({x, paper.getY() + 3});
            g.setGradientFill(ColourGradient::horizontal(Colour(0xff64696f), grip.getX(), Colour(0xff191b1e), grip.getRight()));
            g.fillRoundedRectangle(grip, 3.0f);
            g.setColour(hot ? lampYellow : ink);
            g.fillRect(Rectangle<float>(1.8f, 14).withCentre(grip.getCentre()));
            if (hot) {
                const auto flag = Rectangle<float>(66, 21).withCentre({jlimit(paper.getX() + 35, paper.getRight() - 35, x), paper.getBottom() - 13});
                g.setColour(Colour(0xffb3200f));
                g.fillRoundedRectangle(flag, 3.0f);
                g.setColour(Colours::white);
                g.setFont(font(15.0f, true));
                centredText(g, frequencyText(splits[(size_t) i]), flag.getCentre());
            }
        }
        for (int b = 0; b < Imager::numBands; ++b) {
            drawLitButton(g, getButton(b, false), "ON", 12.0f, on[(size_t) b].value > 0.5f, hover == Target{Target::power, b}, false);
            drawLitButton(g, getButton(b, true), "S", 12.0f, solo[(size_t) b].value > 0.5f, hover == Target{Target::solo, b}, false);
        }
    }

    void mouseMove(const MouseEvent& e) override { setHover(find(e.position)); }
    void mouseExit(const MouseEvent&) override { setHover({}); }

    void mouseDown(const MouseEvent& e) override {
        held = find(e.position);
        setHover(held);
        last = e.position;
        if (held.kind == Target::power) flip(on[(size_t) held.index]);
        if (held.kind == Target::solo) flip(solo[(size_t) held.index]);
        if (held.kind == Target::split) grabbed = xFor(getSplits()[(size_t) held.index]);
        if (held.kind == Target::band) grabbed = width[(size_t) held.index].value;
        if (auto* p = getHeld()) p->link->beginGesture();
    }

    void mouseDrag(const MouseEvent& e) override {
        auto* p = getHeld();
        if (p == nullptr) return;
        const auto moved = (e.position - last) * (e.mods.isShiftDown() ? 0.2f : 1.0f); // shift for fine moves
        last = e.position;
        if (held.kind == Target::split) {
            const auto f = getSplits();
            const auto i = (size_t) held.index;
            const float from = i > 0 ? f[i - 1] * Imager::splitRatio : Imager::lowestSplit;
            const float to = i + 1 < f.size() ? f[i + 1] / Imager::splitRatio : Imager::highestSplit;
            grabbed += moved.x;
            p->link->setValueAsPartOfGesture(jlimit(from, to, frequencyAt(grabbed)));
        } else {
            grabbed -= moved.y * 100.0f / reach;
            p->link->setValueAsPartOfGesture(jlimit(-100.0f, 100.0f, grabbed));
        }
    }

    void mouseUp(const MouseEvent& e) override {
        if (auto* p = getHeld()) p->link->endGesture();
        held = {};
        setHover(getLocalBounds().toFloat().contains(e.position) ? find(e.position) : Target{});
    }

    void mouseDoubleClick(const MouseEvent& e) override {
        const auto t = find(e.position);
        if (t.kind == Target::split) split[(size_t) t.index].reset();
        if (t.kind == Target::band) width[(size_t) t.index].reset();
    }

private:
    struct Target {
        enum Kind { none, split, band, power, solo } kind = none;
        int index = 0;
        bool operator==(const Target& o) const { return kind == o.kind && index == o.index; }
    };
    struct Param {
        float value = 0;
        RangedAudioParameter* param = nullptr;
        std::unique_ptr<ParameterAttachment> link;
        void reset() { link->setValueAsCompleteGesture(param->convertFrom0to1(param->getDefaultValue())); }
    };
    static constexpr float lowest = 20.0f, highest = 20000.0f, reach = 38.0f; // reach: from 0 to 100 %, in panel units
    std::array<Param, Imager::numSplits> split;
    std::array<Param, Imager::numBands> width, on, solo;
    Param amount;
    Target hover, held;
    Point<float> last;
    float grabbed = 0; // where the drag has got to, before any limit or rounding
    Artwork case_;

    void attach(Param& p, APVTS& state, const String& id) {
        p.param = state.getParameter(id);
        p.link = std::make_unique<ParameterAttachment>(*p.param, [this, &p](float v) { p.value = v; repaint(); });
        p.link->sendInitialUpdate();
    }
    static void flip(Param& p) { p.link->setValueAsCompleteGesture(p.value > 0.5f ? 0.0f : 1.0f); }

    Param* getHeld() {
        if (held.kind == Target::split) return &split[(size_t) held.index];
        if (held.kind == Target::band) return &width[(size_t) held.index];
        return nullptr;
    }

    Rectangle<float> getPaper() const { return getLocalBounds().toFloat().reduced(14.0f).withTrimmedBottom(28.0f); }
    float xFor(float f) const { return getPaper().getX() + getPaper().getWidth() * std::log(f / lowest) / std::log(highest / lowest); }
    float frequencyAt(float x) const { return lowest * std::pow(highest / lowest, (x - getPaper().getX()) / getPaper().getWidth()); }
    float yFor(float percent) const { return getBand(0).getCentreY() - reach * percent / 100.0f; }
    Imager::Splits getSplits() const { return Imager::ordered({split[0].value, split[1].value, split[2].value}); }

    Rectangle<float> getBand(int b) const {
        const auto paper = getPaper();
        const auto f = getSplits();
        const float left = b > 0 ? xFor(f[(size_t) b - 1]) : paper.getX();
        const float right = b < Imager::numSplits ? xFor(f[(size_t) b]) : paper.getRight();
        return {left, paper.getY() + 14, right - left, paper.getHeight() - 42};
    }
    Rectangle<float> getButton(int b, bool isSolo) const {
        const float x = getBand(b).getCentreX(), y = getPaper().getBottom() + 19;
        return Rectangle<float>(26, 20).withCentre({x + (isSolo ? 14.5f : -14.5f), y});
    }

    Target find(Point<float> p) const {
        const auto f = getSplits();
        for (int b = 0; b < Imager::numBands; ++b) {
            if (getButton(b, false).expanded(1).contains(p)) return {Target::power, b};
            if (getButton(b, true).expanded(1).contains(p)) return {Target::solo, b};
        }
        if (! getPaper().expanded(0, 10).contains(p)) return {};
        for (int i = 0; i < Imager::numSplits; ++i)
            if (std::abs(p.x - xFor(f[(size_t) i])) < 8) return {Target::split, i};
        for (int b = 0; b < Imager::numBands; ++b)
            if (getBand(b).contains(p.withY(getBand(b).getCentreY()))) return {Target::band, b};
        return {};
    }

    void setHover(Target t) {
        setMouseCursor(t.kind == Target::split ? MouseCursor::LeftRightResizeCursor : t.kind == Target::band ? MouseCursor::UpDownResizeCursor
                       : t.kind == Target::none ? MouseCursor::NormalCursor : MouseCursor::PointingHandCursor);
        if (t == hover) return;
        hover = t;
        repaint();
    }

    static String frequencyText(float f) { return f < 1000 ? String(roundToInt(f)) + " Hz" : String(f / 1000, f < 10000 ? 2 : 1) + " kHz"; }

    void render(Image& img, float s) const {
        const auto paper = getPaper();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        drawPaperCase(g, getLocalBounds().toFloat(), paper);
        const Colour black(0xff221a10);
        const float base = paper.getBottom() - 24;
        g.setColour(black);
        g.fillRect(paper.getX(), base, paper.getWidth(), 1.3f);
        for (int decade : {10, 100, 1000, 10000})
            for (int k = 1; k < 10; ++k) {
                const float f = (float) (decade * k);
                if (f <= lowest || f >= highest) continue;
                const bool major = k == 1 || k == 2 || k == 5;
                g.setColour(black.withAlpha(major ? 0.9f : 0.6f));
                g.fillRect(xFor(f) - 0.6f, base - (major ? 9.0f : 5.0f), major ? 1.6f : 1.0f, major ? 9.0f : 5.0f);
                if (! major) continue;
                g.setFont(font(15.0f, true));
                centredText(g, f < 1000 ? String((int) f) : String((int) f / 1000) + "k", {xFor(f), base + 12});
            }
        // zero: the width the recording already has
        g.setColour(black.withAlpha(0.5f));
        for (float x = paper.getX() + 3; x < paper.getRight() - 4; x += 8) g.fillRect(x, yFor(0) - 0.5f, 4.0f, 1.0f);
    }
};
}
