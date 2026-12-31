#pragma once
#include "Dial.h"
#include "Feed.h"
#include "Learner.h"
#include "Scope.h"

// Front panel of Reka Imager.
namespace ui {
class Panel : public Component, private Timer {
public:
    static constexpr int panelW = 860, panelH = 645;

    Panel(APVTS& s, Feed& f) : state(s), feed(f), dial(s) {
        for (auto* c : std::initializer_list<Component*>{&scope, &correlation, &dial, &amount, &amountText, &delta, &learn}) addAndMakeVisible(c);
        scope.setBounds(40, 40, 584, 292);
        correlation.setBounds(642, 200, 178, 114);
        dial.setBounds(40, 348, 780, 172);
        amount.setCentrePosition(amountAt);
        amount.setDoubleClickReturnValue(true, 100.0);
        amountText.setBounds(Rectangle<int>(120, 44).withCentre({amountAt.x - 112, amountAt.y}));
        learn.place({350, 566}, 104, 42);
        delta.place({474, 566}, 104, 42);

        const int view = jlimit(0, 2, (int) state.state.getProperty(viewId, 0));
        for (int i = 0; i < 3; ++i) {
            auto& b = views[(size_t) i];
            addAndMakeVisible(b);
            b.place({731, 60 + i * 47}, 124, 37);
            b.setRadioGroupId(1);
            b.setToggleState(i == view, dontSendNotification);
            b.onClick = [this, i] {
                if (! views[(size_t) i].getToggleState()) return;
                state.state.setProperty(viewId, i, nullptr);
                scope.setView((Scope::View) i);
            };
        }
        scope.setView((Scope::View) view);
        learn.onClick = [this] { if (learn.getToggleState()) learner.start(feed.sampleRate); else learner.cancel(); };
        amountLink = std::make_unique<APVTS::SliderAttachment>(state, "amount", amount);
        deltaLink = std::make_unique<APVTS::ButtonAttachment>(state, "delta", delta);
        setSize(panelW, panelH);
        feed.read([](float, float) {}); // whatever was left over from before the editor opened
        startTimerHz(60);
    }

    void paint(Graphics& g) override {
        metal.draw(g, panelW, panelH, [this](Image& i, float s) { render(i, s); });
    }

private:
    const Point<int> amountAt{756, 584};
    const Identifier viewId{"view"};
    APVTS& state;
    Feed& feed;
    Learner learner;
    Artwork metal;
    Scope scope;
    CorrelationMeter correlation;
    Dial dial;
    Knob amount{"Amount", 27, capIvory, false};
    Caption amountText{amount, "AMOUNT", [](double v) { return String(roundToInt(v)) + " %"; }};
    std::array<LampButton, 3> views{LampButton{"POLAR"}, LampButton{"LEVEL"}, LampButton{"X / Y"}};
    LampButton delta{"DELTA"}, learn{"LEARN"};
    std::unique_ptr<APVTS::SliderAttachment> amountLink;
    std::unique_ptr<APVTS::ButtonAttachment> deltaLink;

    void timerCallback() override {
        bool learnt = false;
        feed.read([&](float l, float r) {
            scope.add(l, r);
            correlation.add(l, r);
            learnt |= learner.add(l, r);
        });
        scope.advance();
        if (learner.isActive()) learn.setButtonText(String(roundToInt(learner.getProgress() * 100)) + " %");
        else if (learn.getButtonText() != "LEARN") learn.setButtonText("LEARN");
        if (learnt) {
            dial.setSplits(learner.getSplits());
            learn.setToggleState(false, dontSendNotification);
        }
    }

    void render(Image& img, float s) const {
        renderEnamel(img, s, panelW, panelH);
        Graphics g(img);
        g.addTransform(AffineTransform::scale(s));
        drawScrews(g, panelW, panelH);
        drawBrand(g, "IMAGER", {130, 566});
        std::vector<ScaleMark> marks;
        for (int i = 0; i <= 10; ++i) marks.push_back({(float) i / 10.0f, i % 5 == 0 ? String(i * 10) : String()});
        drawScale(g, amountAt, 33, marks, 13);
        g.setColour(ink);
        g.setFont(font(14.0f, false, 0.05f));
        centredText(g, "CORRELATION", {731, 326});
        centredText(g, "SET SPLITS", {350, 601});
        centredText(g, "HEAR CHANGE", {474, 601});
    }
};
}
