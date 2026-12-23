#pragma once

#include "PluginProcessor.h"
#include "GUI/LookAndFeel.h"
#include "GUI/Knob.h"
#include "GUI/GlassPanel.h"
#include "GUI/CurveDisplay.h"
#include "GUI/OutputMeter.h"

// The display fills the whole window. Glass panels float over it and can be
// tucked away: Input to the left, Output to the right, Slew / Colour / Clip
// down to their title strips. Which panels are tucked is saved with the session.
class SlewRateEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SlewRateEditor (SlewRateProcessor&);
    ~SlewRateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Tucks or shows every panel (used by the snapshot tool).
    void setAllPanelsCollapsed (bool collapsed);
    void setDisplayZoomSeconds (double seconds) { display.setZoomSeconds (seconds); }

private:
    void timerCallback() override;
    float scale() const { return (float) getWidth() / baseW; }
    juce::Rectangle<int> scaled (juce::Rectangle<float> r) const;
    juce::Rectangle<int> panelBounds (const GlassPanel&) const;
    void layoutPanels (bool animate);
    void togglePanel (GlassPanel&);
    juce::Identifier stateKey (const GlassPanel&) const;

    static constexpr float baseW = 1100.0f, baseH = 640.0f;

    SlewRateProcessor& proc;
    SlewLookAndFeel lnf;

    CurveDisplay display;

    GlassPanel inputPanel  { "INPUT",  Palette::neutral, 0.0f,  GlassPanel::Side::left };
    GlassPanel outputPanel { "OUTPUT", Palette::neutral, 0.0f,  GlassPanel::Side::right };
    GlassPanel slewPanel   { "SLEW",   Palette::green,   0.06f, GlassPanel::Side::bottom };
    GlassPanel colourPanel { "COLOUR", Palette::blue,    0.06f, GlassPanel::Side::bottom };
    GlassPanel clipPanel   { "CLIP",   Palette::red,     0.06f, GlassPanel::Side::bottom };

    Knob slewAmt, slewAsym, slewKnee,
         top, bottom, lowLevel, peak, hardness,
         mix, clipDrive, ceiling, softness;
    GainSlider inDrive, outGain;

    juce::ComboBox osBox;
    FreezeButton freezeBtn;
    juce::ToggleButton autoGainBtn { "AUTO GAIN" }, deltaBtn { "DELTA" }, bypassBtn { "BYPASS" },
                       strictBtn { "STRICT CEILING" };

    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    std::unique_ptr<ComboAtt>  osAtt;
    std::unique_ptr<ButtonAtt> autoGainAtt, deltaAtt, bypassAtt, strictAtt;

    Meter inMeter;
    OutputMeter outMeter;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlewRateEditor)
};
