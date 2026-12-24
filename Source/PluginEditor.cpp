#include "PluginEditor.h"

// Layout is designed on a 1100 x 640 canvas and scaled with the window.
namespace Layout
{
    constexpr float margin = 16.0f;
    constexpr float topY   = 64.0f;  // below the top bar

    // Side panels (expanded)
    constexpr float sideW = 96.0f, sideH = 348.0f;
    // Output panel is wider and taller to hold the big meter.
    constexpr float outW = 184.0f, outH = 348.0f;

    // Bottom panels (expanded)
    constexpr float bottomH = 196.0f;
    constexpr float bottomY = 640.0f - margin - bottomH;
    const juce::Rectangle<float> slew   { margin, bottomY, 266.0f, bottomH };
    const juce::Rectangle<float> colour { 294.0f, bottomY, 512.0f, bottomH };
    const juce::Rectangle<float> clip   { 818.0f, bottomY, 266.0f, bottomH };
}

SlewRateEditor::SlewRateEditor (SlewRateProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      display (p),
      slewAmt   (p.apvts, ParamIDs::slewAmount, "Speed",     Palette::green),
      slewAsym  (p.apvts, ParamIDs::slewAsym,   "Rise/Fall", Palette::green, true),
      slewKnee  (p.apvts, ParamIDs::slewKnee,   "Knee",      Palette::green),
      top       (p.apvts, ParamIDs::top,        "Top",       Palette::blue),
      bottom    (p.apvts, ParamIDs::bottom,     "Bottom",    Palette::blue),
      lowLevel  (p.apvts, ParamIDs::lowLevel,   "Low Level", Palette::blue),
      peak      (p.apvts, ParamIDs::peak,       "Peak",      Palette::blue),
      hardness  (p.apvts, ParamIDs::hardness,   "Hardness",  Palette::blue),
      mix       (p.apvts, ParamIDs::mix,        "Mix",       Palette::blue),
      clipDrive (p.apvts, ParamIDs::clipDrive,  "Drive",     Palette::red),
      ceiling   (p.apvts, ParamIDs::ceiling,    "Ceiling",   Palette::red),
      softness  (p.apvts, ParamIDs::softness,   "Soft/Hard", Palette::red),
      inDrive   (p.apvts, ParamIDs::inDrive,    Palette::neutral),
      outGain   (p.apvts, ParamIDs::outGain,    Palette::neutral)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (display);

    // Panel contents
    inputPanel.addAndMakeVisible (inDrive);
    inputPanel.addAndMakeVisible (inMeter);
    outputPanel.addAndMakeVisible (outGain);
    outputPanel.addAndMakeVisible (outMeter);
    for (auto* k : { &slewAmt, &slewAsym, &slewKnee })             slewPanel.addAndMakeVisible (k);
    for (auto* k : { &top, &bottom, &lowLevel, &peak, &hardness, &mix }) colourPanel.addAndMakeVisible (k);
    for (auto* k : { &clipDrive, &ceiling, &softness })            clipPanel.addAndMakeVisible (k);

    for (auto* panel : { &inputPanel, &outputPanel, &slewPanel, &colourPanel, &clipPanel })
    {
        addAndMakeVisible (panel);
        panel->setCollapsed ((bool) proc.apvts.state.getProperty (stateKey (*panel), false));
        panel->onToggle = [this, panel] { togglePanel (*panel); };
    }

    // Top bar
    freezeBtn.onClick = [this] { display.setFrozen (freezeBtn.getToggleState()); };
    addAndMakeVisible (freezeBtn);

    osBox.addItemList ({ "OS 1x", "OS 2x", "OS 4x", "OS 8x", "OS 16x" }, 1);
    osBox.setTooltip ("Oversampling: higher = less aliasing, more CPU and latency");
    addAndMakeVisible (osBox);
    osAtt = std::make_unique<ComboAtt> (p.apvts, ParamIDs::oversampling, osBox);

    autoGainBtn.setTooltip ("Match the loudness of the colour stages to the input");
    deltaBtn.setTooltip ("Hear only what the plug-in adds or removes");
    bypassBtn.setTooltip ("Latency-compensated bypass");
    autoGainBtn.getProperties().set ("accent", (juce::int64) Palette::blue.getARGB());
    deltaBtn.getProperties().set    ("accent", (juce::int64) Palette::blue.getARGB());
    bypassBtn.getProperties().set   ("accent", (juce::int64) Palette::red.getARGB());
    bypassBtn.getProperties().set   ("solid", true);
    for (auto* b : { &autoGainBtn, &deltaBtn, &bypassBtn })
        addAndMakeVisible (b);
    autoGainAtt = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::autoGain, autoGainBtn);
    deltaAtt    = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::delta, deltaBtn);
    bypassAtt   = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::bypass, bypassBtn);

    // Clip panel switch
    strictBtn.setTooltip ("On: nothing goes over the ceiling, but clipping adds more aliasing. "
                          "Off: cleaner, but peaks can go over the ceiling, up to 0 dBFS");
    strictBtn.getProperties().set ("accent", (juce::int64) Palette::red.getARGB());
    clipPanel.addAndMakeVisible (strictBtn);
    strictAtt = std::make_unique<ButtonAtt> (p.apvts, ParamIDs::strictCeiling, strictBtn);

    setResizable (true, true);
    setResizeLimits (770, 448, 1980, 1152);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (baseW / baseH);
    setSize ((int) baseW, (int) baseH);

    startTimerHz (60);
}

