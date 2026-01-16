#pragma once

#include <JuceHeader.h>
#include <vector>
#include "PluginProcessor.h"

//==============================================================================
/**
*/
class SpectrumDisplay : public juce::Component
{
public:
    SpectrumDisplay() = default;

    void setPath (juce::Path newPath)
    {
        spectrumPath = std::move (newPath);
        repaint();
    }

    void paint (juce::Graphics& g) override;

private:
    juce::Path spectrumPath;
};

class TiltshiftAudioProcessorEditor  : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    TiltshiftAudioProcessorEditor (TiltshiftAudioProcessor&);
    ~TiltshiftAudioProcessorEditor() override;

    //==============================================================================
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // This reference is provided as a quick way for your editor to
    // access the processor object that created it.
    TiltshiftAudioProcessor& audioProcessor;

    juce::Slider tiltSlider;
    juce::Slider amountSlider;
    juce::Slider mixSlider;
    juce::Label tiltLabel;
    juce::Label amountLabel;
    juce::Label mixLabel;
    juce::Label infoLabel;

    SpectrumDisplay spectrumDisplay;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> tiltAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;

    juce::dsp::FFT fft { static_cast<int> (TiltshiftAudioProcessor::fftOrder) };
    juce::dsp::WindowingFunction<float> window { TiltshiftAudioProcessor::fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, TiltshiftAudioProcessor::fftSize> fftBuffer {};
    std::array<float, TiltshiftAudioProcessor::fftSize * 2> fftData {};

    void timerCallback() override;
    void updateSpectrumPath();
    juce::Path buildSpectrumPath (const float* magnitudes, size_t numPoints, juce::Rectangle<float> bounds);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TiltshiftAudioProcessorEditor)
};
