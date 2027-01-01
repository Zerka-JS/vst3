#pragma once
#include "../Common/ScaledEditor.h"
#include <HaasData.h>
#include "Haas.h"
#include "Liquid.h"

// Window of Reka Haas: the liquid surface fills it, the controls are drawn over the top.
namespace ui {
const Colour white{0xfff3f5f7}, dim{0xffa9b2bb};

inline Font sans(float size, bool light = false) {
    static const auto thin = Typeface::createSystemTypefaceFor(HaasData::HankenGroteskLight_ttf, HaasData::HankenGroteskLight_ttfSize);
    static const auto medium = Typeface::createSystemTypefaceFor(HaasData::HankenGroteskMedium_ttf, HaasData::HankenGroteskMedium_ttfSize);
    return Font(FontOptions(light ? thin : medium).withPointHeight(size));
}
inline String utf8(const char* s) { return String(CharPointer_UTF8(s)); }

// A round thumb on a thin line, with its name and setting above.
class LineSlider : public Slider {
public:
    LineSlider(const String& label, float originToUse, std::function<String(double)> formatToUse)
        : Slider(LinearHorizontal, NoTextBox), origin(originToUse), format(std::move(formatToUse)) {
        setName(label);
        setSliderSnapsToMousePosition(false);
    }
    void paint(Graphics& g) override {
        const float w = (float) getWidth(), y = 48, x = 10 + (w - 20) * (float) valueToProportionOfLength(getValue());
        g.setColour(white);
        g.setFont(sans(15));
        g.drawText(getName(), getLocalBounds().removeFromTop(32), Justification::centredLeft, false);
        g.drawText(format(getValue()), getLocalBounds().removeFromTop(32), Justification::centredRight, false);
        g.setColour(Colours::white.withAlpha(0.24f));
        g.fillRoundedRectangle(0, y - 1.5f, w, 3, 1.5f);
        const float from = origin <= 0 ? 0 : w * origin;
        g.setColour(Colours::white);
        g.fillRect(Rectangle<float>::leftTopRightBottom(jmin(from, x), y - 1.5f, jmax(from, x), y + 1.5f));
        g.fillEllipse(Rectangle<float>(20, 20).withCentre({x, y}));
    }
private:
    const float origin; // where the line starts to fill
    const std::function<String(double)> format;
};

// An icon with its name under it.
class Key : public Button {
public:
    Key(const String& label, const char* icon) : Button(label), shape(Drawable::parseSVGPath(icon)) {}
    void paintButton(Graphics& g, bool over, bool) override {
        const bool on = getToggleState();
        const auto move = AffineTransform::translation((float) getWidth() * 0.5f - 12, 8);
        g.setColour(on || over ? Colours::white : dim);
        if (on) g.fillPath(shape, move);
        g.strokePath(shape, PathStrokeType(1.7f, PathStrokeType::curved, PathStrokeType::rounded), move);
        g.setFont(sans(14));
        g.drawText(getName(), getLocalBounds().withTop(36).withHeight(20), Justification::centred, false);
    }
private:
    const Path shape;
};

class Switch : public Button {
public:
    explicit Switch(const String& label) : Button(label) {}
    void paintButton(Graphics& g, bool, bool) override {
        const auto track = Rectangle<float>(44, 26).withCentre({(float) getWidth() - 22, (float) getHeight() * 0.5f});
        const bool on = getToggleState();
        g.setColour(white);
        g.setFont(sans(16));
        g.drawText(getName(), getLocalBounds().withTrimmedRight(54), Justification::centredRight, false);
        g.setColour(Colours::white.withAlpha(on ? 1.0f : 0.17f));
        g.fillRoundedRectangle(track, 13);
        g.setColour(on ? Colour(0xff0b0e11) : Colours::white);
        g.fillEllipse(Rectangle<float>(20, 20).withCentre({on ? track.getRight() - 13 : track.getX() + 13, track.getCentreY()}));
    }
};

class Panel : public Component, private Timer {
public:
    static constexpr int panelW = 860, panelH = 650;
    static constexpr float railY = 344.5f, railWidth = 653.6f, puckRadius = 34;
    // -40 to 40 ms take up four fifths of the rail
    static float puckX(float time) { return panelW * 0.5f + time * railWidth / 100; }

