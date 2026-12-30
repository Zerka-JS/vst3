#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;
using APVTS = AudioProcessorValueTreeState;
using Coefs = dsp::IIR::ArrayCoefficients<float>;
using Filter = dsp::ProcessorDuplicator<dsp::IIR::Filter<float>, dsp::IIR::Coefficients<float>>;

static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto f = [&](const char* id, const char* name, float r) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{id,1}, name, NormalisableRange<float>(-r, r, 0.1f), 0.0f)); };
    f("gain","Gain",24); f("high","High",15); f("mid","Mid",15); f("low","Low",15);
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"pad",1}, "PAD -20 dB", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"hpf",1}, "HPF 80 Hz", false));
    return l;
}

struct Look : LookAndFeel_V4 {
    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override {
        Point<float> c(x + w * 0.5f, y + h * 0.5f);
        float r = jmin(w, h) * 0.5f - 12.0f;
        g.setColour(Colours::grey);
        for (int i = 0; i <= 10; ++i)
            g.fillEllipse(Rectangle<float>(3, 3).withCentre(c.getPointOnCircumference(r + 8, a0 + (a1 - a0) * i / 10)));
        g.setColour(Colour(0xff0a0a14)); g.fillEllipse(Rectangle<float>(r * 2, r * 2).withCentre(c));
        bool white = s.getName() == "gain";
        g.setColour(white ? Colour(0xffd2d2d8) : Colour(0xff2e52d1));
        g.fillEllipse(Rectangle<float>(r * 2 - 14, r * 2 - 14).withCentre(c));
        g.setColour(white ? Colours::black : Colours::white);
        g.drawLine({c, c.getPointOnCircumference(r - 8, a0 + (a1 - a0) * pos)}, 3.5f);
    }
    void drawToggleButton(Graphics& g, ToggleButton& b, bool, bool) override {
        bool on = b.getToggleState();
        g.setColour(on ? Colour(0xfff2d90d) : Colour(0xff242633));
        g.fillRoundedRectangle(b.getLocalBounds().toFloat(), 5.0f);
        g.setColour(on ? Colours::black : Colours::white);
        g.setFont(FontOptions(24.0f, Font::bold));
        g.drawText(b.getButtonText(), b.getLocalBounds(), Justification::centred);
    }
};

struct Editor : AudioProcessorEditor {
    Look look;
    Slider k[4];
    ToggleButton pad{"PAD"}, hpf{"80Hz"};
    std::unique_ptr<APVTS::SliderAttachment> ka[4];
    std::unique_ptr<APVTS::ButtonAttachment> pa, ha;

    Editor(AudioProcessor& p, APVTS& s) : AudioProcessorEditor(p) {
        const char* ids[] = {"gain","high","mid","low"};
        const Point<int> pos[] = {{108,105},{75,246},{201,246},{324,246}};
        for (int i = 0; i < 4; ++i) {
            k[i].setName(ids[i]);
            k[i].setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
            k[i].setTextBoxStyle(Slider::NoTextBox, true, 0, 0);
            k[i].setPopupDisplayEnabled(true, false, this);
            k[i].setLookAndFeel(&look);
            addAndMakeVisible(k[i]);
            k[i].setBounds(Rectangle<int>(96, 96).withCentre(pos[i]));
            ka[i] = std::make_unique<APVTS::SliderAttachment>(s, ids[i], k[i]);
            k[i].setDoubleClickReturnValue(true, 0.0);
        }
        for (auto* b : {&pad, &hpf}) { b->setLookAndFeel(&look); addAndMakeVisible(b); }
        pad.setBounds(213, 33, 156, 48); hpf.setBounds(213, 93, 156, 48);
        pa = std::make_unique<APVTS::ButtonAttachment>(s, "pad", pad);
        ha = std::make_unique<APVTS::ButtonAttachment>(s, "hpf", hpf);
        setSize(378, 303);
    }
    ~Editor() override { for (auto& s : k) s.setLookAndFeel(nullptr); pad.setLookAndFeel(nullptr); hpf.setLookAndFeel(nullptr); }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff1f1c30));
        g.setColour(Colours::white); g.setFont(FontOptions(26.0f, Font::bold));
        auto t = [&](const char* s, int x, int y) { g.drawText(s, x - 50, y - 15, 100, 30, Justification::centred); };
        t("GAIN",108,30); t("HIGH",75,180); t("MID",201,180); t("LOW",324,180);
    }
};

struct Plugin : AudioProcessor {
    APVTS state{*this, nullptr, "state", layout()};
    Filter hp, hi, mi, lo;
    dsp::Gain<float> gain;
    double sr = 44100;

    Plugin() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo())
                                               .withOutput("Out", AudioChannelSet::stereo())) {}
    float val(const char* id) { return state.getRawParameterValue(id)->load(); }
    void update() {
        auto db = [](float d) { return Decibels::decibelsToGain(d); };
        *hp.state = Coefs::makeHighPass(sr, 80.0f);
        *hi.state = Coefs::makeHighShelf(sr, 8000.0f, 0.707f, db(val("high")));
        *mi.state = Coefs::makePeakFilter(sr, 1000.0f, 0.8f, db(val("mid")));
        *lo.state = Coefs::makeLowShelf(sr, 100.0f, 0.707f, db(val("low")));
        gain.setGainDecibels(val("gain") - (val("pad") > 0.5f ? 20.0f : 0.0f));
    }
    void prepareToPlay(double rate, int block) override {
        sr = rate; update();
        dsp::ProcessSpec spec{rate, (uint32) block, (uint32) getTotalNumOutputChannels()};
        for (auto* f : {&hp, &hi, &mi, &lo}) f->prepare(spec);
        gain.setRampDurationSeconds(0.02); gain.prepare(spec);
    }
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override {
        ScopedNoDenormals nd; update();
        dsp::AudioBlock<float> block(buffer);
        dsp::ProcessContextReplacing<float> ctx(block);
        gain.process(ctx);
        if (val("hpf") > 0.5f) hp.process(ctx);
        hi.process(ctx); mi.process(ctx); lo.process(ctx);
    }
    AudioProcessorEditor* createEditor() override { return new Editor(*this, state); }
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Reka Channel"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) state.replaceState(ValueTree::fromXml(*x)); }
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }
