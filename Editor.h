#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>
#include "LevelMeter.h"

// Hardware-style front panel. Everything is laid out in a fixed 720 x 480 space and scaled as a
// whole, so the coordinates below never depend on the window size.
namespace ui {
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

constexpr int panelW = 720, panelH = 480;
constexpr float knobStart = MathConstants<float>::pi * 1.25f, knobEnd = MathConstants<float>::pi * 2.75f;
const Point<float> light{-0.34f, -0.94f}; // every material is lit from the same place, up and slightly left

const Colour ink{0xfff1f0e8}, paintTop{0xff536370}, paintBottom{0xff3a4751};
const Colour capBlue{0xff2e52d1}, capIvory{0xffe6e1d2}, lampYellow{0xfff7d51d};

inline Font font(float height, bool bold = false, float tracking = 0.0f) {
    static const auto medium = Typeface::createSystemTypefaceFor(BinaryData::BarlowSemiCondensedMedium_ttf, BinaryData::BarlowSemiCondensedMedium_ttfSize);
    static const auto semi = Typeface::createSystemTypefaceFor(BinaryData::BarlowSemiCondensedSemiBold_ttf, BinaryData::BarlowSemiCondensedSemiBold_ttfSize);
    Font f(FontOptions(bold ? semi : medium).withHeight(height));
    f.setExtraKerningFactor(tracking);
    return f;
}

inline void centredText(Graphics& g, const String& s, Point<float> c) {
    g.drawText(s, Rectangle<float>(160, 40).withCentre(c), Justification::centred, false);
}

inline float smooth(float from, float to, float x) {
    x = jlimit(0.0f, 1.0f, (x - from) / (to - from));
    return x * x * (3 - 2 * x);
}

inline float hash(int x, int y) {
    auto h = (uint32) x * 374761393u + (uint32) y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

inline float noise(float x, float y) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = (int) fx, iy = (int) fy;
    const float u = smooth(0, 1, x - fx), v = smooth(0, 1, y - fy);
    const float a = hash(ix, iy), b = hash(ix + 1, iy), c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

// An accumulating pixel, for the materials that are computed rather than drawn.
struct Pixel {
    float r = 0, g = 0, b = 0, a = 0; // premultiplied
    void over(Colour c, float shade, float alpha) {
        alpha = jlimit(0.0f, 1.0f, alpha);
        auto mix = [&](float& dst, float src) { dst = jlimit(0.0f, 1.0f, src * shade) * alpha + dst * (1 - alpha); };
        mix(r, c.getFloatRed()); mix(g, c.getFloatGreen()); mix(b, c.getFloatBlue());
        a = alpha + a * (1 - alpha);
    }
    PixelARGB get() const {
        auto q = [](float v) { return (uint8) roundToInt(v * 255.0f); };
        return {q(a), q(r), q(g), q(b)};
    }
};

// Static artwork, rendered once at the resolution of the screen and again only when that changes.
class Artwork {
public:
    template <typename Render>
    void draw(Graphics& g, int w, int h, Render&& render) {
        const float s = jmax(0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (image.isNull() || ! approximatelyEqual(s, scale)) {
            scale = s;
            Image fresh(Image::ARGB, roundToInt(std::ceil((float) w * s)), roundToInt(std::ceil((float) h * s)), true, SoftwareImageType());
            render(fresh, s);
            image = NativeImageType().convert(fresh);
        }
        g.setOpacity(1.0f); // images are otherwise drawn with the alpha of the last colour
        g.drawImageTransformed(image, AffineTransform::scale(1.0f / scale));
    }

    // Calls shade(x, y) for the centre of every pixel, in panel units.
    template <typename Shade>
    static void perPixel(Image& img, float s, Shade&& shade) {
        Image::BitmapData data(img, Image::BitmapData::writeOnly);
        for (int y = 0; y < data.height; ++y)
            for (int x = 0; x < data.width; ++x)
                reinterpret_cast<PixelARGB*>(data.getPixelPointer(x, y))->set(shade(((float) x + 0.5f) / s, ((float) y + 0.5f) / s).get());
    }

private:
    Image image;
    float scale = 0;
};

//==============================================================================
class Knob : public Slider {
public:
    Knob(const String& id, float radiusToUse, Colour capColour, bool metalCap)
        : Slider(RotaryHorizontalVerticalDrag, NoTextBox), radius(radiusToUse), cap(capColour), metal(metalCap) {
        setName(id);
        setRotaryParameters(knobStart, knobEnd, true);
        setSize(roundToInt(radius * 2.9f), roundToInt(radius * 2.9f));
    }

    std::function<void()> onReadoutChange;
    void valueChanged() override { readoutChanged(); }
    void startedDragging() override { readoutChanged(); }
    void stoppedDragging() override { readoutChanged(); }
    void mouseEnter(const MouseEvent& e) override { Slider::mouseEnter(e); readoutChanged(); }
    void mouseExit(const MouseEvent& e) override { Slider::mouseExit(e); readoutChanged(); }

    bool hitTest(int x, int y) override {
        return getLocalBounds().toFloat().getCentre().getDistanceFrom({(float) x, (float) y}) < radius * 1.15f;
    }

    void paint(Graphics& g) override {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float angle = knobStart + (knobEnd - knobStart) * (float) valueToProportionOfLength(getValue());
        base.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderSkirt(i, s, c); });
        drawGrip(g, c, angle);
        top.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderCap(i, s, c); });
        drawPointer(g, c, angle);
    }

