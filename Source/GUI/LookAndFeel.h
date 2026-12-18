#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Visual language: the dark, glowing display of a modern mixing plug-in,
// framed by burgundy hardware panels with teal knobs and dotted value rings.
namespace Palette
{
    const juce::Colour background   { 0xff16171b };
    const juce::Colour topBar       { 0xff1f2126 };
    const juce::Colour panelTop     { 0xff7a4652 };
    const juce::Colour panelBottom  { 0xff5c3440 };
    const juce::Colour panelEdge    { 0xff2a171d };
    const juce::Colour cream        { 0xffeee3d6 };
    const juce::Colour creamDim     { 0xffb9a79c };
    const juce::Colour teal         { 0xff27a99c };
    const juce::Colour tealBright   { 0xff5fe3d2 };
    const juce::Colour tealDark     { 0xff0d4d48 };
    const juce::Colour dotOff       { 0xff3a2228 };
    const juce::Colour display      { 0xff0e1013 };
    const juce::Colour curve        { 0xfffff2e0 };
    const juce::Colour waveIn       { 0xff3d8f8a };
    const juce::Colour waveOut      { 0xffe2667a };
    const juce::Colour amber        { 0xfff2b347 };
}

inline juce::Font uiFont (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

class SlewLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SlewLookAndFeel()
    {
        setColour (juce::ComboBox::backgroundColourId, Palette::display);
        setColour (juce::ComboBox::textColourId, Palette::cream);
        setColour (juce::ComboBox::outlineColourId, Palette::panelTop);
        setColour (juce::ComboBox::arrowColourId, Palette::tealBright);
        setColour (juce::PopupMenu::backgroundColourId, Palette::topBar);
        setColour (juce::PopupMenu::textColourId, Palette::cream);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::teal);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float size   = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto  centre = bounds.getCentre();
        const bool  bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);

        // Dotted value ring
        const int   numDots = 31;
        const float dotR    = juce::jmax (1.1f, size * 0.024f);
        const float ringR   = size * 0.5f - dotR - 1.0f;
        const float lo = bipolar ? juce::jmin (pos, 0.5f) : 0.0f;
        const float hi = bipolar ? juce::jmax (pos, 0.5f) : pos;

        for (int k = 0; k < numDots; ++k)
        {
            const float t   = (float) k / (float) (numDots - 1);
            const float ang = startAngle + t * (endAngle - startAngle);
            const float eps = 0.5f / (float) (numDots - 1);
            const bool  lit = t >= lo - eps && t <= hi + eps;
            const auto  p   = centre.getPointOnCircumference (ringR, ang);
            if (lit)
            {
                g.setColour (Palette::tealBright.withAlpha (0.25f));
                g.fillEllipse (p.x - dotR * 2.0f, p.y - dotR * 2.0f, dotR * 4.0f, dotR * 4.0f);
            }
            g.setColour (lit ? Palette::tealBright : Palette::dotOff);
            g.fillEllipse (p.x - dotR, p.y - dotR, dotR * 2.0f, dotR * 2.0f);
        }

        // Knob body
        const float kr = ringR - dotR * 3.0f;
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (centre.x - kr + size * 0.02f, centre.y - kr + size * 0.035f, kr * 2.0f, kr * 2.0f);

        juce::ColourGradient body (Palette::tealBright.interpolatedWith (Palette::teal, 0.35f),
                                   centre.x - kr * 0.45f, centre.y - kr * 0.55f,
                                   Palette::tealDark, centre.x + kr * 0.7f, centre.y + kr * 0.9f, true);
        g.setGradientFill (body);
        g.fillEllipse (centre.x - kr, centre.y - kr, kr * 2.0f, kr * 2.0f);

        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (centre.x - kr, centre.y - kr, kr * 2.0f, kr * 2.0f, juce::jmax (1.0f, size * 0.02f));

        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillEllipse (centre.x - kr * 0.55f, centre.y - kr * 0.65f, kr * 0.6f, kr * 0.4f);

        // Pointer
        const float ang = startAngle + pos * (endAngle - startAngle);
        const auto p1 = centre.getPointOnCircumference (kr * 0.35f, ang);
        const auto p2 = centre.getPointOnCircumference (kr * 0.88f, ang);
        g.setColour (Palette::cream);
        g.drawLine ({ p1, p2 }, juce::jmax (1.5f, size * 0.035f));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();
        const auto accent = b.getProperties().contains ("accent")
                              ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["accent"])
                              : Palette::teal;

        g.setColour (on ? accent : Palette::display);
        g.fillRoundedRectangle (r, r.getHeight() * 0.25f);
        g.setColour (on ? accent.brighter (0.4f) : Palette::panelTop.withAlpha (highlighted ? 1.0f : 0.7f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.25f, 1.0f);

        g.setColour (on ? juce::Colours::black : (down ? Palette::cream : Palette::creamDim));
        g.setFont (uiFont (r.getHeight() * 0.42f, true));
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const float w = (float) width, h = (float) height;
        auto r = juce::Rectangle<float> (0, 0, w, h).reduced (1.0f);
        g.setColour (Palette::display);
        g.fillRoundedRectangle (r, h * 0.25f);
        g.setColour (box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, h * 0.25f, 1.0f);

        juce::Path arrow;
        const float ax = w - h * 0.55f, ay = h * 0.5f, s = h * 0.13f;
        arrow.addTriangle (ax - s, ay - s * 0.5f, ax + s, ay - s * 0.5f, ax, ay + s * 0.7f);
        g.setColour (Palette::tealBright);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override { return uiFont ((float) box.getHeight() * 0.48f, true); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (4, 1, box.getWidth() - box.getHeight(), box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centred);
    }

    juce::Font getPopupMenuFont() override { return uiFont (15.0f, true); }
};
