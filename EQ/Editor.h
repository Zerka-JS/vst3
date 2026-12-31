#pragma once
#include "../Common/Hardware.h"
#include "LevelMeter.h"

// Front panel of Reka EQ.
namespace ui {
class VuMeter : public NeedleMeter {
public:
    explicit VuMeter(LevelMeter& m) : NeedleMeter({196.0f, 0.76f, 46.0f, {200, 62}}), meter(m) {}

private:
    static constexpr float fullScale = 1.4125f; // +3 VU
    LevelMeter& meter;
    uint32 lastBlock = 0;
    int idleTicks = 0, peakTicks = 0;

    static float deflectionFor(float vu) { return std::pow(10.0f, vu / 20.0f) / fullScale; }

    bool advance() override {
        const auto block = meter.blocks.load();
        idleTicks = block == lastBlock ? idleTicks + 1 : 0; // the host may stop calling us: let the needle fall
        lastBlock = block;
        const float target = idleTicks > 12 ? 0.0f : jmin(1.05f, meter.getVu() / fullScale);
        const float next = shown + (target - shown) * (idleTicks > 12 ? 0.12f : 0.45f);
        const bool wasLit = peakTicks > 0;
        if (meter.peak.exchange(0.0f) >= 0.891f) peakTicks = 60; // -1 dBFS, held for a second
        else if (peakTicks > 0) --peakTicks;
        if (std::abs(next - shown) <= 0.0002f && wasLit == (peakTicks > 0)) return false;
        shown = next;
        return true;
    }

    void printScale(Graphics& g) const override {
        const auto face = getFace();
        const auto pivot = getPivot();
        const float r = shape.arcRadius;
        drawArc(g, r, deflectionFor(-20), deflectionFor(0), 1.4f, black);
        drawArc(g, r + 2.6f, deflectionFor(0), deflectionFor(3), 6.5f, red);
        for (int vu : {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3})
            drawMark(g, deflectionFor((float) vu), String(std::abs(vu)), vu > 0 ? red : black);
        for (int i = 0; i <= 20; ++i) { // lower scale: per cent of 0 VU, evenly spaced
            const float a = angleFor((float) i / 20.0f / fullScale);
            g.setColour(black.withAlpha(0.8f));
            g.drawLine({pivot.getPointOnCircumference(r - (i % 4 == 0 ? 8.0f : 5.0f), a), pivot.getPointOnCircumference(r - 1, a)}, 0.9f);
        }
        g.setColour(black);
        g.setFont(font(34.0f, true, 0.02f));
        centredText(g, "VU", {face.getCentreX(), face.getY() + 101});
        g.setFont(font(20.0f, true));
        const float minus = angleFor(0.0f) - 0.02f, plus = angleFor(1.0f) + 0.05f;
        centredText(g, CharPointer_UTF8("\xe2\x88\x92"), pivot.getPointOnCircumference(r + 5, minus));
        g.setColour(red);
        centredText(g, "+", pivot.getPointOnCircumference(r + 5, plus));
        g.setColour(black);
        g.setFont(font(13.0f, true, 0.06f));
        centredText(g, "PEAK", {face.getRight() - 32, face.getBottom() - 15});
    }

    void drawLamps(Graphics& g) const override {
        const auto face = getFace();
        const Point<float> c(face.getRight() - 32, face.getBottom() - 34);
        const auto lamp = Rectangle<float>(12, 12).withCentre(c);
        const bool lit = peakTicks > 0;
        if (lit) {
            g.setGradientFill({Colour(0xb0ff3018), c, Colour(0x00ff3018), c.translated(22, 0), true});
            g.fillEllipse(lamp.expanded(16));
        }
        g.setColour(Colour(0xff2a1c10));
        g.fillEllipse(lamp.expanded(1.8f));
        g.setGradientFill({lit ? Colour(0xffffb09a) : Colour(0xff8c2a1c), c.translated(-1.5f, -2.0f), lit ? Colour(0xffff2a12) : Colour(0xff3f0d08), c.translated(5, 5), true});
        g.fillEllipse(lamp);
    }
};

class Panel : public Component {
public:
    static constexpr int panelW = 720, panelH = 480;

    Panel(APVTS& state, LevelMeter& meter) : vu(meter) {
        for (auto* k : {&gain, &high, &mid, &low}) {
            k->setDoubleClickReturnValue(true, 0.0);
            addAndMakeVisible(k);
        }
        for (auto* c : {&gainText, &highText, &midText, &lowText}) addAndMakeVisible(c);
        for (auto* b : {&pad, &hpf}) addAndMakeVisible(b);
        addAndMakeVisible(vu);

        place(gain, gainText, gainAt, 100);
        place(high, highText, highAt, 72);
        place(mid, midText, midAt, 72);
        place(low, lowText, lowAt, 72);
        vu.setBounds(300, 32, 372, 194);
        const int m = LampButton::margin;
        pad.setBounds(Rectangle<int>(82, 46).withCentre({103, 390}).expanded(m));
        hpf.setBounds(Rectangle<int>(82, 46).withCentre({201, 390}).expanded(m));

        gainLink = std::make_unique<APVTS::SliderAttachment>(state, "gain", gain);
        highLink = std::make_unique<APVTS::SliderAttachment>(state, "high", high);
        midLink = std::make_unique<APVTS::SliderAttachment>(state, "mid", mid);
        lowLink = std::make_unique<APVTS::SliderAttachment>(state, "low", low);
        padLink = std::make_unique<APVTS::ButtonAttachment>(state, "pad", pad);
        hpfLink = std::make_unique<APVTS::ButtonAttachment>(state, "hpf", hpf);
        setSize(panelW, panelH);
    }

    void paint(Graphics& g) override {
        metal.draw(g, panelW, panelH, [this](Image& i, float s) { render(i, s); });
    }

private:
    const Point<int> gainAt{152, 188}, highAt{350, 322}, midAt{486, 322}, lowAt{622, 322};
    Artwork metal;
    VuMeter vu;
    Knob gain{"Gain", 62, capIvory, false}, high{"High", 36, capBlue, true}, mid{"Mid", 36, capBlue, true}, low{"Low", 36, capBlue, true};
    Caption gainText{gain, "GAIN", decibelText, "dB"}, highText{high, "HIGH", decibelText, "8 kHz"}, midText{mid, "MID", decibelText, "1 kHz"}, lowText{low, "LOW", decibelText, "100 Hz"};
    LampButton pad{"PAD"}, hpf{"80 Hz"};
    std::unique_ptr<APVTS::SliderAttachment> gainLink, highLink, midLink, lowLink;
    std::unique_ptr<APVTS::ButtonAttachment> padLink, hpfLink;

    static void place(Knob& k, Caption& c, Point<int> at, int captionOffset) {
        k.setCentrePosition(at);
        c.setBounds(Rectangle<int>(110, 44).withCentre({at.x, at.y + captionOffset + 10}));
    }

    void render(Image& img, float s) const {
        renderEnamel(img, s, panelW, panelH);
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        drawEngravedLine(g, 269.5f, 40, 400, true);
        drawScrews(g, panelW, panelH);
        drawBipolarScale(g, gainAt, 71, 24, 6, 2, 15);
        for (auto at : {highAt, midAt, lowAt}) drawBipolarScale(g, at, 43, 15, 5, 1, 13);
        drawBrand(g, "EQ", {154, 47});
        g.setFont(font(14.0f, false, 0.05f));
        centredText(g, CharPointer_UTF8("\xe2\x88\x92" "20 dB"), {103, 427});
        centredText(g, "LOW CUT", {201, 427});
    }
};
}
