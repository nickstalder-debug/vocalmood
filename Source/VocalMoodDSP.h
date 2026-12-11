#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vm::dsp
{

enum class TextureType : int
{
    Vinyl  = 0,
    Tape   = 1,
    Static = 2,
    Room   = 3
};

struct MoodParams
{
    float bandwidth   = 0.25f; // 0..1 (Fullrange -> Narrow Radio/Telephone)
    float drive       = 0.30f; // 0..1 (Analog Saturation & Lo-Fi Grit)
    float wobble      = 0.15f; // 0..1 (Tape Wow & Flutter)
    float texture     = 0.25f; // 0..1 (Procedural Noise/Atmosphere Level)
    TextureType textureType = TextureType::Vinyl;
    float space       = 0.20f; // 0..1 (Compact Reflections -> Hallway/Memory)
    float mix         = 0.90f; // 0..1 (Equal-Power Dry/Wet)
};

//==============================================================================
// Cytomic TPT State-Variable Filter (unconditionally stable & zipper-free)
//==============================================================================
class TptSvf
{
public:
    enum class Mode { LowPass, HighPass, BandPass, Bell };

    void reset() noexcept
    {
        ic1eq = 0.0f;
        ic2eq = 0.0f;
    }

    void setParams (double sampleRate, float cutoffHz, float q, float bellGainDb = 0.0f, Mode m = Mode::LowPass) noexcept
    {
        mode = m;
        const float safeSr = static_cast<float> (juce::jmax (8000.0, sampleRate));
        const float fc = juce::jlimit (18.0f, safeSr * 0.45f, cutoffHz);
        const float safeQ = juce::jmax (0.35f, q);

        const float g = std::tan (juce::MathConstants<float>::pi * fc / safeSr);

        if (mode == Mode::Bell)
        {
            const float A = std::pow (10.0f, bellGainDb / 40.0f);
            k = 1.0f / (safeQ * A);
            m0 = 1.0f;
            m1 = k * (A * A - 1.0f);
            m2 = 0.0f;
        }
        else
        {
            k = 1.0f / safeQ;
            m0 = 0.0f;
            m1 = 0.0f;
            m2 = 0.0f;
        }

        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    float process (float v0) noexcept
    {
        const float v3 = v0 - ic2eq;
        const float v1 = a1 * ic1eq + a2 * v3;
        const float v2 = ic2eq + a2 * ic1eq + a3 * v3;

        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;

        switch (mode)
        {
            case Mode::LowPass:  return v2;
            case Mode::HighPass: return v0 - k * v1 - v2;
            case Mode::BandPass: return v1;
            case Mode::Bell:     return m0 * v0 + m1 * v1 + m2 * v2;
        }

        return v0;
    }

private:
    Mode mode = Mode::LowPass;
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float k = 1.41421356f;
    float m0 = 1.0f, m1 = 0.0f, m2 = 0.0f;
    float ic1eq = 0.0f, ic2eq = 0.0f;
};

//==============================================================================
// 1. Bandpass & Speaker-EQ (24 dB/oct HPF + 24 dB/oct LPF + Speaker Mid-Peak)
//==============================================================================
class SpeakerBandwidthEQ
{
public:
    struct CurveParams
    {
        float hpfHz    = 20.0f;
        float lpfHz    = 20000.0f;
        float midHz    = 1550.0f;
        float midQ     = 1.4f;
        float midDb    = 0.0f;
    };

    [[nodiscard]] static CurveParams computeCurve (float bandwidth01) noexcept
    {
        const float bw = juce::jlimit (0.0f, 1.0f, bandwidth01);

        // Logarithmic sweep: HPF 20 Hz -> 760 Hz, LPF 20000 Hz -> 1850 Hz
        const float hpCurve = std::pow (bw, 1.15f);
        const float lpCurve = std::pow (bw, 0.90f);

        CurveParams c;
        c.hpfHz = 20.0f * std::pow (760.0f / 20.0f, hpCurve);
        c.lpfHz = 20000.0f * std::pow (1850.0f / 20000.0f, lpCurve);
        c.midHz = juce::jmap (bw, 1300.0f, 1950.0f);
        c.midQ  = juce::jmap (bw, 1.20f, 2.35f);
        c.midDb = 7.2f * std::pow (bw, 1.15f);
        return c;
    }

    /**
     * Analytic magnitude response (in dB) at freqHz for the UI MoodVisualizer.
     */
    [[nodiscard]] static float getMagnitudeDb (float freqHz, float bandwidth01) noexcept
    {
        const auto c = computeCurve (bandwidth01);
        const float f = juce::jmax (10.0f, freqHz);

        // 4th-order Butterworth-like cascaded HPF & LPF
        const float rHp = c.hpfHz / f;
        const float hpMagSq = 1.0f / std::pow (1.0f + std::pow (rHp, 4.0f), 1.0f);

        const float rLp = f / c.lpfHz;
        const float lpMagSq = 1.0f / std::pow (1.0f + std::pow (rLp, 4.0f), 1.0f);

        // Midrange peaking bell magnitude
        const float A = std::pow (10.0f, c.midDb / 40.0f);
        const float x = (f / c.midHz) - (c.midHz / f);
        const float qx = c.midQ * x;
        const float num = 1.0f + (qx * qx) / (A * A);
        const float den = 1.0f + (qx * qx) * (A * A);
        const float bellMagSq = (A * A) * (num / juce::jmax (1.0e-6f, den));

        const float totalMag = std::sqrt (juce::jmax (1.0e-9f, hpMagSq * lpMagSq * bellMagSq));
        return juce::jlimit (-30.0f, 15.0f, 20.0f * std::log10 (totalMag));
    }

    void prepare (double sr) noexcept
    {
        sampleRate = juce::jmax (8000.0, sr);
        reset();
        updateCoefficients (0.0f);
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].reset();
            hp2[ch].reset();
            lp1[ch].reset();
            lp2[ch].reset();
            midBell[ch].reset();
        }
        lastBandwidth = -1.0f;
    }

    void processStereo (float& l, float& r, float bandwidth01) noexcept
    {
        if (std::abs (bandwidth01 - lastBandwidth) > 0.0004f)
            updateCoefficients (bandwidth01);

        if (bandwidth01 <= 0.001f)
            return;

        // Subtle crossfade near 0% for completely transparent bypass at minimum
        const float engage = juce::jmin (1.0f, bandwidth01 * 20.0f);

        float wl = l;
        wl = hp1[0].process (wl);
        wl = hp2[0].process (wl);
        wl = lp1[0].process (wl);
        wl = lp2[0].process (wl);
        wl = midBell[0].process (wl);

        float wr = r;
        wr = hp1[1].process (wr);
        wr = hp2[1].process (wr);
        wr = lp1[1].process (wr);
        wr = lp2[1].process (wr);
        wr = midBell[1].process (wr);

        l = l + (wl - l) * engage;
        r = r + (wr - r) * engage;
    }

private:
    void updateCoefficients (float bandwidth01) noexcept
    {
        lastBandwidth = bandwidth01;
        const auto c = computeCurve (bandwidth01);

        // 4th-order Linkwitz/Butterworth Q pairs (0.5412 & 1.3066) for steep, smooth slope
        constexpr float q1 = 0.5411961f;
        constexpr float q2 = 1.3065630f;

        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].setParams (sampleRate, c.hpfHz, q1, 0.0f, TptSvf::Mode::HighPass);
            hp2[ch].setParams (sampleRate, c.hpfHz, q2, 0.0f, TptSvf::Mode::HighPass);
            lp1[ch].setParams (sampleRate, c.lpfHz, q1, 0.0f, TptSvf::Mode::LowPass);
            lp2[ch].setParams (sampleRate, c.lpfHz, q2, 0.0f, TptSvf::Mode::LowPass);
            midBell[ch].setParams (sampleRate, c.midHz, c.midQ, c.midDb, TptSvf::Mode::Bell);
        }
    }

    double sampleRate = 48000.0;
    float lastBandwidth = -1.0f;
    TptSvf hp1[2], hp2[2], lp1[2], lp2[2], midBell[2];
};