private:
    static constexpr int flutes = 28;
    static constexpr float gripR = 0.80f, capR = 0.61f;
    const float radius;
    const Colour cap;
    const bool metal;
    Artwork base, top;

    void readoutChanged() { if (onReadoutChange) onReadoutChange(); }

    void renderSkirt(Image& img, float s, Point<float> c) const {
        Artwork::perPixel(img, s, [&](float x, float y) {
            Pixel p;
            const Point<float> d(x - c.x, y - c.y);
            const float r = d.getDistanceFromOrigin();
            const float cast = Point<float>(d.x - radius * 0.07f, d.y - radius * 0.2f).getDistanceFromOrigin();
            p.over(Colours::black, 1, 0.62f * (1 - smooth(radius * 0.72f, radius * 1.2f, cast)));
            p.over(Colours::black, 1, 0.55f * (1 - smooth(radius, radius + 3.5f, r)));
            const float lit = r > 0 ? (d / r).getDotProduct(light) : 0.0f;
            const float bevel = smooth(radius - 3.0f, radius - 1.2f, r);
            const float occluded = smooth(radius * gripR, radius * (gripR + 0.1f), r);
            const float shade = (0.55f + 0.45f * occluded) * (1.0f + 0.25f * -d.y / radius) + bevel * (0.35f + 1.9f * lit);
            p.over(Colour(0xff24272b), shade, (radius - r) * s + 0.5f);
            return p;
        });
    }

    void drawGrip(Graphics& g, Point<float> c, float angle) const {
        Path outline;
        const int steps = flutes * 8;
        for (int i = 0; i < steps; ++i) {
            const float a = MathConstants<float>::twoPi * (float) i / (float) steps;
            const auto pt = c.getPointOnCircumference(radius * (gripR + 0.018f * std::cos(a * (float) flutes)), a + angle);
            if (i == 0) outline.startNewSubPath(pt); else outline.lineTo(pt);
        }
        outline.closeSubPath();
        g.setGradientFill({Colour(0xff4b4f55), c.translated(light.x * radius, light.y * radius),
                           Colour(0xff0b0c0e), c.translated(-light.x * radius, -light.y * radius), false});
        g.fillPath(outline);
        for (int i = 0; i < flutes; ++i) {
            const float a = angle + MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) flutes;
            const Line<float> groove(c.getPointOnCircumference(radius * capR, a), c.getPointOnCircumference(radius * (gripR - 0.012f), a));
            g.setColour(Colours::black.withAlpha(0.6f));
            g.drawLine(groove, radius * 0.055f);
            // the wall of the groove that faces the light catches it
            const float facing = Point<float>(std::cos(a), std::sin(a)).getDotProduct(light);
            const auto side = Point<float>(std::cos(a), std::sin(a)) * (radius * 0.036f * (facing > 0 ? -1.0f : 1.0f));
            g.setColour(Colours::white.withAlpha(0.05f + 0.22f * std::abs(facing)));
            g.drawLine({groove.getStart() + side, groove.getEnd() + side}, radius * 0.018f);
        }
    }

    void renderCap(Image& img, float s, Point<float> c) const {
        const float rc = radius * capR;
        Artwork::perPixel(img, s, [&](float x, float y) {
            Pixel p;
            const Point<float> d(x - c.x, y - c.y);
            const float r = d.getDistanceFromOrigin();
            p.over(Colours::black, 1, 0.7f * (1 - smooth(rc, rc + radius * 0.07f, r)));
            const float lit = r > 0 ? (d / r).getDotProduct(light) : 0.0f;
            const float edge = smooth(rc - radius * 0.06f, rc - radius * 0.025f, r);
            float shade, gloss;
            if (metal) { // turned aluminium: highlights fan out from the centre
                const float fan = std::pow(std::abs(lit), 7.0f) * smooth(0, rc * 0.25f, r);
                const float turning = noise(r * 2.6f, 3.0f) - 0.5f;
                shade = 0.80f + 0.42f * fan + 0.10f * turning;
                gloss = 0.26f * fan + 0.02f;
            } else {     // moulded plastic: a shallow dish, brighter on the far side
                shade = 0.93f - 0.11f * lit * r / rc;
                gloss = 0;
            }
            shade += edge * (metal ? 0.65f : 0.22f) * lit;
            const float alpha = (rc - r) * s + 0.5f;
            p.over(cap, shade, alpha);
            p.over(Colours::white, 1, gloss * jlimit(0.0f, 1.0f, alpha));
            return p;
        });
    }

    void drawPointer(Graphics& g, Point<float> c, float angle) const {
        const float w = jmax(2.2f, radius * 0.06f);
        auto bar = [&](float from, float to, Colour colour, Point<float> offset) {
            Path p;
            p.addRoundedRectangle(-w / 2, -radius * to, w, radius * (to - from), w * 0.3f);
            g.setColour(colour);
            g.fillPath(p, AffineTransform::rotation(angle).translated(c + offset));
        };
        const bool darkLine = cap.getPerceivedBrightness() > 0.6f;
        bar(0.14f, capR - 0.05f, darkLine ? Colours::white.withAlpha(0.7f) : Colours::black.withAlpha(0.45f), {0.5f, 0.8f});
        bar(0.14f, capR - 0.05f, darkLine ? Colour(0xff1c1d20) : ink, {});
        bar(gripR + 0.045f, 0.95f, ink, {});
    }
};

