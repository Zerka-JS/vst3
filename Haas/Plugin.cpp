#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Editor.h"
using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"time", 1}, "Time", NormalisableRange<float>(-Haas::maxDelayMs, Haas::maxDelayMs, 0.1f), 15.0f, "ms"));
    NormalisableRange<float> bass(20, 500, 1);
    bass.setSkewForCentre(100);
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"bass", 1}, "Bass", bass, 120.0f, "Hz"));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"level", 1}, "Late Side Level", NormalisableRange<float>(-12, 12, 0.1f), 0.0f, "dB"));
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"mono", 1}, "Mono", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID{"on", 1}, "Effect", true));
    return l;
}

struct Plugin : AudioProcessor {
    APVTS state{*this, nullptr, "state", layout()};
    Haas haas;
    Loudness loudness;

    Plugin() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo())
                                               .withOutput("Out", AudioChannelSet::stereo())) {}
    Haas::Settings settings() const {
        return {time->load(), bass->load(), level->load(), mono->load() > 0.5f, on->load() > 0.5f};
    }
    // A mono track may open into stereo: that is where the effect is most useful.
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        const auto in = b.getMainInputChannelSet();
        return b.getMainOutputChannelSet() == AudioChannelSet::stereo() && (in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
    }
    void prepareToPlay(double rate, int block) override {
        power = 0;
        window = 1.0f - (float) std::exp(-1.0 / (0.012 * rate));
        haas.prepare(rate, block, settings());
    }
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override {
        ScopedNoDenormals nd;
        if (buffer.getNumChannels() < 2) return;
        if (getTotalNumInputChannels() == 1) buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
        auto *left = buffer.getWritePointer(0), *right = buffer.getWritePointer(1);
        for (int n = 0; n < buffer.getNumSamples(); ++n) {
            const float x = 0.5f * (left[n] + right[n]);
            power += window * (x * x - power);
        }
        if (! std::isfinite(power)) power = 0;
        loudness.rms = std::sqrt(power);
        ++loudness.blocks;
        haas.update(settings());
        haas.process(left, right, buffer.getNumSamples());
    }
    AudioProcessorEditor* createEditor() override { return new ui::HaasEditor(*this, state, loudness); }
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Reka Haas"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return Haas::maxDelayMs * 0.001; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) state.replaceState(ValueTree::fromXml(*x)); }

private:
    std::atomic<float>*time = state.getRawParameterValue("time"), *bass = state.getRawParameterValue("bass"),
        *level = state.getRawParameterValue("level"), *mono = state.getRawParameterValue("mono"), *on = state.getRawParameterValue("on");
    float power = 0, window = 0;
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }
