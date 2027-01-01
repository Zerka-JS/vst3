#pragma once
#include "ScaledEditor.h"
#include <ModernData.h>

// Typeface, colours and controls of the modern windows.
namespace ui {
const Colour white{0xfff3f5f7}, dim{0xffa9b2bb};

inline Font sans(float size, bool light = false) {
    static const auto thin = Typeface::createSystemTypefaceFor(ModernData::HankenGroteskLight_ttf, ModernData::HankenGroteskLight_ttfSize);
    static const auto medium = Typeface::createSystemTypefaceFor(ModernData::HankenGroteskMedium_ttf, ModernData::HankenGroteskMedium_ttfSize);
    return Font(FontOptions(light ? thin : medium).withPointHeight(size));
}
inline String utf8(const char* s) { return String(CharPointer_UTF8(s)); }

// A round thumb on a thin line, with its name and setting above if it has any.
class LineSlider : public Slider {
public:
    explicit LineSlider(const String& label, float originToUse = 0, std::function<String(double)> formatToUse = {})
        : Slider(LinearHorizontal, NoTextBox), origin(originToUse), format(std::move(formatToUse)) {
        setName(label);
        setSliderSnapsToMousePosition(false);
    }
    void paint(Graphics& g) override {
        const float w = (float) getWidth(), y = (float) getHeight() - 22, x = 10 + (w - 20) * (float) valueToProportionOfLength(getValue());
        g.setColour(white);
        g.setFont(sans(15));
        g.drawText(getName(), getLocalBounds().removeFromTop(32), Justification::centredLeft, false);
        if (format) g.drawText(format(getValue()), getLocalBounds().removeFromTop(32), Justification::centredRight, false);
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

// An icon with its name under it. Once on, the icon fills up or, for shapes that cannot, the key does.
class Key : public Button {
public:
    Key(const String& label, const char* icon, bool fillsIcon = true) : Button(label), shape(Drawable::parseSVGPath(icon)), solid(fillsIcon) {}
    void paintButton(Graphics& g, bool over, bool) override {
        const bool on = getToggleState();
        const auto move = AffineTransform::translation((float) getWidth() * 0.5f - 12, 8);
        if (on && ! solid) {
            g.setColour(Colours::white.withAlpha(0.09f));
            g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(3, 0), 14);
        }
        g.setColour(on || over ? Colours::white : dim);
        if (on && solid) g.fillPath(shape, move);
        g.strokePath(shape, PathStrokeType(1.7f, PathStrokeType::curved, PathStrokeType::rounded), move);
        g.setFont(sans(14));
        g.drawText(getButtonText(), getLocalBounds().withTop(36).withHeight(20), Justification::centred, false);
    }
private:
    const Path shape;
    const bool solid;
};
}
