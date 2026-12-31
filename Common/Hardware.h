#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>

// The parts every Reka front panel is built from: enamel, screws, knobs, lamps and needle meters.
// A panel is laid out in a fixed coordinate space and scaled as a whole (see ScaledEditor).
namespace ui {
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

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

    void invalidate() { image = {}; }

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
inline String signedText(double v, int decimals) {
    const double least = decimals > 0 ? 0.049 : 0.49;
    return (v > least ? "+" : v < -least ? String(CharPointer_UTF8("\xe2\x88\x92")) : String()) + String(std::abs(v), decimals);
}
inline String decibelText(double v) { return signedText(v, 1) + " dB"; }

// Engraved name under a knob. The second line gives way to the setting while the knob is in use.
class Caption : public Component {
public:
    using Format = String (*)(double);
    // with no detail the setting stays on show
    Caption(Knob& k, String titleText, Format formatToUse, String detailText = {})
        : knob(k), title(titleText), detail(detailText), format(formatToUse) {
        setInterceptsMouseClicks(false, false);
        knob.onReadoutChange = [this] { repaint(); };
    }
    void paint(Graphics& g) override {
        const float x = (float) getWidth() * 0.5f;
        g.setColour(ink);
        g.setFont(font(21.0f, true, 0.08f));
        centredText(g, title, {x, 12.0f});
        const bool live = knob.isMouseOverOrDragging();
        g.setColour(live ? lampYellow : ink.withAlpha(0.85f));
        g.setFont(font(16.0f, live, 0.03f));
        centredText(g, live || detail.isEmpty() ? format(knob.getValue()) : detail, {x, 32.0f});
    }
private:
    Knob& knob;
    const String title, detail;
    const Format format;
};

//==============================================================================
// Push button with a lamp behind a yellow lens. All of it follows from the height of the housing.
inline void drawLitButton(Graphics& g, Rectangle<float> housing, const String& label, float textHeight, bool on, bool over, bool down) {
    const float k = housing.getHeight() / 46.0f;
    if (on)
        for (float i = 0; i < 14.0f * k; ++i) {
            g.setColour(lampYellow.withAlpha(0.018f));
            g.fillRoundedRectangle(housing.expanded(i), 5.0f * k + i);
        }
    g.setGradientFill(ColourGradient::vertical(Colour(0xff050607), housing.getY(), Colour(0xff2b2f33), housing.getBottom()));
    g.fillRoundedRectangle(housing, 5.0f * k);
    g.setColour(Colours::white.withAlpha(0.22f));
    g.drawLine(housing.getX() + 5, housing.getBottom() + 0.4f, housing.getRight() - 5, housing.getBottom() + 0.4f, 0.8f);

    // a latched button sits lower in its housing
    const float travel = (down ? 1.6f : on ? 0.9f : 0.0f) * k;
    const auto lens = housing.reduced(4.0f * k).translated(0, travel).withTrimmedBottom(on || down ? 0.0f : 1.5f * k);
    if (on) {
        ColourGradient glow(Colour(0xfffff3a0), lens.getCentre(), Colour(0xffeeb40f), lens.getTopLeft(), true);
        glow.addColour(0.45, lampYellow);
        g.setGradientFill(glow);
    } else {
        g.setGradientFill(ColourGradient::vertical(Colour(over ? 0xff9a7a22 : 0xff86691b), lens.getY(), Colour(0xff4f3c0d), lens.getBottom()));
    }
    g.fillRoundedRectangle(lens, 3.0f * k);
    g.setGradientFill(ColourGradient::vertical(Colours::white.withAlpha(on ? 0.5f : 0.3f), lens.getY(), Colours::transparentWhite, lens.getCentreY()));
    g.drawRoundedRectangle(lens.reduced(0.6f), 2.6f * k, 1.0f);

    g.setColour(on ? Colour(0xff241c02) : Colour(0xfff3ecc9));
    g.setFont(font(textHeight, true, 0.05f));
    centredText(g, label, lens.getCentre());
}

class LampButton : public ToggleButton {
public:
    explicit LampButton(const String& label) : ToggleButton(label) {}
    static constexpr int margin = 14; // room for the halo

