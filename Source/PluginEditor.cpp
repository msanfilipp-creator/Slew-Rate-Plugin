#include "PluginEditor.h"

// Layout is designed on a 1100 x 640 canvas and scaled with the window.
// Rows:   top bar | INPUT panel, display, OUTPUT panel | SLEW, COLOUR, CLIP panels
namespace Layout
{
    const juce::Rectangle<float> inputPanel  { 12, 56, 170, 300 };
    const juce::Rectangle<float> displayArea { 194, 56, 712, 300 };
    const juce::Rectangle<float> outputPanel { 918, 56, 170, 300 };
    const juce::Rectangle<float> slewPanel   { 12, 368, 300, 260 };
    const juce::Rectangle<float> colourPanel { 324, 368, 470, 260 };
    const juce::Rectangle<float> clipPanel   { 806, 368, 282, 260 };
}

SlewRateEditor::SlewRateEditor (SlewRateProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      inDrive   (p.apvts, ParamIDs::inDrive,    "Drive", true),
      slewAmt   (p.apvts, ParamIDs::slewAmount, "Speed"),
      slewAsym  (p.apvts, ParamIDs::slewAsym,   "Rise/Fall", true),
      slewKnee  (p.apvts, ParamIDs::slewKnee,   "Knee"),
      top       (p.apvts, ParamIDs::top,        "Top"),
      bottom    (p.apvts, ParamIDs::bottom,     "Bottom"),
      lowLevel  (p.apvts, ParamIDs::lowLevel,   "Low Level"),
      peak      (p.apvts, ParamIDs::peak,       "Peak"),
      hardness  (p.apvts, ParamIDs::hardness,   "Hardness"),
      mix       (p.apvts, ParamIDs::mix,        "Mix"),
      outGain   (p.apvts, ParamIDs::outGain,    "Output", true),
      clipDrive (p.apvts, ParamIDs::clipDrive,  "Drive"),
      ceiling   (p.apvts, ParamIDs::ceiling,    "Ceiling"),
      softness  (p.apvts, ParamIDs::softness,   "Soft/Hard"),
      display (p)
{
    setLookAndFeel (&lnf);

    for (auto* k : { &inDrive, &slewAmt, &slewAsym, &slewKnee, &top, &bottom, &lowLevel, &peak, &hardness,
                     &mix, &outGain, &clipDrive, &ceiling, &softness })
        addAndMakeVisible (k);

    osBox.addItemList ({ "1x", "2x", "4x", "8x", "16x" }, 1);
    osBox.setTooltip ("Oversampling: higher = less aliasing, more CPU and latency");
    addAndMakeVisible (osBox);
    osAtt = std::make_unique<ComboAtt> (p.apvts, ParamIDs::oversampling, osBox);

    autoGainBtn.setTooltip ("Match the loudness of the colour stages to the input");
    deltaBtn.setTooltip ("Hear only what the plug-in adds or removes");
    bypassBtn.setTooltip ("Latency-compensated bypass");
    deltaBtn.getProperties().set ("accent", (juce::int64) Palette::waveOut.getARGB());
    bypassBtn.getProperties().set ("accent", (juce::int64) Palette::amber.getARGB());
    for (auto* b : { &autoGainBtn, &deltaBtn, &bypassBtn })
        addAndMakeVisible (b);
    autoGainAtt = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::autoGain, autoGainBtn);
    deltaAtt    = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::delta, deltaBtn);
    bypassAtt   = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::bypass, bypassBtn);

    addAndMakeVisible (display);
    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    setResizable (true, true);
    setResizeLimits (770, 448, 1980, 1152);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (baseW / baseH);
    setSize ((int) baseW, (int) baseH);

    startTimerHz (60);
}

SlewRateEditor::~SlewRateEditor()
{
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> SlewRateEditor::scaled (float x, float y, float w, float h) const
{
    const float s = (float) getWidth() / baseW;
    return juce::Rectangle<float> (x * s, y * s, w * s, h * s).toNearestInt();
}

void SlewRateEditor::drawPanel (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title) const
{
    const float s = (float) getWidth() / baseW;
    r = r * s;

    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r.translated (0, 3.0f * s), 6.0f * s);

    juce::ColourGradient grad (Palette::panelTop, 0, r.getY(), Palette::panelBottom, 0, r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, 6.0f * s);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + 6.0f * s, r.getRight() - 6.0f * s);
    g.setColour (Palette::panelEdge);
    g.drawRoundedRectangle (r, 6.0f * s, 1.2f);

    g.setColour (Palette::cream);
    g.setFont (uiFont (17.0f * s, true));
    g.drawText (title, r.withHeight (30.0f * s), juce::Justification::centred);
}