//==============================================================================
// 2. Analog Saturation & Lo-Fi Grit (2x oversampled asymmetric waveshaper)
//==============================================================================
class AnalogDriveShaper
{
public:
    void prepare (double sr) noexcept
    {
        sampleRate = juce::jmax (8000.0, sr);
        dcCoeff = std::exp (-juce::MathConstants<float>::twoPi * 24.0f / static_cast<float> (sampleRate));
        gritLpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 6200.0f / static_cast<float> (sampleRate));
        reset();
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            prevIn[ch] = 0.0f;
            dcPrevIn[ch] = 0.0f;
            dcPrevOut[ch] = 0.0f;
            holdSample[ch] = 0.0f;
            gritLpState[ch] = 0.0f;
        }
        holdPhase = 0.0f;
    }

    void processStereo (float& l, float& r, float drive01) noexcept
    {
        const float d = juce::jlimit (0.0f, 1.0f, drive01);
        if (d <= 0.001f)
            return;

        // Pre-gain: 0 dB -> +17.5 dB
        const float preGain = 1.0f + 6.5f * std::pow (d, 1.35f);
        // Makeup compensation so loudness stays rock-steady
        const float postGain = 1.0f / (1.0f + 1.85f * std::pow (d, 1.1f));
        const float asymBias = 0.18f * d;

        auto shapeSample = [preGain, asymBias] (float x) noexcept -> float
        {
            const float g = x * preGain;
            // Smooth asymmetric tube/tape transfer function
            const float biased = g + asymBias * (g * g) / (1.0f + std::abs (g));
            return std::tanh (biased);
        };

        float out[2];
        const float in[2] = { l, r };

        // 2x linear oversampling eliminates harsh upper-harmonic aliasing
        for (int ch = 0; ch < 2; ++ch)
        {
            const float mid = 0.5f * (prevIn[ch] + in[ch]);
            prevIn[ch] = in[ch];

            const float s1 = shapeSample (mid);
            const float s2 = shapeSample (in[ch]);
            const float sat = 0.5f * (s1 + s2) * postGain;

            // Remove tiny DC offset introduced by asymmetric even harmonics
            const float dcFree = sat - dcPrevIn[ch] + dcCoeff * dcPrevOut[ch];
            dcPrevIn[ch] = sat;
            dcPrevOut[ch] = dcFree;
            out[ch] = dcFree;
        }

        // Subtle vintage Lo-Fi bit/sample-rate grit in the upper 45% of DRIVE
        if (d > 0.52f)
        {
            const float gritNorm = (d - 0.52f) / 0.48f; // 0..1
            const float targetRate = juce::jmap (gritNorm, 22000.0f, 7500.0f);
            const float phaseInc = targetRate / static_cast<float> (sampleRate);
            const float quantSteps = juce::jmap (gritNorm, 128.0f, 22.0f);
            const float gritBlend = 0.22f * gritNorm * gritNorm;

            holdPhase += phaseInc;
            const bool latch = (holdPhase >= 1.0f);
            if (latch)
                holdPhase -= std::floor (holdPhase);

            for (int ch = 0; ch < 2; ++ch)
            {
                if (latch)
                    holdSample[ch] = std::round (out[ch] * quantSteps) / quantSteps;

                gritLpState[ch] += gritLpCoeff * (holdSample[ch] - gritLpState[ch]);
                out[ch] = out[ch] * (1.0f - gritBlend) + gritLpState[ch] * gritBlend;
            }
        }

        l = out[0];
        r = out[1];
    }

