#pragma once
#include "../Common/Modern.h"
#include "../Common/Spectrum.h"
#include "Imager.h"

namespace ui {
// The frequency bar: everything that is written on it and every gesture. The liquid itself is drawn
// by Surface. Drag a round handle to move a split, pull a band apart or together to set its width.
// A double-click resets.
class Bar : public Component {
public:
    static constexpr float above = 32, below = 46, side = 24; // room around the basin
    std::function<void()> onChange;                            // a value or the selection
    std::function<void(const String&)> onTell;                 // what just happened, in words

    explicit Bar(APVTS& state) {
        for (size_t i = 0; i < split.size(); ++i) attach(split[i], state, "split" + String(i + 1));
        for (size_t i = 0; i < width.size(); ++i) {
            attach(width[i], state, "width" + String(i + 1));
            attach(on[i], state, "on" + String(i + 1));
            attach(solo[i], state, "solo" + String(i + 1));
        }
    }

    int getSelected() const { return selected; }
    bool isSolo() const { return solo[(size_t) selected].value > 0.5f; }
    bool isIgnored() const { return on[(size_t) selected].value < 0.5f; }
    void toggleSolo() { flip(solo[(size_t) selected]); }
    void toggleIgnored() { flip(on[(size_t) selected]); describe(); }
    void setSplits(Imager::Splits f) {
        for (size_t i = 0; i < f.size(); ++i) split[i].link->setValueAsCompleteGesture(f[i]);
    }

    void describe() const {
        const auto f = getSplits();
        const auto b = (size_t) selected;
        const float w = width[b].value;
        const String range = b == 0 ? utf8("jusqu’à ") + withUnit(f[0]) : b == 3 ? utf8("à partir de ") + withUnit(f[2])
                                    : "de " + withUnit(f[b - 1]) + utf8(" à ") + withUnit(f[b]);
        tell(getName(selected) + ", " + range + " : " + utf8(isIgnored() ? "son d’origine" : w <= -99.5f ? "tout au centre" : w < -0.5f ? "plus serré"
                                                              : w > 0.5f ? "plus large" : "largeur d’origine") + ".");
    }

    void paint(Graphics& g) override {
        const auto basin = getBasin();
        const auto f = getSplits();
        g.setFont(sans(13));
        g.setColour(Colour(0xffc9d0d6));
        for (int mark : {50, 100, 200, 500, 1000, 2000, 5000, 10000}) {
            bool hidden = false;
            for (float s : f) hidden |= std::abs(xFor(s) - xFor((float) mark)) < 22;
            if (! hidden) centred(g, mark < 1000 ? String(mark) : String(mark / 1000) + "k", xFor((float) mark), basin.getBottom() - 13);
        }
        for (int b = 0; b < Imager::numBands; ++b) {
            const float from = b > 0 ? xFor(f[(size_t) b - 1]) : basin.getX(), to = b < Imager::numSplits ? xFor(f[(size_t) b]) : basin.getRight();
            const float x = (from + to) * 0.5f, room = to - from;
            if (room < 50) continue;
            g.setColour(b == selected ? Colours::white : dim);
            g.setFont(sans(18));
            centred(g, on[(size_t) b].value < 0.5f ? utf8("Ignoré") : withSign(width[(size_t) b].value) + (room < 74 ? "" : " %"), x, basin.getBottom() + 15);
            g.setFont(sans(14));
            if (room >= 62) centred(g, solo[(size_t) b].value > 0.5f ? String("Solo") : getName(b), x, basin.getBottom() + 34);
        }
        g.setColour(Colours::white);
        g.setFont(sans(14));
        for (float s : f) {
            const float x = xFor(s);
            g.fillRect(x - 1, basin.getY(), 2.0f, basin.getHeight());
            g.fillEllipse(Rectangle<float>(16, 16).withCentre({x, basin.getY()}));
            centred(g, shortText(s), x, basin.getY() - 21);
        }
    }

