#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace ui {
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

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
    void paint(Graphics& g) override { g.fillAll(Colour(0xff3a4751)); }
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