//==============================================================================
// Engraved name under a knob. The second line gives way to the setting while the knob is in use.
class Caption : public Component {
public:
    Caption(Knob& k, String titleText, String detailText) : knob(k), title(titleText), detail(detailText) {
        setInterceptsMouseClicks(false, false);
        knob.onReadoutChange = [this] { repaint(); };
    }
    void paint(Graphics& g) override {
        const float x = (float) getWidth() * 0.5f;
        g.setColour(ink);
        g.setFont(font(21.0f, true, 0.08f));
        centredText(g, title, {x, 12.0f});
        const bool live = knob.isMouseOverOrDragging();
        const double v = knob.getValue();
        const auto value = (v > 0.049 ? "+" : v < -0.049 ? String(CharPointer_UTF8("\xe2\x88\x92")) : String()) + String(std::abs(v), 1) + " dB";
        g.setColour(live ? lampYellow : ink.withAlpha(0.85f));
        g.setFont(font(16.0f, live, 0.03f));
        centredText(g, live ? value : detail, {x, 32.0f});
    }
private:
    Knob& knob;
    const String title, detail;
};

//==============================================================================
// Latching push button with a lamp behind a yellow lens.
class LampButton : public ToggleButton {
public:
    explicit LampButton(const String& label) : ToggleButton(label) {}
    static constexpr int margin = 14; // room for the halo

    void paintButton(Graphics& g, bool over, bool down) override {
        const auto housing = getLocalBounds().toFloat().reduced((float) margin);
        const bool on = getToggleState();
        if (on)
            for (int i = 0; i < margin; ++i) {
                g.setColour(lampYellow.withAlpha(0.018f));
                g.fillRoundedRectangle(housing.expanded((float) i), 5.0f + (float) i);
            }
        g.setGradientFill(ColourGradient::vertical(Colour(0xff050607), housing.getY(), Colour(0xff2b2f33), housing.getBottom()));
        g.fillRoundedRectangle(housing, 5.0f);
        g.setColour(Colours::white.withAlpha(0.22f));
        g.drawLine(housing.getX() + 5, housing.getBottom() + 0.4f, housing.getRight() - 5, housing.getBottom() + 0.4f, 0.8f);

        // a latched button sits lower in its housing
        const float travel = down ? 1.6f : on ? 0.9f : 0.0f;
        const auto lens = housing.reduced(4.0f).translated(0, travel).withTrimmedBottom(on || down ? 0.0f : 1.5f);
        if (on) {
            ColourGradient glow(Colour(0xfffff3a0), lens.getCentre(), Colour(0xffeeb40f), lens.getTopLeft(), true);
            glow.addColour(0.45, lampYellow);
            g.setGradientFill(glow);
        } else {
            g.setGradientFill(ColourGradient::vertical(Colour(over ? 0xff9a7a22 : 0xff86691b), lens.getY(), Colour(0xff4f3c0d), lens.getBottom()));
        }
        g.fillRoundedRectangle(lens, 3.0f);
        g.setGradientFill(ColourGradient::vertical(Colours::white.withAlpha(on ? 0.5f : 0.3f), lens.getY(), Colours::transparentWhite, lens.getCentreY()));
        g.drawRoundedRectangle(lens.reduced(0.6f), 2.6f, 1.0f);

        g.setColour(on ? Colour(0xff241c02) : Colour(0xfff3ecc9));
        g.setFont(font(20.0f, true, 0.05f));
        centredText(g, getButtonText(), lens.getCentre());
    }
};

//==============================================================================
class VuMeter : public Component, private Timer {
public:
    explicit VuMeter(LevelMeter& m) : meter(m) {
        setInterceptsMouseClicks(false, false);
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        const auto face = getFace();
        const auto pivot = getPivot();
        back.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderFace(i, s); });
        drawPeakLamp(g);
        {
            Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(face.getSmallestIntegerContainer());
            auto needle = [&](Point<float> offset, float width, Colour colour) {
                const auto root = pivot + offset, tip = root.getPointOnCircumference(arcR + 9, angleFor(shown));
                Path p;
                p.addLineSegment({root, tip}, width);
                g.setColour(colour);
                g.fillPath(p);
            };
            needle({5.0f, 4.0f}, 2.6f, Colours::black.withAlpha(0.13f));
            needle({4.0f, 3.2f}, 1.4f, Colours::black.withAlpha(0.18f));
            needle({}, 1.7f, Colour(0xff17120c));
        }
        front.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderFront(i, s); });
    }

