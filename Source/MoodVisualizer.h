#pragma once

#include "CustomLookAndFeel.h"
#include "VocalMoodDSP.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>

namespace vm::ui
{

/**
 * Central Technical Frequency-Response, Ducking & Texture Visualizer for VocalMood v1.1.
 */
class MoodVisualizer final : public juce::Component
{
public:
    explicit MoodVisualizer (juce::RangedAudioParameter& textureTypeParam)
        : textureAttachment (textureTypeParam,
                             [this] (float newValue)
                             {
                                 activeTextureIdx = juce::jlimit (0, 3, juce::roundToInt (newValue));
                                 repaint();
                             },
                             nullptr)
    {
        textureAttachment.sendInitialUpdate();
        setOpaque (true);
        setRepaintsOnMouseActivity (true);
    }

    void updateTelemetry (vm::dsp::DeviceModel deviceModel, float bandwidth01,
                          float texture01, float duck01, bool bypassed,
                          float outLevel, float texLevel, float duckReduction)
    {
        activeDevice = deviceModel;
        bandwidth    = juce::jlimit (0.0f, 1.0f, bandwidth01);
        texture      = juce::jlimit (0.0f, 1.0f, texture01);
        duckAmount   = juce::jlimit (0.0f, 1.0f, duck01);
        isBypassed   = bypassed;

        smoothOut  = (outLevel      > smoothOut)  ? outLevel      : smoothOut  * 0.84f;
        smoothTex  = (texLevel      > smoothTex)  ? texLevel      : smoothTex  * 0.82f;
        smoothDuck = (duckReduction > smoothDuck) ? duckReduction : smoothDuck * 0.85f;

        historySig[historyHead] = juce::jlimit (0.0f, 1.0f, std::pow (smoothOut, 0.65f));
        historyTex[historyHead] = juce::jlimit (0.0f, 1.0f, std::pow (smoothTex, 0.72f));
        historyHead = (historyHead + 1u) % kHistoryLen;

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.fillAll (Colours::kPanelRecessed);

        const float rightPanelW = 166.0f;
        const auto rightPanel = bounds.withLeft (bounds.getRight() - rightPanelW);
        const auto plotOuter  = bounds.withRight (rightPanel.getX());

        g.setColour (Colours::kHairline);
        g.drawVerticalLine (static_cast<int> (rightPanel.getX()), bounds.getY(), bounds.getBottom());

        drawFrequencyAndTexturePlot (g, plotOuter);
        drawRightControlColumn (g, rightPanel);

        g.setColour (Colours::kHairline);
        g.drawHorizontalLine (getHeight() - 1, 0.0f, static_cast<float> (getWidth()));
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int idx = textureSegmentAt (e.position);
        if (idx != hoveredTextureIdx)
        {
            hoveredTextureIdx = idx;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hoveredTextureIdx != -1)
        {
            hoveredTextureIdx = -1;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int idx = textureSegmentAt (e.position);
        if (idx >= 0 && idx < 4 && idx != activeTextureIdx)
            textureAttachment.setValueAsCompleteGesture (static_cast<float> (idx));
    }

private:
    static constexpr size_t kHistoryLen = 96;
    static constexpr std::array<const char*, 4> kTextureNames { "VINYL", "TAPE", "STATIC", "ROOM" };

    juce::Rectangle<float> getTextureStackBounds() const noexcept
    {
        const auto bounds = getLocalBounds().toFloat();
        const auto rightPanel = bounds.withLeft (bounds.getRight() - 166.0f);
        return rightPanel.reduced (14.0f, 12.0f).withTrimmedTop (20.0f);
    }

    int textureSegmentAt (juce::Point<float> pos) const noexcept
    {
        const auto stack = getTextureStackBounds();
        if (! stack.contains (pos))
            return -1;

        const float cellH = stack.getHeight() / 4.0f;
        return juce::jlimit (0, 3, static_cast<int> ((pos.y - stack.getY()) / cellH));
    }

    void drawFrequencyAndTexturePlot (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto plot = area.reduced (16.0f, 24.0f).withTrimmedBottom (4.0f);

        constexpr float minFreq = 20.0f;
        constexpr float maxFreq = 20000.0f;
        constexpr float minDb   = -24.0f;
        constexpr float maxDb   = +12.0f;

        auto freqToX = [&] (float hz) -> float
        {
            const float norm = std::log (hz / minFreq) / std::log (maxFreq / minFreq);
            return plot.getX() + norm * plot.getWidth();
        };

        auto dbToY = [&] (float db) -> float
        {
            const float clamped = juce::jlimit (minDb, maxDb, db);
            const float norm = (clamped - minDb) / (maxDb - minDb);
            return plot.getBottom() - norm * plot.getHeight();
        };

        constexpr std::array<float, 8> kGridFreqs { 50.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
        constexpr std::array<const char*, 8> kGridLabels { "50", "100", "250", "500", "1k", "2k", "5k", "10k" };

        g.setFont (CustomLookAndFeel::makeMonoFont (9.0f, false));
        for (size_t i = 0; i < kGridFreqs.size(); ++i)
        {
            const float gx = freqToX (kGridFreqs[i]);
            g.setColour (Colours::kGridSubtle);
            g.drawVerticalLine (static_cast<int> (std::round (gx)), plot.getY(), plot.getBottom());

            g.setColour (Colours::kTextMuted.withAlpha (0.68f));
            g.drawText (kGridLabels[i],
                        juce::Rectangle<float> (gx - 18.0f, plot.getBottom() + 3.0f, 36.0f, 13.0f),
                        juce::Justification::centred, false);
        }

        constexpr std::array<float, 5> kGridDbs { 6.0f, 0.0f, -6.0f, -12.0f, -18.0f };
        for (float db : kGridDbs)
        {
            const float gy = dbToY (db);
            g.setColour (db == 0.0f ? Colours::kHairline : Colours::kGridSubtle);
            g.drawHorizontalLine (static_cast<int> (std::round (gy)), plot.getX(), plot.getRight());
        }

        // Live scrolling signal & texture activity bars
        const float colW = plot.getWidth() / static_cast<float> (kHistoryLen);
        const float meterMaxH = plot.getHeight() * 0.42f;
        for (size_t i = 0; i < kHistoryLen; ++i)
        {
            const size_t idx = (historyHead + i) % kHistoryLen;
            const float x = plot.getX() + static_cast<float> (i) * colW;

            const float sigH = historySig[idx] * meterMaxH;
            if (sigH > 0.5f)
            {
                g.setColour (Colours::kTextPrimary.withAlpha (0.14f));
                g.fillRect (x, plot.getBottom() - sigH, juce::jmax (1.2f, colW - 1.0f), sigH);
            }

            const float texH = historyTex[idx] * meterMaxH * 0.85f;
            if (texH > 0.5f && ! isBypassed)
            {
                g.setColour (Colours::kAccentAmber.withAlpha (0.38f));
                g.fillRect (x, plot.getBottom() - texH, juce::jmax (1.2f, colW - 1.0f), texH);
            }
        }

        // Exact Device-Modeled EQ magnitude curve
        constexpr int kSteps = 160;
        juce::Path curvePath;
        juce::Path fillPath;

        for (int i = 0; i <= kSteps; ++i)
        {
            const float t = static_cast<float> (i) / static_cast<float> (kSteps);
            const float freq = minFreq * std::pow (maxFreq / minFreq, t);
            const float magDb = isBypassed ? 0.0f : vm::dsp::SpeakerBandwidthEQ::getMagnitudeDb (freq, bandwidth, activeDevice);
            const float px = plot.getX() + t * plot.getWidth();
            const float py = dbToY (magDb);

            if (i == 0)
            {
                curvePath.startNewSubPath (px, py);
                fillPath.startNewSubPath (px, plot.getBottom());
                fillPath.lineTo (px, py);
            }
            else
            {
                curvePath.lineTo (px, py);
                fillPath.lineTo (px, py);
            }
        }
        fillPath.lineTo (plot.getRight(), plot.getBottom());
        fillPath.closeSubPath();

        const auto curveColour = isBypassed ? Colours::kTextMuted : Colours::kAccentAmber;
        g.setColour (curveColour.withAlpha (0.11f));
        g.fillPath (fillPath);

        g.setColour (curveColour);
        g.strokePath (curvePath, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto c = vm::dsp::SpeakerBandwidthEQ::computeCurve (bandwidth, activeDevice);
        if (! isBypassed && bandwidth > 0.04f)
        {
            const float mx = freqToX (c.peak1Hz);
            const float my = dbToY (vm::dsp::SpeakerBandwidthEQ::getMagnitudeDb (c.peak1Hz, bandwidth, activeDevice));

            g.setColour (Colours::kPanelRecessed);
            g.fillEllipse (mx - 4.0f, my - 4.0f, 8.0f, 8.0f);
            g.setColour (Colours::kAccentAmber);
            g.drawEllipse (mx - 3.5f, my - 3.5f, 7.0f, 7.0f, 1.4f);
        }

        // Top telemetry header inside visualizer
        const juce::String hpStr = (c.hpfHz >= 1000.0f)
                                       ? juce::String (c.hpfHz * 0.001f, 1) + "k"
                                       : juce::String (juce::roundToInt (c.hpfHz)) + "Hz";
        const juce::String lpStr = (c.lpfHz >= 1000.0f)
                                       ? juce::String (c.lpfHz * 0.001f, 1) + "kHz"
                                       : juce::String (juce::roundToInt (c.lpfHz)) + "Hz";

        g.setFont (CustomLookAndFeel::makeMonoFont (9.5f, false));
        g.setColour (Colours::kTextMuted);
        g.drawText ((c.mono ? "MONO // " : "STEREO // ") + hpStr + " - " + lpStr,
                    area.reduced (16.0f, 5.0f).removeFromTop (15.0f),
                    juce::Justification::centredLeft, false);

        // Live Vocal-Ducking gain reduction readout + Noise info
        const float duckDb = -18.0f * smoothDuck;
        const juce::String duckStr = (duckAmount > 0.02f && ! isBypassed)
                                         ? ("DUCK " + juce::String (duckDb, 1) + " dB   //   ")
                                         : "";

        const juce::String rightMeta = isBypassed
                                           ? "BYPASSED"
                                           : (duckStr + "NOISE " + juce::String (kTextureNames[static_cast<size_t> (activeTextureIdx)])
                                              + " " + juce::String (juce::roundToInt (texture * 100.0f)) + "%");

        g.setColour (isBypassed ? Colours::kTextMuted : Colours::kAccentAmber.withAlpha (0.90f));
        g.drawText (rightMeta,
                    area.reduced (16.0f, 5.0f).removeFromTop (15.0f),
                    juce::Justification::centredRight, false);

        g.setColour (Colours::kHairline);
        g.drawRect (plot, 1.0f);
    }

    void drawRightControlColumn (juce::Graphics& g, juce::Rectangle<float> panel) const
    {
        const auto inner = panel.reduced (14.0f, 12.0f);

        g.setFont (CustomLookAndFeel::makeMonoFont (9.5f, true));
        g.setColour (Colours::kTextMuted);
        g.drawText ("TEXTURE SOURCE", inner.withHeight (14.0f), juce::Justification::centredLeft, false);

        const float dotX = inner.getRight() - 6.0f;
        const float dotY = inner.getY() + 4.0f;
        const float activePulse = isBypassed ? 0.0f : juce::jlimit (0.0f, 1.0f, smoothTex * 1.6f);
        g.setColour (Colours::kControlSurface.interpolatedWith (Colours::kAccentAmber, activePulse));
        g.fillEllipse (dotX, dotY, 6.0f, 6.0f);

        const auto stack = inner.withTrimmedTop (20.0f);
        const float cellH = stack.getHeight() / 4.0f;

        g.setFont (CustomLookAndFeel::makeMonoFont (11.0f, true));
        for (int i = 0; i < 4; ++i)
        {
            const auto cell = juce::Rectangle<float> (
                stack.getX(),
                stack.getY() + static_cast<float> (i) * cellH,
                stack.getWidth(),
                cellH - 4.0f);

            const bool selected = (i == activeTextureIdx);
            const bool hovered  = (i == hoveredTextureIdx);

            g.setColour (selected ? Colours::kBackground
                                  : (hovered ? Colours::kControlHover : Colours::kControlSurface));
            g.fillRoundedRectangle (cell, 2.0f);

            if (selected)
            {
                g.setColour (isBypassed ? Colours::kTextMuted : Colours::kAccentAmber);
                g.fillRect (cell.getX() + 1.0f, cell.getY() + 1.0f, 3.0f, cell.getHeight() - 2.0f);
            }

            g.setColour (selected ? (isBypassed ? Colours::kHairline : Colours::kAccentAmber) : Colours::kHairline);
            g.drawRoundedRectangle (cell, 2.0f, 1.0f);

            g.setColour (selected ? Colours::kTextPrimary : Colours::kTextMuted);
            g.drawText (kTextureNames[static_cast<size_t> (i)],
                        cell.reduced (12.0f, 0.0f),
                        juce::Justification::centredLeft, false);

            g.setFont (CustomLookAndFeel::makeMonoFont (9.0f, false));
            g.setColour (selected ? Colours::kAccentAmber : Colours::kTextMuted.withAlpha (0.5f));
            g.drawText ("0" + juce::String (i + 1),
                        cell.reduced (10.0f, 0.0f),
                        juce::Justification::centredRight, false);
            g.setFont (CustomLookAndFeel::makeMonoFont (11.0f, true));
        }
    }

    juce::ParameterAttachment textureAttachment;
    int activeTextureIdx = 2;
    int hoveredTextureIdx = -1;

    vm::dsp::DeviceModel activeDevice = vm::dsp::DeviceModel::AmRadio;
    float bandwidth  = 0.88f;
    float texture    = 0.42f;
    float duckAmount = 0.38f;
    bool isBypassed  = false;

    float smoothOut  = 0.0f;
    float smoothTex  = 0.0f;
    float smoothDuck = 0.0f;

    std::array<float, kHistoryLen> historySig {};
    std::array<float, kHistoryLen> historyTex {};
    size_t historyHead = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MoodVisualizer)
};

} // namespace vm::ui
