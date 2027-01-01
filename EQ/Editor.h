#pragma once
#include "../Common/Feed.h"
#include "../Common/Modern.h"
#include "Tube.h"

// Window of Reka EQ: the liquid tube fills it, the controls are drawn over the top.
namespace ui {
inline String withSign(double v) {
    const String figures = String(std::abs(v), 1).replaceCharacter('.', ',');
    return (v > 0.049 ? String("+") : v < -0.049 ? utf8("−") : String()) + figures;
}

class LevelBar : public Component {
public:
    LevelBar() { setInterceptsMouseClicks(false, false); }
    void update(float decibels, bool loud) {
        const String now = loud ? String("Trop fort") : decibels <= -48 ? String() : withMinus(roundToInt(jmin(0.0f, decibels))) + " dB";
        const float next = jlimit(0.0f, 1.0f, decibels / 48 + 1);
        if (now == word && loud == tooLoud && std::abs(next - shown) < 0.002f) return;
        word = now;
        tooLoud = loud;
        shown = next;
        repaint();
    }
    void paint(Graphics& g) override {
        const float w = (float) getWidth(), y = (float) getHeight() - 22;
        const auto text = getLocalBounds().removeFromTop(32);
        g.setColour(white);
        g.setFont(sans(15));
        g.drawText("Niveau", text, Justification::centredLeft, false);
        g.drawText(word, text, Justification::centredRight, false);
        g.setColour(Colours::white.withAlpha(0.22f));
        g.fillRoundedRectangle(0, y - 1.5f, w, 3, 1.5f);
        g.setColour(tooLoud ? Colour(0xffff7a45) : Colours::white);
        g.fillRect(0.0f, y - 1.5f, w * shown, 3.0f);
    }
private:
    float shown = 0;
    bool tooLoud = false;
    String word;
    static String withMinus(int v) { return (v < 0 ? utf8("−") : String()) + String(std::abs(v)); }
};

// What is written along the tube and the three handles that bend it.
class Bands : public Component {
public:
    static constexpr int count = 3;
    static constexpr float range = 17, reach = 192, middle = 224, side = 32; // dB; the rest in panel units
    std::function<void(const String&)> onTell; // what just happened, in words

    Bands(APVTS& state, const Picture& p, std::atomic<int>& selection) : picture(p), selected(selection) {
        const std::array<const char*, count> ids{"low", "mid", "high"};
        for (size_t i = 0; i < ids.size(); ++i)
            links[i] = std::make_unique<ParameterAttachment>(*state.getParameter(ids[i]), [this, i](float v) { gains[i] = v; repaint(); });
        for (auto& l : links) l->sendInitialUpdate();
        setMouseCursor(MouseCursor::UpDownResizeCursor);
    }

    static float getHandle(int band) { return Spectrum::position(std::array<float, count>{60, 1000, 11500}[(size_t) band]); }
    void reset() { for (auto& l : links) l->setValueAsCompleteGesture(0); }

    void paint(Graphics& g) override {
        g.setFont(sans(13));
        g.setColour(Colour(0xff9aa4ad));
        for (int mark : {50, 100, 200, 500, 1000, 2000, 5000, 10000})
            centred(g, mark < 1000 ? String(mark) : String(mark / 1000) + "k", xFor(Spectrum::position((float) mark)), middle + reach + 17);
        for (int i = 0; i < count; ++i) {
            const float x = xFor(getHandle(i));
            const bool chosen = i == selected;
            g.setColour(chosen ? Colours::white : dim);
            g.setFont(sans(38, true));
            centred(g, withSign(gains[(size_t) i]), x, middle + reach + 54);
            g.setFont(sans(15));
            centred(g, getName(i), x, middle + reach + 84);

            const Point<float> c(x, middle - jlimit(-range, range, picture.getCurve(getHandle(i))) * reach / range);
            const auto disc = Rectangle<float>(60, 60).withCentre(c);
            g.setGradientFill({Colours::white.withAlpha(0.18f), c.translated(0, -9), Colours::white.withAlpha(0.05f), c.translated(0, 33), true});
            g.fillEllipse(disc);
            g.setColour(Colours::white.withAlpha(chosen ? 1.0f : 0.69f));
            g.drawEllipse(disc.reduced(chosen ? 1.0f : 0.75f), chosen ? 2.0f : 1.5f);
            g.setColour(Colours::white);
            for (float way : {-1.0f, 1.0f}) {
                Path arrow;
                arrow.startNewSubPath(c.x - 5.5f, c.y + way * 9);
                arrow.lineTo(c.x, c.y + way * 14.5f);
                arrow.lineTo(c.x + 5.5f, c.y + way * 9);
                g.strokePath(arrow, PathStrokeType(2));
            }
        }
    }