private:
    static constexpr float arcR = 196.0f, sweep = 0.76f, fullScale = 1.4125f; // +3 VU
    LevelMeter& meter;
    Artwork back, front;
    float shown = 0;      // needle deflection, 0 at rest and 1 at +3 VU
    uint32 lastBlock = 0;
    int idleTicks = 0, peakTicks = 0;

    Rectangle<float> getFace() const { return getLocalBounds().toFloat().reduced(13.0f); }
    Point<float> getPivot() const { return {getFace().getCentreX(), getFace().getY() + 46.0f + arcR}; }
    static float angleFor(float deflection) { return sweep * (2.0f * deflection - 1.0f); }
    static float deflectionFor(float vu) { return std::pow(10.0f, vu / 20.0f) / fullScale; }

    void timerCallback() override {
        const auto block = meter.blocks.load();
        idleTicks = block == lastBlock ? idleTicks + 1 : 0; // the host may stop calling us: let the needle fall
        lastBlock = block;
        const float target = idleTicks > 12 ? 0.0f : jmin(1.05f, meter.getVu() / fullScale);
        const float next = shown + (target - shown) * (idleTicks > 12 ? 0.12f : 0.45f);
        const bool wasLit = peakTicks > 0;
        if (meter.peak.exchange(0.0f) >= 0.891f) peakTicks = 60; // -1 dBFS, held for a second
        else if (peakTicks > 0) --peakTicks;
        if (std::abs(next - shown) > 0.0002f || wasLit != (peakTicks > 0)) { shown = next; repaint(); }
    }

    void renderFace(Image& img, float s) const {
        const auto face = getFace();
        const auto pivot = getPivot();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        // bezel, let into the panel
        const auto bezel = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(Colours::white.withAlpha(0.25f));
        g.drawRoundedRectangle(bezel.translated(0, 0.8f), 9.0f, 1.0f);
        g.setGradientFill(ColourGradient::vertical(Colour(0xff2f3236), bezel.getY(), Colour(0xff0d0e10), bezel.getBottom()));
        g.fillRoundedRectangle(bezel, 9.0f);
        g.setGradientFill(ColourGradient::vertical(Colour(0xff6b7077), bezel.getY(), Colour(0xff1d1f22), bezel.getCentreY()));
        g.drawRoundedRectangle(bezel.reduced(0.8f), 8.4f, 1.2f);
        g.setGradientFill(ColourGradient::vertical(Colours::black, face.getY() - 4, Colour(0xff3c4045), face.getBottom() + 4));
        g.fillRoundedRectangle(face.expanded(3.0f), 5.0f);

        // paper, lit by two bulbs at the bottom
        g.setColour(Colour(0xffeed39a));
        g.fillRoundedRectangle(face, 3.0f);
        Path paper;
        paper.addRoundedRectangle(face, 3.0f);
        {
            Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(paper);
            for (float x : {0.24f, 0.76f}) {
                const Point<float> bulb(face.getX() + face.getWidth() * x, face.getBottom() - 6);
                g.setGradientFill({Colour(0xfffff6d8).withAlpha(0.75f), bulb, Colour(0x00fff6d8), bulb.translated(150, 0), true});
                g.fillRect(face);
            }
            ColourGradient dusk(Colours::transparentBlack, face.getCentreX(), face.getBottom(), Colour(0xff7a4a12).withAlpha(0.42f), face.getX() - 20, face.getY() - 20, true);
            dusk.addColour(0.55, Colours::transparentBlack);
            g.setGradientFill(dusk);
            g.fillRect(face);
        }

        const Colour black(0xff221a10), red(0xffb3200f);
        auto arc = [&](float r, float from, float to, float width, Colour colour) {
            Path p;
            p.addCentredArc(pivot.x, pivot.y, r, r, 0, angleFor(deflectionFor(from)), angleFor(deflectionFor(to)), true);
            g.setColour(colour);
            g.strokePath(p, PathStrokeType(width));
        };
        arc(arcR, -20, 0, 1.4f, black);
        arc(arcR + 2.6f, 0, 3, 6.5f, red);

        struct Mark { float vu; const char* text; };
        for (auto m : {Mark{-20, "20"}, {-10, "10"}, {-7, "7"}, {-5, "5"}, {-3, "3"}, {-2, "2"}, {-1, "1"}, {0, "0"}, {1, "1"}, {2, "2"}, {3, "3"}}) {
            const float a = angleFor(deflectionFor(m.vu));
            g.setColour(m.vu > 0 ? red : black);
            g.drawLine({pivot.getPointOnCircumference(arcR - 0.7f, a), pivot.getPointOnCircumference(arcR + 9.5f, a)}, 1.7f);
            g.setFont(font(17.0f, true));
            Graphics::ScopedSaveState state(g);
            const auto at = pivot.getPointOnCircumference(arcR + 19.0f, a);
            g.addTransform(AffineTransform::rotation(a, at.x, at.y));
            centredText(g, m.text, at);
        }
        for (int i = 0; i <= 20; ++i) { // lower scale: per cent of 0 VU, evenly spaced
            const float a = angleFor((float) i / 20.0f / fullScale);
            g.setColour(black.withAlpha(0.8f));
            g.drawLine({pivot.getPointOnCircumference(arcR - (i % 4 == 0 ? 8.0f : 5.0f), a), pivot.getPointOnCircumference(arcR - 1, a)}, 0.9f);
        }
        g.setColour(black);
        g.setFont(font(34.0f, true, 0.02f));
        centredText(g, "VU", {face.getCentreX(), face.getY() + 101});
        g.setFont(font(20.0f, true));
        const float minus = angleFor(0.0f) - 0.02f, plus = angleFor(1.0f) + 0.05f;
        centredText(g, CharPointer_UTF8("\xe2\x88\x92"), pivot.getPointOnCircumference(arcR + 5, minus));
        g.setColour(red);
        centredText(g, "+", pivot.getPointOnCircumference(arcR + 5, plus));
        g.setColour(black);
        g.setFont(font(13.0f, true, 0.06f));
        centredText(g, "PEAK", {face.getRight() - 32, face.getBottom() - 15});
    }

    void drawPeakLamp(Graphics& g) const {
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

    void renderFront(Image& img, float s) const {
        const auto face = getFace();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        g.reduceClipRegion(face.getSmallestIntegerContainer());
        // movement cover
        Path cover;
        cover.addEllipse(Rectangle<float>(200, 62).withCentre({face.getCentreX(), face.getBottom() + 16}));
        g.setColour(Colours::black.withAlpha(0.22f));
        g.fillPath(cover, AffineTransform::translation(0, -2.5f));
        g.setGradientFill(ColourGradient::vertical(Colour(0xff3d3a36), face.getBottom() - 15, Colour(0xff141312), face.getBottom()));
        g.fillPath(cover);
        // shadow of the bezel on the paper, then the window reflected in the glass
        g.setGradientFill(ColourGradient::vertical(Colours::black.withAlpha(0.42f), face.getY(), Colours::transparentBlack, face.getY() + 13));
        g.fillRect(face.withHeight(13));
        g.setGradientFill(ColourGradient::horizontal(Colours::black.withAlpha(0.25f), face.getX(), Colours::transparentBlack, face.getX() + 8));
        g.fillRect(face.withWidth(8));
        Path glare;
        glare.addQuadrilateral(face.getX() + 40, face.getY(), face.getX() + 150, face.getY(), face.getX() + 62, face.getBottom(), face.getX() - 48, face.getBottom());
        g.setGradientFill(ColourGradient::vertical(Colours::white.withAlpha(0.17f), face.getY(), Colours::white.withAlpha(0.02f), face.getBottom()));
        g.fillPath(glare);
    }
};

