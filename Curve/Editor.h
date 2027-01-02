#pragma once
#include "../Common/Feed.h"
#include "../Common/Modern.h"
#include "Bank.h"
#include "Surface.h"

// Window of Reka Curve: every band is a dot to drag anywhere, and the row at the bottom sets its shape.
namespace ui {
inline String figure(double v, int decimals) { return String(std::abs(v), decimals).replaceCharacter('.', ','); }
inline String shortFigure(double v, int decimals) { // without zeros at the end
    auto s = figure(v, decimals);
    return s.containsChar(',') ? s.trimCharactersAtEnd("0").trimCharactersAtEnd(",") : s;
}

class Graph : public Component {
public:
    static constexpr float top = 46, bottom = 610, reach = 265, middle = top + reach, range = 25.5f; // panel units, and dB for the last
    std::function<void(const String&)> onTell; // what just happened, in words

    Graph(const Bank& b) : bank(b), settings(b.read()) {
        setMouseCursor(MouseCursor::CrosshairCursor);
        setWantsKeyboardFocus(true);
    }

    const Settings& getSettings() const { return settings; }
    int getSelected() const { return selected; }

    void update() { // 60 times a second: the host may move the settings too
        const auto now = bank.read();
        if (now == settings) return;
        settings = now;
        if (selected >= 0 && ! settings.bands[(size_t) selected].on) selected = -1;
        repaint();
    }

    void chooseShape(Shape s) { // for the selected band, or for a new one
        if (selected < 0) {
            add(s == Shape::lowCut ? 40.0f : s == Shape::highCut ? 14000.0f : s == Shape::lowShelf ? 120.0f : s == Shape::highShelf ? 6000.0f : 632.0f, 0, s);
            if (selected < 0) return;
        } else {
            bank.put(selected, Bank::shape, (float) s);
            keepWidth(s);
        }
        update();
        tell(Bank::getShapes()[(int) s] + ".");
    }

    void paint(Graphics& g) override {
        g.setFont(sans(13));
        g.setColour(Colour(0xff9aa4ad));
        for (int mark : {50, 100, 200, 500, 1000, 2000, 5000, 10000})
            g.drawText(mark < 1000 ? String(mark) : String(mark / 1000) + "k",
                       Rectangle<float>(60, 20).withCentre({Spectrum::position((float) mark) * (float) getWidth(), bottom + 12}), Justification::centred, false);
        for (int mark = -18; mark <= 18; mark += 6)
            g.drawText(signedFigure((float) mark, 0), Rectangle<float>(60, 20).withCentre({(float) getWidth() - 42, yFor((float) mark)}), Justification::centredRight, false);

        for (int i = 0; i < bandCount; ++i)
            if (isOn(i) && i != selected) drawDot(g, i);
        if (selected >= 0) drawDot(g, selected);
        drawLabels(g);
    }

    void mouseDown(const MouseEvent& e) override {
        grabKeyboardFocus();
        moved = false;
        last = e.position;
        held = findNear(e.position);
        if (held != selected) { selected = held; repaint(); }
        if (held >= 0) hold();
    }
    void mouseDrag(const MouseEvent& e) override {
        if (! moved && e.position.getDistanceFrom(e.mouseDownPosition) < 3) return;
        moved = true;
        if (held < 0) {
            if (full) return;
            add(frequencyAt(e.position.x), gainAt(e.position.y));
            full = selected < 0;
            if (full) return;
            held = selected;
            hold();
            last = e.position;
            tell(getHint());
        }
        // left and right for the frequency, up and down for the gain
        const auto by = (e.position - last) * (e.mods.isShiftDown() ? 0.2f : 1.0f);
        last = e.position;
        dragged = {jlimit(0.0f, 1.0f, dragged.x + by.x / (float) getWidth()), jlimit(-Bank::highest, Bank::highest, dragged.y - by.y * range / reach)};
        bank.move(held, Bank::freq, Spectrum::frequency(dragged.x));
        bank.move(held, Bank::gain, rounded(dragged.y));
        update();
    }
    void mouseUp(const MouseEvent&) override {
        if (held >= 0) for (auto k : {Bank::freq, Bank::gain}) bank.end(held, k);
        if (held >= 0 && ! moved) tell(getHint());
        held = -1;
        full = false;
    }
    void mouseDoubleClick(const MouseEvent& e) override {
        if (moved) return;
        if (const int i = findNear(e.position); i >= 0) remove(i);
        else { add(frequencyAt(e.position.x), gainAt(e.position.y)); tell(getHint()); }
    }
    void mouseWheelMove(const MouseEvent&, const MouseWheelDetails& w) override { squeeze((w.isReversed ? -w.deltaY : w.deltaY) * 0.9f); }
    void mouseMagnify(const MouseEvent&, float factor) override { if (factor > 0) squeeze(-std::log(factor) * 1.4f); }

