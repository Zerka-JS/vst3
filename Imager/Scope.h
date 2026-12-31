#pragma once
#include "../Common/Hardware.h"

namespace ui {
// Stereo oscilloscope: a phosphor screen that glows where the beam has been and slowly fades.
class Scope : public Component {
public:
    enum View { polar, level, lissajous };

    Scope() { setInterceptsMouseClicks(false, false); }
    void setView(View v) { view = v; glow.assign(glow.size(), 0.0f); lobe.fill(0); lit = true; front.invalidate(); repaint(); }

    void resized() override {
        const auto screen = getScreen();
        columns = roundToInt(screen.getWidth());
        rows = roundToInt(screen.getHeight());
        glow.assign((size_t) (columns * rows), 0.0f);
    }

    void add(float left, float right) {
        // mono points up, a lone left channel leans 45 degrees to the left
        float x = (right - left) * MathConstants<float>::sqrt2 * 0.5f, y = (left + right) * MathConstants<float>::sqrt2 * 0.5f;
        const float r = std::sqrt(x * x + y * y);
        if (! std::isfinite(r)) return;
        loudest = jmax(loudest, r);
        leftPower += 0.0004f * (left * left - leftPower);
        rightPower += 0.0004f * (right * right - rightPower);
        x *= zoom; y *= zoom;
        if (r * zoom < 0.002f) { beam = {}; return; } // silence leaves the screen dark
        if (view == lissajous) {
            const Point<float> to(x, y);
            const auto c = getOrigin();
            const float scale = getRadius();
            // a fast beam leaves a fainter line
            const int steps = jlimit(1, 24, (int) (to.getDistanceFrom(beam) * scale * 0.5f));
            for (int i = 1; i <= steps; ++i) {
                const auto p = beam + (to - beam) * ((float) i / (float) steps);
                deposit(c.x + p.x * scale, c.y - p.y * scale, 0.9f / (float) steps);
            }
            beam = to;
        } else {
            if (y < 0) { x = -x; y = -y; } // opposite polarity is the same place in the stereo field
            if (view == polar) {
                const auto c = getOrigin();
                deposit(c.x + x * getRadius(), c.y - y * getRadius(), 1.0f);
            } else if (r > 0) {
                const float at = (std::atan2(x, y) / MathConstants<float>::pi + 0.5f) * (float) (lobes - 1);
                auto& l = lobe[(size_t) jlimit(0, lobes - 1, roundToInt(at))];
                l = jmax(l, r * zoom);
            }
        }
    }

    // Once per frame, after the new samples.
    void advance() {
        const float wanted = jlimit(0.9f, 30.0f, 0.92f / jmax(loudest, 1.0e-6f));
        if (loudest > 0.0005f) zoom += (wanted - zoom) * (wanted < zoom ? 0.5f : 0.02f);
        loudest *= 0.97f;
        const float sum = std::sqrt(leftPower) + std::sqrt(rightPower);
        const float target = sum > 0.0005f ? (std::sqrt(rightPower) - std::sqrt(leftPower)) / sum : 0.0f;
        const bool moving = std::abs(target - balance) > 0.0005f;
        balance += (target - balance) * 0.15f;
        if (lit || moving) repaint();
        float brightest = 0;
        for (auto& v : glow) { v *= 0.86f; brightest = jmax(brightest, v); }
        for (auto& l : lobe) { l *= 0.93f; brightest = jmax(brightest, l); }
        lit = brightest > 0.004f;
    }

    void paint(Graphics& g) override {
        back.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderBack(i, s); });
        const auto screen = getScreen();
        {
            Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(screen.getSmallestIntegerContainer());
            if (view == level) drawLobes(g); else drawGlow(g);
            // balance: a marker that slides under the base line
            const float x = getWidth() * 0.5f + balance * 232.0f, y = screen.getBottom() - 12;
            Path marker;
            marker.addTriangle(x, y - 6, x - 6, y + 4, x + 6, y + 4);
            g.setColour(phosphor);
            g.fillPath(marker);
        }
        front.draw(g, getWidth(), getHeight(), [&](Image& i, float s) { renderFront(i, s); });
    }