private:
    double sampleRate = 48000.0;
    float dcCoeff = 0.996f;
    float gritLpCoeff = 0.5f;

    float prevIn[2] = { 0.0f, 0.0f };
    float dcPrevIn[2] = { 0.0f, 0.0f };
    float dcPrevOut[2] = { 0.0f, 0.0f };
    float holdSample[2] = { 0.0f, 0.0f };
    float gritLpState[2] = { 0.0f, 0.0f };
    float holdPhase = 0.0f;
};

//==============================================================================
// 3. Tape Flutter & Pitch Drift (max 15 ms modulated delay, Hermite cubic)
//==============================================================================
class TapeWobbleModulator
{
public:
    void prepare (double sr)
    {
        sampleRate = juce::jmax (8000.0, sr);
        // Pre-allocate power-of-two ring buffer >= 22 ms (comfortably holds max 15 ms modulation)
        const int needed = static_cast<int> (std::ceil (sampleRate * 0.025)) + 16;
        int cap = 64;
        while (cap < needed)
            cap <<= 1;

        buffer.setSize (2, cap, false, true, false);
        buffer.clear();
        chL = buffer.getWritePointer (0);
        chR = buffer.getWritePointer (1);
        mask = cap - 1;
        writePos = 0;

        reset();
    }

    void reset() noexcept
    {
        buffer.clear();
        writePos = 0;
        wowPhase1 = 0.0;
        wowPhase2 = 1.1;
        flutterPhase = 0.0;
    }