    bool keyPressed(const KeyPress& k) override {
        if (selected < 0) return false;
        if (k.isKeyCode(KeyPress::deleteKey) || k.isKeyCode(KeyPress::backspaceKey)) { remove(selected); return true; }
        const int x = k.isKeyCode(KeyPress::rightKey) - k.isKeyCode(KeyPress::leftKey), y = k.isKeyCode(KeyPress::upKey) - k.isKeyCode(KeyPress::downKey);
        if (x == 0 && y == 0) return false;
        const float part = k.getModifiers().isShiftDown() ? 0.2f : 1.0f;
        const auto& b = settings.bands[(size_t) selected];
        if (x != 0) bank.put(selected, Bank::freq, Spectrum::frequency(jlimit(0.0f, 1.0f, Spectrum::position(b.freq) + (float) x * part * 0.01f)));
        if (y != 0) bank.put(selected, Bank::gain, rounded(jlimit(-Bank::highest, Bank::highest, b.gain + (float) y * part * 0.5f)));
        update();
        return true;
    }

private:
    const Bank& bank;
    Settings settings;
    int selected = -1, held = -1;
    bool moved = false, full = false;
    Point<float> last, dragged; // dragged: where the gesture has got to, in position and dB, before any rounding
    float turned = 0;           // part of a step of the slope

    static String getHint() { return utf8("Molette : largeur. Double-clic : retirer."); }
    static String signedFigure(float v, int decimals) { return (v > 0.049f ? String("+") : v < -0.049f ? utf8("−") : String()) + figure(v, decimals); }
    static float rounded(float gain) { return std::abs(gain) < 0.3f ? 0.0f : std::round(gain * 10) / 10; } // zero holds a little
    static float yFor(float gain) { return middle - gain * reach / range; }
    float frequencyAt(float x) const { return Spectrum::frequency(jlimit(0.0f, 1.0f, x / (float) getWidth())); }
    static float gainAt(float y) { return rounded(jlimit(-Bank::highest, Bank::highest, (middle - y) * range / reach)); }
    bool isOn(int i) const { return settings.bands[(size_t) i].on; }
    Point<float> getDot(int i) const {
        const auto& b = settings.bands[(size_t) i];
        return {jlimit(8.0f, (float) getWidth() - 8, Spectrum::position(b.freq) * (float) getWidth()), yFor(b.gain)};
    }
    void tell(const String& s) const { if (onTell) onTell(s); }

    int findNear(Point<float> p) const {
        int found = -1;
        float nearest = 24;
        for (int i = 0; i < bandCount; ++i) {
            const float d = isOn(i) ? getDot(i).getDistanceFrom(p) - (i == selected ? 2.0f : 0.0f) : nearest;
            if (d < nearest) { nearest = d; found = i; }
        }
        return found;
    }
    void hold() {
        dragged = {Spectrum::position(settings.bands[(size_t) held].freq), settings.bands[(size_t) held].gain};
        for (auto k : {Bank::freq, Bank::gain}) bank.begin(held, k);
    }
    void add(float freq, float gain) { // the edges call for a cut or a shelf
        add(freq, gain, freq < 28 ? Shape::lowCut : freq > 16500 ? Shape::highCut : freq < 60 ? Shape::lowShelf : freq > 9000 ? Shape::highShelf : Shape::bell);
    }
    void add(float freq, float gain, Shape shape) {
        int i = 0;
        while (i < bandCount && isOn(i)) ++i;
        if (i == bandCount) return tell("Tu as atteint " + String(bandCount) + " bandes.");
        bank.put(i, Bank::shape, (float) shape);
        bank.put(i, Bank::freq, freq);
        bank.put(i, Bank::gain, gain);
        bank.put(i, Bank::q, Band::isShelf(shape) ? 0.7f : Band().q);
        bank.put(i, Bank::slope, 3);
        bank.put(i, Bank::on, 1);
        settings = bank.read();
        selected = i;
        repaint();
    }
    void remove(int i) {
        bank.put(i, Bank::on, 0);
        selected = -1;
        update();
        repaint();
        tell(utf8("Bande retirée."));
    }
    void keepWidth(Shape s) const {
        if (Band::isShelf(s) && settings.bands[(size_t) selected].q > (float) Filters::widestShelf) bank.put(selected, Bank::q, 0.7f);
    }
    void squeeze(float by) { // narrower above 0; a cut gets steeper instead
        if (selected < 0) return;
        const auto& b = settings.bands[(size_t) selected];
        if (b.shape == Shape::notch) return tell(utf8("Lève ou baisse le rond pour la largeur."));
        if (b.shape == Shape::tilt) return tell(utf8("La bascule n’a pas de largeur."));
        if (Band::isCut(b.shape)) {
            turned += by * 4;
            const int step = (int) turned;
            if (step == 0) return;
            turned -= (float) step;
            int at = 0;
            while (slopes[(size_t) at] < b.slope) ++at;
            bank.put(selected, Bank::slope, (float) jlimit(0, (int) slopes.size() - 1, at + jlimit(-1, 1, step)));
            update();
            return tell("Pente : " + String(settings.bands[(size_t) selected].slope) + " dB par octave.");
        }
        bank.put(selected, Bank::q, jlimit(Bank::widest, Band::isShelf(b.shape) ? (float) Filters::widestShelf : Bank::narrowest, b.q * std::exp(by)));
        update();
        tell("Largeur : Q " + figure(settings.bands[(size_t) selected].q, 1));
    }