    explicit Panel(APVTS& state)
        : timeLink(*state.getParameter("time"), [this](float v) { time = v; repaint(); }) {
        for (auto* c : std::initializer_list<Component*>{&bass, &level, &swap, &mono, &centre, &effect}) {
            addAndMakeVisible(c);
            c->setMouseCursor(MouseCursor::PointingHandCursor);
        }
        effect.setBounds(716, 20, 120, 44);
        bass.setBounds(116, 486, 301, 70);
        level.setBounds(443, 486, 301, 70);
        swap.setBounds(230, 564, 100, 64);
        mono.setBounds(380, 564, 100, 64);
        centre.setBounds(530, 564, 100, 64);
        for (auto* b : std::initializer_list<Button*>{&mono, &effect}) b->setClickingTogglesState(true);
        effect.onStateChange = [this] { repaint(); };
        swap.onClick = [this] { moveTo(-time); };
        centre.onClick = [this] { moveTo(0); };
        bass.setDoubleClickReturnValue(true, 120.0);
        level.setDoubleClickReturnValue(true, 0.0);
        bassLink = std::make_unique<APVTS::SliderAttachment>(state, "bass", bass);
        levelLink = std::make_unique<APVTS::SliderAttachment>(state, "level", level);
        monoLink = std::make_unique<APVTS::ButtonAttachment>(state, "mono", mono);
        effectLink = std::make_unique<APVTS::ButtonAttachment>(state, "on", effect);
        timeLink.sendInitialUpdate();
        setMouseCursor(MouseCursor::LeftRightResizeCursor);
        setSize(panelW, panelH);
        startTimer(6000);
    }

    void paint(Graphics& g) override {
        const bool on = effect.getToggleState();
        g.setColour(white);
        g.setFont(sans(17));
        g.drawText("Reka Haas", 24, 20, 200, 44, Justification::centredLeft, false);
        drawFigures(g, String(on ? std::abs(time) : 0.0f, 1));
        g.setFont(sans(18));
        centred(g, ! on ? utf8("Effet coup\xc3\xa9, son d\xe2\x80\x99origine")
                   : time > 0 ? String("La droite arrive en premier")
                   : time < 0 ? String("La gauche arrive en premier")
                              : utf8("Les deux c\xc3\xb4t\xc3\xa9s arrivent ensemble"), panelW * 0.5f, 211);
        g.setFont(sans(15));
        g.setColour(Colour(0xffb9dcff));
        centred(g, "L", (panelW - railWidth) * 0.5f, railY + 35);
        g.setColour(Colour(0xffff7a45));
        centred(g, "R", (panelW + railWidth) * 0.5f, railY + 35);
        if (isTimerRunning()) {
            g.setColour(dim);
            centred(g, "Fais glisser le cercle.", panelW * 0.5f, 462);
        }

        const Point<float> c(puckX(time), railY);
        const auto disc = Rectangle<float>(puckRadius * 2, puckRadius * 2).withCentre(c);
        g.setGradientFill({Colours::white.withAlpha(0.18f), c.translated(0, -10), Colours::white.withAlpha(0.05f), c.translated(0, 38), true});
        g.fillEllipse(disc);
        g.setColour(Colours::white.withAlpha(0.85f));
        g.drawEllipse(disc.reduced(0.75f), 1.5f);
        g.setColour(Colours::white);
        for (float side : {-1.0f, 1.0f}) {
            Path arrow;
            arrow.startNewSubPath(c.x + side * 11, c.y - 5.5f);
            arrow.lineTo(c.x + side * 16.5f, c.y);
            arrow.lineTo(c.x + side * 11, c.y + 5.5f);
            g.strokePath(arrow, PathStrokeType(2));
        }
    }