    void paintButton(Graphics& g, bool over, bool down) override {
        const auto housing = getLocalBounds().toFloat().reduced((float) margin);
        drawLitButton(g, housing, getButtonText(), housing.getHeight() * 0.435f, getToggleState(), over, down);
    }
    void place(Point<int> centre, int w, int h) { setBounds(Rectangle<int>(w, h).withCentre(centre).expanded(margin)); }
};

//==============================================================================
// Black case with an opening, let into the panel.
inline void drawCase(Graphics& g, Rectangle<float> bounds, Rectangle<float> face) {
    // bezel, let into the panel
    const auto bezel = bounds.reduced(1.0f);
    g.setColour(Colours::white.withAlpha(0.25f));
    g.drawRoundedRectangle(bezel.translated(0, 0.8f), 9.0f, 1.0f);
    g.setGradientFill(ColourGradient::vertical(Colour(0xff2f3236), bezel.getY(), Colour(0xff0d0e10), bezel.getBottom()));
    g.fillRoundedRectangle(bezel, 9.0f);
    g.setGradientFill(ColourGradient::vertical(Colour(0xff6b7077), bezel.getY(), Colour(0xff1d1f22), bezel.getCentreY()));
    g.drawRoundedRectangle(bezel.reduced(0.8f), 8.4f, 1.2f);
    g.setGradientFill(ColourGradient::vertical(Colours::black, face.getY() - 4, Colour(0xff3c4045), face.getBottom() + 4));
    g.fillRoundedRectangle(face.expanded(3.0f), 5.0f);
}

// The same with a lit paper scale behind the opening.
inline void drawPaperCase(Graphics& g, Rectangle<float> bounds, Rectangle<float> face) {
    drawCase(g, bounds, face);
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
}

// Moving-coil meter: a lit paper scale in a black case, a needle and a pane of glass.
class NeedleMeter : public Component, private Timer {
public:
    struct Shape { float arcRadius, sweep, arcTop; Point<float> cover; };
    explicit NeedleMeter(Shape s) : shape(s) {
        setInterceptsMouseClicks(false, false);
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        const auto face = getFace();
        const auto pivot = getPivot();
        back.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderFace(i, s); });
        drawLamps(g);
        {
            Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(face.getSmallestIntegerContainer());
            auto needle = [&](Point<float> offset, float width, Colour colour) {
                const auto root = pivot + offset, tip = root.getPointOnCircumference(shape.arcRadius + 9, angleFor(shown));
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

protected:
    const Colour black{0xff221a10}, red{0xffb3200f};
    const Shape shape;
    float shown = 0; // needle deflection, 0 at the left end of the scale and 1 at the right

    virtual void printScale(Graphics&) const = 0;
    virtual void drawLamps(Graphics&) const {}
    virtual bool advance() = 0; // called 60 times a second: move the needle, return true to repaint

    Rectangle<float> getFace() const { return getLocalBounds().toFloat().reduced(13.0f); }
    Point<float> getPivot() const { return {getFace().getCentreX(), getFace().getY() + shape.arcTop + shape.arcRadius}; }
    float angleFor(float deflection) const { return shape.sweep * (2.0f * deflection - 1.0f); }

    void drawArc(Graphics& g, float r, float from, float to, float width, Colour colour) const {
        Path p;
        p.addCentredArc(getPivot().x, getPivot().y, r, r, 0, angleFor(from), angleFor(to), true);
        g.setColour(colour);
        g.strokePath(p, PathStrokeType(width));
    }

    // a mark across the scale with its figure standing on it
    void drawMark(Graphics& g, float deflection, const String& text, Colour colour) const {
        const float a = angleFor(deflection), r = shape.arcRadius;
        const auto pivot = getPivot();
        g.setColour(colour);
        g.drawLine({pivot.getPointOnCircumference(r - 0.7f, a), pivot.getPointOnCircumference(r + 9.5f, a)}, 1.7f);
        g.setFont(font(17.0f, true));
        Graphics::ScopedSaveState state(g);
        const auto at = pivot.getPointOnCircumference(r + 19.0f, a);
        g.addTransform(AffineTransform::rotation(a, at.x, at.y));
        centredText(g, text, at);
    }

private:
    Artwork back, front;

    void timerCallback() override { if (advance()) repaint(); }

    void renderFace(Image& img, float s) const {
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        drawPaperCase(g, getLocalBounds().toFloat(), getFace());
        printScale(g);
    }

    void renderFront(Image& img, float s) const {
        const auto face = getFace();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        g.reduceClipRegion(face.getSmallestIntegerContainer());
        // movement cover
        Path cover;
        cover.addEllipse(Rectangle<float>(shape.cover.x, shape.cover.y).withCentre({face.getCentreX(), face.getBottom() + 16}));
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
struct ScaleMark { float at; String text; }; // at: proportion of the knob's travel; no text for a minor mark

// A knob's scale is printed on the panel, not on the knob.
inline void drawScale(Graphics& g, Point<int> centre, float r, const std::vector<ScaleMark>& marks, float textSize) {
    const auto c = centre.toFloat();
    for (auto& m : marks) {
        const float a = knobStart + (knobEnd - knobStart) * m.at;
        const bool major = m.text.isNotEmpty();
        g.setColour(ink.withAlpha(major ? 1.0f : 0.7f));
        g.drawLine({c.getPointOnCircumference(r, a), c.getPointOnCircumference(r + (major ? 7.0f : 4.5f), a)}, major ? 1.8f : 1.0f);
        if (major) {
            g.setFont(font(textSize, m.text == "0"));
            centredText(g, m.text, c.getPointOnCircumference(r + 9.0f + textSize * 0.55f, a));
        }
    }
}

// Scale for a setting that goes either side of zero.
inline void drawBipolarScale(Graphics& g, Point<int> centre, float r, int range, int majorStep, int minorStep, float textSize) {
    std::vector<ScaleMark> marks;
    for (int v = -range; v <= range; v += minorStep)
        marks.push_back({(float) (v + range) / (float) (2 * range), v % majorStep == 0 ? String(std::abs(v)) : String()});
    drawScale(g, centre, r, marks, textSize);
    const auto c = centre.toFloat();
    g.setColour(ink);
    g.setFont(font(textSize + 4, true));
    const float y = c.y + r + 8;
    centredText(g, CharPointer_UTF8("\xe2\x88\x92"), {c.x - r * 0.38f, y});
    centredText(g, "+", {c.x + r * 0.38f, y});
}

inline void drawScrew(Graphics& g, Point<float> c, float turn) {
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

// Enamel with a faint orange peel, folded over at the edges.
inline void renderEnamel(Image& img, float s, int w, int h) {
    Artwork::perPixel(img, s, [&](float x, float y) {
        Pixel p;
        const float grain = noise(x * 0.62f, y * 0.62f) - noise(x * 0.62f + 0.3f, y * 0.62f + 0.75f);
        const float side = jmin(x, (float) w - x), end = jmin(y, (float) h - y);
        const float fold = 1 - smooth(0.5f, 3.0f, jmin(side, end));
        const float lit = end < side ? (y < h / 2 ? 0.45f : -0.4f) : (x < w / 2 ? 0.15f : -0.4f);
        const float pool = 1 - smooth(0, 520, Point<float>(x, y).getDistanceFrom({230, 0}));
        p.over(paintTop.interpolatedWith(paintBottom, y / (float) h), 1.0f + 0.075f * grain + 0.09f * pool + fold * lit, 1);
        return p;
    });

}

inline void drawScrews(Graphics& g, int w, int h) {
    drawScrew(g, {21, 21}, 0.5f);
    drawScrew(g, {(float) w - 21, 21}, 2.2f);
    drawScrew(g, {21, (float) h - 21}, 1.2f);
    drawScrew(g, {(float) w - 21, (float) h - 21}, 2.8f);
}

inline void drawEngravedLine(Graphics& g, float x, float y, float length, bool vertical) {
    g.setColour(Colours::black.withAlpha(0.4f));
    g.fillRect(vertical ? Rectangle<float>(x, y, 1.3f, length) : Rectangle<float>(x, y, length, 1.3f));
    g.setColour(Colours::white.withAlpha(0.18f));
    g.fillRect(vertical ? Rectangle<float>(x + 1.3f, y, 1.0f, length) : Rectangle<float>(x, y + 1.3f, length, 1.0f));
}

inline void drawBrand(Graphics& g, const String& model, Point<float> c) {
    g.setColour(ink);
    g.setFont(font(27.0f, true, 0.2f));
    centredText(g, "REKA", c);
    g.setFont(font(13.0f, true, 0.42f));
    centredText(g, model, c + Point<float>(1, 20));
}

// Window around a panel of fixed proportions. It remembers its width with the session.
class ScaledEditor : public AudioProcessorEditor {
public:
    ScaledEditor(AudioProcessor& p, APVTS& s, std::unique_ptr<Component> content)
        : AudioProcessorEditor(p), state(s), panel(std::move(content)), panelW(panel->getWidth()), panelH(panel->getHeight()) {
        // read first: setting the limits below already resizes, which stores a width
        const int width = jlimit(panelW * 2 / 3, panelW * 2, (int) state.state.getProperty(widthId, panelW));
        addAndMakeVisible(*panel);
        setResizable(true, true);
        getConstrainer()->setFixedAspectRatio((double) panelW / panelH);
        setResizeLimits(panelW * 2 / 3, panelH * 2 / 3, panelW * 2, panelH * 2);
        setSize(width, width * panelH / panelW);
    }
    void paint(Graphics& g) override { g.fillAll(paintBottom); }
    void resized() override {
        panel->setTransform(AffineTransform::scale((float) getWidth() / (float) panelW, (float) getHeight() / (float) panelH));
        state.state.setProperty(widthId, getWidth(), nullptr); // reopen at the size it was left
    }
private:
    const Identifier widthId{"editorWidth"};
    APVTS& state;
    const std::unique_ptr<Component> panel;
    const int panelW, panelH;
};
}