//==============================================================================
class Panel : public Component {
public:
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
    Caption gainText{gain, "GAIN", "dB"}, highText{high, "HIGH", "8 kHz"}, midText{mid, "MID", "1 kHz"}, lowText{low, "LOW", "100 Hz"};
    LampButton pad{"PAD"}, hpf{"80 Hz"};
    std::unique_ptr<APVTS::SliderAttachment> gainLink, highLink, midLink, lowLink;
    std::unique_ptr<APVTS::ButtonAttachment> padLink, hpfLink;

    static void place(Knob& k, Caption& c, Point<int> at, int captionOffset) {
        k.setCentrePosition(at);
        c.setBounds(Rectangle<int>(110, 44).withCentre({at.x, at.y + captionOffset + 10}));
    }

    static void drawScale(Graphics& g, Point<int> centre, float r, int range, int majorStep, int minorStep, float textSize) {
        const auto c = centre.toFloat();
        for (int v = -range; v <= range; v += minorStep) {
            const float a = jmap((float) v, (float) -range, (float) range, knobStart, knobEnd);
            const bool major = v % majorStep == 0;
            g.setColour(ink.withAlpha(major ? 1.0f : 0.7f));
            g.drawLine({c.getPointOnCircumference(r, a), c.getPointOnCircumference(r + (major ? 7.0f : 4.5f), a)}, major ? 1.8f : 1.0f);
            if (major) {
                g.setFont(font(textSize, v == 0));
                centredText(g, String(std::abs(v)), c.getPointOnCircumference(r + 9.0f + textSize * 0.55f, a));
            }
        }
        g.setFont(font(textSize + 4, true));
        const float y = c.y + r + 8;
        centredText(g, CharPointer_UTF8("\xe2\x88\x92"), {c.x - r * 0.38f, y});
        centredText(g, "+", {c.x + r * 0.38f, y});
    }

