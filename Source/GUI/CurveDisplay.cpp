#include "CurveDisplay.h"
#include "GlassPanel.h"
#include "LookAndFeel.h"
#include "../PluginProcessor.h"

namespace
{
    constexpr float  kRange         = 1.12f;  // plotted amplitude range: +/- kRange (1.0 = 0 dBFS)
    constexpr double kDefaultWindow = 3.0;    // seconds shown when fully zoomed out
    constexpr double kMinWindow     = 64.0;   // samples shown when fully zoomed in
    constexpr float  kHandleBase    = 0.35f;  // handle input level at 0 dB drive
}

CurveDisplay::CurveDisplay (SlewRateProcessor& p)
    : proc (p), histIn ((size_t) historySize, 0.0f), histOut ((size_t) historySize, 0.0f)
{
    setOpaque (true);
}

//==============================================================================
void CurveDisplay::pullData()
{
    proc.visFifo.pull ([this] (const float* in, const float* out, int n)
    {
        if (frozen)
            return; // drain, but keep the picture still
        for (int i = 0; i < n; ++i)
        {
            const auto idx = (size_t) (written & (historySize - 1));
            histIn[idx]  = in[i];
            histOut[idx] = out[i];
            ++written;
        }
    });
}

void CurveDisplay::setStats (float clipReductionDb, float autoGainDb, bool autoGainOn)
{
    grDb = clipReductionDb;
    agDb = autoGainDb;
    agOn = autoGainOn;
}

double CurveDisplay::maxWindow() const
{
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    return juce::jmin (kDefaultWindow * sr, (double) historySize - 4096.0);
}

void CurveDisplay::setZoomSeconds (double seconds)
{
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    windowSamples = juce::jlimit (kMinWindow, maxWindow(), seconds * sr);
    repaint();
}

void CurveDisplay::zoomBy (double factor)
{
    if (windowSamples <= 0.0) windowSamples = maxWindow();
    windowSamples = juce::jlimit (kMinWindow, maxWindow(), windowSamples * factor);
    repaint();
}

//==============================================================================
juce::Rectangle<float> CurveDisplay::plotArea() const
{
    return getLocalBounds().toFloat().reduced (6.0f * scale());
}

float CurveDisplay::yOf (float v) const
{
    const auto p = plotArea();
    return p.getCentreY() - juce::jlimit (-kRange, kRange, v) / kRange * p.getHeight() * 0.5f;
}

float CurveDisplay::xOf (float v) const
{
    const auto p = plotArea();
    return p.getCentreX() + juce::jlimit (-kRange, kRange, v) / kRange * p.getWidth() * 0.5f;
}

float CurveDisplay::valueAtX (float px) const
{
    const auto p = plotArea();
    return (px - p.getCentreX()) / (p.getWidth() * 0.5f) * kRange;
}

float CurveDisplay::handleInput() const
{
    const float drive = sr::dbToGain (proc.apvts.getRawParameterValue (ParamIDs::inDrive)->load());
    return juce::jlimit (0.06f, 1.08f, kHandleBase / drive);
}

juce::Point<float> CurveDisplay::handlePos (Handle h) const
{
    const float x = h == Handle::upper ? handleInput() : -handleInput();
    return { xOf (x), yOf (proc.evalStaticCurve (x)) };
}

CurveDisplay::Handle CurveDisplay::hitHandle (juce::Point<float> p) const
{
    const float r = 16.0f * scale();
    if (p.getDistanceFrom (handlePos (Handle::upper)) < r) return Handle::upper;
    if (p.getDistanceFrom (handlePos (Handle::lower)) < r) return Handle::lower;
    return Handle::none;
}

