#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Editor.h"
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    const std::array<const char*, Imager::numBands> bands{"Low", "Low Mid", "High Mid", "High"};
    const Imager::Splits splits{120, 1000, 5000};
    for (int i = 0; i < Imager::numSplits; ++i) {
        NormalisableRange<float> range(Imager::lowestSplit, Imager::highestSplit, 1.0f);
        range.setSkewForCentre(std::sqrt(Imager::lowestSplit * Imager::highestSplit));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{"split" + String(i + 1), 1}, "Split " + String(i + 1), range, splits[(size_t) i], "Hz"));
    }
    for (int i = 0; i < Imager::numBands; ++i) {
        const String name = bands[(size_t) i], n(i + 1);
        l.add(std::make_unique<AudioParameterFloat>(ParameterID{"width" + n, 1}, name + " Width", NormalisableRange<float>(-100, 100, 1), 0.0f, "%"));
        l.add(std::make_unique<AudioParameterBool>(ParameterID{"on" + n, 1}, name + " On", true));
        l.add(std::make_unique<AudioParameterBool>(ParameterID{"solo" + n, 1}, name + " Solo", false));
    }
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"amount", 1}, "Amount", NormalisableRange<float>(0, 100, 1), 100.0f, "%"));
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"delta", 1}, "Delta", false));
    return l;
}

struct Plugin : AudioProcessor {
    APVTS state{*this, nullptr, "state", layout()};
    Imager imager;
    Feed feed;

    Plugin() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo())
                                               .withOutput("Out", AudioChannelSet::stereo())) {
        auto raw = [this](const String& id) { return state.getRawParameterValue(id); };
        for (size_t i = 0; i < split.size(); ++i) split[i] = raw("split" + String(i + 1));
        for (size_t i = 0; i < width.size(); ++i) {
            const String n(i + 1);
            width[i] = raw("width" + n); on[i] = raw("on" + n); solo[i] = raw("solo" + n);
        }
        amount = raw("amount"); delta = raw("delta");
    }
    Imager::Settings settings() const {
        Imager::Settings s;
        for (size_t i = 0; i < split.size(); ++i) s.split[i] = split[i]->load();
        for (size_t i = 0; i < width.size(); ++i) {
            s.width[i] = width[i]->load() * 0.01f;
            s.on[i] = on[i]->load() > 0.5f;
            s.solo[i] = solo[i]->load() > 0.5f;
        }
        s.amount = amount->load() * 0.01f;
        s.delta = delta->load() > 0.5f;
        return s;
    }
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainInputChannelSet() == AudioChannelSet::stereo() && b.getMainOutputChannelSet() == AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate, int block) override {
        feed.sampleRate = rate;
        imager.prepare(rate, block, settings());
    }
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override {
        ScopedNoDenormals nd;
        if (buffer.getNumChannels() < 2) return;
        imager.update(settings());
        imager.process(buffer.getWritePointer(0), buffer.getWritePointer(1), buffer.getNumSamples());
        feed.push(buffer.getReadPointer(0), buffer.getReadPointer(1), buffer.getNumSamples());
    }
    AudioProcessorEditor* createEditor() override { return new ui::ScaledEditor(*this, state, std::make_unique<ui::Panel>(state, feed)); }
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Reka Imager"; }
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

private:
    std::array<std::atomic<float>*, Imager::numSplits> split{};
    std::array<std::atomic<float>*, Imager::numBands> width{}, on{}, solo{};
    std::atomic<float>*amount = nullptr, *delta = nullptr;
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }
