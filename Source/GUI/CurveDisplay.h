#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

class SlewRateProcessor;

// The plug-in's background: the transfer curve over a live waveform of the
// input (amber) and output (blue).
//
//  - Scroll or pinch over it to zoom the waveform in time, from a few seconds
//    down to single samples, to see what the slew stage does to transients.
//    Double-click empty space to zoom back out.
//  - The two handles on the curve can be dragged: up/down sets Top (upper
//    handle) or Bottom (lower handle), left/right sets Input Drive.
//    Hold Shift for fine control, double-click a handle to reset it.
class CurveDisplay : public juce::Component
{
public:
    explicit CurveDisplay (SlewRateProcessor& p);

    void pullData();                          // call from the editor timer
    void setStats (float clipReductionDb, float autoGainDb, bool autoGainOn);
    void setFrozen (bool shouldFreeze) { frozen = shouldFreeze; }
    void setZoomSeconds (double seconds);     // used by the snapshot tool

    void paint (juce::Graphics& g) override;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

private:
    enum class Handle { none, upper, lower };

    juce::Rectangle<float> plotArea() const;
    float scale() const { return (float) getWidth() / 1100.0f; }
    float xOf (float v) const;
    float yOf (float v) const;
    float valueAtX (float px) const;
    float handleInput() const;                 // |input| level where the handles sit
    juce::Point<float> handlePos (Handle h) const;
    Handle hitHandle (juce::Point<float> p) const;
    void zoomBy (double factor);
    double maxWindow() const;
    void setParam (const char* id, float value);

    SlewRateProcessor& proc;

    // Raw sample history (mono mid, base rate)
    static constexpr int historySize = 1 << 19;
    std::vector<float> histIn, histOut;
    juce::int64 written = 0;
    bool frozen = false;
    double windowSamples = 0.0;               // visible time span; 0 = not set yet

    float grDb = 0.0f, agDb = 0.0f;
    bool agOn = false;

    Handle hover = Handle::none, dragging = Handle::none;
    float dragStartAmount = 0.0f;
    juce::Point<float> dragStart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CurveDisplay)
};