    void processStereo (float& l, float& r, float wobble01) noexcept
    {
        if (mask <= 0)
            return;

        chL[writePos & mask] = l;
        chR[writePos & mask] = r;

        const float w = juce::jlimit (0.0f, 1.0f, wobble01);

        // Advance organic multi-sine Wow & Flutter LFOs continuously
        const double invSr = 1.0 / sampleRate;
        const double twoPi = juce::MathConstants<double>::twoPi;

        wowPhase1    += twoPi * (0.58 + 0.35 * w) * invSr;
        wowPhase2    += twoPi * 0.31 * invSr;
        flutterPhase += twoPi * (5.90 + 1.40 * w) * invSr;

        if (wowPhase1 > twoPi)    wowPhase1 -= twoPi;
        if (wowPhase2 > twoPi)    wowPhase2 -= twoPi;
        if (flutterPhase > twoPi) flutterPhase -= twoPi;

        if (w <= 0.001f)
        {
            ++writePos;
            return;
        }

        // Slightly stereo-offset tape transport drift (center 7.2 ms, max swing +-6.2 ms -> <= 13.4 ms)
        const auto computeModDelaySamples = [&] (double phaseOffset) noexcept -> double
        {
            const double wow     = 0.68 * std::sin (wowPhase1 + phaseOffset)
                                 + 0.32 * std::sin (wowPhase2 * 1.37 + phaseOffset * 0.7);
            const double flutter = 0.16 * std::sin (flutterPhase + phaseOffset * 1.9);
            const double depthMs = 5.4 * std::pow (static_cast<double> (w), 1.25);
            const double delayMs = juce::jlimit (0.8, 14.5, 7.2 + (wow + flutter) * depthMs);
            return delayMs * 0.001 * sampleRate;
        };

        const float wetL = readCubic (chL, static_cast<double> (writePos) - computeModDelaySamples (0.0));
        const float wetR = readCubic (chR, static_cast<double> (writePos) - computeModDelaySamples (0.42));

        // Smooth transparent engage over the first 10% of the knob
        const float engage = juce::jmin (1.0f, w * 10.0f);
        l = l + (wetL - l) * engage;
        r = r + (wetR - r) * engage;

        ++writePos;
    }

private:
    float readCubic (const float* data, double pos) const noexcept
    {
        const auto base = static_cast<int> (std::floor (pos));
        const auto frac = static_cast<float> (pos - static_cast<double> (base));

        const float y0 = data[(base - 1) & mask];
        const float y1 = data[base & mask];
        const float y2 = data[(base + 1) & mask];
        const float y3 = data[(base + 2) & mask];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    double sampleRate = 48000.0;
    juce::AudioBuffer<float> buffer;
    float* chL = nullptr;
    float* chR = nullptr;
    int mask = 0;
    int writePos = 0;

    double wowPhase1 = 0.0;
    double wowPhase2 = 1.1;
    double flutterPhase = 0.0;
};

//==============================================================================
// 4. Procedural Real-Time Texture & Noise Generator (Vinyl / Tape / Static / Room)
//==============================================================================
class ProceduralTextureGenerator
{
public:
    void prepare (double sr) noexcept
    {
        sampleRate = juce::jmax (8000.0, sr);

        // Vocal envelope follower (~12 ms attack, ~220 ms release)
        envAttack  = 1.0f - std::exp (-1.0f / static_cast<float> (0.012 * sampleRate));
        envRelease = 1.0f - std::exp (-1.0f / static_cast<float> (0.220 * sampleRate));

        // Vinyl crackle decay (~0.75 ms) and dust pop decay (~2.8 ms)
        crackleDecay = std::exp (-1.0f / static_cast<float> (0.00075 * sampleRate));
        popDecay     = std::exp (-1.0f / static_cast<float> (0.00280 * sampleRate));

        // Configure dedicated spectral shapers for each texture type
        for (int ch = 0; ch < 2; ++ch)
        {
            vinylHp[ch].setParams (sampleRate, 140.0f, 0.707f, 0.0f, TptSvf::Mode::HighPass);
            vinylLp[ch].setParams (sampleRate, 5400.0f, 0.75f, 0.0f, TptSvf::Mode::LowPass);

            tapeHp[ch].setParams (sampleRate, 420.0f, 0.707f, 0.0f, TptSvf::Mode::HighPass);
            tapeLp[ch].setParams (sampleRate, 9200.0f, 0.707f, 0.0f, TptSvf::Mode::LowPass);

            staticBp[ch].setParams (sampleRate, 1750.0f, 0.85f, 0.0f, TptSvf::Mode::BandPass);

            roomHp[ch].setParams (sampleRate, 95.0f, 0.707f, 0.0f, TptSvf::Mode::HighPass);
            roomLp[ch].setParams (sampleRate, 2100.0f, 0.65f, 0.0f, TptSvf::Mode::LowPass);
        }

        reset();
    }

    void reset() noexcept
    {
        vocalEnv = 0.0f;
        modPhase1 = 0.0;
        modPhase2 = 0.7;
        for (int ch = 0; ch < 2; ++ch)
        {
            pink[ch].fill (0.0f);
            crackleState[ch] = 0.0f;
            popState[ch] = 0.0f;
            vinylHp[ch].reset();
            vinylLp[ch].reset();
            tapeHp[ch].reset();
            tapeLp[ch].reset();
            staticBp[ch].reset();
            roomHp[ch].reset();
            roomLp[ch].reset();
        }
    }