private:
    static constexpr int lobes = 61;
    const Colour phosphor{0xff8dffc0}, etched{0xff6fae92};
    Artwork back, front;
    View view = polar;
    int columns = 0, rows = 0;
    std::vector<float> glow;
    std::array<float, lobes> lobe{};
    Point<float> beam;
    float zoom = 1, loudest = 0, leftPower = 0, rightPower = 0, balance = 0;
    bool lit = true;

    Rectangle<float> getScreen() const { return getLocalBounds().toFloat().reduced(14.0f); }
    // relative to the screen
    Point<float> getOrigin() const { return {(float) columns * 0.5f, view == lissajous ? (float) rows * 0.5f - 8.0f : (float) rows - 26.0f}; }
    float getRadius() const { return view == lissajous ? 112.0f : 226.0f; }

    void deposit(float x, float y, float amount) {
        const int ix = (int) std::floor(x - 0.5f), iy = (int) std::floor(y - 0.5f);
        if (ix < 0 || iy < 0 || ix + 1 >= columns || iy + 1 >= rows) return;
        const float u = x - 0.5f - (float) ix, v = y - 0.5f - (float) iy;
        auto* p = glow.data() + iy * columns + ix;
        p[0] += amount * (1 - u) * (1 - v);       p[1] += amount * u * (1 - v);
        p[columns] += amount * (1 - u) * v;       p[columns + 1] += amount * u * v;
    }

    void drawGlow(Graphics& g) const {
        Image img(Image::ARGB, columns, rows, false, SoftwareImageType());
        {
            Image::BitmapData data(img, Image::BitmapData::writeOnly);
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < columns; ++x) {
                    const float e = glow[(size_t) (y * columns + x)];
                    const float a = e < 0.004f ? 0.0f : 1 - 1 / (1 + 1.6f * e), hot = a * a; // the core burns towards white
                    auto q = [](float v) { return (uint8) jlimit(0, 255, roundToInt(v * 255.0f)); };
                    reinterpret_cast<PixelARGB*>(data.getPixelPointer(x, y))->set(PixelARGB(q(a), q(a * (0.30f + 0.6f * hot)), q(a), q(a * (0.62f + 0.3f * hot))));
                }
        }
        g.setOpacity(1.0f);
        g.drawImage(img, getScreen());
    }

    void drawLobes(Graphics& g) const {
        const auto c = getOrigin() + getScreen().getPosition();
        Path fan;
        fan.startNewSubPath(c);
        for (int i = 0; i < lobes; ++i) {
            auto at = [&](int k) { return lobe[(size_t) jlimit(0, lobes - 1, k)]; };
            const float r = jmin(1.0f, 0.25f * at(i - 1) + 0.5f * at(i) + 0.25f * at(i + 1)) * getRadius();
            fan.lineTo(c.getPointOnCircumference(r, MathConstants<float>::pi * ((float) i / (float) (lobes - 1) - 0.5f)));
        }
        fan.closeSubPath();
        g.setGradientFill({phosphor.withAlpha(0.10f), c, phosphor.withAlpha(0.55f), c.translated(0, -getRadius()), true});
        g.fillPath(fan);
        g.setColour(phosphor.withAlpha(0.25f));
        g.strokePath(fan, PathStrokeType(5.0f, PathStrokeType::curved));
        g.setColour(phosphor);
        g.strokePath(fan, PathStrokeType(1.5f, PathStrokeType::curved));
    }

    void renderBack(Image& img, float s) const {
        const auto screen = getScreen();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        drawCase(g, getLocalBounds().toFloat(), screen);
        g.setGradientFill({Colour(0xff123029), screen.getCentre(), Colour(0xff050e0c), screen.getTopLeft(), true});
        g.fillRoundedRectangle(screen, 8.0f);
    }

    // The graticule is etched into the glass, in front of the trace.
    void renderFront(Image& img, float s) const {
        const auto screen = getScreen();
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        const auto c = getOrigin() + screen.getPosition();
        const float r = getRadius();
        const float half = MathConstants<float>::halfPi, quarter = half / 2;
        auto ray = [&](float angle, float from, float to) { g.drawLine({c.getPointOnCircumference(from, angle), c.getPointOnCircumference(to, angle)}, 1.0f); };
        g.setColour(etched.withAlpha(0.55f));
        if (view == lissajous) {
            for (float k : {1.0f, 0.5f}) {
                Path p;
                p.addQuadrilateral(c.x, c.y - r * k, c.x + r * k, c.y, c.x, c.y + r * k, c.x - r * k, c.y);
                g.strokePath(p, PathStrokeType(k < 1 ? 0.6f : 1.1f));
            }
            for (int i = 0; i < 4; ++i) { ray((float) i * half, 0, r); ray((float) i * half + quarter, 0, r * 0.7071f); }
        } else {
            for (float k : {1.0f, 0.5f}) {
                Path p;
                p.addCentredArc(c.x, c.y, r * k, r * k, 0, -half, half, true);
                g.strokePath(p, PathStrokeType(k < 1 ? 0.6f : 1.1f));
            }
            g.drawLine(c.x - r, c.y, c.x + r, c.y, 1.1f);
            for (float side : {-1.0f, 1.0f}) ray(side * quarter, 0, r);
            for (int i = -5; i <= 5; ++i) ray((float) i * half / 6, r - 7, r);
        }
        g.setColour(etched);
        g.setFont(font(15.0f, true));
        const float names = (view == lissajous ? r * 0.7071f : r) + 14;
        centredText(g, "L", c.getPointOnCircumference(names, -quarter));
        centredText(g, "R", c.getPointOnCircumference(names, quarter));

        Path glare;
        glare.addQuadrilateral(screen.getX() + 60, screen.getY(), screen.getX() + 210, screen.getY(), screen.getX() + 70, screen.getBottom(), screen.getX() - 80, screen.getBottom());
        Path glass;
        glass.addRoundedRectangle(screen, 8.0f);
        g.reduceClipRegion(glass);
        g.setGradientFill(ColourGradient::vertical(Colours::white.withAlpha(0.07f), screen.getY(), Colours::transparentWhite, screen.getBottom()));
        g.fillPath(glare);
        g.setGradientFill(ColourGradient::vertical(Colours::black.withAlpha(0.6f), screen.getY(), Colours::transparentBlack, screen.getY() + 16));
        g.fillRect(screen.withHeight(16));
    }
};

