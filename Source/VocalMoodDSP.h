#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vm::dsp
{

enum class DeviceModel : int
{
    Telephone  = 0,
    AmRadio    = 1,
    Megaphone  = 2,
    Dictaphone = 3,
    Vinyl      = 4,
    Cassette   = 5
};

enum class TextureType : int
{
    Vinyl  = 0,
    Tape   = 1,
    Static = 2,
    Room   = 3
};

struct MoodParams
{
    DeviceModel device      = DeviceModel::AmRadio;
    float bandwidth         = 0.80f; // 0..1 (Device Character Intensity)
    float drive             = 0.45f; // 0..1 (Analog Saturation & Grit)
    float wobble            = 0.18f; // 0..1 (Tape Wow & Flutter)
    float texture           = 0.35f; // 0..1 (Procedural Noise/Atmosphere Level)
    TextureType textureType = TextureType::Static;
    float space             = 0.20f; // 0..1 (Compact Reflections -> Hallway/Memory)
    float duck              = 0.35f; // 0..1 (Auto Vocal Ducking on Space & Texture)
    float mix               = 0.95f; // 0..1 (Equal-Power Dry/Wet)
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
// 1. Modeled Speaker & Device EQ (6 Authentic Hardware Profiles + Mono Collapse)
//==============================================================================
class SpeakerBandwidthEQ
{
public:
    struct DeviceProfile
    {
        float targetHpfHz;
        float targetLpfHz;
        float peak1Hz;
        float peak1Q;
        float peak1Db;
        float peak2Hz;
        float peak2Q;
        float peak2Db;
        float driveBias;      // Device-specific saturation character multiplier
        float asymFactor;     // Asymmetric clipping character
        bool  monoCollapse;   // Authentic mono speaker collapse
    };

    struct CurveParams
    {
        float hpfHz   = 20.0f;
        float lpfHz   = 20000.0f;
        float peak1Hz = 1600.0f;
        float peak1Q  = 1.5f;
        float peak1Db = 0.0f;
        float peak2Hz = 900.0f;
        float peak2Q  = 1.2f;
        float peak2Db = 0.0f;
        bool  mono    = false;
    };

    [[nodiscard]] static constexpr DeviceProfile getDeviceProfile (DeviceModel model) noexcept
    {
        switch (model)
        {
            case DeviceModel::Telephone:
                // Carbon-mic handset: tight 340 Hz - 3.3 kHz, nasal 1.85 kHz peak, full Mono
                return { 340.0f, 3300.0f, 1850.0f, 2.55f, 8.5f,  780.0f, 1.4f, -2.5f, 1.25f, 0.26f, true };

            case DeviceModel::AmRadio:
                // 1940s tube table radio: wooden box warmth + resonant speaker cone, full Mono
                return { 240.0f, 4100.0f, 2100.0f, 2.00f, 5.5f,  920.0f, 1.6f,  4.2f, 1.15f, 0.22f, true };

            case DeviceModel::Megaphone:
                // Bullhorn PA: aggressive 520 Hz - 3.5 kHz, piercing horn resonance, heavy Mono
                return { 520.0f, 3500.0f, 1650.0f, 3.10f, 10.5f, 2850.0f, 2.2f, 3.5f, 1.65f, 0.36f, true };

            case DeviceModel::Dictaphone:
                // Microcassette voice memo: crisp vocal intelligibility peak, lo-fi Mono
                return { 290.0f, 4800.0f, 2400.0f, 1.90f, 6.0f,  420.0f, 1.1f, -3.0f, 1.10f, 0.20f, true };

            case DeviceModel::Vinyl:
                // Warm hi-fi turntable: gentle bass rolloff, warm 220 Hz body, silky top, Stereo
                return { 55.0f, 12800.0f, 220.0f,  0.90f, 2.8f,  3400.0f, 1.1f, -1.8f, 0.90f, 0.16f, false };

            case DeviceModel::Cassette:
                // Ferric cassette deck: classic head bump @ 120 Hz + smooth HF rolloff, Stereo
                return { 72.0f, 9200.0f,  125.0f,  1.25f, 3.2f,  2600.0f, 0.9f,  1.5f, 1.05f, 0.19f, false };
        }

        return { 240.0f, 4100.0f, 2100.0f, 2.00f, 5.5f, 920.0f, 1.6f, 4.2f, 1.15f, 0.22f, true };
    }

    [[nodiscard]] static CurveParams computeCurve (float bandwidth01, DeviceModel model) noexcept
    {
        const float bw = juce::jlimit (0.0f, 1.0f, bandwidth01);
        const auto p = getDeviceProfile (model);

        const float hpCurve = std::pow (bw, 1.08f);
        const float lpCurve = std::pow (bw, 0.92f);

        CurveParams c;
        c.hpfHz   = 20.0f * std::pow (p.targetHpfHz / 20.0f, hpCurve);
        c.lpfHz   = 20000.0f * std::pow (p.targetLpfHz / 20000.0f, lpCurve);
        c.peak1Hz = p.peak1Hz;
        c.peak1Q  = juce::jmap (bw, 0.9f, p.peak1Q);
        c.peak1Db = p.peak1Db * std::pow (bw, 1.1f);
        c.peak2Hz = p.peak2Hz;
        c.peak2Q  = juce::jmap (bw, 0.9f, p.peak2Q);
        c.peak2Db = p.peak2Db * std::pow (bw, 1.1f);
        c.mono    = p.monoCollapse && (bw > 0.05f);
        return c;
    }

    [[nodiscard]] static float getMagnitudeDb (float freqHz, float bandwidth01, DeviceModel model) noexcept
    {
        const auto c = computeCurve (bandwidth01, model);
        const float f = juce::jmax (10.0f, freqHz);

        const float rHp = c.hpfHz / f;
        const float hpMagSq = 1.0f / (1.0f + std::pow (rHp, 4.0f));

        const float rLp = f / c.lpfHz;
        const float lpMagSq = 1.0f / (1.0f + std::pow (rLp, 4.0f));

        auto bellMagSq = [f] (float centerHz, float q, float gainDb) noexcept -> float
        {
            if (std::abs (gainDb) < 0.01f)
                return 1.0f;
            const float A = std::pow (10.0f, gainDb / 40.0f);
            const float x = (f / centerHz) - (centerHz / f);
            const float qx = q * x;
            const float num = 1.0f + (qx * qx) / (A * A);
            const float den = 1.0f + (qx * qx) * (A * A);
            return (A * A) * (num / juce::jmax (1.0e-6f, den));
        };

        const float b1 = bellMagSq (c.peak1Hz, c.peak1Q, c.peak1Db);
        const float b2 = bellMagSq (c.peak2Hz, c.peak2Q, c.peak2Db);

        const float totalMag = std::sqrt (juce::jmax (1.0e-9f, hpMagSq * lpMagSq * b1 * b2));
        return juce::jlimit (-30.0f, 15.0f, 20.0f * std::log10 (totalMag));
    }

    void prepare (double sr) noexcept
    {
        sampleRate = juce::jmax (8000.0, sr);
        reset();
        updateCoefficients (0.0f, DeviceModel::AmRadio);
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].reset();
            hp2[ch].reset();
            lp1[ch].reset();
            lp2[ch].reset();
            bell1[ch].reset();
            bell2[ch].reset();
        }
        lastBandwidth = -1.0f;
        lastModel = static_cast<DeviceModel> (-1);
    }

    void processStereo (float& l, float& r, float bandwidth01, DeviceModel model) noexcept
    {
        if (std::abs (bandwidth01 - lastBandwidth) > 0.0004f || model != lastModel)
            updateCoefficients (bandwidth01, model);

        if (bandwidth01 <= 0.001f)
            return;

        const auto profile = getDeviceProfile (model);
        const float engage = juce::jmin (1.0f, bandwidth01 * 18.0f);

        // Authentic Mono Collapse for Telephone, AM Radio, Megaphone & Dictaphone
        float srcL = l;
        float srcR = r;
        if (profile.monoCollapse)
        {
            const float mono = 0.5f * (l + r);
            const float monoAmt = juce::jmin (1.0f, bandwidth01 * 2.5f);
            srcL = l + (mono - l) * monoAmt;
            srcR = r + (mono - r) * monoAmt;
        }

        float wl = srcL;
        wl = hp1[0].process (wl);
        wl = hp2[0].process (wl);
        wl = lp1[0].process (wl);
        wl = lp2[0].process (wl);
        wl = bell1[0].process (wl);
        wl = bell2[0].process (wl);

        float wr = srcR;
        wr = hp1[1].process (wr);
        wr = hp2[1].process (wr);
        wr = lp1[1].process (wr);
        wr = lp2[1].process (wr);
        wr = bell1[1].process (wr);
        wr = bell2[1].process (wr);

        l = l + (wl - l) * engage;
        r = r + (wr - r) * engage;
    }

private:
    void updateCoefficients (float bandwidth01, DeviceModel model) noexcept
    {
        lastBandwidth = bandwidth01;
        lastModel = model;
        const auto c = computeCurve (bandwidth01, model);

        constexpr float q1 = 0.5411961f;
        constexpr float q2 = 1.3065630f;

        for (int ch = 0; ch < 2; ++ch)
        {
            hp1[ch].setParams (sampleRate, c.hpfHz, q1, 0.0f, TptSvf::Mode::HighPass);
            hp2[ch].setParams (sampleRate, c.hpfHz, q2, 0.0f, TptSvf::Mode::HighPass);
            lp1[ch].setParams (sampleRate, c.lpfHz, q1, 0.0f, TptSvf::Mode::LowPass);
            lp2[ch].setParams (sampleRate, c.lpfHz, q2, 0.0f, TptSvf::Mode::LowPass);
            bell1[ch].setParams (sampleRate, c.peak1Hz, c.peak1Q, c.peak1Db, TptSvf::Mode::Bell);
            bell2[ch].setParams (sampleRate, c.peak2Hz, c.peak2Q, c.peak2Db, TptSvf::Mode::Bell);
        }
    }

    double sampleRate = 48000.0;
    float lastBandwidth = -1.0f;
    DeviceModel lastModel = static_cast<DeviceModel> (-1);
    TptSvf hp1[2], hp2[2], lp1[2], lp2[2], bell1[2], bell2[2];
};