    /**
     * Generates stereo procedural texture modulated by the live vocal envelope
     * and mixes it directly into (l, r). Returns instantaneous texture magnitude for UI meter.
     */
    float processAndAdd (float& l, float& r, float vocalRefL, float vocalRefR,
                         float amount01, TextureType type) noexcept
    {
        const float vocalMag = juce::jmax (std::abs (vocalRefL), std::abs (vocalRefR));
        const float envCoeff = (vocalMag > vocalEnv) ? envAttack : envRelease;
        vocalEnv += envCoeff * (vocalMag - vocalEnv);

        const float amt = juce::jlimit (0.0f, 1.0f, amount01);
        if (amt <= 0.001f)
            return 0.0f;

        // Slow organic modulation oscillators for realistic atmosphere movement
        const double twoPi = juce::MathConstants<double>::twoPi;
        modPhase1 += twoPi * 0.73 / sampleRate;
        modPhase2 += twoPi * 1.91 / sampleRate;
        if (modPhase1 > twoPi) modPhase1 -= twoPi;
        if (modPhase2 > twoPi) modPhase2 -= twoPi;

        float texL = 0.0f;
        float texR = 0.0f;

        switch (type)
        {
            case TextureType::Vinyl:
            {
                const float crackleProb = static_cast<float> (18.0 / sampleRate);
                const float popProb     = static_cast<float> (3.2 / sampleRate);

                for (int ch = 0; ch < 2; ++ch)
                {
                    const float w = nextWhite (ch);
                    const float p = nextPink (ch, w);

                    // Sparse natural dust micro-crackles & warm vinyl pops
                    const float u = nextUniform (ch);
                    if (u < crackleProb)
                        crackleState[ch] += (nextUniform (ch) * 2.0f - 1.0f) * 1.35f;
                    else if (u < crackleProb + popProb)
                        popState[ch] += (nextUniform (ch) * 2.0f - 1.0f) * 0.95f;

                    crackleState[ch] *= crackleDecay;
                    popState[ch]     *= popDecay;

                    const float surface = p * 0.16f + crackleState[ch] * 0.55f + popState[ch] * 0.42f;
                    const float shaped  = vinylLp[ch].process (vinylHp[ch].process (surface));
                    if (ch == 0) texL = shaped; else texR = shaped;
                }
                break;
            }

            case TextureType::Tape:
            {
                const float transportSwirl = 0.88f + 0.12f * static_cast<float> (std::sin (modPhase1));
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float w = nextWhite (ch);
                    const float p = nextPink (ch, w);
                    const float raw = (w * 0.45f + p * 0.55f) * 0.24f * transportSwirl;
                    const float shaped = tapeLp[ch].process (tapeHp[ch].process (raw));
                    if (ch == 0) texL = shaped; else texR = shaped;
                }
                break;
            }

            case TextureType::Static:
            {
                // AM radio interference: fluttering carrier band + atmospheric sputter
                const float amFade = 0.65f + 0.35f * static_cast<float> (
                    0.6 * std::sin (modPhase1 * 1.8) + 0.4 * std::sin (modPhase2 * 2.3));
                const float sputterProb = static_cast<float> (24.0 / sampleRate);

                for (int ch = 0; ch < 2; ++ch)
                {
                    const float w = nextWhite (ch);
                    if (nextUniform (ch) < sputterProb)
                        crackleState[ch] += (nextUniform (ch) * 2.0f - 1.0f) * 1.1f;
                    crackleState[ch] *= crackleDecay;

                    const float raw = (w * 0.32f + crackleState[ch] * 0.55f) * amFade;
                    const float shaped = staticBp[ch].process (raw) * 0.72f;
                    if (ch == 0) texL = shaped; else texR = shaped;
                }
                break;
            }

            case TextureType::Room:
            {
                // Soft stereo-decorrelated Rain / Warm Studio Room tone
                const float swellL = 0.86f + 0.14f * static_cast<float> (std::sin (modPhase1 * 0.45));
                const float swellR = 0.86f + 0.14f * static_cast<float> (std::sin (modPhase1 * 0.45 + 1.2));
                const float dropProb = static_cast<float> (14.0 / sampleRate);

                for (int ch = 0; ch < 2; ++ch)
                {
                    const float w = nextWhite (ch);
                    const float p = nextPink (ch, w);
                    if (nextUniform (ch) < dropProb)
                        popState[ch] += (nextUniform (ch) * 2.0f - 1.0f) * 0.28f;
                    popState[ch] *= popDecay;

                    const float swell = (ch == 0) ? swellL : swellR;
                    const float raw = (p * 0.28f + popState[ch] * 0.18f) * swell;
                    const float shaped = roomLp[ch].process (roomHp[ch].process (raw));
                    if (ch == 0) texL = shaped; else texR = shaped;
                }
                break;
            }
        }

        // Gentle vocal-reactive breathing/ducking: stays atmospheric in silence,
        // tucks softly (~ -3.5 dB) under loud speech so vocals stay crisp and clear.
        const float voicePresence = juce::jlimit (0.0f, 1.0f, vocalEnv * 4.5f);
        const float dynamicScale  = 1.0f - 0.34f * voicePresence;

        // Smooth musical taper (~ -19 dBFS at 100%)
        const float gain = 0.24f * std::pow (amt, 1.35f) * dynamicScale;
        texL *= gain;
        texR *= gain;

        l += texL;
        r += texR;

        return juce::jlimit (0.0f, 1.0f, juce::jmax (std::abs (texL), std::abs (texR)) * 5.0f);
    }

private:
    float nextUniform (int ch) noexcept
    {
        uint32_t x = rng[ch];
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng[ch] = x;
        return static_cast<float> (x & 0x00FFFFFFu) / static_cast<float> (0x01000000u);
    }

    float nextWhite (int ch) noexcept
    {
        return nextUniform (ch) * 2.0f - 1.0f;
    }

    // Paul Kellet accurate stereo pink noise filter
    float nextPink (int ch, float white) noexcept
    {
        auto& b = pink[ch];
        b[0] = 0.99886f * b[0] + white * 0.0555179f;
        b[1] = 0.99332f * b[1] + white * 0.0750759f;
        b[2] = 0.96900f * b[2] + white * 0.1538520f;
        b[3] = 0.86650f * b[3] + white * 0.3104856f;
        b[4] = 0.55000f * b[4] + white * 0.5329522f;
        b[5] = -0.7616f * b[5] - white * 0.0168980f;
        const float out = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + white * 0.5362f) * 0.11f;
        b[6] = white * 0.115926f;
        return out;
    }

    double sampleRate = 48000.0;
    float envAttack = 0.002f;
    float envRelease = 0.0001f;
    float vocalEnv = 0.0f;

    float crackleDecay = 0.95f;
    float popDecay = 0.99f;
    float crackleState[2] = { 0.0f, 0.0f };
    float popState[2] = { 0.0f, 0.0f };

    double modPhase1 = 0.0;
    double modPhase2 = 0.7;

    uint32_t rng[2] = { 0xA341316Cu, 0xC8013EA4u };
    std::array<float, 7> pink[2] {};

    TptSvf vinylHp[2], vinylLp[2];
    TptSvf tapeHp[2], tapeLp[2];
    TptSvf staticBp[2];
    TptSvf roomHp[2], roomLp[2];
};

//==============================================================================
// 5. Compact Space / Early Reflections + 4-Channel Hadamard FDN Chamber
//==============================================================================
class CompactSpaceReverb
{
public:
    void prepare (double sr)
    {
        sampleRate = juce::jmax (8000.0, sr);

        // Pre-allocate Early Reflection buffer (40 ms)
        erCapacity = juce::jmax (256, static_cast<int> (std::ceil (sampleRate * 0.045)) + 16);
        erBuffer.setSize (2, erCapacity, false, true, false);
        erBuffer.clear();
        erL = erBuffer.getWritePointer (0);
        erR = erBuffer.getWritePointer (1);

        // Early reflection tap times (ms) for Booth / Car / Studio Room density
        constexpr std::array<float, kNumErTaps> kErMsL { 3.7f, 6.9f, 11.3f, 15.8f, 21.4f, 27.9f };
        constexpr std::array<float, kNumErTaps> kErMsR { 4.3f, 7.6f, 12.1f, 16.9f, 22.8f, 29.5f };

        for (size_t i = 0; i < kNumErTaps; ++i)
        {
            erTapsL[i] = juce::jlimit (1, erCapacity - 2, static_cast<int> (std::round (kErMsL[i] * 0.001 * sampleRate)));
            erTapsR[i] = juce::jlimit (1, erCapacity - 2, static_cast<int> (std::round (kErMsR[i] * 0.001 * sampleRate)));
        }

        // Pre-allocate 4 prime-ratio FDN delay lines (17.3, 23.9, 31.7, 41.9 ms)
        constexpr std::array<float, 4> kFdnMs { 17.3f, 23.9f, 31.7f, 41.9f };
        int maxFdnLen = 0;
        for (size_t i = 0; i < 4; ++i)
        {
            fdnLengths[i] = juce::jmax (32, static_cast<int> (std::round (kFdnMs[i] * 0.001 * sampleRate)));
            maxFdnLen = juce::jmax (maxFdnLen, fdnLengths[i] + 4);
        }

        fdnBuffer.setSize (4, maxFdnLen, false, true, false);
        fdnBuffer.clear();
        for (int i = 0; i < 4; ++i)
            fdnPtrs[i] = fdnBuffer.getWritePointer (i);

        // Pre-allocate 2 stereo input diffusers (Schroeder allpasses ~4.8 ms & 7.1 ms)
        constexpr std::array<float, 2> kApMs { 4.8f, 7.1f };
        int maxApLen = 0;
        for (size_t i = 0; i < 2; ++i)
        {
            apLengths[i] = juce::jmax (16, static_cast<int> (std::round (kApMs[i] * 0.001 * sampleRate)));
            maxApLen = juce::jmax (maxApLen, apLengths[i] + 4);
        }
        apBuffer.setSize (2, maxApLen, false, true, false);
        apBuffer.clear();
        apPtrs[0] = apBuffer.getWritePointer (0);
        apPtrs[1] = apBuffer.getWritePointer (1);

        // Clean vocal chamber conditioning (190 Hz HPF, 5.2 kHz LPF, 3.8 kHz FDN damping)
        inHp.setParams (sampleRate, 190.0f, 0.707f, 0.0f, TptSvf::Mode::HighPass);
        inLp.setParams (sampleRate, 5200.0f, 0.707f, 0.0f, TptSvf::Mode::LowPass);
        dampCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 3800.0f / static_cast<float> (sampleRate));