void CurveDisplay::setParam (const char* id, float value)
{
    if (auto* prm = proc.apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

//==============================================================================
void CurveDisplay::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitHandle (e.position);
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor (h != Handle::none ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void CurveDisplay::mouseExit (const juce::MouseEvent&)
{
    if (hover != Handle::none) { hover = Handle::none; repaint(); }
}

void CurveDisplay::mouseDown (const juce::MouseEvent& e)
{
    dragging = hitHandle (e.position);
    if (dragging == Handle::none)
        return;

    const char* amountId = dragging == Handle::upper ? ParamIDs::top : ParamIDs::bottom;
    dragStartAmount = proc.apvts.getRawParameterValue (amountId)->load();
    dragStart = e.position;
    for (auto* id : { amountId, ParamIDs::inDrive })
        proc.apvts.getParameter (id)->beginChangeGesture();
}

void CurveDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == Handle::none)
        return;

    const bool fine = e.mods.isShiftDown();
    const auto p = plotArea();

    // Up/down: Top pulls the upper half down, Bottom pulls the lower half up.
    const float dy = (e.position.y - dragStart.y) / (p.getHeight() * 0.5f);
    const float amountDelta = (dragging == Handle::upper ? dy : -dy) * 150.0f * (fine ? 0.2f : 1.0f);
    setParam (dragging == Handle::upper ? ParamIDs::top : ParamIDs::bottom,
              juce::jlimit (0.0f, 100.0f, dragStartAmount + amountDelta));

    // Left/right: where the bend starts, i.e. Input Drive.
    const float x = std::abs (valueAtX (e.position.x));
    if (! fine && x > 0.01f)
        setParam (ParamIDs::inDrive, juce::jlimit (-12.0f, 12.0f, sr::gainToDb (kHandleBase / x)));

    repaint();
}

void CurveDisplay::mouseUp (const juce::MouseEvent&)
{
    if (dragging == Handle::none)
        return;
    for (auto* id : { dragging == Handle::upper ? ParamIDs::top : ParamIDs::bottom, ParamIDs::inDrive })
        proc.apvts.getParameter (id)->endChangeGesture();
    dragging = Handle::none;
    repaint();
}

void CurveDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitHandle (e.position);
    if (h == Handle::none)
    {
        windowSamples = maxWindow(); // zoom all the way out
        repaint();
        return;
    }
    auto* prm = proc.apvts.getParameter (h == Handle::upper ? ParamIDs::top : ParamIDs::bottom);
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (prm->getDefaultValue());
    prm->endChangeGesture();
}

void CurveDisplay::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    zoomBy (std::exp (-(double) w.deltaY * 2.5));
}

void CurveDisplay::mouseMagnify (const juce::MouseEvent&, float scaleFactor)
{
    if (scaleFactor > 0.0f)
        zoomBy (1.0 / (double) scaleFactor);
}