SlewRateEditor::~SlewRateEditor()
{
    for (auto* panel : { &inputPanel, &outputPanel, &slewPanel, &colourPanel, &clipPanel })
        juce::Desktop::getInstance().getAnimator().cancelAnimation (panel, false);
    setLookAndFeel (nullptr);
}

juce::Identifier SlewRateEditor::stateKey (const GlassPanel& p) const
{
    if (&p == &inputPanel)  return "uiCollapsedInput";
    if (&p == &outputPanel) return "uiCollapsedOutput";
    if (&p == &slewPanel)   return "uiCollapsedSlew";
    if (&p == &colourPanel) return "uiCollapsedColour";
    return "uiCollapsedClip";
}

juce::Rectangle<int> SlewRateEditor::scaled (juce::Rectangle<float> r) const
{
    return (r * scale()).toNearestInt();
}

juce::Rectangle<int> SlewRateEditor::panelBounds (const GlassPanel& p) const
{
    using namespace Layout;
    const bool c = p.isCollapsed();

    if (&p == &inputPanel)
        return scaled ({ c ? margin - (sideW - GlassPanel::tab) : margin, topY, sideW, sideH });
    if (&p == &outputPanel)
        return scaled ({ c ? baseW - margin - GlassPanel::tab : baseW - margin - outW, topY, outW, outH });

    auto r = &p == &slewPanel ? slew : (&p == &colourPanel ? colour : clip);
    if (c)
        r.setY (baseH - margin - GlassPanel::strip);
    return scaled (r);
}

void SlewRateEditor::layoutPanels (bool animate)
{
    auto& animator = juce::Desktop::getInstance().getAnimator();
    for (auto* panel : { &inputPanel, &outputPanel, &slewPanel, &colourPanel, &clipPanel })
    {
        const auto target = panelBounds (*panel);
        if (animate)
            animator.animateComponent (panel, target, 1.0f, 220, false, 1.0, 0.0);
        else
        {
            animator.cancelAnimation (panel, false);
            panel->setBounds (target);
        }
    }
}

void SlewRateEditor::togglePanel (GlassPanel& panel)
{
    panel.setCollapsed (! panel.isCollapsed());
    proc.apvts.state.setProperty (stateKey (panel), panel.isCollapsed(), nullptr);
    layoutPanels (true);
}

void SlewRateEditor::setAllPanelsCollapsed (bool collapsed)
{
    for (auto* panel : { &inputPanel, &outputPanel, &slewPanel, &colourPanel, &clipPanel })
        panel->setCollapsed (collapsed);
    layoutPanels (false);
}

void SlewRateEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::bgBottom); // the display covers everything
}

void SlewRateEditor::resized()
{
    display.setBounds (getLocalBounds());

    for (auto* panel : { &inputPanel, &outputPanel, &slewPanel, &colourPanel, &clipPanel })
        panel->setScale (scale());
    layoutPanels (false);

    // Panel contents, in each panel's own coordinates.
    auto in = [this] (float x, float y, float w, float h) { return scaled ({ x, y, w, h }); };

    inDrive.setBounds  (in (10, 40, 44, 300));
    inMeter.setBounds  (in (66, 44, 12, 282));

    outGain.setBounds  (in (8, 40, 44, 300));
    outMeter.setBounds (in (58, 36, 118, 304));

    // Bottom panels: equal-width knob columns.
    const float ky = 30, kh = 160, kw = 82, kx = 10;
    auto col = [&] (int i) { return in (kx + kw * (float) i, ky, kw, kh); };
    slewAmt.setBounds  (col (0));
    slewAsym.setBounds (col (1));
    slewKnee.setBounds (col (2));

    top.setBounds      (col (0));
    bottom.setBounds   (col (1));
    lowLevel.setBounds (col (2));
    peak.setBounds     (col (3));
    hardness.setBounds (col (4));
    mix.setBounds      (col (5));

    clipDrive.setBounds (col (0));
    ceiling.setBounds   (col (1));
    softness.setBounds  (col (2));
    strictBtn.setBounds (in (68, 166, 130, 28));

    // Top bar
    // Top bar, left to right (each box includes 5 px around the button for its glow).
    bypassBtn.setBounds   (scaled ({ 11,  13, 92, 36 }));
    deltaBtn.setBounds    (scaled ({ 99,  13, 84, 36 }));
    autoGainBtn.setBounds (scaled ({ 179, 13, 106, 36 }));
    osBox.setBounds       (scaled ({ 281, 13, 102, 36 }));
    freezeBtn.setBounds   (scaled ({ 379, 13, 46, 36 }));
}

void SlewRateEditor::timerCallback()
{
    display.pullData();

    inMeter.setLevel (proc.inPeak.exchange (0.0f));
    const float ratio = proc.clipRatio.exchange (1.0f);
    const bool bypassed = proc.apvts.getRawParameterValue (ParamIDs::bypass)->load() > 0.5f;
    outMeter.update (proc.outPeakL.exchange (0.0f), proc.outPeakR.exchange (0.0f),
                     bypassed ? 0.0f : juce::Decibels::gainToDecibels (ratio, -60.0f), proc.getCeilingGain());

    const bool agOn = proc.apvts.getRawParameterValue (ParamIDs::autoGain)->load() > 0.5f;
    display.setStats (juce::Decibels::gainToDecibels (ratio, -60.0f),
                      juce::Decibels::gainToDecibels (proc.autoGainLin.load(), -60.0f), agOn);
    display.repaint();
}
