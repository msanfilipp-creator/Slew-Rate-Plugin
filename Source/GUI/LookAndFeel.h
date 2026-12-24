#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Dark, flat palette (approved Dec 2026): near-black base, muted section
// colours, slate-blue input wave under a light output line.
namespace Palette
{
    const juce::Colour bgTop      { 0xff13171c };
    const juce::Colour bgBottom   { 0xff0d1014 };
    const juce::Colour panel      { 0xff161a20 };
    const juce::Colour text       { 0xffe4e6e9 };
    const juce::Colour textMuted  { 0xff7c838d };
    const juce::Colour neutral    { 0xffaab2bc }; // input / output controls

    const juce::Colour green      { 0xff4e9c93 }; // Slew (teal)
    const juce::Colour blue       { 0xff7f88d1 }; // Colour (periwinkle)
    const juce::Colour red        { 0xffd0504a }; // Clip
    const juce::Colour amber      { 0xffc9a55a }; // meter only
    const juce::Colour active     { 0xff5a8fd6 }; // Delta / Auto Gain / freeze when on

    const juce::Colour display    { 0xff0a0c0f };
    const juce::Colour knobFace   { 0xff1c2028 };
    const juce::Colour knobTrack  { 0xff2a2f38 };
    const juce::Colour curve      { 0xffe4e6e9 };
    const juce::Colour waveIn     { 0xff5b6e96 }; // input: slate blue fill
    const juce::Colour waveOut    { 0xffdce2e8 }; // output: light line on top
}

inline juce::Font uiFont (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Colour accentOf (const juce::Component& c, juce::Colour fallback = Palette::neutral)
{
    const auto v = c.getProperties()["accent"];
    return v.isVoid() ? fallback : juce::Colour ((juce::uint32) (juce::int64) v);
}

// Draws one panel: a flat, see-through dark sheet. The only outline is a
// hairline along the top that fades to nothing down the sides.
inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour tint, float tintAmount,
                       float radius, float scale)
{
    juce::ignoreUnused (scale);
    g.setColour (Palette::panel.withAlpha (0.88f));
    g.fillRoundedRectangle (r, radius);
    if (tintAmount > 0.0f)
    {
        g.setColour (tint.withAlpha (tintAmount * 0.5f));
        g.fillRoundedRectangle (r, radius);
    }

    const float fade = juce::jmin (r.getHeight() * 0.5f, 90.0f * scale);
    const auto edge = tintAmount > 0.0f ? tint.interpolatedWith (juce::Colours::white, 0.35f)
                                        : juce::Colours::white;
    juce::ColourGradient line (edge.withAlpha (0.30f), 0, r.getY(),
                               edge.withAlpha (0.0f), 0, r.getY() + fade, false);
    g.setGradientFill (line);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// Top-bar button body: slightly rounded corners like the panels. When on it
// glows in its accent colour; "solid" buttons (Bypass) fill with the colour.
inline void drawBarButton (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool highlighted,
                           juce::Colour accent, bool solid = false)
{
    const float rad = r.getHeight() * 0.24f;
    if (on)
    {
        const float spread = r.getHeight() * 0.06f;
        for (int i = 3; i >= 1; --i) // soft outer glow
        {
            g.setColour (accent.withAlpha (0.07f * (float) (4 - i)));
            g.fillRoundedRectangle (r.expanded ((float) i * spread), rad + (float) i * spread);
        }
        g.setColour (solid ? accent.withAlpha (0.9f) : accent.withAlpha (0.45f));
        g.fillRoundedRectangle (r, rad);
        g.setColour (accent.brighter (0.3f).withAlpha (0.8f));
        g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
    }
    else
    {
        g.setColour (juce::Colours::white.withAlpha (highlighted ? 0.07f : 0.04f));
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
    }
}

// Icon toggle that freezes the waveform: pause bars, or a play triangle when frozen.
class FreezeButton : public juce::Button
{
public:
    FreezeButton() : juce::Button ("Freeze")
    {
        setClickingTogglesState (true);
        setTooltip ("Freeze the waveform. Scroll or pinch over the graph to zoom.");
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced ((float) getHeight() * 0.14f);
        const bool on = getToggleState();
        drawBarButton (g, r, on, highlighted, Palette::active);

        const auto c = r.getCentre();
        const float h = r.getHeight() * 0.32f;
        g.setColour (on ? Palette::text : Palette::textMuted);
        if (on)
        {
            juce::Path tri;
            tri.addTriangle (c.x - h * 0.6f, c.y - h, c.x - h * 0.6f, c.y + h, c.x + h * 0.9f, c.y);
            g.fillPath (tri);
        }
        else
        {
            g.fillRoundedRectangle (c.x - h * 0.75f, c.y - h, h * 0.5f, h * 2.0f, 1.0f);
            g.fillRoundedRectangle (c.x + h * 0.25f, c.y - h, h * 0.5f, h * 2.0f, 1.0f);
        }
    }
};

class SlewLookAndFeel : public juce::LookAndFeel_V4
{
public:
    // Vertical fader: thin track, fill from the centre (0 dB) to the handle,
    // dB ticks, and a flat pill handle.
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float, float, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, s);
            return;
        }

        const auto accent = accentOf (s);
        const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const float cx = r.getCentreX();
        const float trackW = juce::jmax (3.0f, r.getWidth() * 0.12f);
        const float handleH = juce::jmax (8.0f, r.getWidth() * 0.32f);
        const auto track = juce::Rectangle<float> (cx - trackW * 0.5f, r.getY(), trackW, r.getHeight());

        // Ticks every 6 dB, longer at 0.
        const double lo = s.getMinimum(), hi = s.getMaximum();
        for (double db = std::ceil (lo / 6.0) * 6.0; db <= hi; db += 6.0)
        {
            const float ty = (float) s.getPositionOfValue (db);
            const float len = db == 0.0 ? r.getWidth() * 0.42f : r.getWidth() * 0.22f;
            g.setColour (juce::Colours::white.withAlpha (db == 0.0 ? 0.35f : 0.14f));
            g.fillRect (cx - len, ty - 0.5f, len * 2.0f, 1.0f);
        }

        g.setColour (Palette::knobTrack);
        g.fillRoundedRectangle (track, trackW * 0.5f);

        const float zeroY = (float) s.getPositionOfValue (0.0);
        auto fill = juce::Rectangle<float> (track.getX(), juce::jmin (zeroY, sliderPos), trackW, std::abs (sliderPos - zeroY));
        g.setColour (accent);
        g.fillRoundedRectangle (fill, trackW * 0.5f);

        auto handle = juce::Rectangle<float> (r.getWidth() * 0.62f, handleH).withCentre ({ cx, sliderPos });
        g.setColour (Palette::knobTrack);
        g.fillRoundedRectangle (handle, handleH * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (handle.reduced (0.5f), handleH * 0.5f, 1.0f);
        g.setColour (accent);
        g.fillRect (handle.getX() + handle.getWidth() * 0.25f, sliderPos - 0.75f, handle.getWidth() * 0.5f, 1.5f);
    }

    SlewLookAndFeel()
    {
        setColour (juce::ComboBox::textColourId, Palette::text);
        setColour (juce::ComboBox::arrowColourId, Palette::textMuted);
        setColour (juce::PopupMenu::backgroundColourId, Palette::bgTop);
        setColour (juce::PopupMenu::textColourId, Palette::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::active.withAlpha (0.6f));
        setColour (juce::PopupMenu::highlightedTextColourId, Palette::text);
        setColour (juce::TooltipWindow::backgroundColourId, Palette::bgTop);
        setColour (juce::TooltipWindow::textColourId, Palette::text);
        setColour (juce::TooltipWindow::outlineColourId, Palette::textMuted.withAlpha (0.4f));
    }

    // Flat knob: solid dark face with a thick ring around it. The ring is a
    // dark track with the value arc in the section colour, and a short light
    // pointer on the face. No gradients, no glow.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds  = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float size   = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto  centre = bounds.getCentre();
        const auto  accent = accentOf (slider);
        const bool  bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);

        const float arcW  = juce::jmax (3.0f, size * 0.075f);
        const float arcR  = size * 0.5f - arcW * 0.5f - 1.0f;
        const float faceR = arcR - arcW * 0.5f - juce::jmax (1.5f, size * 0.025f);
        const float ang   = startAngle + pos * (endAngle - startAngle);
        const auto  stroke = juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::butt);

        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Palette::knobTrack);
        g.strokePath (track, stroke);

        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        if (std::abs (ang - from) > 0.01f)
        {
            juce::Path value;
            value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (from, ang), juce::jmax (from, ang), true);
            g.setColour (accent);
            g.strokePath (value, stroke);
        }

        g.setColour (Palette::knobFace);
        g.fillEllipse (centre.x - faceR, centre.y - faceR, faceR * 2.0f, faceR * 2.0f);

        const auto p1 = centre.getPointOnCircumference (faceR * 0.45f, ang);
        const auto p2 = centre.getPointOnCircumference (faceR * 0.85f, ang);
        g.setColour (Palette::text);
        g.drawLine ({ p1, p2 }, juce::jmax (1.5f, size * 0.035f));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced ((float) b.getHeight() * 0.14f); // room for the glow
        const bool on = b.getToggleState();
        drawBarButton (g, r, on, highlighted, accentOf (b, Palette::active), (bool) b.getProperties()["solid"]);

        g.setColour (on || down ? Palette::text : Palette::textMuted);
        g.setFont (uiFont (r.getHeight() * 0.42f, true));
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox&) override
    {
        const float w = (float) width, h = (float) height;
        auto r = juce::Rectangle<float> (0, 0, w, h).reduced (h * 0.14f);
        drawBarButton (g, r, false, false, Palette::active);

        juce::Path arrow;
        const float ax = w - h * 0.6f, ay = h * 0.5f, s = h * 0.12f;
        arrow.addTriangle (ax - s, ay - s * 0.5f, ax + s, ay - s * 0.5f, ax, ay + s * 0.7f);
        g.setColour (Palette::textMuted);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override { return uiFont ((float) box.getHeight() * 0.31f, true); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (box.getHeight() / 3, 1, box.getWidth() - box.getHeight(), box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centred);
    }

    juce::Font getPopupMenuFont() override { return uiFont (15.0f, true); }
};