    // The surface takes the whole gesture: no need to aim at the circle.
    void mouseDown(const MouseEvent& e) override {
        dragged = time;
        lastX = e.position.x;
        timeLink.beginGesture();
    }
    void mouseDrag(const MouseEvent& e) override {
        dragged = jlimit(-Haas::maxDelayMs, Haas::maxDelayMs, dragged + (e.position.x - lastX) / railWidth * 100 * (e.mods.isShiftDown() ? 0.2f : 1.0f));
        lastX = e.position.x;
        timeLink.setValueAsPartOfGesture(std::abs(dragged) < 0.4f ? 0.0f : dragged); // the centre holds a little
        if (isTimerRunning()) timerCallback();
    }
    void mouseUp(const MouseEvent&) override { timeLink.endGesture(); }

private:
    float time = 0, dragged = 0, lastX = 0;
    LineSlider bass{"Basses", 0.0f, [](double v) { return String(roundToInt(v)) + " Hz"; }};
    LineSlider level{utf8("Retard\xc3\xa9"), 0.5f, [](double v) {
        return (v > 0.049 ? String("+") : v < -0.049 ? utf8("\xe2\x88\x92") : String()) + String(std::abs(v), 1) + " dB"; }};
    Key swap{"Inverser", "M4 8h15M15 4l4 4-4 4M20 16H5M9 12l-4 4 4 4"}, mono{"Mono", "M4.5 12a7.5 7.5 0 1 0 15 0a7.5 7.5 0 1 0 -15 0"},
        centre{"Centrer", "M12 4v16M4 12h4M16 12h4"};
    Switch effect{"Effet"};
    ParameterAttachment timeLink;
    std::unique_ptr<APVTS::SliderAttachment> bassLink, levelLink;
    std::unique_ptr<APVTS::ButtonAttachment> monoLink, effectLink;

    void moveTo(float v) { timeLink.setValueAsCompleteGesture(v); }
    void timerCallback() override { stopTimer(); repaint(); } // the hint has been read

    static void centred(Graphics& g, const String& s, float x, float y) {
        g.drawText(s, Rectangle<float>(500, 40).withCentre({x, y}), Justification::centred, false);
    }

    // Every digit gets the same width, so that the number holds still while it changes.
    static void drawFigures(Graphics& g, const String& s) {
        const auto f = sans(123.5f, true);
        auto widthOf = [&](juce_wchar c) { return GlyphArrangement::getStringWidth(f, String::charToString(c)); };
        const float digit = widthOf('0') - 5.5f, point = widthOf('.') - 5.5f;
        float total = 0;
        for (auto c : s) total += c == '.' ? point : digit;
        float x = (panelW - total) * 0.5f;
        g.setFont(f);
        for (auto c : s) {
            const float w = c == '.' ? point : digit;
            centred(g, String::charToString(c), x + w * 0.5f, 130);
            x += w;
        }
        g.setFont(sans(24));
        g.drawText("ms", Rectangle<float>(x + 10, 155, 60, 36), Justification::centredLeft, false);
    }
};

class HaasEditor : public ScaledEditor, private OpenGLRenderer {
public:
    HaasEditor(AudioProcessor& p, APVTS& s, const Loudness& loudness)
        : ScaledEditor(p, s, std::make_unique<Panel>(s)), liquid(loudness),
          time(*s.getRawParameterValue("time")), level(*s.getRawParameterValue("level")),
          mono(*s.getRawParameterValue("mono")), on(*s.getRawParameterValue("on")) {
        context.setRenderer(this);
        context.setContinuousRepainting(true);
        context.attachTo(*this);
    }
    ~HaasEditor() override { context.detach(); }
    void paint(Graphics&) override {} // the surface is behind everything

private:
    Liquid liquid;
    const std::atomic<float>&time, &level, &mono, &on;
    OpenGLContext context;

    void newOpenGLContextCreated() override { liquid.create(context); }
    void openGLContextClosing() override { liquid.destroy(context); }
    void renderOpenGL() override {
        const double scale = context.getRenderingScale();
        const Liquid::Place place{Panel::railY / Panel::panelH, Panel::railWidth / Panel::panelW,
                                  Panel::puckX(time) / Panel::panelW, Panel::puckRadius / Panel::panelW};
        liquid.render(context, roundToInt(scale * getWidth()), roundToInt(scale * getHeight()),
                      {time, level, mono > 0.5f, on > 0.5f}, place);
    }
};
}
