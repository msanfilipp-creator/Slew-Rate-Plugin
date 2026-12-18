#pragma once

#include "PluginProcessor.h"
#include "GUI/LookAndFeel.h"
#include "GUI/Knob.h"
#include "GUI/CurveDisplay.h"

class SlewRateEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SlewRateEditor (SlewRateProcessor&);
    ~SlewRateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<int> scaled (float x, float y, float w, float h) const;
    void drawPanel (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title) const;

    static constexpr float baseW = 1100.0f, baseH = 640.0f;

    SlewRateProcessor& proc;
    SlewLookAndFeel lnf;

    Knob inDrive, slewAmt, slewAsym, slewKnee,
         top, bottom, lowLevel, peak, hardness,
         mix, outGain, clipDrive, ceiling, softness;

    juce::ComboBox osBox;
    juce::ToggleButton autoGainBtn { "AUTO GAIN" }, deltaBtn { "DELTA" }, bypassBtn { "BYPASS" };

    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<ComboAtt>  osAtt;
    std::unique_ptr<ButtonAtt> autoGainAtt, deltaAtt, bypassAtt;

    CurveDisplay display;
    Meter inMeter, outMeter;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlewRateEditor)
};