    // The nearest band takes the whole gesture: no need to aim at its handle.
    void mouseDown(const MouseEvent& e) override {
        int nearest = 0;
        for (int i = 1; i < count; ++i)
            if (std::abs(e.position.x - xFor(getHandle(i))) < std::abs(e.position.x - xFor(getHandle(nearest)))) nearest = i;
        selected = held = nearest;
        dragged = gains[(size_t) held];
        lastY = e.position.y;
        links[(size_t) held]->beginGesture();
        describe();
        repaint();
    }
    void mouseDrag(const MouseEvent& e) override {
        const float moved = (lastY - e.position.y) * (e.mods.isShiftDown() ? 0.2f : 1.0f); // shift for fine moves
        lastY = e.position.y;
        if (held < 0 || exactlyEqual(moved, 0.0f)) return;
        dragged = jlimit(-15.0f, 15.0f, dragged + moved * range / reach);
        links[(size_t) held]->setValueAsPartOfGesture(std::abs(dragged) < 0.35f ? 0.0f : dragged); // zero holds a little
        describe();
    }
    void mouseUp(const MouseEvent&) override {
        if (held >= 0) links[(size_t) held]->endGesture();
        held = -1;
    }
    void mouseDoubleClick(const MouseEvent&) override {
        links[(size_t) selected.load()]->setValueAsCompleteGesture(0);
        describe();
    }

private:
    const Picture& picture;
    std::atomic<int>& selected;
    std::array<float, count> gains{};
    std::array<std::unique_ptr<ParameterAttachment>, count> links;
    int held = -1;
    float dragged = 0, lastY = 0; // dragged: where the gesture has got to, before any rounding

    static String getName(int band) { return utf8(std::array<const char*, count>{"Basses", "Médiums", "Aigus"}[(size_t) band]); }
    float xFor(float x) const { return side + x * ((float) getWidth() - 2 * side); }
    void describe() const {
        const auto i = (size_t) selected.load();
        const float v = gains[i];
        if (onTell) onTell(getName((int) i) + utf8(std::array<const char*, count>{", sous 100 Hz : ", ", autour de 1 kHz : ", ", au-dessus de 8 kHz : "}[i])
                           + utf8(v > 0.049f ? "plus fort." : v < -0.049f ? "moins fort." : "inchangé."));
    }
    static void centred(Graphics& g, const String& s, float x, float y) {
        g.drawText(s, Rectangle<float>(160, 50).withCentre({x, y}), Justification::centred, false);
    }
};

class Panel : public Component, private Timer {
public:
    static constexpr int panelW = 860, panelH = 668;
    static Tube::Layout getLayout() {
        return {(float) panelW, Bands::side, panelW - 2 * Bands::side, Bands::middle, Bands::reach, Bands::range,
                {Bands::getHandle(0), Bands::getHandle(1), Bands::getHandle(2)}};
    }

