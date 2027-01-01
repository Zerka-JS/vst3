#pragma once
#include "../Common/Feed.h"
#include "Bar.h"
#include "Learner.h"
#include "Surface.h"

// Window of Reka Imager: the liquid surface fills it, the controls are drawn over the top.
namespace ui {
// One of a row of names, the chosen one underlined.
class Tab : public Button {
public:
    explicit Tab(const String& label) : Button(label) { setClickingTogglesState(true); }
    void paintButton(Graphics& g, bool over, bool) override {
        g.setFont(sans(15));
        g.setColour(over || getToggleState() ? Colours::white : dim);
        g.drawText(getButtonText(), getLocalBounds(), Justification::centred, false);
        const float w = GlyphArrangement::getStringWidth(g.getCurrentFont(), getButtonText());
        if (getToggleState()) g.fillRect(Rectangle<float>(w, 2).withCentre({(float) getWidth() * 0.5f, (float) getHeight() * 0.5f + 12}));
    }
};

// How much of the sound is left when left and right are played through one loudspeaker.
class MonoMeter : public Component {
public:
    MonoMeter() { setInterceptsMouseClicks(false, false); }
    void update(const Picture& picture) {
        const bool signal = picture.hasSignal();
        const float target = signal ? picture.getCorrelation() : 0.0f;
        shown += (target - shown) * 0.12f;
        const String now = ! signal ? String() : target > 0.3f ? "Bon" : target > 0 ? "Fragile" : utf8("À corriger");
        if (now == word && std::abs(shown - painted) < 0.004f) return;
        word = now;
        painted = shown;
        repaint();
    }
    void paint(Graphics& g) override {
        const auto text = getLocalBounds().withTrimmedBottom(10);
        g.setFont(sans(15));
        g.setColour(white);
        g.drawText("En mono", text, Justification::centredLeft, false);
        g.drawText(word, text, Justification::centredRight, false);
        const float w = (float) getWidth(), y = (float) getHeight() - 5, x = w * 0.5f * (1 + jlimit(-1.0f, 1.0f, painted));
        g.setColour(Colours::white.withAlpha(0.22f));
        g.fillRoundedRectangle(0, y, w, 3, 1.5f);
        g.setColour(painted < 0 ? Colour(0xffff7a45) : Colours::white);
        g.fillRect(Rectangle<float>::leftTopRightBottom(jmin(x, w * 0.5f), y, jmax(x, w * 0.5f), y + 3));
    }
private:
    float shown = 0, painted = 0;
    String word;
};

class Panel : public Component, private Timer {
public:
    static constexpr int panelW = 860, panelH = 668;
    static constexpr float scopeX = 430, scopeY = 278, scopeRadius = 242;
    static Surface::Layout getLayout() {
        return {(float) panelW, (float) panelH, {scopeX, scopeY}, scopeRadius, {Bar::side, 368, panelW - 2 * Bar::side, 138}};
    }

