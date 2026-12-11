#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

namespace vm::ui
{

namespace Colours
{
    inline const juce::Colour kBackground       { 0xff121316 }; // Matte deep charcoal
    inline const juce::Colour kPanelRecessed    { 0xff0d0e11 }; // Visualizer recessed surface
    inline const juce::Colour kControlSurface   { 0xff1c1e22 }; // Brushed dark grey
    inline const juce::Colour kControlHover     { 0xff23262c }; // Subtle hover state
    inline const juce::Colour kHairline         { 0xff26282e }; // 1px architectural divider
    inline const juce::Colour kGridSubtle       { 0xff1a1c21 }; // Visualizer inner grid
    inline const juce::Colour kBevelRim         { 0xff2f323b }; // Machined hardware rim
    inline const juce::Colour kGrooveDark       { 0xff090a0c }; // Knob recess groove
    inline const juce::Colour kTextPrimary      { 0xffeaecef }; // Crisp studio white
    inline const juce::Colour kTextMuted        { 0xff7b808b }; // Technical label grey
    inline const juce::Colour kAccentAmber      { 0xffe07a3f }; // Warm studio amber/copper
    inline const juce::Colour kAccentAmberDim   { 0xff6e3e22 }; // Muted amber
} // namespace Colours

/**
 * Boutique studio hardware LookAndFeel (Braun / Teenage Engineering / FabFilter inspired).
 * Strictly flat architectural geometry, crisp 1px hairlines, zero neon glows or AI gradients.
 */
class CustomLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    CustomLookAndFeel()
    {
        setColour (juce::ResizableWindow::backgroundColourId, Colours::kBackground);
        setColour (juce::ComboBox::backgroundColourId,        Colours::kControlSurface);
        setColour (juce::ComboBox::outlineColourId,           Colours::kHairline);
        setColour (juce::ComboBox::textColourId,              Colours::kTextPrimary);
        setColour (juce::ComboBox::arrowColourId,             Colours::kAccentAmber);
        setColour (juce::PopupMenu::backgroundColourId,       Colours::kControlSurface);
        setColour (juce::PopupMenu::textColourId,             Colours::kTextPrimary);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::kBackground);
        setColour (juce::PopupMenu::highlightedTextColourId,  Colours::kAccentAmber);
        setColour (juce::TextButton::buttonColourId,          Colours::kControlSurface);
        setColour (juce::TextButton::textColourOffId,         Colours::kTextPrimary);
        setColour (juce::TextButton::textColourOnId,          Colours::kAccentAmber);
    }

    static juce::Font makeMonoFont (float heightPx, bool bold = false)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                              heightPx,
                                              bold ? juce::Font::bold : juce::Font::plain));
    }

    static juce::Font makeSansFont (float heightPx, bool bold = false)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(),
                                              heightPx,
                                              bold ? juce::Font::bold : juce::Font::plain));
    }

    void drawRotarySlider (juce::Graphics& g,
                           int x, int y, int width, int height,
                           float sliderPosProportional,
                           float rotaryStartAngle,
                           float rotaryEndAngle,
                           juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
        const float diameter = juce::jmin (bounds.getWidth(), bounds.getHeight());
        if (diameter <= 10.0f)
            return;

        const float radius = diameter * 0.5f;
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY();
        const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

        const bool isHovered  = slider.isMouseOverOrDragging();
        const bool isDragging = slider.isMouseButtonDown();

        // 1. Precision radial scale ticks (11 hardware graduation marks)
        constexpr int kNumTicks = 11;
        const float tickInner = radius - 4.0f;
        const float tickOuter = radius + 0.5f;
        for (int i = 0; i < kNumTicks; ++i)
        {
            const float norm = static_cast<float> (i) / static_cast<float> (kNumTicks - 1);
            const float tickA = rotaryStartAngle + norm * (rotaryEndAngle - rotaryStartAngle);
            const float dx = std::sin (tickA);
            const float dy = -std::cos (tickA);
            const bool major = (i == 0 || i == 5 || i == 10);
            const bool active = (norm <= sliderPosProportional + 0.005f);

            g.setColour (active ? Colours::kAccentAmber.withAlpha (major ? 0.95f : 0.65f)
                                : Colours::kHairline.brighter (major ? 0.2f : 0.0f));
            g.drawLine (cx + dx * (major ? tickInner - 1.2f : tickInner),
                        cy + dy * (major ? tickInner - 1.2f : tickInner),
                        cx + dx * tickOuter,
                        cy + dy * tickOuter,
                        major ? 1.35f : 1.0f);
        }

        // 2. Background & active value arcs
        const float arcRadius = radius - 7.5f;
        constexpr float arcStroke = 2.1f;

        juce::Path bgArc;
        bgArc.addCentredArc (cx, cy, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (Colours::kHairline);
        g.strokePath (bgArc, juce::PathStrokeType (arcStroke, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        if (sliderPosProportional > 0.002f)
        {
            juce::Path valArc;
            valArc.addCentredArc (cx, cy, arcRadius, arcRadius, 0.0f, rotaryStartAngle, angle, true);
            g.setColour (Colours::kAccentAmber);
            g.strokePath (valArc, juce::PathStrokeType (arcStroke, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }

        // 3. Machined brushed dark-grey knob cap (flat, crisp 1px rim)
        const float capRadius = arcRadius - 5.5f;
        const auto capRect = juce::Rectangle<float> (cx - capRadius, cy - capRadius, capRadius * 2.0f, capRadius * 2.0f);

        g.setColour (Colours::kGrooveDark);
        g.fillEllipse (capRect.expanded (1.5f));

        g.setColour (isHovered ? Colours::kControlHover : Colours::kControlSurface);
        g.fillEllipse (capRect);

        g.setColour (isDragging ? Colours::kAccentAmber.withAlpha (0.75f) : Colours::kBevelRim);
        g.drawEllipse (capRect.reduced (0.5f), 1.0f);

        // Subtle inner lathe hairline
        g.setColour (Colours::kBackground.withAlpha (0.5f));
        g.drawEllipse (capRect.reduced (capRadius * 0.27f), 0.9f);

        // 4. Crisp milled indicator notch
        const float px = std::sin (angle);
        const float py = -std::cos (angle);
        g.setColour (isDragging ? Colours::kAccentAmber : Colours::kTextPrimary);
        g.drawLine (cx + px * (capRadius * 0.28f), cy + py * (capRadius * 0.28f),
                    cx + px * (capRadius - 2.2f),  cy + py * (capRadius - 2.2f),
                    2.0f);
    }

    void drawButtonBackground (juce::Graphics& g,
                               juce::Button& button,
                               const juce::Colour&,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool isOn = button.getToggleState();

        juce::Colour fill = Colours::kControlSurface;
        if (shouldDrawButtonAsDown)
            fill = Colours::kBackground;
        else if (isOn)
            fill = Colours::kAccentAmber.withAlpha (0.14f);
        else if (shouldDrawButtonAsHighlighted)
            fill = Colours::kControlHover;

        g.setColour (fill);
        g.fillRoundedRectangle (bounds, 2.0f);

        g.setColour ((isOn || shouldDrawButtonAsHighlighted) ? Colours::kAccentAmber : Colours::kHairline);
        g.drawRoundedRectangle (bounds, 2.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g,
                         juce::TextButton& button,
                         bool shouldDrawButtonAsHighlighted,
                         bool) override
    {
        const bool isOn = button.getToggleState();
        g.setFont (makeMonoFont (11.0f, true));
        g.setColour (isOn ? Colours::kAccentAmber
                          : (shouldDrawButtonAsHighlighted ? Colours::kTextPrimary
                                                           : Colours::kTextPrimary.withAlpha (0.90f)));
        g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (4, 1),
                          juce::Justification::centred, 1);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int, int, int, int, juce::ComboBox& box) override
    {
        const auto bounds = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
        const bool hovered = box.isMouseOver();

        g.setColour (isButtonDown ? Colours::kBackground
                                  : (hovered ? Colours::kControlHover : Colours::kControlSurface));
        g.fillRoundedRectangle (bounds, 2.0f);

        g.setColour (hovered ? Colours::kAccentAmber : Colours::kHairline);
        g.drawRoundedRectangle (bounds, 2.0f, 1.0f);

        // Minimalist geometric chevron on the right
        const float arrowX = bounds.getRight() - 14.0f;
        const float arrowY = bounds.getCentreY();
        juce::Path chevron;
        chevron.startNewSubPath (arrowX - 3.5f, arrowY - 1.8f);
        chevron.lineTo (arrowX, arrowY + 2.2f);
        chevron.lineTo (arrowX + 3.5f, arrowY - 1.8f);

        g.setColour (Colours::kAccentAmber);
        g.strokePath (chevron, juce::PathStrokeType (1.4f));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override
    {
        return makeMonoFont (11.5f, false);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 26, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    juce::Font getPopupMenuFont() override
    {
        return makeMonoFont (11.5f, false);
    }
};

} // namespace vm::ui
