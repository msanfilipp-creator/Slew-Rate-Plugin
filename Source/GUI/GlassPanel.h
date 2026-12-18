#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "LookAndFeel.h"

// A glass sheet that floats over the display and can be tucked away:
// bottom panels slide down to their title strip, side panels slide out to
// a thin tab on the left or right edge. Click the chevron (or the title
// strip) to toggle.
class GlassPanel : public juce::Component
{
public:
    enum class Side { left, right, bottom };

    static constexpr float radius = 10.0f; // shared with the display (base units)
    static constexpr float strip  = 28.0f; // title strip height
    static constexpr float tab    = 24.0f; // visible width of a collapsed side panel

    GlassPanel (const juce::String& panelTitle, juce::Colour panelTint, float panelTintAmount, Side panelSide)
        : title (panelTitle), tint (panelTint), tintAmount (panelTintAmount), side (panelSide)
    {
        setInterceptsMouseClicks (true, true);
    }

    std::function<void()> onToggle;

    void setScale (float s) { scale = s; repaint(); }
    Side getSide() const { return side; }
    bool isCollapsed() const { return collapsed; }

    void setCollapsed (bool shouldCollapse)
    {
        collapsed = shouldCollapse;
        for (auto* c : getChildren())
            c->setVisible (! collapsed);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawGlass (g, r, tint, tintAmount, radius * scale, scale);

        const auto titleColour = tintAmount > 0.0f ? tint : Palette::text;
        g.setColour (titleColour);
        g.setFont (uiFont (13.0f * scale, true));

        if (collapsed && side != Side::bottom)
        {
            // Vertical title down the visible tab
            const auto tabArea = visibleTab();
            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi,
                                                             tabArea.getCentreX(), tabArea.getCentreY()));
            const auto rotated = juce::Rectangle<float> (tabArea.getHeight(), tabArea.getWidth())
                                     .withCentre (tabArea.getCentre());
            g.drawText (title, rotated, juce::Justification::centred);
        }
        else
        {
            g.drawText (title, r.withHeight (strip * scale), juce::Justification::centred);
        }

        drawChevron (g, chevronArea(), titleColour.withAlpha (0.8f));
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (toggleArea().contains (e.position) ? juce::MouseCursor::PointingHandCursor
                                                           : juce::MouseCursor::NormalCursor);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (toggleArea().contains (e.position) && onToggle)
            onToggle();
    }

private:
    juce::Rectangle<float> visibleTab() const
    {
        const auto r = getLocalBounds().toFloat();
        return side == Side::left ? r.withLeft (r.getRight() - tab * scale)
                                  : r.withWidth (tab * scale);
    }

    juce::Rectangle<float> chevronArea() const
    {
        const auto r = getLocalBounds().toFloat();
        const float s = strip * scale;
        switch (side)
        {
            case Side::left:   return { r.getRight() - tab * scale, 0.0f, tab * scale, s };
            case Side::right:  return { 0.0f, 0.0f, tab * scale, s };
            case Side::bottom: break;
        }
        return { r.getRight() - s - 4.0f * scale, 0.0f, s, s };
    }

    juce::Rectangle<float> toggleArea() const
    {
        if (side == Side::bottom)
            return getLocalBounds().toFloat().withHeight (strip * scale);
        return collapsed ? visibleTab() : chevronArea();
    }

    void drawChevron (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) const
    {
        // Points the way the panel will move when clicked.
        const float sz = 4.5f * scale;
        const auto c = area.getCentre();
        juce::Path p;
        auto chevron = [&] (float dx1, float dy1, float dx2, float dy2)
        {
            p.startNewSubPath (c.x + dx1, c.y + dy1);
            p.lineTo (c);
            p.lineTo (c.x + dx2, c.y + dy2);
        };

        const bool towardsEdge = ! collapsed;
        switch (side)
        {
            case Side::left:   towardsEdge ? chevron (sz * 0.6f, -sz, sz * 0.6f, sz) : chevron (-sz * 0.6f, -sz, -sz * 0.6f, sz); break;
            case Side::right:  towardsEdge ? chevron (-sz * 0.6f, -sz, -sz * 0.6f, sz) : chevron (sz * 0.6f, -sz, sz * 0.6f, sz); break;
            case Side::bottom: towardsEdge ? chevron (-sz, -sz * 0.6f, sz, -sz * 0.6f) : chevron (-sz, sz * 0.6f, sz, sz * 0.6f); break;
        }
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.6f * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::String title;
    juce::Colour tint;
    float tintAmount;
    Side side;
    bool collapsed = false;
    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GlassPanel)
};