    Panel(APVTS& s, Feed& f, Picture& p, std::atomic<int>& selection)
        : low(*s.getRawParameterValue("low")), mid(*s.getRawParameterValue("mid")), high(*s.getRawParameterValue("high")),
          cut(*s.getRawParameterValue("hpf")), feed(f), picture(p), bands(s, p, selection) {
        for (auto* c : std::initializer_list<Component*>{&bands, &volume, &level, &hpf, &pad, &flat}) addAndMakeVisible(c);
        for (auto* c : std::initializer_list<Component*>{&volume, &hpf, &pad, &flat}) c->setMouseCursor(MouseCursor::PointingHandCursor);
        bands.setBounds(0, 0, panelW, 514);
        bands.onTell = [this](const String& words) { tell(words); };
        volume.setBounds(116, 540, 301, 62);
        volume.setDoubleClickReturnValue(true, 0.0);
        level.setBounds(443, 540, 301, 62);
        int x = 202;
        for (auto* k : {&pad, &hpf, &flat}) {
            k->setBounds(x, 604, 152, 56);
            x += 152;
        }
        for (auto* k : {&hpf, &pad}) k->setClickingTogglesState(true);
        volumeLink = std::make_unique<APVTS::SliderAttachment>(s, "gain", volume);
        hpfLink = std::make_unique<APVTS::ButtonAttachment>(s, "hpf", hpf);
        padLink = std::make_unique<APVTS::ButtonAttachment>(s, "pad", pad);
        hpf.onClick = [this] { tell(utf8(hpf.getToggleState() ? "Tout ce qui est sous 80 Hz est coupé." : "Le coupe-bas est arrêté.")); };
        pad.onClick = [this] { tell(utf8(pad.getToggleState() ? "PAD activé : le son entre 20 dB moins fort." : "PAD coupé : le son entre à son niveau d’origine.")); };
        flat.onClick = [this] {
            bands.reset();
            hpf.setToggleState(false, sendNotificationSync);
            tell(utf8("L’égaliseur ne change plus rien."));
        };
        setSize(panelW, panelH);
        feed.read([](float, float) {}); // whatever was left over from before the editor opened
        picture.advance(getTarget(), feed.sampleRate);
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        g.setColour(white);
        g.setFont(sans(17));
        g.drawText("Reka EQ", 24, 10, 200, 32, Justification::centredLeft, false);
        g.setColour(dim);
        g.setFont(sans(15));
        g.drawText(message, messageText, Justification::centred, false);
    }

private:
    const Rectangle<int> messageText{130, 516, 600, 24};
    const std::atomic<float>&low, &mid, &high, &cut;
    Feed& feed;
    Picture& picture;
    String message{"Tire un rond vers le haut ou vers le bas."};
    Bands bands;
    LineSlider volume{"Volume", 0.5f, [](double v) { return withSign(v) + " dB"; }};
    LevelBar level;
    Key hpf{"Coupe-bas", "M4 19c3 0 3.5-12 8-12h8", false}, pad{utf8("PAD −20 dB"), "M12 4v15M6 13l6 6 6-6", false},
        flat{utf8("À plat"), "M4 12h16M12 4v3M12 17v3", false};
    std::unique_ptr<APVTS::SliderAttachment> volumeLink;
    std::unique_ptr<APVTS::ButtonAttachment> hpfLink, padLink;

    Response getTarget() const { return {low, mid, high, cut > 0.5f ? 1.0f : 0.0f}; }
    void tell(const String& s) {
        if (s == message) return;
        message = s;
        repaint(messageText);
    }
    void timerCallback() override {
        feed.read([this](float l, float r) { picture.add(l, r); });
        if (picture.advance(getTarget(), feed.sampleRate)) bands.repaint(); // the handles ride on the curve
        level.update(picture.getLevel(), picture.isTooLoud());
    }
};

class EqEditor : public ScaledEditor, private OpenGLRenderer {
public:
    EqEditor(AudioProcessor& p, APVTS& s, Feed& f) : EqEditor(p, s, f, std::make_shared<Shared>()) {}
    ~EqEditor() override { context.detach(); }
    void paint(Graphics&) override {} // the tube is behind everything

private:
    struct Shared { // between the panel and the OpenGL thread
        Picture picture;
        std::atomic<int> selected{1};
    };
    const std::shared_ptr<Shared> shared;
    Tube tube;
    OpenGLContext context;

    EqEditor(AudioProcessor& p, APVTS& s, Feed& f, std::shared_ptr<Shared> sh)
        : ScaledEditor(p, s, std::make_unique<Panel>(s, f, sh->picture, sh->selected)), shared(sh) {
        context.setRenderer(this);
        context.setContinuousRepainting(true);
        context.attachTo(*this);
    }

    void newOpenGLContextCreated() override { tube.create(context); }
    void openGLContextClosing() override { tube.destroy(context); }
    void renderOpenGL() override {
        const double scale = context.getRenderingScale();
        tube.render(context, roundToInt(scale * getWidth()), roundToInt(scale * getHeight()), shared->picture, shared->selected, Panel::getLayout());
    }
};
}