    static void drawScrew(Graphics& g, Point<float> c, float turn) {
        const auto head = Rectangle<float>(17, 17).withCentre(c);
        g.setColour(Colours::black.withAlpha(0.35f));
        g.fillEllipse(head.expanded(1.8f).translated(0.4f, 1.0f));
        g.setGradientFill({Colour(0xffc9cdd0), head.getTopLeft(), Colour(0xff5d6266), head.getBottomRight(), false});
        g.fillEllipse(head);
        g.setGradientFill({Colour(0xff8d9296), head.getTopLeft(), Colour(0xffa9aeb1), head.getBottomRight(), false});
        g.fillEllipse(head.reduced(1.6f));
        Path slot;
        slot.addRectangle(-6.6f, -1.1f, 13.2f, 2.2f);
        g.setColour(Colours::white.withAlpha(0.45f));
        g.fillPath(slot, AffineTransform::rotation(turn).translated(c.x, c.y + 0.9f));
        g.setColour(Colour(0xff1d2023));
        g.fillPath(slot, AffineTransform::rotation(turn).translated(c));
    }

    void render(Image& img, float s) const {
        // enamel with a faint orange peel, folded over at the edges
        Artwork::perPixel(img, s, [&](float x, float y) {
            Pixel p;
            const float grain = noise(x * 0.62f, y * 0.62f) - noise(x * 0.62f + 0.3f, y * 0.62f + 0.75f);
            const float side = jmin(x, (float) panelW - x), end = jmin(y, (float) panelH - y);
            const float fold = 1 - smooth(0.5f, 3.0f, jmin(side, end));
            const float lit = end < side ? (y < panelH / 2 ? 0.45f : -0.4f) : (x < panelW / 2 ? 0.15f : -0.4f);
            const float pool = 1 - smooth(0, 520, Point<float>(x, y).getDistanceFrom({230, 0}));
            p.over(paintTop.interpolatedWith(paintBottom, y / (float) panelH), 1.0f + 0.075f * grain + 0.09f * pool + fold * lit, 1);
            return p;
        });

        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        g.setColour(Colours::black.withAlpha(0.4f));
        g.fillRect(269.5f, 40.0f, 1.3f, 400.0f);
        g.setColour(Colours::white.withAlpha(0.18f));
        g.fillRect(270.8f, 40.0f, 1.0f, 400.0f);

        drawScrew(g, {21, 21}, 0.5f);
        drawScrew(g, {panelW - 21, 21}, 2.2f);
        drawScrew(g, {21, panelH - 21}, 1.2f);
        drawScrew(g, {panelW - 21, panelH - 21}, 2.8f);

        // each knob's scale is printed on the panel, not on the knob
        drawScale(g, gainAt, 71, 24, 6, 2, 15);
        for (auto at : {highAt, midAt, lowAt}) drawScale(g, at, 43, 15, 5, 1, 13);

        g.setColour(ink);
        g.setFont(font(27.0f, true, 0.2f));
        centredText(g, "REKA", {154, 47});
        g.setFont(font(13.0f, true, 0.42f));
        centredText(g, "CHANNEL", {155, 67});
        g.setFont(font(14.0f, false, 0.05f));
        centredText(g, CharPointer_UTF8("\xe2\x88\x92" "20 dB"), {103, 427});
        centredText(g, "LOW CUT", {201, 427});
    }
};

//==============================================================================
class Editor : public AudioProcessorEditor {
public:
    Editor(AudioProcessor& p, APVTS& s, LevelMeter& meter) : AudioProcessorEditor(p), state(s), panel(s, meter) {
        // read first: setting the limits below already resizes, which stores a width
        const int width = jlimit(panelW * 2 / 3, panelW * 2, (int) state.state.getProperty(widthId, panelW));
        addAndMakeVisible(panel);
        setResizable(true, true);
        getConstrainer()->setFixedAspectRatio((double) panelW / panelH);
        setResizeLimits(panelW * 2 / 3, panelH * 2 / 3, panelW * 2, panelH * 2);
        setSize(width, width * panelH / panelW);
    }
    void paint(Graphics& g) override { g.fillAll(paintBottom); }
    void resized() override {
        panel.setTransform(AffineTransform::scale((float) getWidth() / panelW, (float) getHeight() / panelH));
        state.state.setProperty(widthId, getWidth(), nullptr); // reopen at the size it was left
    }
private:
    const Identifier widthId{"editorWidth"};
    APVTS& state;
    Panel panel;
};
}
