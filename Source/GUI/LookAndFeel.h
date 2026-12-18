#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Colours follow the "competition plate" palette (25 green, 45 blue,
// 55 red, 35 amber on a charcoal platform), lifted a little so they read on
// a dark background. Each section is a sheet of lightly tinted glass.
namespace Palette
{
    const juce::Colour bgTop      { 0xff222b31 };
    const juce::Colour bgBottom   { 0xff151b1f };
    const juce::Colour text       { 0xfff4f2ec };
    const juce::Colour textMuted  { 0xffa9b3bb };
    const juce::Colour neutral    { 0xffdfe4e8 }; // input / output glass

    const juce::Colour green      { 0xff62b386 }; // Slew
    const juce::Colour blue       { 0xff74a2cc }; // Colour
    const juce::Colour red        { 0xffe0484a }; // Clip: a true red, apart from the orange input
    const juce::Colour amber      { 0xffd2a953 };

    const juce::Colour display    { 0xff10151a };
    const juce::Colour knobFace   { 0xff1e252b };
    const juce::Colour curve      { 0xfff8f6f0 };
    const juce::Colour waveIn     { 0xffe26223 }; // input: EZdrummer orange, contrasts with the blue output
    const juce::Colour waveOut    { 0xff74a2cc };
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

// Draws one glass panel: a translucent, slightly tinted sheet with a bright
// top edge and a hairline border. tintAmount 0 gives clear glass.
inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour tint, float tintAmount,
                       float radius, float scale)
{
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillRoundedRectangle (r.translated (0, 4.0f * scale).expanded (1.0f * scale), radius);

    // Frosting: darkens what's behind so controls stay readable over the waveform.
    g.setColour (Palette::bgBottom.withAlpha (0.55f));
    g.fillRoundedRectangle (r, radius);

    const auto base = juce::Colours::white.interpolatedWith (tint, juce::jlimit (0.0f, 1.0f, tintAmount * 4.0f));
    juce::ColourGradient fill (base.withAlpha (0.075f + tintAmount * 0.5f), 0, r.getY(),
                               base.withAlpha (0.03f + tintAmount * 0.25f), 0, r.getBottom(), false);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (r, radius);

    // Sheen across the top third
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.07f), 0, r.getY(),
                                juce::Colours::white.withAlpha (0.0f), 0, r.getY() + r.getHeight() * 0.35f, false);
    g.setGradientFill (sheen);
    g.fillRoundedRectangle (r, radius);

    g.setColour (base.withAlpha (0.16f + tintAmount));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + radius, r.getRight() - radius);
}

// Top-bar button body: slightly rounded corners like the panels. When on it
// glows in its accent colour; "solid" buttons (Bypass) fill with the colour.
inline void drawBarButton (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool highlighted,
                           juce::Colour accent, bool solid = false)
{
    const float rad = r.getHeight() * 0.24f;
    if (on)
    {
        const float spread = r.getHeight() * 0.07f;
        for (int i = 4; i >= 1; --i) // soft outer glow
        {
            g.setColour (accent.withAlpha (0.09f * (float) (5 - i)));
            g.fillRoundedRectangle (r.expanded ((float) i * spread), rad + (float) i * spread);
        }
        g.setColour (solid ? accent.withAlpha (0.9f) : accent.brighter (0.15f).withAlpha (0.55f));
        g.fillRoundedRectangle (r, rad);
        g.setColour (accent.brighter (0.5f));
        g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.2f);
    }
    else
    {
        g.setColour (juce::Colours::white.withAlpha (highlighted ? 0.08f : 0.05f));
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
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
        drawBarButton (g, r, on, highlighted, Palette::blue);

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

        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (track, trackW * 0.5f);

        const float zeroY = (float) s.getPositionOfValue (0.0);
        auto fill = juce::Rectangle<float> (track.getX(), juce::jmin (zeroY, sliderPos), trackW, std::abs (sliderPos - zeroY));
        g.setColour (accent.withAlpha (0.25f));
        g.fillRoundedRectangle (fill.expanded (2.0f, 0), trackW);
        g.setColour (accent);
        g.fillRoundedRectangle (fill, trackW * 0.5f);

        auto handle = juce::Rectangle<float> (r.getWidth() * 0.62f, handleH).withCentre ({ cx, sliderPos });
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (handle.translated (0, 1.5f), handleH * 0.5f);
        g.setGradientFill (juce::ColourGradient (Palette::knobFace.brighter (0.35f), 0, handle.getY(),
                                                 Palette::knobFace, 0, handle.getBottom(), false));
        g.fillRoundedRectangle (handle, handleH * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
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
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::blue.withAlpha (0.6f));
        setColour (juce::PopupMenu::highlightedTextColourId, Palette::text);
        setColour (juce::TooltipWindow::backgroundColourId, Palette::bgTop);
        setColour (juce::TooltipWindow::textColourId, Palette::text);
        setColour (juce::TooltipWindow::outlineColourId, Palette::textMuted.withAlpha (0.4f));
    }

    // Flat, modern knob: dark face, thin track, coloured value arc, pointer.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds  = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float size   = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const auto  centre = bounds.getCentre();
        const auto  accent = accentOf (slider);
        const bool  bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);

        const float arcW  = juce::jmax (2.0f, size * 0.05f);
        const float arcR  = size * 0.5f - arcW;
        const float faceR = arcR - arcW * 1.6f;
        const float ang   = startAngle + pos * (endAngle - startAngle);

        // Track
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.strokePath (track, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Value arc (from the start, or from the centre for bipolar controls)
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        if (std::abs (ang - from) > 0.01f)
        {
            juce::Path value;
            value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, juce::jmin (from, ang), juce::jmax (from, ang), true);
            g.setColour (accent.withAlpha (0.25f));
            g.strokePath (value, juce::PathStrokeType (arcW * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (accent);
            g.strokePath (value, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Face
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (centre.x - faceR, centre.y - faceR + size * 0.025f, faceR * 2.0f, faceR * 2.0f);
        juce::ColourGradient face (Palette::knobFace.brighter (0.25f), centre.x, centre.y - faceR,
                                   Palette::knobFace.darker (0.35f), centre.x, centre.y + faceR, false);
        g.setGradientFill (face);
        g.fillEllipse (centre.x - faceR, centre.y - faceR, faceR * 2.0f, faceR * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (centre.x - faceR, centre.y - faceR, faceR * 2.0f, faceR * 2.0f, 1.0f);

        // Pointer
        const auto p1 = centre.getPointOnCircumference (faceR * 0.42f, ang);
        const auto p2 = centre.getPointOnCircumference (faceR * 0.86f, ang);
        g.setColour (Palette::text);
        g.drawLine ({ p1, p2 }, juce::jmax (1.5f, size * 0.03f));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced ((float) b.getHeight() * 0.14f); // room for the glow
        const bool on = b.getToggleState();
        drawBarButton (g, r, on, highlighted, accentOf (b, Palette::blue), (bool) b.getProperties()["solid"]);

        g.setColour (on || down ? Palette::text : Palette::textMuted);
        g.setFont (uiFont (r.getHeight() * 0.42f, true));
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox&) override
    {
        const float w = (float) width, h = (float) height;
        auto r = juce::Rectangle<float> (0, 0, w, h).reduced (h * 0.14f);
        drawBarButton (g, r, false, false, Palette::blue);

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