void SlewRateEditor::paint (juce::Graphics& g)
{
    const float s = (float) getWidth() / baseW;
    g.fillAll (Palette::background);

    // Top bar
    auto bar = juce::Rectangle<float> (0, 0, (float) getWidth(), 48.0f * s);
    g.setColour (Palette::topBar);
    g.fillRect (bar);
    g.setColour (juce::Colours::black);
    g.drawHorizontalLine (juce::roundToInt (bar.getBottom()), 0.0f, (float) getWidth());

    g.setColour (Palette::cream);
    g.setFont (uiFont (26.0f * s, true));
    g.drawText ("SLEW RATE", juce::Rectangle<float> (20 * s, 0, 200 * s, 48 * s), juce::Justification::centredLeft);
    g.setColour (Palette::teal);
    g.setFont (uiFont (12.0f * s, true));
    g.drawText ("MSANFILIPP AUDIO", juce::Rectangle<float> (176 * s, 4 * s, 200 * s, 48 * s), juce::Justification::centredLeft);

    g.setColour (Palette::creamDim);
    g.setFont (uiFont (11.0f * s, true));
    g.drawText ("OVERSAMPLING", juce::Rectangle<float> (636 * s, 0, 100 * s, 48 * s), juce::Justification::centredRight);

    // Panels
    drawPanel (g, Layout::inputPanel,  "INPUT");
    drawPanel (g, Layout::outputPanel, "OUTPUT");
    drawPanel (g, Layout::slewPanel,   "SLEW");
    drawPanel (g, Layout::colourPanel, "COLOUR");
    drawPanel (g, Layout::clipPanel,   "CLIP");

    // Colour sub-groups, as on the RA panel
    g.setColour (Palette::creamDim);
    g.setFont (uiFont (11.0f * s, true));
    auto sub = [&] (float x, float w, const char* text)
    {
        const auto r = juce::Rectangle<float> (x, 396, w, 14) * s;
        g.drawText (text, r, juce::Justification::centred);
        g.setColour (Palette::creamDim.withAlpha (0.35f));
        g.drawHorizontalLine (juce::roundToInt (r.getBottom() + 2.0f * s), r.getX() + 6.0f * s, r.getRight() - 6.0f * s);
        g.setColour (Palette::creamDim);
    };
    sub (334, 180, "EVEN HARMONICS");
    sub (520, 90,  "ODD");
    sub (612, 172, "PEAK CONTROL");

    // Signal-flow hint
    g.setColour (Palette::creamDim.withAlpha (0.55f));
    g.setFont (uiFont (10.5f * s, true));
    g.drawText ("SLEW  >  COLOUR  >  MIX  >  OUTPUT  >  CLIP",
                juce::Rectangle<float> (194 * s, 356 * s, 712 * s, 12 * s), juce::Justification::centred);
}

void SlewRateEditor::resized()
{
    // Top bar controls
    osBox.setBounds       (scaled (742, 11, 74, 26));
    autoGainBtn.setBounds (scaled (830, 11, 96, 26));
    deltaBtn.setBounds    (scaled (934, 11, 70, 26));
    bypassBtn.setBounds   (scaled (1012, 11, 76, 26));

    // Middle row
    inDrive.setBounds  (scaled (22, 110, 116, 190));
    inMeter.setBounds  (scaled (148, 96, 18, 244));

    display.setBounds  (scaled (Layout::displayArea.getX(), Layout::displayArea.getY(),
                                Layout::displayArea.getWidth(), Layout::displayArea.getHeight()));

    mix.setBounds      (scaled (928, 88, 112, 128));
    outGain.setBounds  (scaled (928, 220, 112, 128));
    outMeter.setBounds (scaled (1056, 96, 18, 244));

    // Bottom row
    const float y = 416, h = 200, w = 92;
    slewAmt.setBounds  (scaled (22,  y, w, h));
    slewAsym.setBounds (scaled (116, y, w, h));
    slewKnee.setBounds (scaled (210, y, w, h));

    top.setBounds      (scaled (334, y, 90, h));
    bottom.setBounds   (scaled (424, y, 90, h));
    lowLevel.setBounds (scaled (520, y, 90, h));
    peak.setBounds     (scaled (612, y, 86, h));
    hardness.setBounds (scaled (698, y, 86, h));

    clipDrive.setBounds (scaled (814, y, w, h));
    ceiling.setBounds   (scaled (904, y, w, h));
    softness.setBounds  (scaled (994, y, w, h));
}

void SlewRateEditor::timerCallback()
{
    display.pullData();

    inMeter.setLevel (proc.inPeak.exchange (0.0f));
    outMeter.setLevel (proc.outPeak.exchange (0.0f));

    const float ratio = proc.clipRatio.exchange (1.0f);
    const bool agOn = proc.apvts.getRawParameterValue (ParamIDs::autoGain)->load() > 0.5f;
    display.setStats (juce::Decibels::gainToDecibels (ratio, -60.0f),
                      juce::Decibels::gainToDecibels (proc.autoGainLin.load(), -60.0f), agOn);
    display.repaint();
}
