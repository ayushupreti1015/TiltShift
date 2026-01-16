#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
TiltshiftAudioProcessorEditor::TiltshiftAudioProcessorEditor (TiltshiftAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    auto& vts = audioProcessor.getValueTreeState();

    auto configureSlider = [] (juce::Slider& slider, double rangeMin, double rangeMax, const juce::String& suffix, const juce::String& tooltip)
    {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 24);
        slider.setRange (rangeMin, rangeMax, 0.01);
        slider.setColour (juce::Slider::thumbColourId, juce::Colour (0xfff97316));
        slider.setColour (juce::Slider::trackColourId, juce::Colour (0xfff97316).darker (0.65f));
        slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff38bdf8));
        slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff0f172a));
        slider.setTextValueSuffix (" " + suffix);
        slider.setPopupDisplayEnabled (true, false, nullptr);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                    juce::MathConstants<float>::pi * 2.75f,
                                    true); // stop at ends (no wrap)
        slider.setTooltip (tooltip);
    };

    configureSlider (tiltSlider,    0.0, 100.0, "%",  "Tilt: balance brightness vs warmth");
    configureSlider (amountSlider,  0.0, 24.0,  "dB", "Amount: shelf depth, stronger tilt contour");
    configureSlider (mixSlider,     0.0, 100.0, "%",  "Dry/Wet: blend original with tilted signal");

    auto configureLabel = [] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        label.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        juce::FontOptions opts (13.0f, juce::Font::plain);
        label.setFont (juce::Font (opts));
    };

    configureLabel (tiltLabel,   "Tilt: brighten highs or warm lows");
    configureLabel (amountLabel, "Amount: shelf depth (dB)");
    configureLabel (mixLabel,    "Dry/Wet: blend original vs tilt");

    infoLabel.setText ("TiltShift - Spectral Tilt Controller", juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::centredLeft);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::whitesmoke);
    infoLabel.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));

    addAndMakeVisible (tiltSlider);
    addAndMakeVisible (amountSlider);
    addAndMakeVisible (mixSlider);
    addAndMakeVisible (tiltLabel);
    addAndMakeVisible (amountLabel);
    addAndMakeVisible (mixLabel);
    addAndMakeVisible (infoLabel);
    addAndMakeVisible (spectrumDisplay);

    tiltAttachment.reset   (new juce::AudioProcessorValueTreeState::SliderAttachment (vts, "TILT", tiltSlider));
    amountAttachment.reset (new juce::AudioProcessorValueTreeState::SliderAttachment (vts, "AMOUNT", amountSlider));
    mixAttachment.reset    (new juce::AudioProcessorValueTreeState::SliderAttachment (vts, "MIX", mixSlider));
    setSize (640, 320);
    startTimerHz (30);
}

TiltshiftAudioProcessorEditor::~TiltshiftAudioProcessorEditor()
{
}

//==============================================================================
void SpectrumDisplay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    juce::ColourGradient bg (juce::Colour (0xff0b0f1a), bounds.getTopLeft(),
                             juce::Colour (0xff0f1626), bounds.getBottomRight(), false);
    g.setGradientFill (bg);
    g.fillRect (bounds);

    g.setColour (juce::Colour (0x22ffffff));
    constexpr int gridLines = 4;
    for (int i = 1; i < gridLines; ++i)
    {
        auto y = juce::jmap ((float) i / (float) gridLines, bounds.getY(), bounds.getBottom());
        g.drawHorizontalLine ((int) y, bounds.getX(), bounds.getRight());
    }
    for (int i = 1; i < 6; ++i)
    {
        auto x = juce::jmap ((float) i / 6.0f, bounds.getX(), bounds.getRight());
        g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
    }

    g.setColour (juce::Colour (0x5538bdf8));
    g.fillPath (spectrumPath);

    g.setColour (juce::Colour (0xff38bdf8));
    g.strokePath (spectrumPath, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void TiltshiftAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient bg (juce::Colour (0xff0b0f17), { 0.0f, 0.0f },
                             juce::Colour (0xff0d111c), { 0.0f, (float) getHeight() }, false);
    g.setGradientFill (bg);
    g.fillAll ();

    // Title drawn via infoLabel for clarity; no extra paint text to avoid overlap
}

void TiltshiftAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();

    auto titleArea = bounds.removeFromTop (40);
    infoLabel.setBounds (titleArea.reduced (12, 0));

    auto controlHeight = 170;
    auto spectrumArea = bounds.removeFromBottom (bounds.getHeight() - controlHeight);
    spectrumDisplay.setBounds (spectrumArea.reduced (14, 10));

    auto controlArea = bounds.reduced (18);

    // Top row: core controls
    auto topRow = controlArea.removeFromTop (140);
    auto columnWidth = topRow.getWidth() / 3;

    auto column = topRow.removeFromLeft (columnWidth);
    auto knobArea = column.removeFromTop (110);
    tiltSlider.setBounds (knobArea.reduced (16));
    tiltLabel.setBounds (column.removeFromTop (24));

    column = topRow.removeFromLeft (columnWidth);
    knobArea = column.removeFromTop (110);
    amountSlider.setBounds (knobArea.reduced (16));
    amountLabel.setBounds (column.removeFromTop (24));

    column = topRow;
    knobArea = column.removeFromTop (110);
    mixSlider.setBounds (knobArea.reduced (16));
    mixLabel.setBounds (column.removeFromTop (24));

    // Gap between rows
    controlArea.removeFromTop (8);
}

void TiltshiftAudioProcessorEditor::timerCallback()
{
    updateSpectrumPath();
}

void TiltshiftAudioProcessorEditor::updateSpectrumPath()
{
    if (! audioProcessor.readFftData (fftBuffer))
        return;

    std::fill (fftData.begin(), fftData.end(), 0.0f);
    for (size_t i = 0; i < TiltshiftAudioProcessor::fftSize; ++i)
        fftData[i] = fftBuffer[i];

    window.multiplyWithWindowingTable (fftData.data(), static_cast<int> (TiltshiftAudioProcessor::fftSize));
    fft.performRealOnlyForwardTransform (fftData.data());

    // Magnitude for bins 0..(N/2)
    const auto numBins = TiltshiftAudioProcessor::fftSize / 2;
    std::vector<float> magnitudes (numBins);

    for (size_t i = 0; i < numBins; ++i)
    {
        auto real = fftData[i * 2];
        auto imag = fftData[i * 2 + 1];
        auto mag = std::sqrt (real * real + imag * imag);
        auto dB = juce::Decibels::gainToDecibels (mag / static_cast<float> (TiltshiftAudioProcessor::fftSize), -120.0f);
        magnitudes[i] = juce::jmap (juce::jlimit (-80.0f, 6.0f, dB), -80.0f, 6.0f, 0.0f, 1.0f);
    }

    auto path = buildSpectrumPath (magnitudes.data(), magnitudes.size(), spectrumDisplay.getLocalBounds().toFloat());
    spectrumDisplay.setPath (path);
}

juce::Path TiltshiftAudioProcessorEditor::buildSpectrumPath (const float* magnitudes, size_t numPoints, juce::Rectangle<float> bounds)
{
    juce::Path p;
    if (numPoints == 0)
        return p;

    auto left = bounds.getX();
    auto top = bounds.getY();
    auto width = bounds.getWidth();
    auto height = bounds.getHeight();

    p.startNewSubPath (left, top + height);

    for (size_t i = 0; i < numPoints; ++i)
    {
        auto normX = static_cast<float> (i) / static_cast<float> (numPoints - 1);
        auto normY = 1.0f - magnitudes[i];

        auto x = left + (normX * width);
        auto y = top + (normY * height);
        p.lineTo (x, y);
    }

    p.lineTo (left + width, top + height);
    p.closeSubPath();
    return p;
}