    Panel(APVTS& s, Feed& f, Picture& p, std::atomic<int>& selection) : state(s), feed(f), picture(p), selected(selection), bar(s) {
        for (auto* c : std::initializer_list<Component*>{&meter, &bar, &amount, &solo, &ignore, &delta, &learn}) addAndMakeVisible(c);
        const int view = jlimit(0, 2, (int) state.state.getProperty(viewId, 0));
        const std::array<int, 3> starts{14, 85, 152}, widths{71, 67, 58};
        for (int i = 0; i < 3; ++i) {
            auto& b = views[(size_t) i];
            addAndMakeVisible(b);
            b.setBounds(starts[(size_t) i], 296, widths[(size_t) i], 40);
            b.setRadioGroupId(1);
            b.setToggleState(i == view, dontSendNotification);
            b.onClick = [this, i] {
                if (! views[(size_t) i].getToggleState()) return;
                state.state.setProperty(viewId, i, nullptr);
                picture.setView((Picture::View) i);
                repaint();
            };
            b.setMouseCursor(MouseCursor::PointingHandCursor);
        }
        picture.setView((Picture::View) view);
        meter.setBounds(586, 300, 250, 34);
        const auto basin = getLayout().bar;
        bar.setBounds((basin.withTrimmedTop(-Bar::above).withTrimmedBottom(-Bar::below).expanded(Bar::side, 0)).toNearestInt());
        bar.onChange = [this] { refresh(); };
        bar.onTell = [this](const String& words) { tell(words); };
        amount.setBounds(178, 572, 480, 44);
        amount.setDoubleClickReturnValue(true, 100.0);
        amount.onValueChange = [this] { repaint(amountText); };
        int x = 126;
        for (auto* k : {&solo, &ignore, &delta, &learn}) {
            k->setBounds(x, 610, 152, 56);
            x += 152;
        }
        for (auto* c : std::initializer_list<Component*>{&amount, &solo, &ignore, &delta, &learn}) c->setMouseCursor(MouseCursor::PointingHandCursor);
        solo.onClick = [this] { bar.toggleSolo(); };
        ignore.onClick = [this] { bar.toggleIgnored(); };
        delta.setClickingTogglesState(true);
        delta.onClick = [this] { if (delta.getToggleState()) tell("Tu entends seulement ce qui change."); else bar.describe(); };
        learn.onClick = [this] {
            if (learner.isActive()) learner.cancel(); else learner.start(feed.sampleRate);
            tell(learner.isActive() ? utf8("Lance la musique : j’écoute 5 secondes pour placer les coupures.") : utf8("Les coupures n’ont pas bougé."));
        };
        amountLink = std::make_unique<APVTS::SliderAttachment>(state, "amount", amount);
        deltaLink = std::make_unique<APVTS::ButtonAttachment>(state, "delta", delta);
        refresh();
        setSize(panelW, panelH);
        feed.read([](float, float) {}); // whatever was left over from before the editor opened
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        g.setColour(white);
        g.setFont(sans(17));
        g.drawText("Reka Imager", 24, 10, 200, 32, Justification::centredLeft, false);
        const bool diamond = picture.getView() == Picture::lissajous;
        const float x = scopeRadius * (diamond ? 0.25f : 0.7071f) + 13, y = scopeY - scopeRadius * (diamond ? 0.75f : 0.7071f) - 13;
        g.setFont(sans(15));
        g.setColour(Colour(0xffb9dcff));
        g.drawText("L", Rectangle<float>(20, 20).withCentre({scopeX - x, y}), Justification::centred, false);
        g.setColour(Colour(0xffff7a45));
        g.drawText("R", Rectangle<float>(20, 20).withCentre({scopeX + x, y}), Justification::centred, false);
        g.setColour(dim);
        g.drawText(message, messageText, Justification::centred, false);
        g.setColour(white);
        g.drawText("Dosage", amountText.withWidth(60), Justification::centredLeft, false);
        g.drawText(String(roundToInt(amount.getValue())) + " %", amountText, Justification::centredRight, false);
    }

private:
    const Identifier viewId{"view"};
    const Rectangle<int> messageText{130, 552, 600, 24}, amountText{110, 582, 640, 24};
    APVTS& state;
    Feed& feed;
    Picture& picture;
    std::atomic<int>& selected;
    Learner learner;
    String message{utf8("Écarte une bande pour l’élargir.")};
    std::array<Tab, 3> views{Tab{"Polaire"}, Tab{"Niveau"}, Tab{"X / Y"}};
    MonoMeter meter;
    Bar bar;
    LineSlider amount{""};
    Key solo{"Solo", "M4 14v-2a8 8 0 0 1 16 0v2M4 14h3v6H5a1 1 0 0 1-1-1zM20 14h-3v6h2a1 1 0 0 0 1-1z", false},
        ignore{"Ignorer", "M4.5 12a7.5 7.5 0 1 0 15 0a7.5 7.5 0 1 0 -15 0M6.8 17.2L17.2 6.8", false},
        delta{utf8("Différence"), "M12 5l8 14H4z", false},
        learn{"Auto", "M12 4l1.9 6.1L20 12l-6.1 1.9L12 20l-1.9-6.1L4 12l6.1-1.9z", false};
    std::unique_ptr<APVTS::SliderAttachment> amountLink;
    std::unique_ptr<APVTS::ButtonAttachment> deltaLink;

