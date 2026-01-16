#pragma once

#include <JuceHeader.h>
#include <array>

//==============================================================================
/**
*/
class TiltshiftAudioProcessor  : public juce::AudioProcessor
{
public:
    //==============================================================================
    TiltshiftAudioProcessor();
    ~TiltshiftAudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    //==============================================================================
    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    //==============================================================================
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }

    // FFT data made available to the editor
    static constexpr size_t fftOrder = 11;                   // 2048-point FFT
    static constexpr size_t fftSize  = 1u << fftOrder;
    bool readFftData (std::array<float, fftSize>& target);

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    APVTS apvts;
    APVTS::ParameterLayout createParameterLayout();

    struct TiltFilters
    {
        juce::dsp::IIR::Filter<float> lowShelf;
        juce::dsp::IIR::Filter<float> highShelf;
    };

    std::array<TiltFilters, 2> filters;
    float currentSampleRate = 44100.0f;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> tiltSmoothed;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> amountSmoothed;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmoothed;

    // FFT capture for spectrum display
    juce::dsp::FFT fft { static_cast<int> (fftOrder) };
    std::array<float, fftSize> fifo {};
    std::array<float, fftSize> fftData {};
    int fifoIndex = 0;
    std::atomic<bool> nextFFTBlockReady { false };
    juce::SpinLock fftLock;

    void pushNextSampleIntoFifo (float sample) noexcept;
    void updateFilters (float lowGainLinear, float highGainLinear, float lowFreq, float highFreq) noexcept;
    void resetFilters();

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TiltshiftAudioProcessor)
};
