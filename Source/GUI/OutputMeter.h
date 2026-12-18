#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookAndFeel.h"

// Large output meter in the style of a mastering limiter:
//   - a red gain-reduction bar hanging down from 0 dB,
//   - left and right output level bars with peak-hold lines,
//   - a dB scale, and a dashed marker at the clip ceiling,
//   - readouts on top for the highest output peak and the most gain reduction.
// Click the meter to reset the readouts.
class OutputMeter : public juce::Component
{
public:
    // Call once per UI frame. Peaks are linear; reduction is in dB (<= 0).
    void update (float peakL, float peakR, float reductionDb, float ceilingGain)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const float db = juce::Decibels::gainToDecibels (ch == 0 ? peakL : peakR, floorDb - 12.0f);
            level[ch] = db > level[ch] ? db : juce::jmax (floorDb - 12.0f, level[ch] - 0.7f);
            if (db > hold[ch] || --holdFrames[ch] <= 0) { hold[ch] = db; holdFrames[ch] = 60; }
            maxPeak = juce::jmax (maxPeak, db);
        }

        reductionDb = juce::jmin (0.0f, reductionDb);
        gr = reductionDb < gr ? reductionDb : juce::jmin (0.0f, gr + 0.2f);
        if (reductionDb < grHold || --grHoldFrames <= 0) { grHold = reductionDb; grHoldFrames = 60; }
        maxGr = juce::jmin (maxGr, reductionDb);

        ceilingDb = juce::Decibels::gainToDecibels (ceilingGain, floorDb);
        repaint();
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        maxPeak = -100.0f;
        maxGr = 0.0f;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const float s = b.getHeight() / 304.0f;

        // ---- readouts
        auto head = b.removeFromTop (34.0f * s);
        auto peakBox = head.removeFromLeft (head.getWidth() * 0.5f);
        auto readout = [&] (juce::Rectangle<float> r, const juce::String& label, const juce::String& value, juce::Colour c)
        {
            g.setColour (Palette::textMuted);
            g.setFont (uiFont (9.5f * s, true));
            g.drawText (label, r.removeFromTop (13.0f * s), juce::Justification::centred);
            g.setColour (c);
            g.setFont (uiFont (14.0f * s, true));
            g.drawText (value, r, juce::Justification::centred);
        };
        readout (peakBox, "PEAK", maxPeak <= -99.0f ? juce::String ("-inf") : juce::String (maxPeak, 1),
                 maxPeak > ceilingDb + 0.05f ? Palette::red : Palette::text);
        readout (head, "GR", maxGr > -0.05f ? juce::String ("0.0") : juce::String (maxGr, 1),
                 maxGr < -0.05f ? Palette::red : Palette::text);

        b.removeFromTop (6.0f * s);
        b.removeFromBottom (16.0f * s); // channel labels

        // ---- columns: GR | L | R | scale
        const float gap = 4.0f * s, scaleW = 24.0f * s;
        const float barW = (b.getWidth() - scaleW - 3.0f * gap - 1.0f * s) / 3.0f;
        auto grCol = b.removeFromLeft (barW);
        b.removeFromLeft (gap + 1.0f * s);
        auto lCol = b.removeFromLeft (barW);
        b.removeFromLeft (gap);
        auto rCol = b.removeFromLeft (barW);
        b.removeFromLeft (4.0f * s);
        auto scaleCol = b;

        auto toY = [&] (float db)
        {
            return juce::jmap (juce::jlimit (floorDb, topDb, db), floorDb, topDb, lCol.getBottom(), lCol.getY());
        };

        auto well = [&] (juce::Rectangle<float> r)
        {
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            g.fillRoundedRectangle (r, 3.0f * s);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f * s, 1.0f);
        };
        for (auto r : { grCol, lCol, rCol })
            well (r);

        // Scale ticks across all three bars, labels to the right.
        g.setFont (uiFont (9.5f * s, false));
        for (float db : { 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f, -24.0f, -30.0f, -36.0f, -48.0f })
        {
            const float y = toY (db);
            g.setColour (juce::Colours::white.withAlpha (0.09f));
            g.drawHorizontalLine (juce::roundToInt (y), grCol.getX() + 1.0f, rCol.getRight() - 1.0f);
            g.setColour (Palette::textMuted);
            g.drawText (juce::String ((int) db), scaleCol.withY (y - 6.0f * s).withHeight (12.0f * s),
                        juce::Justification::centredLeft);
        }

        // Gain reduction: hangs down from 0 dB.
        if (gr < -0.05f)
        {
            auto bar = grCol.reduced (2.0f * s, 0).withTop (toY (0.0f)).withBottom (toY (gr));
            g.setGradientFill (juce::ColourGradient (Palette::red, 0, bar.getY(), Palette::red.darker (0.35f), 0, bar.getBottom(), false));
            g.fillRoundedRectangle (bar, 2.0f * s);
        }
        if (grHold < -0.05f)
        {
            g.setColour (Palette::red.brighter (0.4f));
            g.fillRect (grCol.getX() + 2.0f * s, toY (grHold) - 0.75f, grCol.getWidth() - 4.0f * s, 1.5f);
        }

        // Output levels.
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto col = ch == 0 ? lCol : rCol;
            if (level[ch] > floorDb)
            {
                auto bar = col.reduced (2.0f * s, 0).withTop (toY (level[ch])).withBottom (col.getBottom() - 2.0f * s);
                juce::ColourGradient grad (Palette::waveOut.darker (0.4f), 0, toY (floorDb),
                                           Palette::waveOut.brighter (0.5f), 0, toY (0.0f), false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (bar, 2.0f * s);
            }
            if (hold[ch] > floorDb)
            {
                g.setColour (Palette::text);
                g.fillRect (col.getX() + 2.0f * s, toY (hold[ch]) - 0.75f, col.getWidth() - 4.0f * s, 1.5f);
            }
        }

        // Ceiling marker across the level bars.
        if (ceilingDb < -0.05f)
        {
            const float y = toY (ceilingDb);
            const float dashes[] = { 3.0f * s, 2.0f * s };
            g.setColour (Palette::red.withAlpha (0.9f));
            g.drawDashedLine ({ lCol.getX(), y, rCol.getRight(), y }, dashes, 2, 1.2f);
        }

        // Channel labels under the bars.
        g.setColour (Palette::textMuted);
        g.setFont (uiFont (9.0f * s, true));
        const float ly = lCol.getBottom() + 2.0f * s;
        g.drawText ("GR", grCol.withY (ly).withHeight (12.0f * s), juce::Justification::centred);
        g.drawText ("L",  lCol.withY (ly).withHeight (12.0f * s),  juce::Justification::centred);
        g.drawText ("R",  rCol.withY (ly).withHeight (12.0f * s),  juce::Justification::centred);
    }

    void resized() override {}

private:
    static constexpr float floorDb = -48.0f, topDb = 0.5f;

    float level[2] { -60.0f, -60.0f }, hold[2] { -60.0f, -60.0f };
    int holdFrames[2] { 0, 0 };
    float gr = 0.0f, grHold = 0.0f;
    int grHoldFrames = 0;
    float maxPeak = -100.0f, maxGr = 0.0f, ceilingDb = 0.0f;
};
