// PhaseTestSynth: 8-voice juce::Synthesiser, naive saw + ADSR + one-pole lowpass, params gain/cutoff.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

namespace
{
struct SawSound final : juce::SynthesiserSound
{
    bool appliesToNote (int) override { return true; }
    bool appliesToChannel (int) override { return true; }
};

struct SawVoice final : juce::SynthesiserVoice
{
    SawVoice (std::atomic<float>& g, std::atomic<float>& c) : gain (g), cutoff (c)
    {
        adsrParams = { 0.005f, 0.15f, 0.6f, 0.25f };
    }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<SawSound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        inc = juce::MidiMessage::getMidiNoteInHertz (note) / getSampleRate();
        level = velocity;
        adsr.setSampleRate (getSampleRate());
        adsr.setParameters (adsrParams);
        adsr.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
            adsr.noteOff();
        else
        {
            adsr.reset();
            clearCurrentNote();
        }
    }

    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    using juce::SynthesiserVoice::renderNextBlock;
    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! isVoiceActive())
            return;
        const float g = gain.load (std::memory_order_relaxed) * level * 0.3f;
        const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff.load (std::memory_order_relaxed)
                                         / (float) getSampleRate());
        for (int i = start; i < start + num; ++i)
        {
            const float saw = (float) (2.0 * phase - 1.0);
            phase += inc;
            if (phase >= 1.0)
                phase -= 1.0;
            lp += a * (saw - lp);
            const float s = lp * adsr.getNextSample() * g;
            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.addSample (ch, i, s);
            if (! adsr.isActive())
            {
                clearCurrentNote();
                break;
            }
        }
    }

    std::atomic<float>& gain;
    std::atomic<float>& cutoff;
    juce::ADSR adsr;
    juce::ADSR::Parameters adsrParams;
    double phase = 0, inc = 0;
    float level = 0, lp = 0;
};

class TestSynthProcessor final : public juce::AudioProcessor
{
public:
    TestSynthProcessor()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          state (*this, nullptr, "PhaseTestSynth",
                 { std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Gain",
                                                                juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f),
                   std::make_unique<juce::AudioParameterFloat> (
                       juce::ParameterID { "cutoff", 1 }, "Cutoff",
                       juce::NormalisableRange<float> (40.0f, 18000.0f, 0.0f, 0.3f), 4000.0f) })
    {
        gain = state.getRawParameterValue ("gain");
        cutoff = state.getRawParameterValue ("cutoff");
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new SawVoice (*gain, *cutoff));
        synth.addSound (new SawSound());
    }

    const juce::String getName() const override { return "PhaseTestSynth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.25; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto out = l.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
    }

    void prepareToPlay (double sr, int) override { synth.setCurrentPlaybackSampleRate (sr); }
    void releaseResources() override {}

    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
    }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = state.copyState().createXml())
            copyXmlToBinary (*xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            state.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* gain = nullptr;
    std::atomic<float>* cutoff = nullptr;
    juce::Synthesiser synth;
};
} // namespace

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestSynthProcessor(); }
