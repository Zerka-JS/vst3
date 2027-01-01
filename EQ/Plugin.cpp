#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Editor.h"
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

struct Plugin : AudioProcessor {
    APVTS state{*this, nullptr, "state", layout()};
    Filter hp, hi, mi, lo;
    dsp::Gain<float> gain;
    Feed feed;
    double sr = 44100;

    Plugin() : AudioProcessor(BusesProperties().withInput("In", AudioChannelSet::stereo())
                                               .withOutput("Out", AudioChannelSet::stereo())) {}
    float val(const char* id) { return state.getRawParameterValue(id)->load(); }
    void update() {
        auto db = [](float d) { return Decibels::decibelsToGain(d); };
        *hp.state = Coefs::makeHighPass(sr, Response::cutAt);
        *hi.state = Coefs::makeHighShelf(sr, Response::highAt, Response::shelfQ, db(val("high")));
        *mi.state = Coefs::makePeakFilter(sr, Response::midAt, Response::midQ, db(val("mid")));
        *lo.state = Coefs::makeLowShelf(sr, Response::lowAt, Response::shelfQ, db(val("low")));
        gain.setGainDecibels(val("gain") - (val("pad") > 0.5f ? 20.0f : 0.0f));
    }
    void prepareToPlay(double rate, int block) override {
        sr = rate; update();
        dsp::ProcessSpec spec{rate, (uint32) block, (uint32) getTotalNumOutputChannels()};
        for (auto* f : {&hp, &hi, &mi, &lo}) f->prepare(spec);
        gain.setRampDurationSeconds(0.02); gain.prepare(spec);
        feed.sampleRate = rate;
    }
    void releaseResources() override {}
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override {
        ScopedNoDenormals nd; update();
        dsp::AudioBlock<float> block(buffer);
        dsp::ProcessContextReplacing<float> ctx(block);
        gain.process(ctx);
        if (val("hpf") > 0.5f) hp.process(ctx);
        hi.process(ctx); mi.process(ctx); lo.process(ctx);
        const int channels = jmin(buffer.getNumChannels(), getTotalNumOutputChannels());
        if (channels > 0) feed.push(buffer.getReadPointer(0), buffer.getReadPointer(channels > 1 ? 1 : 0), buffer.getNumSamples());
    }
    AudioProcessorEditor* createEditor() override { return new ui::EqEditor(*this, state, feed); }
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Reka EQ"; }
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