    void tell(const String& s) {
        if (s == message) return;
        message = s;
        repaint(messageText);
    }
    void refresh() {
        selected = bar.getSelected();
        solo.setToggleState(bar.isSolo(), dontSendNotification);
        ignore.setToggleState(bar.isIgnored(), dontSendNotification);
    }

    void timerCallback() override {
        bool learnt = false;
        feed.read([&](float l, float r) {
            picture.add(l, r);
            learnt |= learner.add(l, r);
        });
        picture.advance(feed.sampleRate);
        meter.update(picture);
        learn.setToggleState(learner.isActive(), dontSendNotification);
        learn.setButtonText(learner.isActive() ? String(roundToInt(learner.getProgress() * 100)) + " %" : String("Auto"));
        if (learnt) {
            bar.setSplits(learner.getSplits());
            tell(utf8("Les coupures sont placées dans les creux du morceau."));
        }
    }
};

class ImagerEditor : public ScaledEditor, private OpenGLRenderer {
public:
    ImagerEditor(AudioProcessor& p, APVTS& s, Feed& f) : ImagerEditor(p, s, f, std::make_shared<Shared>()) {}
    ~ImagerEditor() override { context.detach(); }
    void paint(Graphics&) override {} // the surface is behind everything

private:
    struct Shared { // between the panel and the OpenGL thread
        Picture picture;
        std::atomic<int> selected{0};
    };
    using Value = const std::atomic<float>*;
    const std::shared_ptr<Shared> shared;
    Surface surface;
    std::array<Value, Imager::numSplits> split{};
    std::array<Value, Imager::numBands> width{}, on{}, solo{};
    Value amount;
    OpenGLContext context;

    ImagerEditor(AudioProcessor& p, APVTS& s, Feed& f, std::shared_ptr<Shared> sh)
        : ScaledEditor(p, s, std::make_unique<Panel>(s, f, sh->picture, sh->selected)), shared(sh), amount(s.getRawParameterValue("amount")) {
        for (size_t i = 0; i < split.size(); ++i) split[i] = s.getRawParameterValue("split" + String(i + 1));
        for (size_t i = 0; i < width.size(); ++i) {
            const String n(i + 1);
            width[i] = s.getRawParameterValue("width" + n);
            on[i] = s.getRawParameterValue("on" + n);
            solo[i] = s.getRawParameterValue("solo" + n);
        }
        context.setRenderer(this);
        context.setContinuousRepainting(true);
        context.attachTo(*this);
    }

    void newOpenGLContextCreated() override { surface.create(context); }
    void openGLContextClosing() override { surface.destroy(context); }
    void renderOpenGL() override {
        Surface::Controls c;
        const auto f = Imager::ordered({split[0]->load(), split[1]->load(), split[2]->load()});
        for (size_t i = 0; i < f.size(); ++i) c.split[i] = Spectrum::position(f[i]);
        bool anySolo = false;
        for (auto* v : solo) anySolo |= v->load() > 0.5f;
        for (size_t i = 0; i < width.size(); ++i) {
            c.open[i] = on[i]->load() > 0.5f ? 0.5f + width[i]->load() * amount->load() * 0.00005f : 0.5f;
            c.audible[i] = ! anySolo || solo[i]->load() > 0.5f;
        }
        c.selected = shared->selected;
        c.view = shared->picture.getView();
        const double scale = context.getRenderingScale();
        surface.render(context, roundToInt(scale * getWidth()), roundToInt(scale * getHeight()), shared->picture, c, Panel::getLayout());
    }
};
}
