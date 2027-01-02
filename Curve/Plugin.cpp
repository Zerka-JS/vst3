#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Editor.h"
#include "Equaliser.h"
using namespace juce;

struct Plugin : AudioProcessor, private AudioProcessorValueTreeState::Listener, private AsyncUpdater {
    AudioProcessorValueTreeState state{*this, nullptr, "state", Bank::getLayout()};
    Bank bank{state};
    Equaliser equaliser{[this] { return bank.read(); }};
    SmoothedValue<float> pad;
    Feed feed;

    Plugin() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo())
                                               .withOutput("Out", AudioChannelSet::stereo())) {
        state.addParameterListener("phase", this);
    }
    ~Plugin() override {
        state.removeParameterListener("phase", this);
        cancelPendingUpdate();
    }
    float getPad() const { return bank.isPadOn() ? 0.1f : 1.0f; }
    void prepareToPlay(double rate, int) override {
        equaliser.prepare(rate);
        pad.reset(rate, 0.02);
        pad.setCurrentAndTargetValue(getPad());
        feed.sampleRate = rate;
        handleAsyncUpdate();
    }
    void releaseResources() override { equaliser.release(); }
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        return l.getMainInputChannelSet() == AudioChannelSet::stereo() && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
    }
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override { process(buffer, false); }
    void processBlockBypassed(AudioBuffer<float>& buffer, MidiBuffer&) override { process(buffer, true); }
    void process(AudioBuffer<float>& buffer, bool bypassed) {
        ScopedNoDenormals nd;
        const int n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0) return;
        float *l = buffer.getWritePointer(0), *r = buffer.getWritePointer(1);
        equaliser.passDry(l, r, n, bypassed);
        if (! bypassed) {
            pad.setTargetValue(getPad());
            pad.applyGain(buffer, n);
            equaliser.process(l, r, n, ! isNonRealtime());
        }
        feed.push(l, r, n);
    }
    // the host is told from the message thread that the sound now comes later, or sooner
    void parameterChanged(const String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { setLatencySamples(equaliser.getLatency(bank.read().phase)); }

    AudioProcessorEditor* createEditor() override { return new ui::CurveEditor(*this, state, bank, feed); }
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Reka Curve"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) state.replaceState(ValueTree::fromXml(*x)); }
};
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Plugin(); }
