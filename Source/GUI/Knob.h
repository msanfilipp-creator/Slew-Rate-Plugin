#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookAndFeel.h"

// Rotary control with its name above and a black value readout below,
// in the style of the RA / Europa front panels.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID,
          const juce::String& displayName, bool bipolar = false)
        : param (state.getParameter (paramID)),
          name (displayName),
          attachment (state, paramID, slider)
    {
        jassert (param != nullptr);

        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                    juce::MathConstants<float>::pi * 2.8f, true);
        slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        slider.setMouseDragSensitivity (220);
        slider.getProperties().set ("bipolar", bipolar);
        slider.onValueChange = [this] { repaint (valueArea); };
        slider.setTooltip (displayName);
        addAndMakeVisible (slider);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Palette::cream);
        g.setFont (uiFont ((float) nameArea.getHeight() * 0.62f, true));
        g.drawFittedText (name.toUpperCase(), nameArea, juce::Justification::centred, 1, 0.8f);

        auto box = valueArea.toFloat().reduced ((float) valueArea.getWidth() * 0.06f, 1.0f);
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (box, 2.0f);
        g.setColour (Palette::panelEdge);
        g.drawRoundedRectangle (box, 2.0f, 1.0f);

        const auto text = param->getText (param->convertTo0to1 ((float) slider.getValue()), 0);
        g.setColour (juce::Colours::white);
        g.setFont (uiFont (box.getHeight() * 0.56f, true));
        g.drawFittedText (text, box.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        nameArea  = r.removeFromTop (juce::roundToInt ((float) r.getHeight() * 0.13f));
        valueArea = r.removeFromBottom (juce::roundToInt ((float) getHeight() * 0.15f));
        slider.setBounds (r.reduced (0, 2));
    }

private:
    juce::RangedAudioParameter* param;
    juce::String name;
    juce::Slider slider;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    juce::Rectangle<int> nameArea, valueArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};

// Vertical peak meter, -48..+3 dBFS.
class Meter : public juce::Component
{
public:
    void setLevel (float linearPeak)
    {
        const float db = juce::Decibels::gainToDecibels (linearPeak, -60.0f);
        level = db > level ? db : juce::jmax (-60.0f, level - 1.2f);
        if (db > hold || --holdFrames <= 0) { hold = db; holdFrames = 45; }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (r, 2.0f);

        auto toY = [&] (float db) { return juce::jmap (juce::jlimit (-48.0f, 3.0f, db), -48.0f, 3.0f, r.getBottom() - 2.0f, r.getY() + 2.0f); };

        auto bar = r.reduced (2.0f).withTop (toY (level));
        juce::ColourGradient grad (Palette::teal, 0, toY (-48.0f), juce::Colour (0xffff4b4b), 0, toY (3.0f), false);
        grad.addColour (0.75, Palette::amber);
        g.setGradientFill (grad);
        g.fillRect (bar);

        g.setColour (Palette::cream);
        g.fillRect (r.getX() + 2.0f, toY (hold) - 1.0f, r.getWidth() - 4.0f, 1.5f);

        g.setColour (juce::Colours::white.withAlpha (0.25f));
        for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f })
            g.fillRect (r.getX(), toY (db), 3.0f, 1.0f);
    }

private:
    float level = -60.0f, hold = -60.0f;
    int holdFrames = 0;
};