        reset();
    }

    void reset() noexcept
    {
        erBuffer.clear();
        fdnBuffer.clear();
        apBuffer.clear();
        erWritePos = 0;
        fdnWritePos.fill (0);
        fdnDampState.fill (0.0f);
        apWritePos.fill (0);
        inHp.reset();
        inLp.reset();
    }

    void processStereo (float& l, float& r, float space01) noexcept
    {
        const float sp = juce::jlimit (0.0f, 1.0f, space01);
        if (sp <= 0.001f || erCapacity <= 0)
            return;

        // 1. Conditioned mono-summed send with light input diffusion
        float monoSend = inLp.process (inHp.process (0.5f * (l + r)));

        for (int a = 0; a < 2; ++a)
        {
            const int len = apLengths[static_cast<size_t> (a)];
            int& pos = apWritePos[static_cast<size_t> (a)];
            const float delayed = apPtrs[a][pos];
            constexpr float g = 0.52f;
            const float v = monoSend + delayed * g;
            apPtrs[a][pos] = v;
            monoSend = delayed - v * g;
            if (++pos >= len) pos = 0;
        }

        // 2. Write into Early Reflection stereo buffer
        erL[erWritePos] = monoSend;
        erR[erWritePos] = monoSend;

        constexpr std::array<float, kNumErTaps> kErGains { 0.44f, -0.36f, 0.30f, -0.24f, 0.19f, -0.15f };
        float earlyL = 0.0f;
        float earlyR = 0.0f;

        for (size_t i = 0; i < kNumErTaps; ++i)
        {
            int idxL = erWritePos - erTapsL[i];
            if (idxL < 0) idxL += erCapacity;
            int idxR = erWritePos - erTapsR[i];
            if (idxR < 0) idxR += erCapacity;

            earlyL += erL[idxL] * kErGains[i];
            earlyR += erR[idxR] * kErGains[i];
        }

        if (++erWritePos >= erCapacity)
            erWritePos = 0;

        // 3. 4-Channel Hadamard FDN tail (scales smoothly from tight Booth -> Dreamy Hallway)
        const float feedback = juce::jmap (std::pow (sp, 0.85f), 0.18f, 0.79f);

        std::array<float, 4> d {};
        for (size_t i = 0; i < 4; ++i)
        {
            const float raw = fdnPtrs[i][fdnWritePos[i]];
            fdnDampState[i] += dampCoeff * (raw - fdnDampState[i]);
            d[i] = fdnDampState[i];
        }

        // Orthogonal 4x4 Hadamard feedback mixing matrix (normalized by 0.5)
        const float h0 = 0.5f * ( d[0] + d[1] + d[2] + d[3]);
        const float h1 = 0.5f * ( d[0] - d[1] + d[2] - d[3]);
        const float h2 = 0.5f * ( d[0] + d[1] - d[2] - d[3]);
        const float h3 = 0.5f * ( d[0] - d[1] - d[2] + d[3]);

        const std::array<float, 4> nextIn {
            monoSend * 0.35f + h0 * feedback,
           -monoSend * 0.35f + h1 * feedback,
            earlyL   * 0.30f + h2 * feedback,
            earlyR   * 0.30f + h3 * feedback
        };

        for (size_t i = 0; i < 4; ++i)
        {
            fdnPtrs[i][fdnWritePos[i]] = nextIn[i];
            if (++fdnWritePos[i] >= fdnLengths[i])
                fdnWritePos[i] = 0;
        }

        const float tailL = 0.5f * (d[0] + d[2]);
        const float tailR = 0.5f * (d[1] + d[3]);

        // Blend early reflections (present immediately) + late tail (grows with SPACE)
        const float earlyAmt = 0.36f * std::pow (sp, 0.85f);
        const float tailAmt  = 0.58f * std::pow (sp, 1.35f);

        l += earlyL * earlyAmt + tailL * tailAmt;
        r += earlyR * earlyAmt + tailR * tailAmt;
    }

