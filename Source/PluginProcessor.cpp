#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <vector>

//==============================================================================
TiltshiftAudioProcessor::TiltshiftAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
    , apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
}

TiltshiftAudioProcessor::~TiltshiftAudioProcessor()
{
}

//==============================================================================
const juce::String TiltshiftAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool TiltshiftAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool TiltshiftAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool TiltshiftAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double TiltshiftAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int TiltshiftAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int TiltshiftAudioProcessor::getCurrentProgram()
{
    return 0;
}

void TiltshiftAudioProcessor::setCurrentProgram (int index)
{
}

const juce::String TiltshiftAudioProcessor::getProgramName (int index)
{
    return {};
}

void TiltshiftAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void TiltshiftAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = static_cast<float> (sampleRate);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (getTotalNumOutputChannels());

    for (auto& filt : filters)
    {
        filt.lowShelf.prepare (spec);
        filt.highShelf.prepare (spec);
    }

    updateFilters (1.0f, 1.0f, 120.0f, 1800.0f);
    resetFilters();

    const auto smoothingTime = 0.01; // 10ms transitions
    tiltSmoothed.reset (sampleRate, smoothingTime);
    amountSmoothed.reset (sampleRate, smoothingTime);
    mixSmoothed.reset (sampleRate, smoothingTime);

    auto* tiltParam   = apvts.getRawParameterValue ("TILT");
    auto* amountParam = apvts.getRawParameterValue ("AMOUNT");
    auto* mixParam    = apvts.getRawParameterValue ("MIX");

    tiltSmoothed.setCurrentAndTargetValue (*tiltParam);
    amountSmoothed.setCurrentAndTargetValue (*amountParam);
    mixSmoothed.setCurrentAndTargetValue (*mixParam);

    fifoIndex = 0;
    nextFFTBlockReady = false;
    std::fill (fifo.begin(), fifo.end(), 0.0f);
    std::fill (fftData.begin(), fftData.end(), 0.0f);
}

void TiltshiftAudioProcessor::releaseResources()
{
    resetFilters();
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool TiltshiftAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    // Some plugin hosts, such as certain GarageBand versions, will only
    // load plugins that support stereo bus layouts.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    return true;
  #endif
}
#endif

void TiltshiftAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    auto* tiltParam   = apvts.getRawParameterValue ("TILT");
    auto* amountParam = apvts.getRawParameterValue ("AMOUNT");
    auto* mixParam    = apvts.getRawParameterValue ("MIX");

    tiltSmoothed.setTargetValue (*tiltParam);
    amountSmoothed.setTargetValue (*amountParam);
    mixSmoothed.setTargetValue (*mixParam);

    const auto numSamples = buffer.getNumSamples();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto tiltPercent = tiltSmoothed.getNextValue();
        const auto amountDb    = amountSmoothed.getNextValue();
        const auto mixPercent  = mixSmoothed.getNextValue();

        const auto tiltSigned = (tiltPercent * 0.01f * 2.0f) - 1.0f; // -1..1
        const auto tiltDb     = tiltSigned * amountDb;

        const auto lowGain  = juce::Decibels::decibelsToGain (tiltDb);
        const auto highGain = juce::Decibels::decibelsToGain (-tiltDb);

        // Adaptive pivoting shelves for smoother tilt perception
        const auto tilt01 = tiltPercent * 0.01f; // 0..1
        const auto lowFreq  = juce::jlimit (70.0f, 220.0f, 140.0f + (tiltSigned < 0 ? std::abs (tiltSigned) * 100.0f : 0.0f));
        const auto highFreq = juce::jlimit (1500.0f, 6500.0f, 2100.0f + (tiltSigned > 0 ? tilt01 * 3300.0f : 0.0f));

        updateFilters (lowGain, highGain, lowFreq, highFreq);

        const auto wetMix = juce::jlimit (0.0f, 1.0f, mixPercent * 0.01f);
        const auto dryMix = 1.0f - wetMix;

        for (int channel = 0; channel < totalNumInputChannels; ++channel)
        {
            auto* channelData = buffer.getWritePointer (channel);
            const auto dry = channelData[sample];

            auto wet = filters[(size_t) channel].lowShelf.processSample (dry);
            wet = filters[(size_t) channel].highShelf.processSample (wet);

            const auto mixed = (dry * dryMix) + (wet * wetMix);
            channelData[sample] = mixed;

            if (channel == 0)
                pushNextSampleIntoFifo (mixed);
        }
    }
}

//==============================================================================
bool TiltshiftAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* TiltshiftAudioProcessor::createEditor()
{
    return new TiltshiftAudioProcessorEditor (*this);
}

//==============================================================================
void TiltshiftAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void TiltshiftAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xmlState = getXmlFromBinary (data, sizeInBytes))
        if (xmlState->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TiltshiftAudioProcessor();
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout TiltshiftAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "TILT", 1 },
                                                                   "Tilt",
                                                                   juce::NormalisableRange<float> (0.0f, 100.0f, 0.01f),
                                                                   50.0f,
                                                                   "Percent"));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "AMOUNT", 1 },
                                                                   "Amount",
                                                                   juce::NormalisableRange<float> (0.0f, 24.0f, 0.01f),
                                                                   12.0f,
                                                                   "dB"));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "MIX", 1 },
                                                                   "Dry / Wet",
                                                                   juce::NormalisableRange<float> (0.0f, 100.0f, 0.01f),
                                                                   50.0f,
                                                                   "Percent"));

    return { params.begin(), params.end() };
}

void TiltshiftAudioProcessor::updateFilters (float lowGainLinear, float highGainLinear, float lowFreq, float highFreq) noexcept
{
    auto lowCoeffs  = juce::dsp::IIR::Coefficients<float>::makeLowShelf  (currentSampleRate, lowFreq, 0.7071, lowGainLinear);
    auto highCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighShelf (currentSampleRate, highFreq, 0.7071, highGainLinear);

    for (auto& filt : filters)
    {
        filt.lowShelf.coefficients  = lowCoeffs;
        filt.highShelf.coefficients = highCoeffs;
    }
}

void TiltshiftAudioProcessor::resetFilters()
{
    for (auto& filt : filters)
    {
        filt.lowShelf.reset();
        filt.highShelf.reset();
    }
}

void TiltshiftAudioProcessor::pushNextSampleIntoFifo (float sample) noexcept
{
    fifo[(size_t) fifoIndex++] = sample;

    if (fifoIndex == static_cast<int> (fftSize))
    {
        const juce::SpinLock::ScopedTryLockType lock (fftLock);
        if (lock.isLocked())
        {
            std::copy (fifo.begin(), fifo.end(), fftData.begin());
            nextFFTBlockReady.store (true);
        }

        fifoIndex = 0;
    }
}

bool TiltshiftAudioProcessor::readFftData (std::array<float, fftSize>& target)
{
    if (! nextFFTBlockReady.load())
        return false;

    const juce::SpinLock::ScopedTryLockType lock (fftLock);
    if (! lock.isLocked())
        return false;

    std::copy (fftData.begin(), fftData.begin() + static_cast<long> (fftSize), target.begin());
    nextFFTBlockReady.store (false);
    return true;
}
