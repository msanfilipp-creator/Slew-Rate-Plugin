#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>
#include "../VisFifo.h"

class SlewRateProcessor;

// Transfer curve (input -> output) drawn over a live scrolling waveform of
// the input (teal) and output (rose). Both share the same linear amplitude
// scale, so you can see where the signal sits on the curve as it plays.
class CurveDisplay : public juce::Component
{
public:
    explicit CurveDisplay (SlewRateProcessor& p);

    void pullData();                         // call from the editor timer
    void setStats (float clipReductionDb, float autoGainDb, bool autoGainOn);

    void paint (juce::Graphics& g) override;

private:
    SlewRateProcessor& proc;

    static constexpr int historySize = 1024;
    static constexpr int visibleColumns = 400;
    std::vector<VisColumn> history;
    int writePos = 0;

    float grDb = 0.0f, agDb = 0.0f;
    bool agOn = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CurveDisplay)
};