    void mouseMove(const MouseEvent& e) override {
        setMouseCursor(findSplit(e.position) >= 0 ? MouseCursor::LeftRightResizeCursor
                       : getBasin().contains(e.position) ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
    }

    void mouseDown(const MouseEvent& e) override {
        held = nullptr;
        heldSplit = findSplit(e.position);
        last = e.position;
        if (heldSplit >= 0) {
            held = &split[(size_t) heldSplit];
            grabbed = xFor(getSplits()[(size_t) heldSplit]);
        } else {
            const auto basin = getBasin();
            if (! basin.withTrimmedBottom(-below).contains(e.position)) return;
            const float f = frequencyAt(e.position.x);
            selected = 0;
            for (float s : getSplits()) selected += f >= s ? 1 : 0;
            changed();
            describe();
            held = &width[(size_t) selected];
            grabbed = held->value;
            outward = e.position.y > basin.getCentreY() ? 1.0f : -1.0f; // the lower edge opens downwards
        }
        held->link->beginGesture();
    }

    void mouseDrag(const MouseEvent& e) override {
        if (held == nullptr) return;
        const auto moved = (e.position - last) * (e.mods.isShiftDown() ? 0.2f : 1.0f); // shift for fine moves
        last = e.position;
        if (heldSplit >= 0) {
            const auto f = getSplits();
            const auto i = (size_t) heldSplit;
            const float from = i > 0 ? f[i - 1] * Imager::splitRatio : Imager::lowestSplit;
            const float to = i + 1 < f.size() ? f[i + 1] / Imager::splitRatio : Imager::highestSplit;
            grabbed += moved.x;
            held->link->setValueAsPartOfGesture(jlimit(from, to, frequencyAt(grabbed)));
            tell(getName(heldSplit) + utf8(" jusqu’à ") + withUnit(held->value) + ", puis " + getName(heldSplit + 1).toLowerCase() + ".");
        } else if (std::abs(moved.y) > 0) {
            if (isIgnored()) flip(on[(size_t) selected]); // setting a width is asking for it
            grabbed = jlimit(-100.0f, 100.0f, grabbed + moved.y * outward * 400.0f / getBasin().getHeight());
            held->link->setValueAsPartOfGesture(std::abs(grabbed) < 4 ? 0.0f : grabbed); // zero holds a little
            describe();
        }
    }

    void mouseUp(const MouseEvent&) override {
        if (held != nullptr) held->link->endGesture();
        held = nullptr;
    }

    void mouseDoubleClick(const MouseEvent& e) override {
        const int i = findSplit(e.position);
        if (i >= 0) split[(size_t) i].reset();
        else if (getBasin().withTrimmedBottom(-below).contains(e.position)) width[(size_t) selected].reset();
    }

private:
    struct Param {
        float value = 0;
        RangedAudioParameter* param = nullptr;
        std::unique_ptr<ParameterAttachment> link;
        void reset() { link->setValueAsCompleteGesture(param->convertFrom0to1(param->getDefaultValue())); }
    };
    std::array<Param, Imager::numSplits> split;
    std::array<Param, Imager::numBands> width, on, solo;
    int selected = 2, heldSplit = -1;
    Param* held = nullptr;
    Point<float> last;
    float grabbed = 0, outward = 1; // grabbed: where the drag has got to, before any limit or rounding

    void attach(Param& p, APVTS& state, const String& id) {
        p.param = state.getParameter(id);
        p.link = std::make_unique<ParameterAttachment>(*p.param, [this, &p](float v) { p.value = v; changed(); });
        p.link->sendInitialUpdate();
    }
    static void flip(Param& p) { p.link->setValueAsCompleteGesture(p.value > 0.5f ? 0.0f : 1.0f); }
    void changed() { repaint(); if (onChange) onChange(); }
    void tell(const String& s) const { if (onTell) onTell(s); }

    static String getName(int band) { return utf8(std::array<const char*, Imager::numBands>{"Basses", "Corps", "Présence", "Aigus"}[(size_t) band]); }
    static String withSign(float v) {
        const int n = roundToInt(v);
        return (n > 0 ? String("+") : n < 0 ? utf8("−") : String()) + String(std::abs(n));
    }
    static String shortText(float f) {
        if (f < 1000) return String(roundToInt(f));
        const int tenths = roundToInt(f / 100);
        return String(tenths / 10) + (tenths % 10 ? "," + String(tenths % 10) : String()) + " k";
    }
    static String withUnit(float f) { return shortText(f) + (f < 1000 ? " Hz" : "Hz"); }
    static void centred(Graphics& g, const String& s, float x, float y) {
        g.drawText(s, Rectangle<float>(160, 24).withCentre({x, y}), Justification::centred, false);
    }

    Rectangle<float> getBasin() const { return getLocalBounds().toFloat().reduced(side, 0).withTrimmedTop(above).withTrimmedBottom(below); }
    float xFor(float f) const { return getBasin().getX() + getBasin().getWidth() * Spectrum::position(f); }
    float frequencyAt(float x) const { return Spectrum::frequency((x - getBasin().getX()) / getBasin().getWidth()); }
    Imager::Splits getSplits() const { return Imager::ordered({split[0].value, split[1].value, split[2].value}); }

    int findSplit(Point<float> p) const {
        const auto basin = getBasin();
        if (p.y > basin.getBottom()) return -1;
        const auto f = getSplits();
        float nearest = p.y < basin.getY() + 9 ? 24.0f : 8.0f; // the handle is easier to hit than the line
        int found = -1;
        for (int i = 0; i < Imager::numSplits; ++i)
            if (const float d = std::abs(p.x - xFor(f[(size_t) i])); d < nearest) { nearest = d; found = i; }
        return found;
    }
};
}