    void drawDot(Graphics& g, int i) const {
        const auto c = getDot(i);
        const bool chosen = i == selected;
        auto disc = [&](float size, Colour colour) { g.setColour(colour); g.fillEllipse(Rectangle<float>(size, size).withCentre(c)); };
        disc(chosen ? 26.0f : 17.0f, Colours::black.withAlpha(0.45f));
        if (chosen) {
            disc(24, Colours::white);
            disc(21, Colour(0xff06080a));
        }
        disc(chosen ? 17.0f : 13.0f, chosen ? Colours::white : Colour(0xffdfe5ea));
    }
    void drawLabels(Graphics& g) const { // the selected band first; the others where there is room
        std::array<Rectangle<float>, bandCount> taken;
        int count = 0;
        for (int n = -1; n < bandCount; ++n) {
            const int i = n < 0 ? selected : n;
            if (i < 0 || (n >= 0 && n == selected) || ! isOn(i)) continue;
            const bool chosen = i == selected;
            const auto& b = settings.bands[(size_t) i];
            const String words[] = {b.freq < 999.5f ? String(roundToInt(b.freq)) + " Hz" : shortFigure(b.freq / 1000, b.freq < 9995 ? 2 : 1) + " kHz",
                                    b.shape == Shape::notch ? "Q " + figure(Band::notchQ(b.gain), 1) : signedFigure(b.gain, 1) + " dB"};
            const auto font = sans(chosen ? 15.0f : 13.0f);
            const float w = jmax(GlyphArrangement::getStringWidth(font, words[0]), GlyphArrangement::getStringWidth(font, words[1])) + 10, line = chosen ? 19.0f : 16.0f;
            const auto dot = getDot(i);
            const float gap = chosen ? 14.0f : 10.0f;
            for (float y : {dot.y - gap - line * 2 - 2, dot.y + gap}) {
                const Rectangle<float> box(jlimit(2.0f, (float) getWidth() - w - 2, dot.x - w / 2), y, w, line * 2 + 2);
                bool free = y >= 0;
                for (int k = 0; k < count; ++k) free = free && ! box.intersects(taken[(size_t) k]);
                if (! chosen) for (int k = 0; k < bandCount; ++k) free = free && (k == i || ! isOn(k) || ! box.expanded(5).contains(getDot(k)));
                if (! free) continue;
                taken[(size_t) count++] = box;
                g.setColour(Colour(0xc407090b));
                g.fillRoundedRectangle(box, 7);
                g.setColour(chosen ? Colours::white : Colour(0xffd3dae0));
                g.setFont(font);
                for (int k = 0; k < 2; ++k) g.drawText(words[k], box.withTrimmedTop(1 + (float) k * line).withHeight(line), Justification::centred, false);
                break;
            }
        }
    }
};

// A word to click, with an icon before it if it has one.
class Word : public Button {
public:
    explicit Word(const String& label, const char* icon = nullptr) : Button(label), hasIcon(icon != nullptr) {
        if (hasIcon) {
            shape = Drawable::parseSVGPath(icon);
            shape.applyTransform(AffineTransform::scale(iconSize));
        }
        setMouseCursor(MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(false);
    }
    void setValue(const String& v) { // shown in white after the name
        if (v == value) return;
        value = v;
        repaint();
    }
    void paintButton(Graphics& g, bool over, bool) override {
        const auto font = sans(14);
        const bool on = getToggleState();
        const float h = (float) getHeight(), name = GlyphArrangement::getStringWidth(font, getButtonText()),
                    icon = hasIcon ? 26 * iconSize + 7 : 0, all = icon + name + GlyphArrangement::getStringWidth(font, value);
        float x = ((float) getWidth() - all) / 2;
        if (on && ! hasIcon) {
            g.setColour(Colours::white.withAlpha(0.12f));
            g.fillRoundedRectangle(getLocalBounds().toFloat(), 10);
        }
        g.setColour(on || over ? Colours::white : dim);
        if (hasIcon) {
            g.strokePath(shape, PathStrokeType(1.3f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation(x, h / 2 - 12 * iconSize));
            if (on) g.fillRect(x + icon + name / 2 - 9, h - 6, 18.0f, 2.0f);
        }
        g.setFont(font);
        g.drawText(getButtonText(), Rectangle<float>(x + icon, 0, name + 2, h), Justification::centredLeft, false);
        g.setColour(Colours::white);
        g.drawText(value, Rectangle<float>(x + icon + name, 0, (float) getWidth(), h), Justification::centredLeft, false);
    }
private:
    static constexpr float iconSize = 0.73f;
    const bool hasIcon;
    Path shape;
    String value;
};

class CurvePanel : public Component, private Timer {
public:
    static constexpr int panelW = 1000, panelH = 682;
    static Surface::Layout getLayout() { return {(float) panelW, Graph::middle, Graph::bottom, Graph::reach, Graph::range}; }

    CurvePanel(APVTS& s, const Bank& b, Feed& f, Picture& p) : bank(b), feed(f), picture(p), graph(b) {
        addAndMakeVisible(graph);
        graph.setBounds(0, 0, panelW, 632);
        graph.onTell = [this](const String& words) { tell(words); };
        const char* icons[] = {"M2 17c6 0 6-11 11-11s5 11 11 11", "M2 7h6c5 0 5 10 10 10h6", "M2 17h6c5 0 5-10 10-10h6", "M3 20c3 0 3-13 9-13h12",
                               "M2 7h12c6 0 6 13 9 13", "M2 7h7c3 0 3 13 4 13s1-13 4-13h7", "M3 20c5 0 5-13 10-13s5 13 10 13", "M3 18L23 6"};
        for (int i = 0; i < (int) shapes.size(); ++i) {
            auto& w = shapes[(size_t) i];
            w = std::make_unique<Word>(Bank::getShapes()[i], icons[i]);
            w->setBounds(28 + i * 118, 634, 118, 42);
            w->onClick = [this, i] { graph.chooseShape((Shape) i); };
            addAndMakeVisible(*w);
        }
        addAndMakeVisible(phase);
        phase.setBounds(712, 14, 160, 36);
        phase.onClick = [this] {
            const int next = ((int) bank.read().phase + 1) % 3;
            bank.setPhase((Phase) next);
            tell(utf8(std::array<const char*, 3>{"Sans retard : pour jouer en direct.", "Phase naturelle : le meilleur choix pour mixer.",
                                                 "Phase linéaire : pour le mastering."}[(size_t) next]));
        };
        addAndMakeVisible(pad);
        pad.setBounds(880, 14, 104, 36);
        pad.setClickingTogglesState(true);
        padLink = std::make_unique<APVTS::ButtonAttachment>(s, "pad", pad);
        pad.onClick = [this] { tell(utf8(pad.getToggleState() ? "PAD activé : le son entre 20 dB moins fort." : "PAD coupé : niveau d’origine.")); };
        setSize(panelW, panelH);
        feed.read([](float, float) {}); // whatever was left over from before the editor opened
        timerCallback();
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        g.setColour(white);
        g.setFont(sans(17));
        g.drawText("Reka Curve", 24, 16, 200, 32, Justification::centredLeft, false);
    }
    void paintOverChildren(Graphics& g) override {
        g.setColour(dim.withMultipliedAlpha(jmin(1.0f, (float) told / 30)));
        g.setFont(sans(14));
        g.drawText(message, messageText, Justification::centred, false);
    }

private:
    const Rectangle<int> messageText{250, 52, 500, 24};
    const Bank& bank;
    Feed& feed;
    Picture& picture;
    Graph graph;
    std::array<std::unique_ptr<Word>, 8> shapes;
    Word phase{"Phase : "}, pad{utf8("PAD −20 dB")};
    std::unique_ptr<APVTS::ButtonAttachment> padLink;
    String message{utf8("Tire n’importe où pour créer une bande.")};
    int told = 600; // how long the message still shows, in 60ths of a second

    void tell(const String& s) {
        message = s;
        told = 270;
        repaint(messageText);
    }
    void timerCallback() override {
        feed.read([this](float l, float r) { picture.add(l, r); });
        graph.update();
        const auto& s = graph.getSettings();
        const int selected = graph.getSelected();
        picture.advance(s, selected, feed.sampleRate);
        for (size_t i = 0; i < shapes.size(); ++i)
            shapes[i]->setToggleState(selected >= 0 && (size_t) s.bands[(size_t) selected].shape == i, dontSendNotification);
        phase.setValue(Bank::getPhases()[(int) s.phase]);
        if (told > 0 && --told < 30) repaint(messageText);
    }
};

class CurveEditor : public ScaledEditor, private OpenGLRenderer {
public:
    CurveEditor(AudioProcessor& p, APVTS& s, const Bank& b, Feed& f) : CurveEditor(p, s, b, f, std::make_shared<Picture>()) {}
    ~CurveEditor() override { context.detach(); }
    void paint(Graphics&) override {} // the surface is behind everything

private:
    const std::shared_ptr<Picture> picture; // between the panel and the OpenGL thread
    Surface surface;
    OpenGLContext context;

    CurveEditor(AudioProcessor& p, APVTS& s, const Bank& b, Feed& f, std::shared_ptr<Picture> shared)
        : ScaledEditor(p, s, std::make_unique<CurvePanel>(s, b, f, *shared)), picture(shared) {
        context.setRenderer(this);
        context.setContinuousRepainting(true);
        context.attachTo(*this);
    }

    void newOpenGLContextCreated() override { surface.create(context); }
    void openGLContextClosing() override { surface.destroy(context); }
    void renderOpenGL() override {
        const double scale = context.getRenderingScale();
        surface.render(context, roundToInt(scale * getWidth()), roundToInt(scale * getHeight()), *picture, CurvePanel::getLayout());
    }
};
}
