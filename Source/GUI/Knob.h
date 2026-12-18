#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LookAndFeel.h"

// Flat rotary control: name above, knob, and the value as plain text below. Double-click resets to the default.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID,
          const juce::String& displayName, juce::Colour sectionColour, bool bipolar = false)
        : param (state.getParameter (paramID)),
          name (displayName),
          accent (sectionColour),
          attachment (state, paramID, slider)
    {
        jassert (param != nullptr);

        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                    juce::MathConstants<float>::pi * 2.75f, true);
        slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        slider.setMouseDragSensitivity (220);
        slider.getProperties().set ("bipolar", bipolar);
        slider.getProperties().set ("accent", (juce::int64) accent.getARGB());
        slider.onValueChange = [this] { repaint (valueArea); };
        slider.setTooltip (displayName);
        addAndMakeVisible (slider);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Palette::textMuted);
        g.setFont (uiFont ((float) nameArea.getHeight() * 0.72f, true));
        g.drawFittedText (name.toUpperCase(), nameArea, juce::Justification::centred, 1, 0.8f);

        auto box = valueArea.toFloat().reduced ((float) valueArea.getWidth() * 0.1f, 0.5f);
        const auto text = param->getText (param->convertTo0to1 ((float) slider.getValue()), 0);
        g.setColour (Palette::text);
        g.setFont (uiFont (box.getHeight() * 0.56f, true));
        g.drawFittedText (text, box.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }

    void resized() override
    {
        // Name, knob and value are stacked tightly and centred vertically.
        const auto b      = getLocalBounds();
        const int  nameH  = juce::roundToInt ((float) b.getWidth() * 0.17f);
        const int  valueH = juce::roundToInt ((float) b.getWidth() * 0.24f);
        const int  gap    = juce::roundToInt ((float) b.getWidth() * 0.04f);
        const int  knob   = juce::jmin (b.getWidth(), b.getHeight() - nameH - valueH - 2 * gap);
        const int  total  = nameH + gap + knob + gap + valueH;

        auto r = b.withSizeKeepingCentre (b.getWidth(), total);
        nameArea  = r.removeFromTop (nameH);
        r.removeFromTop (gap);
        slider.setBounds (r.removeFromTop (knob).withSizeKeepingCentre (knob, knob));
        r.removeFromTop (gap);
        valueArea = r.removeFromTop (valueH);
    }

private:
    juce::RangedAudioParameter* param;
    juce::String name;
    juce::Colour accent;
    juce::Slider slider;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    juce::Rectangle<int> nameArea, valueArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};

// Vertical fader with 0 dB in the middle; the value sits underneath.
// Double-click resets to the default.
class GainSlider : public juce::Component
{
public:
    GainSlider (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, juce::Colour colour)
        : param (state.getParameter (paramID)), attachment (state, paramID, slider)
    {
        jassert (param != nullptr);
        slider.setSliderStyle (juce::Slider::LinearVertical);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
        slider.setVelocityBasedMode (false);
        slider.getProperties().set ("accent", (juce::int64) colour.getARGB());
        slider.onValueChange = [this] { repaint (valueArea); };
        slider.setTooltip (param->getName (64));
        addAndMakeVisible (slider);
    }

    void paint (juce::Graphics& g) override
    {
        const auto text = param->getText (param->convertTo0to1 ((float) slider.getValue()), 0);
        g.setColour (Palette::text);
        g.setFont (uiFont ((float) valueArea.getHeight() * 0.62f, true));
        g.drawFittedText (text, valueArea, juce::Justification::centred, 1, 0.6f);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        valueArea = b.removeFromBottom (juce::roundToInt ((float) b.getWidth() * 0.42f));
        slider.setBounds (b);
    }

private:
    juce::RangedAudioParameter* param;
    juce::Slider slider;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    juce::Rectangle<int> valueArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainSlider)
};

// Slim vertical peak meter, -48..+3 dBFS.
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
        const float rad = r.getWidth() * 0.5f;
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);

        auto toY = [&] (float db) { return juce::jmap (juce::jlimit (-48.0f, 3.0f, db), -48.0f, 3.0f, r.getBottom() - 2.0f, r.getY() + 2.0f); };

        if (level > -48.0f)
        {
            auto bar = r.reduced (2.0f).withTop (toY (level));
            juce::ColourGradient grad (Palette::green, 0, toY (-48.0f), Palette::red, 0, toY (3.0f), false);
            grad.addColour (0.8, Palette::amber);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar, (r.getWidth() - 4.0f) * 0.5f);
        }

        if (hold > -48.0f)
        {
            g.setColour (Palette::text);
            g.fillRect (r.getX() + 2.0f, toY (hold) - 1.0f, r.getWidth() - 4.0f, 1.5f);
        }
    }

private:
    float level = -60.0f, hold = -60.0f;
    int holdFrames = 0;
};