//==============================================================================
void CurveDisplay::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float s = scale();
    g.fillAll (Palette::bgBottom);

    // The display is the whole plug-in background; everything else floats on it.
    const auto plot = plotArea();
    juce::Graphics::ScopedSaveState save (g);
    {
        juce::Path clip;
        clip.addRoundedRectangle (plot, GlassPanel::radius * s);
        g.reduceClipRegion (clip);
    }

    g.setGradientFill (juce::ColourGradient (Palette::display.brighter (0.12f), 0, plot.getY(),
                                             Palette::display, 0, plot.getBottom(), false));
    g.fillRect (plot);

    auto wash = [&] (juce::Colour c, float x, float y, float r, float alpha)
    {
        g.setGradientFill (juce::ColourGradient (c.withAlpha (alpha), x * s, y * s,
                                                 c.withAlpha (0.0f), (x + r) * s, y * s, true));
        g.fillRect (plot);
    };
    wash (Palette::blue,  560, 260, 620, 0.08f);
    wash (Palette::green, 150, 600, 380, 0.08f);
    wash (Palette::red,   950, 600, 380, 0.08f);

    // ---- grid: 0, -6, -12 dBFS (linear amplitude 1, .5, .25)
    for (float v : { 0.25f, 0.5f, 1.0f })
        for (float sgn : { 1.0f, -1.0f })
        {
            g.setColour (juce::Colours::white.withAlpha (v == 1.0f ? 0.07f : 0.035f));
            g.drawHorizontalLine (juce::roundToInt (yOf (sgn * v)), plot.getX(), plot.getRight());
            g.drawVerticalLine (juce::roundToInt (xOf (sgn * v)), plot.getY(), plot.getBottom());
        }
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), plot.getX(), plot.getRight());
    g.drawVerticalLine (juce::roundToInt (plot.getCentreX()), plot.getY(), plot.getBottom());

    // ---- waveform: input (amber) behind, output (blue) in front, newest at the right.
    // The input is delayed by the plug-in's latency so the two line up exactly.
    if (windowSamples <= 0.0) windowSamples = maxWindow();
    {
        const int cols = juce::jmax (2, juce::roundToInt (plot.getWidth()));
        const double spp = windowSamples / cols;
        const double start = (double) written - windowSamples;
        const int latency = proc.getLatencySamples();
        const juce::int64 oldest = written - historySize + 1;

        auto sample = [&] (const std::vector<float>& h, juce::int64 i) -> float
        {
            return (i < 0 || i < oldest || i >= written) ? 0.0f : h[(size_t) (i & (historySize - 1))];
        };

        std::vector<float> inLo ((size_t) cols), inHi ((size_t) cols), outLo ((size_t) cols), outHi ((size_t) cols);

        for (int c = 0; c < cols; ++c)
        {
            const double a = start + c * spp;
            float iLo = 0, iHi = 0, oLo = 0, oHi = 0; // bands always include zero
            if (spp >= 1.0)
            {
                const auto i0 = (juce::int64) std::floor (a), i1 = (juce::int64) std::floor (a + spp);
                for (auto i = i0; i <= i1; ++i)
                {
                    const float vi = sample (histIn, i - latency), vo = sample (histOut, i);
                    iLo = juce::jmin (iLo, vi); iHi = juce::jmax (iHi, vi);
                    oLo = juce::jmin (oLo, vo); oHi = juce::jmax (oHi, vo);
                }
            }
            else
            {
                const auto i0 = (juce::int64) std::floor (a);
                const float t = (float) (a - (double) i0);
                const float vi = juce::jmap (t, sample (histIn, i0 - latency), sample (histIn, i0 + 1 - latency));
                const float vo = juce::jmap (t, sample (histOut, i0), sample (histOut, i0 + 1));
                iLo = juce::jmin (0.0f, vi); iHi = juce::jmax (0.0f, vi);
                oLo = juce::jmin (0.0f, vo); oHi = juce::jmax (0.0f, vo);
            }
            inLo[(size_t) c] = iLo; inHi[(size_t) c] = iHi; outLo[(size_t) c] = oLo; outHi[(size_t) c] = oHi;
        }

        // Per column, the larger signal goes behind and the smaller in front, so
        // both colours always show: the rim is the difference between them.
        const float dx = plot.getWidth() / (float) cols;
        const auto inColour  = Palette::waveIn.withAlpha (0.85f);
        const auto outColour = Palette::waveOut.withAlpha (0.85f);
        auto bar = [&] (int c, float lo, float hi, juce::Colour colour)
        {
            const float yTop = yOf (hi), yBottom = yOf (lo);
            g.setColour (colour);
            g.fillRect (plot.getX() + dx * (float) c, yTop, dx + 0.6f, juce::jmax (1.0f, yBottom - yTop));
        };
        for (int c = 0; c < cols; ++c)
        {
            const auto i = (size_t) c;
            const bool inBigger = (inHi[i] - inLo[i]) > (outHi[i] - outLo[i]);
            if (inBigger) { bar (c, inLo[i], inHi[i], inColour);  bar (c, outLo[i], outHi[i], outColour); }
            else          { bar (c, outLo[i], outHi[i], outColour); bar (c, inLo[i], inHi[i], inColour); }
        }
    }

    // ---- ceiling
    const float ceil = proc.getCeilingGain();
    g.setColour (Palette::red.withAlpha (0.75f));
    const float dashes[] = { 6.0f * s, 4.0f * s };
    for (float sgn : { 1.0f, -1.0f })
        g.drawDashedLine ({ plot.getX(), yOf (sgn * ceil), plot.getRight(), yOf (sgn * ceil) }, dashes, 2, 1.2f);

    // ---- unity reference and transfer curve
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawLine (xOf (-kRange), yOf (-kRange), xOf (kRange), yOf (kRange), 1.0f);

    juce::Path curve;
    const int steps = 360;
    for (int k = 0; k <= steps; ++k)
    {
        const float x = -kRange + 2.0f * kRange * (float) k / (float) steps;
        const float y = proc.evalStaticCurve (x);
        if (k == 0) curve.startNewSubPath (xOf (x), yOf (y));
        else        curve.lineTo (xOf (x), yOf (y));
    }
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.strokePath (curve, juce::PathStrokeType (7.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (Palette::curve);
    g.strokePath (curve, juce::PathStrokeType (2.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // ---- where the signal is now (small rings, not draggable)
    {
        const int recent = juce::jmax (1, (int) ((proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0) * 0.03));
        float lo = 0, hi = 0;
        for (juce::int64 i = juce::jmax ((juce::int64) 0, written - recent); i < written; ++i)
        {
            const float v = histIn[(size_t) (i & (historySize - 1))];
            lo = juce::jmin (lo, v); hi = juce::jmax (hi, v);
        }
        for (float v : { hi, lo })
        {
            if (std::abs (v) < 1.0e-3f) continue;
            const float r = 4.0f * s;
            const auto pt = juce::Point<float> (xOf (v), yOf (proc.evalStaticCurve (v)));
            g.setColour (Palette::waveIn);
            g.drawEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f, 1.6f * s);
        }
    }

    // ---- draggable handles (upper = Top, lower = Bottom; left/right = Input Drive)
    for (auto h : { Handle::upper, Handle::lower })
    {
        const auto pt = handlePos (h);
        const bool active = hover == h || dragging == h;
        const float r = (active ? 8.5f : 7.0f) * s;
        g.setColour (Palette::blue.withAlpha (active ? 0.35f : 0.2f));
        g.fillEllipse (pt.x - r * 2.0f, pt.y - r * 2.0f, r * 4.0f, r * 4.0f);
        g.setColour (Palette::blue);
        g.fillEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
        g.setColour (Palette::text);
        g.drawEllipse (pt.x - r, pt.y - r, r * 2.0f, r * 2.0f, 1.8f * s);
    }

    // Value readout next to the handle while dragging
    if (dragging != Handle::none)
    {
        const auto pt = handlePos (dragging);
        const char* id = dragging == Handle::upper ? ParamIDs::top : ParamIDs::bottom;
        auto* amount = proc.apvts.getParameter (id);
        auto* drive  = proc.apvts.getParameter (ParamIDs::inDrive);
        const auto text = juce::String (dragging == Handle::upper ? "TOP " : "BOTTOM ") + amount->getCurrentValueAsText()
                        + "   DRIVE " + drive->getCurrentValueAsText();
        g.setFont (uiFont (12.0f * s, true));
        auto box = juce::Rectangle<float> (0, 0, 210.0f * s, 24.0f * s)
                       .withCentre ({ pt.x, pt.y + (dragging == Handle::upper ? 30.0f : -30.0f) * s });
        box = box.constrainedWithin (plot.reduced (8.0f * s));
        g.setColour (Palette::bgBottom.withAlpha (0.85f));
        g.fillRoundedRectangle (box, box.getHeight() * 0.5f);
        g.setColour (Palette::blue.withAlpha (0.6f));
        g.drawRoundedRectangle (box, box.getHeight() * 0.5f, 1.0f);
        g.setColour (Palette::text);
        g.drawText (text, box, juce::Justification::centred);
    }

    // ---- top bar shade so the controls read over the waveform
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.45f), 0, plot.getY(),
                                             juce::Colours::black.withAlpha (0.0f), 0, plot.getY() + 64.0f * s, false));
    g.fillRect (plot.withHeight (64.0f * s));

    g.setColour (Palette::text);
    g.setFont (uiFont (20.0f * s, true));
    g.drawText ("SLEW RATE", juce::Rectangle<float> (bounds.getWidth() - 264.0f * s, 18.0f * s, 240.0f * s, 26.0f * s),
                juce::Justification::centredRight);

    // ---- live readouts, only when they say something
    juce::StringArray stats;
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    if (windowSamples < maxWindow() * 0.98)
    {
        const double ms = windowSamples / sr * 1000.0;
        stats.add (ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (ms, ms < 10.0 ? 1 : 0) + " ms");
    }
    if (frozen)        stats.add ("FROZEN");
    if (grDb < -0.05f) stats.add ("GR " + juce::String (grDb, 1) + " dB");
    if (agOn)          stats.add ("AUTO " + juce::String (agDb >= 0 ? "+" : "") + juce::String (agDb, 1) + " dB");
    if (! stats.isEmpty())
    {
        g.setFont (uiFont (12.0f * s, true));
        g.setColour (Palette::textMuted);
        g.drawText (stats.joinIntoString ("    "), juce::Rectangle<float> (0, 52.0f * s, bounds.getWidth(), 16.0f * s),
                    juce::Justification::centred);
    }
}