private:
    static constexpr size_t kNumErTaps = 6;

    double sampleRate = 48000.0;
    juce::AudioBuffer<float> erBuffer;
    float* erL = nullptr;
    float* erR = nullptr;
    int erCapacity = 0;
    int erWritePos = 0;
    std::array<int, kNumErTaps> erTapsL {};
    std::array<int, kNumErTaps> erTapsR {};

    juce::AudioBuffer<float> fdnBuffer;
    std::array<float*, 4> fdnPtrs {};
    std::array<int, 4> fdnLengths {};
    std::array<int, 4> fdnWritePos {};
    std::array<float, 4> fdnDampState {};

    juce::AudioBuffer<float> apBuffer;
    std::array<float*, 2> apPtrs {};
    std::array<int, 2> apLengths {};
    std::array<int, 2> apWritePos {};

    TptSvf inHp, inLp;
    float dampCoeff = 0.35f;
};

//==============================================================================
// Master VocalMood Engine (Chains all 6 modules + Auto-Gain + Equal-Power Mix)
//==============================================================================
class VocalMoodEngine
{
public:
    void prepare (double sr)
    {
        bandwidthEq.prepare (sr);
        driveShaper.prepare (sr);
        wobbleMod.prepare (sr);
        textureGen.prepare (sr);
        spaceReverb.prepare (sr);
    }

    void reset() noexcept
    {
        bandwidthEq.reset();
        driveShaper.reset();
        wobbleMod.reset();
        textureGen.reset();
        spaceReverb.reset();
    }

    /**
     * Processes one stereo sample pair.
     * Returns instantaneous procedural texture activity level [0..1] for visualizer telemetry.
     */
    float processSample (float inL, float inR, const MoodParams& p,
                         float bypassBlend, float& outL, float& outR) noexcept
    {
        float wl = inL;
        float wr = inR;

        // 1. Bandpass & Speaker EQ
        bandwidthEq.processStereo (wl, wr, p.bandwidth);

        // 2. Analog Saturation & Lo-Fi Grit
        driveShaper.processStereo (wl, wr, p.drive);

        // 3. Tape Wow & Flutter Pitch Drift
        wobbleMod.processStereo (wl, wr, p.wobble);

        // 4. Procedural Texture & Noise Generator (envelope-following the dry voice)
        const float texMeter = textureGen.processAndAdd (wl, wr, inL, inR, p.texture, p.textureType);

        // 5. Compact Space / Early Reflections & FDN
        spaceReverb.processStereo (wl, wr, p.space);

        // 6. Auto-Gain Compensation + Equal-Power Dry/Wet + Soft Master Safety Ceiling
        // Offsets mid-narrowing & space density so preset switching stays consistent in loudness
        const float autoGainDb = -1.6f * p.bandwidth * p.bandwidth
                                 + 1.8f * p.bandwidth
                                 - 1.4f * p.space
                                 - 0.8f * p.drive;
        const float autoGainLin = std::pow (10.0f, autoGainDb / 20.0f);
        wl *= autoGainLin;
        wr *= autoGainLin;

        const float clampedMix = juce::jlimit (0.0f, 1.0f, p.mix);
        const float angle = clampedMix * juce::MathConstants<float>::halfPi;
        const float dryGain = std::cos (angle);
        const float wetGain = std::sin (angle);

        float mixedL = softCeiling (inL * dryGain + wl * wetGain);
        float mixedR = softCeiling (inR * dryGain + wr * wetGain);

        // Smooth click-free bypass crossfade (0 = active, 1 = bypassed)
        outL = mixedL + (inL - mixedL) * bypassBlend;
        outR = mixedR + (inR - mixedR) * bypassBlend;

        return texMeter * (1.0f - bypassBlend);
    }

private:
    static float softCeiling (float x) noexcept
    {
        // Transparent up to +-0.85, gentle analog soft-clip toward +-0.98
        const float ax = std::abs (x);
        if (ax <= 0.85f)
            return x;

        const float excess = (ax - 0.85f) / 0.13f;
        const float limited = 0.85f + 0.13f * std::tanh (excess);
        return (x >= 0.0f) ? limited : -limited;
    }

    SpeakerBandwidthEQ bandwidthEq;
    AnalogDriveShaper driveShaper;
    TapeWobbleModulator wobbleMod;
    ProceduralTextureGenerator textureGen;
    CompactSpaceReverb spaceReverb;
};

} // namespace vm::dsp