//==============================================================================
// 2. Device-Voiced Analog Saturation & Lo-Fi Grit (2x oversampled)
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

    void processStereo (float& l, float& r, float drive01, DeviceModel model) noexcept
    {
        const float d = juce::jlimit (0.0f, 1.0f, drive01);
        if (d <= 0.001f)
            return;

        const auto profile = SpeakerBandwidthEQ::getDeviceProfile (model);
        const float preGain  = 1.0f + (6.2f * profile.driveBias) * std::pow (d, 1.32f);
        const float postGain = 1.0f / (1.0f + (1.75f * profile.driveBias) * std::pow (d, 1.08f));
        const float asymBias = profile.asymFactor * d;

        auto shapeSample = [preGain, asymBias] (float x) noexcept -> float
        {
            const float g = x * preGain;
            const float biased = g + asymBias * (g * g) / (1.0f + std::abs (g));
            return std::tanh (biased);
        };

        float out[2];
        const float in[2] = { l, r };

        for (int ch = 0; ch < 2; ++ch)
        {
            const float mid = 0.5f * (prevIn[ch] + in[ch]);
            prevIn[ch] = in[ch];

            const float s1 = shapeSample (mid);
            const float s2 = shapeSample (in[ch]);
            const float sat = 0.5f * (s1 + s2) * postGain;

            const float dcFree = sat - dcPrevIn[ch] + dcCoeff * dcPrevOut[ch];
            dcPrevIn[ch] = sat;
            dcPrevOut[ch] = dcFree;
            out[ch] = dcFree;
        }

        if (d > 0.52f)
        {
            const float gritNorm = (d - 0.52f) / 0.48f;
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
// 4. Procedural Real-Time Texture & Noise Generator (Duck-Aware)
//==============================================================================
class ProceduralTextureGenerator
{
public:
    void prepare (double sr) noexcept
    {
        sampleRate = juce::jmax (8000.0, sr);

        crackleDecay = std::exp (-1.0f / static_cast<float> (0.00075 * sampleRate));
        popDecay     = std::exp (-1.0f / static_cast<float> (0.00280 * sampleRate));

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
     * Generates stereo procedural texture scaled by duckGain [0.12..1.0]
     * and adds it to (l, r). Returns instantaneous texture meter [0..1].
     */
    float processAndAdd (float& l, float& r, float amount01,
                         TextureType type, float duckGain) noexcept
    {
        const float amt = juce::jlimit (0.0f, 1.0f, amount01);
        if (amt <= 0.001f)
            return 0.0f;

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

        const float gain = 0.24f * std::pow (amt, 1.35f) * duckGain;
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

    float nextWhite (int ch) noexcept { return nextUniform (ch) * 2.0f - 1.0f; }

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
// 5. Compact Space / Early Reflections + 4-Channel Hadamard FDN (Duck-Aware)
//==============================================================================
class CompactSpaceReverb
{
public:
    void prepare (double sr)
    {
        sampleRate = juce::jmax (8000.0, sr);

        erCapacity = juce::jmax (256, static_cast<int> (std::ceil (sampleRate * 0.045)) + 16);
        erBuffer.setSize (2, erCapacity, false, true, false);
        erBuffer.clear();
        erL = erBuffer.getWritePointer (0);
        erR = erBuffer.getWritePointer (1);

        constexpr std::array<float, kNumErTaps> kErMsL { 3.7f, 6.9f, 11.3f, 15.8f, 21.4f, 27.9f };
        constexpr std::array<float, kNumErTaps> kErMsR { 4.3f, 7.6f, 12.1f, 16.9f, 22.8f, 29.5f };

        for (size_t i = 0; i < kNumErTaps; ++i)
        {
            erTapsL[i] = juce::jlimit (1, erCapacity - 2, static_cast<int> (std::round (kErMsL[i] * 0.001 * sampleRate)));
            erTapsR[i] = juce::jlimit (1, erCapacity - 2, static_cast<int> (std::round (kErMsR[i] * 0.001 * sampleRate)));
        }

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

    /**
     * Processes compact room reflections & FDN tail, dynamically ducked by duckGain
     * so reverb stays crystal clear during speech and blooms in pauses.
     */
    void processStereo (float& l, float& r, float space01, float duckGain) noexcept
    {
        const float sp = juce::jlimit (0.0f, 1.0f, space01);
        if (sp <= 0.001f || erCapacity <= 0)
            return;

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

        const float feedback = juce::jmap (std::pow (sp, 0.85f), 0.18f, 0.79f);

        std::array<float, 4> d {};
        for (size_t i = 0; i < 4; ++i)
        {
            const float raw = fdnPtrs[i][fdnWritePos[i]];
            fdnDampState[i] += dampCoeff * (raw - fdnDampState[i]);
            d[i] = fdnDampState[i];
        }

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

        const float earlyAmt = 0.36f * std::pow (sp, 0.85f) * duckGain;
        const float tailAmt  = 0.58f * std::pow (sp, 1.35f) * duckGain;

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
// Master VocalMood v1.1 Engine (Device Profiles + Auto Vocal Ducking + Mix)
//==============================================================================
class VocalMoodEngine
{
public:
    struct SampleTelemetry
    {
        float textureLevel = 0.0f;
        float duckReduction = 0.0f; // 0 = no ducking, 1 = max ducking
    };

    void prepare (double sr)
    {
        sampleRate = juce::jmax (8000.0, sr);
        // Fast attack (~8 ms) catches vocal syllables immediately; smooth ~240 ms release blooms space/noise in pauses
        duckAttackCoeff  = 1.0f - std::exp (-1.0f / static_cast<float> (0.008 * sampleRate));
        duckReleaseCoeff = 1.0f - std::exp (-1.0f / static_cast<float> (0.240 * sampleRate));
        vocalEnv = 0.0f;

        bandwidthEq.prepare (sampleRate);
        driveShaper.prepare (sampleRate);
        wobbleMod.prepare (sampleRate);
        textureGen.prepare (sampleRate);
        spaceReverb.prepare (sampleRate);
    }

    void reset() noexcept
    {
        vocalEnv = 0.0f;
        bandwidthEq.reset();
        driveShaper.reset();
        wobbleMod.reset();
        textureGen.reset();
        spaceReverb.reset();
    }

    SampleTelemetry processSample (float inL, float inR, const MoodParams& p,
                                   float bypassBlend, float& outL, float& outR) noexcept
    {
        // Sidechain envelope follower on the dry voice for automatic SPACE + TEXTURE ducking
        const float dryMag = juce::jmax (std::abs (inL), std::abs (inR));
        const float envCoeff = (dryMag > vocalEnv) ? duckAttackCoeff : duckReleaseCoeff;
        vocalEnv += envCoeff * (dryMag - vocalEnv);

        // Compute vocal ducking gain reduction (up to ~ -18 dB at DUCK = 100%)
        const float voicePresence = juce::jlimit (0.0f, 1.0f, (vocalEnv - 0.012f) * 6.5f);
        const float duckDepth = juce::jlimit (0.0f, 1.0f, p.duck);
        const float duckReduction = voicePresence * duckDepth;
        const float duckGain = 1.0f - 0.88f * duckReduction; // 1.0 -> 0.12 (-18.4 dB)

        float wl = inL;
        float wr = inR;

        // 1. Modeled Speaker / Device EQ + Authentic Mono Collapse
        bandwidthEq.processStereo (wl, wr, p.bandwidth, p.device);

        // 2. Device-Voiced 2x Oversampled Analog Saturation & Grit
        driveShaper.processStereo (wl, wr, p.drive, p.device);

        // 3. Tape Wow & Flutter Pitch Drift
        wobbleMod.processStereo (wl, wr, p.wobble);

        // 4. Compact Space / Early Reflections & FDN (dynamically ducked under voice!)
        spaceReverb.processStereo (wl, wr, p.space, duckGain);

        // 5. Procedural Texture & Noise Generator (dynamically ducked under voice!)
        const float texMeter = textureGen.processAndAdd (wl, wr, p.texture, p.textureType, duckGain);

        // 6. Auto-Gain Compensation + Equal-Power Dry/Wet + Soft Master Safety Ceiling
        const float autoGainDb = -1.6f * p.bandwidth * p.bandwidth
                                 + 1.7f * p.bandwidth
                                 - 1.3f * p.space
                                 - 0.8f * p.drive;
        const float autoGainLin = std::pow (10.0f, autoGainDb / 20.0f);
        wl *= autoGainLin;
        wr *= autoGainLin;

        const float clampedMix = juce::jlimit (0.0f, 1.0f, p.mix);
        const float angle = clampedMix * juce::MathConstants<float>::halfPi;
        const float dryGain = std::cos (angle);
        const float wetGain = std::sin (angle);

        const float mixedL = softCeiling (inL * dryGain + wl * wetGain);
        const float mixedR = softCeiling (inR * dryGain + wr * wetGain);

        outL = mixedL + (inL - mixedL) * bypassBlend;
        outR = mixedR + (inR - mixedR) * bypassBlend;

        return { texMeter * (1.0f - bypassBlend), duckReduction * (1.0f - bypassBlend) };
    }

private:
    static float softCeiling (float x) noexcept
    {
        const float ax = std::abs (x);
        if (ax <= 0.85f)
            return x;

        const float excess = (ax - 0.85f) / 0.13f;
        const float limited = 0.85f + 0.13f * std::tanh (excess);
        return (x >= 0.0f) ? limited : -limited;
    }

    double sampleRate = 48000.0;
    float duckAttackCoeff = 0.002f;
    float duckReleaseCoeff = 0.0001f;
    float vocalEnv = 0.0f;

    SpeakerBandwidthEQ bandwidthEq;
    AnalogDriveShaper driveShaper;
    TapeWobbleModulator wobbleMod;
    ProceduralTextureGenerator textureGen;
    CompactSpaceReverb spaceReverb;
};

} // namespace vm::dsp
