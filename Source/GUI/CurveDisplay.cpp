#include "CurveDisplay.h"
#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace
{
    constexpr float kRange = 1.12f; // plotted amplitude range: +/- kRange (1.0 = 0 dBFS)
}

CurveDisplay::CurveDisplay (SlewRateProcessor& p)
    : proc (p), history ((size_t) historySize)
{
    setOpaque (true);
}

void CurveDisplay::pullData()
{
    proc.visFifo.pull ([this] (const VisColumn& c)
    {
        history[(size_t) writePos] = c;
        writePos = (writePos + 1) % historySize;
    });
}

void CurveDisplay::setStats (float clipReductionDb, float autoGainDb, bool autoGainOn)
{
    grDb = clipReductionDb;
    agDb = autoGainDb;
    agOn = autoGainOn;
}

void CurveDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll (Palette::panelEdge);

    auto plot = bounds.reduced (3.0f);
    juce::ColourGradient bg (Palette::display.brighter (0.06f), plot.getCentreX(), plot.getCentreY(),
                             Palette::display, plot.getX(), plot.getY(), true);
    g.setGradientFill (bg);
    g.fillRoundedRectangle (plot, 4.0f);

    const float cx = plot.getCentreX(), cy = plot.getCentreY();
    const float halfW = plot.getWidth() * 0.5f, halfH = plot.getHeight() * 0.5f;
    auto yOf = [&] (float v) { return cy - juce::jlimit (-kRange, kRange, v) / kRange * halfH; };
    auto xOf = [&] (float v) { return cx + juce::jlimit (-kRange, kRange, v) / kRange * halfW; };

    // ---- grid: 0, -6, -12 dBFS lines (linear amplitude 1, .5, .25)
    const float scale = plot.getHeight() / 300.0f;
    g.setFont (uiFont (11.0f * scale, true));
    for (float v : { 0.25f, 0.5f, 1.0f })
    {
        for (float sgn : { 1.0f, -1.0f })
        {
            g.setColour (juce::Colours::white.withAlpha (v == 1.0f ? 0.10f : 0.05f));
            g.drawHorizontalLine (juce::roundToInt (yOf (sgn * v)), plot.getX(), plot.getRight());
            g.drawVerticalLine (juce::roundToInt (xOf (sgn * v)), plot.getY(), plot.getBottom());
        }
        g.setColour (Palette::creamDim.withAlpha (0.5f));
        const auto label = v == 1.0f ? juce::String ("0") : juce::String (juce::roundToInt (juce::Decibels::gainToDecibels (v)));
        g.drawText (label, juce::Rectangle<float> (plot.getRight() - 30.0f * scale, yOf (v) - 14.0f * scale, 26.0f * scale, 12.0f * scale),
                    juce::Justification::centredRight);
    }
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawHorizontalLine (juce::roundToInt (cy), plot.getX(), plot.getRight());
    g.drawVerticalLine (juce::roundToInt (cx), plot.getY(), plot.getBottom());

    // ---- live waveform history (oldest on the left, newest on the right)
    // Peak envelope mirrored around zero (like a DAW waveform overview).
    auto envelope = [&] (auto getPeak)
    {
        juce::Path p;
        const float dx = plot.getWidth() / (float) (visibleColumns - 1);
        for (int k = 0; k < visibleColumns; ++k)
        {
            const auto& c = history[(size_t) ((writePos - visibleColumns + k + historySize) % historySize)];
            const float x = plot.getX() + dx * (float) k;
            if (k == 0) p.startNewSubPath (x, yOf (getPeak (c)));
            else        p.lineTo (x, yOf (getPeak (c)));
        }
        for (int k = visibleColumns - 1; k >= 0; --k)
        {
            const auto& c = history[(size_t) ((writePos - visibleColumns + k + historySize) % historySize)];
            p.lineTo (plot.getX() + dx * (float) k, yOf (-getPeak (c)));
        }
        p.closeSubPath();
        return p;
    };

    {
        juce::Graphics::ScopedSaveState save (g);
        juce::Path clip;
        clip.addRoundedRectangle (plot, 4.0f);
        g.reduceClipRegion (clip);

        const auto inPath  = envelope ([] (const VisColumn& c) { return juce::jmax (std::abs (c.inMin),  std::abs (c.inMax)); });
        const auto outPath = envelope ([] (const VisColumn& c) { return juce::jmax (std::abs (c.outMin), std::abs (c.outMax)); });

        g.setColour (Palette::waveOut.withAlpha (0.26f));
        g.fillPath (outPath);
        g.setColour (Palette::waveOut.withAlpha (0.6f));
        g.strokePath (outPath, juce::PathStrokeType (1.0f));
        g.setColour (Palette::waveIn.withAlpha (0.30f));
        g.fillPath (inPath);
        g.setColour (Palette::tealBright.withAlpha (0.55f));
        g.strokePath (inPath, juce::PathStrokeType (1.0f));
    }

    // ---- ceiling
    const float ceil = proc.getCeilingGain();
    g.setColour (Palette::amber.withAlpha (0.75f));
    const float dashes[] = { 6.0f * scale, 4.0f * scale };
    for (float sgn : { 1.0f, -1.0f })
        g.drawDashedLine ({ plot.getX(), yOf (sgn * ceil), plot.getRight(), yOf (sgn * ceil) }, dashes, 2, 1.2f);
    g.setFont (uiFont (11.0f * scale, true));
    g.drawText ("CEILING", juce::Rectangle<float> (plot.getRight() - 120.0f * scale, yOf (ceil) + 3.0f * scale, 84.0f * scale, 12.0f * scale),
                juce::Justification::centredRight);

    // ---- unity reference and transfer curve
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawLine (xOf (-kRange), yOf (-kRange), xOf (kRange), yOf (kRange), 1.0f);

    juce::Path curve;
    const int steps = 240;
    for (int k = 0; k <= steps; ++k)
    {
        const float x = -kRange + 2.0f * kRange * (float) k / (float) steps;
        const float y = proc.evalStaticCurve (x);
        if (k == 0) curve.startNewSubPath (xOf (x), yOf (y));
        else        curve.lineTo (xOf (x), yOf (y));
    }
    g.setColour (Palette::waveOut.withAlpha (0.18f));
    g.strokePath (curve, juce::PathStrokeType (7.0f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (Palette::curve);
    g.strokePath (curve, juce::PathStrokeType (2.0f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // ---- where the current signal sits on the curve
    const auto& last = history[(size_t) ((writePos - 1 + historySize) % historySize)];
    for (float v : { last.inMax, last.inMin })
    {
        if (std::abs (v) < 1.0e-3f) continue;
        const float r = 4.5f * scale;
        const auto pt = juce::Point<float> (xOf (v), yOf (proc.evalStaticCurve (v)));
        g.setColour (Palette::tealBright.withAlpha (0.3f));
        g.fillEllipse (pt.x - r * 2.0f, pt.y - r * 2.0f, r * 4.0f, r * 4.0f);
        g.setColour (Palette::tealBright);
        g.fillEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
    }

    // ---- labels and stats
    g.setFont (uiFont (11.0f * scale, true));
    g.setColour (Palette::creamDim.withAlpha (0.7f));
    g.drawText ("INPUT", plot.withTrimmedLeft (10.0f * scale).withTrimmedBottom (6.0f * scale), juce::Justification::bottomLeft);
    g.drawText ("OUTPUT", plot.withTrimmedLeft (10.0f * scale).withTrimmedTop (6.0f * scale), juce::Justification::topLeft);

    auto legend = juce::Rectangle<float> (plot.getCentreX() + 12.0f * scale, plot.getBottom() - 20.0f * scale, 200.0f * scale, 14.0f * scale);
    g.setColour (Palette::tealBright);
    g.fillRect (legend.removeFromLeft (10.0f * scale).reduced (0, 4.0f * scale));
    g.setColour (Palette::creamDim.withAlpha (0.7f));
    g.drawText (" IN", legend.removeFromLeft (34.0f * scale), juce::Justification::centredLeft);
    g.setColour (Palette::waveOut);
    g.fillRect (legend.removeFromLeft (10.0f * scale).reduced (0, 4.0f * scale));
    g.setColour (Palette::creamDim.withAlpha (0.7f));
    g.drawText (" OUT", legend.removeFromLeft (40.0f * scale), juce::Justification::centredLeft);

    g.setFont (uiFont (13.0f * scale, true));
    auto stats = plot.reduced (10.0f * scale, 6.0f * scale);
    g.setColour (grDb < -0.05f ? Palette::amber : Palette::creamDim.withAlpha (0.6f));
    g.drawText ("CLIP " + juce::String (grDb, 1) + " dB", stats.removeFromTop (16.0f * scale).withTrimmedRight (34.0f * scale),
                juce::Justification::centredRight);
    if (agOn)
    {
        g.setColour (Palette::tealBright);
        g.drawText ("AUTO " + juce::String (agDb >= 0 ? "+" : "") + juce::String (agDb, 1) + " dB",
                    stats.removeFromTop (16.0f * scale).withTrimmedRight (34.0f * scale), juce::Justification::centredRight);
    }
}
