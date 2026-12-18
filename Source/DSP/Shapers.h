#pragma once

// Pure C++ DSP building blocks for Slew Rate. No JUCE dependency so the
// unit tests can build them on their own.
//
// Level convention: 1.0f == 0 dBFS, and the curves are voiced as if
// 0 dBFS == +18 dBu. A signal around -18 dBFS (0 dBu) is close to clean,
// and the colour grows as it approaches 0 dBFS, like the analog units the
// stages are modelled on.

#include <algorithm>
#include <cmath>

namespace sr
{

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept  { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

//==============================================================================
// Linear up to `thresh`, then bends smoothly towards `limit` (never reaching
// past it). Slope is 1 at the knee so there is no corner.
inline float kneeClip (float x, float thresh, float limit) noexcept
{
    const float a = std::abs (x);
    if (a <= thresh)
        return x;

    const float w = limit - thresh;
    if (w <= 1.0e-6f)
        return std::copysign (limit, x);

    return std::copysign (thresh + w * std::tanh ((a - thresh) / w), x);
}

//==============================================================================
// RA-style colour stage: Top / Bottom (even), Low Level (odd, upward),
// Peak + Hardness (soft limit, odd). All controls are 0..1.
struct ColourParams
{
    float top = 0.0f, bottom = 0.0f, low = 0.0f, peak = 0.0f, hardness = 0.5f;
};

struct ColourCoeffs
{
    float cTop = 0.0f, cBottom = 0.0f;
    float lowA = 0.0f, lowNorm = 1.0f;
    float peakAmt = 0.0f, peakLimit = 1.0f, peakThresh = 1.0f;
};

constexpr float kLowLevelShape = 4.0f;

inline ColourCoeffs makeColour (const ColourParams& p) noexcept
{
    ColourCoeffs c;
    // Even harmonics: rounds only one half of the wave.
    c.cTop    = 0.6f * std::clamp (p.top, 0.0f, 1.0f);
    c.cBottom = 0.6f * std::clamp (p.bottom, 0.0f, 1.0f);

    // Low Level: up to ~+6.5 dB on quiet material, unity at 0 dBFS.
    c.lowA    = 0.6f * std::clamp (p.low, 0.0f, 1.0f);
    c.lowNorm = 1.0f / (1.0f + c.lowA * std::tanh (kLowLevelShape));

    // Peak: Hardness 0 limits to about -3 dBFS with a wide knee,
    // Hardness 1 limits to about -10 dBFS with a tight knee.
    const float h = std::clamp (p.hardness, 0.0f, 1.0f);
    c.peakAmt    = std::clamp (p.peak, 0.0f, 1.0f);
    c.peakLimit  = dbToGain (-3.0f - 7.0f * h);
    c.peakThresh = c.peakLimit * (0.35f + 0.6f * h);
    return c;
}

inline float colour (float x, const ColourCoeffs& c) noexcept
{
    // 1. Even harmonics (Top rounds the positive half, Bottom the negative).
    //    Equal amounts cancel the even part and leave third harmonic.
    if (x > 0.0f)  x = x / (1.0f + c.cTop * x);
    else           x = x / (1.0f - c.cBottom * x);

    // 2. Low Level: lifts the quiet part of the wave more than the loud part.
    if (c.lowA > 0.0f)
        x = (x + c.lowA * std::tanh (kLowLevelShape * x)) * c.lowNorm;

    // 3. Peak / Hardness: adjustable soft clip on the peaks only.
    if (c.peakAmt > 0.0f)
        x += c.peakAmt * (kneeClip (x, c.peakThresh, c.peakLimit) - x);

    return x;
}

//==============================================================================
// Final clipper. softness 0 = hard clip at the ceiling, 1 = fully soft
// (tanh-like from zero). Output is guaranteed to stay within +/- ceiling.
inline float clipper (float x, float ceiling, float softness) noexcept
{
    const float t = ceiling * (1.0f - std::clamp (softness, 0.0f, 1.0f));
    return std::clamp (kneeClip (x, t, ceiling), -ceiling, ceiling);
}

//==============================================================================
// Slew-rate limiter (Europa SPEED). Small changes pass untouched, large fast
// changes are slowed to the maximum rate. The knee blends between a hard
// per-sample clamp and the soft bend of an op-amp running out of slew rate.
struct SlewParams
{
    double riseStep = 1.0e9, fallStep = 1.0e9; // max change per sample (full scale)
    double p = 8.0;                             // knee exponent: 2 = soft, 32 = hard
    bool bypass = true;
};

constexpr double kSlewFastHz = 40000.0; // amount ~0: a full-scale 40 kHz sine just fits
constexpr double kSlewSlowHz = 500.0;   // amount 1: a full-scale 500 Hz sine is limited

// amount 0..1 (0 = "Fast", out of the path), asym -1..1 (<0 slower rise,
// >0 slower fall), knee 0..1 (0 hard, 1 soft), sampleRate = processing rate.
inline SlewParams makeSlew (float amount, float asym, float knee, double sampleRate) noexcept
{
    SlewParams s;
    s.bypass = amount < 1.0e-4f;

    constexpr double twoPi = 6.283185307179586;
    const double lnFast = std::log (twoPi * kSlewFastHz);
    const double lnSlow = std::log (twoPi * kSlewSlowHz);
    const double rate   = std::exp (lnFast + (lnSlow - lnFast) * (double) std::clamp (amount, 0.0f, 1.0f));

    const double a = (double) std::clamp (asym, -1.0f, 1.0f);
    const double rise = rate * std::pow (4.0, std::min (a, 0.0));
    const double fall = rate * std::pow (4.0, -std::max (a, 0.0));

    s.riseStep = rise / sampleRate;
    s.fallStep = fall / sampleRate;
    s.p = 2.0 * std::pow (16.0, 1.0 - (double) std::clamp (knee, 0.0f, 1.0f));
    return s;
}

class SlewLimiter
{
public:
    void reset (double value = 0.0) noexcept { y = value; }

    float process (float x, const SlewParams& s) noexcept
    {
        if (s.bypass)
        {
            y = x;
            return x;
        }

        const double d = (double) x - y;
        const double m = d > 0.0 ? s.riseStep : s.fallStep;
        const double r = d / m;
        const double a = std::abs (r);

        double shaped;
        if (a < 1.0e-12)
            shaped = r;
        else if (a <= 1.0)
            shaped = r / std::pow (1.0 + std::pow (a, s.p), 1.0 / s.p);
        else // rewritten so huge ratios cannot overflow
            shaped = std::copysign (1.0 / std::pow (std::pow (a, -s.p) + 1.0, 1.0 / s.p), r);

        y += shaped * m;
        return (float) y;
    }

private:
    double y = 0.0;
};

//==============================================================================
// 5 Hz one-pole DC blocker for the asymmetric (even harmonic) curves.
class DCBlocker
{
public:
    void prepare (double sampleRate) noexcept { R = std::exp (-6.283185307179586 * 5.0 / sampleRate); }
    void reset() noexcept { x1 = y1 = 0.0; }

    float process (float x) noexcept
    {
        const double y = (double) x - x1 + R * y1;
        x1 = x;
        y1 = y;
        return (float) y;
    }

private:
    double R = 0.9999, x1 = 0.0, y1 = 0.0;
};

} // namespace sr