//==============================================================================
// +1 both channels alike, 0 unrelated, -1 opposite: they cancel out in mono.
class CorrelationMeter : public NeedleMeter {
public:
    CorrelationMeter() : NeedleMeter({86.0f, 0.62f, 37.0f, {96, 48}}) { shown = 0.5f; }

    void add(float left, float right) {
        const float k = 0.0002f;
        cross += k * (left * right - cross);
        leftPower += k * (left * left - leftPower);
        rightPower += k * (right * right - rightPower);
    }

private:
    float cross = 0, leftPower = 0, rightPower = 0;

    bool advance() override {
        if (! std::isfinite(cross + leftPower + rightPower)) cross = leftPower = rightPower = 0;
        const float power = std::sqrt(leftPower * rightPower);
        const float target = power > 1.0e-7f ? jlimit(-1.0f, 1.0f, cross / power) * 0.5f + 0.5f : 0.5f;
        const float next = shown + (target - shown) * 0.18f;
        if (std::abs(next - shown) < 0.0002f) return false;
        shown = next;
        return true;
    }

    void printScale(Graphics& g) const override {
        drawArc(g, shape.arcRadius + 2.0f, 0, 0.5f, 5.0f, red);
        drawArc(g, shape.arcRadius, 0.5f, 1, 1.4f, black);
        for (int i = 0; i <= 10; ++i) {
            const float a = angleFor((float) i / 10.0f);
            g.setColour(i < 5 ? red : black);
            g.drawLine({getPivot().getPointOnCircumference(shape.arcRadius - 6, a), getPivot().getPointOnCircumference(shape.arcRadius, a)}, 0.9f);
        }
        drawMark(g, 0, CharPointer_UTF8("\xe2\x88\x92" "1"), red);
        drawMark(g, 0.5f, "0", black);
        drawMark(g, 1, "+1", black);
    }
};
}
