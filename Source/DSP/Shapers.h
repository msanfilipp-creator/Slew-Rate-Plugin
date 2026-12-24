#pragma once

// Pure C++ DSP building blocks for Slew Rate. No JUCE dependency so the
// unit tests can build them on their own.
//
// Level convention: 1.0f == 0 dBFS, and the curves are voiced as if
// 0 dBFS == +18 dBu. A signal around -18 dBFS (0 dBu) is close to clean,
// and the colour grows as it approaches 0 dBFS, like the analog units the
// stages are modelled on.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace sr
{

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept  { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

// tanh to float accuracy, without branches or library calls so that the compiler can work
// out several values at once: tanh (a) = -m / (2 + m) with m = exp (-2a) - 1.
inline float fastTanh (float x) noexcept
{
    const float a = std::abs (x);
    const float v = -2.0f * (a < 10.0f ? a : 10.0f);
    const int n = (int) (v * 1.44269504f - 0.5f);                    // v = n ln 2 + r
    const float r = (v - (float) n * 0.693359375f) + (float) n * 2.12194440e-4f;
    const float p = r * (1.0f + r * (1.0f / 2 + r * (1.0f / 6 + r * (1.0f / 24 + r * (1.0f / 120
                      + r * (1.0f / 720 + r * (1.0f / 5040)))))));   // exp (r) - 1
    const std::int32_t bits = (n + 127) << 23;
    float scale;                                                     // 2^n
    std::memcpy (&scale, &bits, sizeof (scale));
    const float m = scale * p + (scale - 1.0f);
    return std::copysign (-m / (2.0f + m), x);
}

//==============================================================================
// Linear up to `thresh`, then bends smoothly towards `limit` (never reaching
// past it). Slope is 1 at the knee so there is no corner.
inline float kneeClip (float x, float thresh, float limit) noexcept
{
    const float a = std::abs (x);
    const float w = limit - thresh, room = w > 1.0e-6f ? w : 1.0e-6f;
    const float bent = thresh + w * fastTanh ((a - thresh) / room);
    return a <= thresh ? x : std::copysign (bent, x);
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
    c.lowNorm = 1.0f / (1.0f + c.lowA * fastTanh (kLowLevelShape));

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
    x = x / (1.0f + (x > 0.0f ? c.cTop : -c.cBottom) * x);

    // 2. Low Level: lifts the quiet part of the wave more than the loud part.
    if (c.lowA > 0.0f)
        x = (x + c.lowA * fastTanh (kLowLevelShape * x)) * c.lowNorm;

    // 3. Peak / Hardness: adjustable soft clip on the peaks only.
    if (c.peakAmt > 0.0f)
        x += c.peakAmt * (kneeClip (x, c.peakThresh, c.peakLimit) - x);

    return x;
}

// The same for several values at once, one step at a time so that each loop is simple
// enough for the compiler to run in groups.
template <size_t n>
inline void colour (std::array<float, n>& v, const ColourCoeffs& coeffs) noexcept
{
    const ColourCoeffs c = coeffs;
    for (size_t k = 0; k < n; ++k)
        v[k] = v[k] / (1.0f + (v[k] > 0.0f ? c.cTop : -c.cBottom) * v[k]);
    if (c.lowA > 0.0f)
        for (size_t k = 0; k < n; ++k)
            v[k] = (v[k] + c.lowA * fastTanh (kLowLevelShape * v[k])) * c.lowNorm;
    if (c.peakAmt > 0.0f)
        for (size_t k = 0; k < n; ++k)
            v[k] += c.peakAmt * (kneeClip (v[k], c.peakThresh, c.peakLimit) - v[k]);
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
// Slew-rate limiter (Europa SPEED). Slow changes pass untouched, large fast
// changes are held to the maximum rate. The knee blends between a hard limit
// and the soft bend of an op-amp running out of slew rate.
//
// With error e = x - y, the output follows  y' = R * shape ((x' + w * e) / R).
// Deciding once per sample whether to limit puts every corner of the wave on the
// sample grid, and those timing errors build up into loud low-frequency aliasing.
// So the equation is solved between samples, with as many steps as each corner
// needs. This also keeps the sound the same at every oversampling setting.
struct SlewParams
{
    double riseRate = 1.0e9, fallRate = 1.0e9; // max change per second (full scale)
    double sampleRate = 48000.0;
    float knee = 0.5f;                          // 0 = hard, 1 = soft
    bool bypass = true;
};

constexpr double kSlewFastHz = 40000.0;     // amount ~0: a full-scale 40 kHz sine just fits
constexpr double kSlewSlowHz = 500.0;       // amount 1: a full-scale 500 Hz sine is limited
constexpr double kSlewCatchUp = 192000.0;   // w: how fast a remaining error is closed, per second

// amount 0..1 (0 = off, out of the path), asym -1..1 (<0 slower rise,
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
    s.riseRate = rate * std::pow (4.0, std::min (a, 0.0));
    s.fallRate = rate * std::pow (4.0, -std::max (a, 0.0));
    s.sampleRate = sampleRate;
    s.knee = std::clamp (knee, 0.0f, 1.0f);
    return s;
}

// shape (a) = a / (1 + a^p)^(1/p), with p from 32 (hard) to 2 (soft), from a table.
// For a > 1, shape (a) = T (1/a) where T (a) = shape (a) / a, so 0..1 is enough.
class SlewKnee
{
public:
    static constexpr int size = 1024, numKnees = 65;

    SlewKnee() { set (0.5f); }

    void set (float knee) noexcept
    {
        if (std::abs (knee - current) < 1.0e-7f) return;
        current = knee;
        const auto& all = tables();
        const float pos = std::clamp (knee, 0.0f, 1.0f) * (float) (numKnees - 1);
        const int k = std::min ((int) pos, numKnees - 2);
        const float f = pos - (float) k;
        const auto& a = all.t[(size_t) k];
        const auto& b = all.t[(size_t) k + 1];
        for (size_t i = 0; i < active.size(); ++i)
            active[i] = a[i] + f * (b[i] - a[i]);
        // Below this input the bend is under about 1e-7, so the signal is simply followed.
        const double p = 2.0 * std::pow (16.0, 1.0 - (double) knee);
        followBelow = std::pow (1.0e-7 * p, 1.0 / p);
    }

    double shape (double x) const noexcept
    {
        const double a = std::abs (x);
        return a <= 1.0 ? x * lookup (a) : std::copysign (lookup (1.0 / a), x);
    }

    double followBelow = 0.0;

private:
    using Table = std::array<float, (size_t) size + 2>;
    struct Tables
    {
        std::array<Table, (size_t) numKnees> t;
        Tables()
        {
            for (int k = 0; k < numKnees; ++k)
            {
                const double p = 2.0 * std::pow (16.0, 1.0 - (double) k / (double) (numKnees - 1));
                for (int i = 0; i < size + 2; ++i)
                    t[(size_t) k][(size_t) i] = (float) std::pow (1.0 + std::pow ((double) i / size, p), -1.0 / p);
            }
        }
    };
    static const Tables& tables() { static const Tables t; return t; }

    double lookup (double a) const noexcept
    {
        const double pos = a * size;
        const int i = (int) pos;
        const double lo = active[(size_t) i];
        return lo + (pos - i) * ((double) active[(size_t) i + 1] - lo);
    }

    float current = -1.0f;
    Table active {};
};

// Averages what a stage adds to the signal over the time between samples (a triangle two
// samples wide) instead of reading it only at the samples. Harmonics too high for the
// processing rate mostly cancel in the average instead of folding back into the audio.
// The average also dulls the top octave slightly; a five-point filter puts that back.
class AddedAverage
{
public:
    static constexpr int delay = 2; // samples, on top of the interval being complete

    // response (w): gain of the plain average at w radians per sample.
    template <typename Response>
    void prepare (Response&& response)
    {
        const double w1 = 0.45, w2 = 0.70; // 0.70 is about 20 kHz at 4x
        const double a1 = 2.0 * (1.0 - std::cos (w1)), b1 = 2.0 * (1.0 - std::cos (2.0 * w1));
        const double a2 = 2.0 * (1.0 - std::cos (w2)), b2 = 2.0 * (1.0 - std::cos (2.0 * w2));
        const double r1 = 1.0 / response (w1) - 1.0, r2 = 1.0 / response (w2) - 1.0;
        const double det = a1 * b2 - a2 * b1;
        near = (r1 * b2 - r2 * b1) / det;
        far  = (a1 * r2 - a2 * r1) / det;
        reset();
    }

    void reset() noexcept { v.fill (0.0); pending = 0.0; }

    // early / late: integral over the newest interval of the added signal times a weight
    // that falls from 1 to 0 / rises from 0 to 1.
    double process (double early, double late) noexcept
    {
        v[4] = v[3]; v[3] = v[2]; v[2] = v[1]; v[1] = v[0];
        v[0] = pending + early;   // centred on the sample at the start of the interval
        const double out = (1.0 + 2.0 * (near + far)) * v[2] - near * (v[1] + v[3]) - far * (v[0] + v[4]);
        pending = late;
        return out;
    }

private:
    std::array<double, 5> v {};
    double pending = 0.0, near = 0.0, far = 0.0;
};

// Runs a memoryless curve at several points between samples and averages the result.
class BetweenSampleShaper
{
public:
    static constexpr int delay = 3 + AddedAverage::delay;
    static constexpr int maxPoints = 8;

    void prepare (int numPoints)
    {
        points = numPoints >= 8 ? 8 : numPoints >= 4 ? 4 : 2;
        for (int k = 0; k < points; ++k)
        {
            const double t = (k + 0.5) / points; // curve through the six samples at -2 .. 3
            for (int j = 0; j < 6; ++j)
            {
                double c = 1.0;
                for (int q = 0; q < 6; ++q)
                    if (q != j) c *= (t - (q - 2)) / (double) (j - q);
                taps[(size_t) j][(size_t) k] = (float) c;
            }
        }
        average.prepare ([this] (double w)
        {
            double sum = 0.0;
            for (int k = 0; k < points; ++k)
                for (int j = 0; j < 6; ++j)
                    sum += (1.0 - (k + 0.5) / points) * taps[(size_t) j][(size_t) k] * std::cos (w * (j - 2));
            return 2.0 * sum / points;
        });
        reset();
    }

    void reset() noexcept { x.fill (0.0f); passed.fill (0.0); lastGain = -1.0f; average.reset(); }

    // Adds up n values (a power of two), destroying them.
    static float sum (float* v, size_t n) noexcept
    {
        for (size_t half = n / 2; half > 0; half /= 2)
            for (size_t k = 0; k < half; ++k)
                v[k] += v[k + half];
        return v[0];
    }

    // added (v, out) gets a std::array of 2, 4 or 8 input values and must fill `out` with
    // curve (v) - gain * v. Returns the shaped signal, `delay` samples late.
    template <typename Added>
    float process (float input, float gain, Added&& added) noexcept
    {
        if (points == 8) return run<8> (input, gain, added);
        if (points == 4) return run<4> (input, gain, added);
        return run<2> (input, gain, added);
    }

private:
    template <size_t n, typename Added>
    float run (float input, float gain, Added& added) noexcept
    {
        for (size_t j = 0; j < 5; ++j) x[j] = x[j + 1]; // oldest first
        x[5] = input;
        if (lastGain < 0.0f) lastGain = gain;

        std::array<float, n> v, all, rising;
        for (size_t k = 0; k < n; ++k)
            v[k] = taps[0][k] * x[0] + taps[1][k] * x[1] + taps[2][k] * x[2]
                 + taps[3][k] * x[3] + taps[4][k] * x[4] + taps[5][k] * x[5];
        added (v, all);
        for (size_t k = 0; k < n; ++k)
            rising[k] = all[k] * (((float) k + 0.5f) / (float) n);

        const double total = sum (all.data(), n) / (float) n, late = sum (rising.data(), n) / (float) n;
        const double out = passed[1] + average.process (total - late, late);
        passed[1] = passed[0];
        passed[0] = (double) x[2] * 0.5 * ((double) gain + lastGain);
        lastGain = gain;
        return (float) out;
    }

    int points = 4;
    std::array<std::array<float, (size_t) maxPoints>, 6> taps {};
    std::array<float, 6> x {};
    std::array<double, 2> passed {};
    float lastGain = -1.0f;
    AddedAverage average;
};

class SlewLimiter
{
public:
    static constexpr int averagedDelay = 3 + AddedAverage::delay;

    SlewLimiter()
    {
        average.prepare ([] (double w) { const double s = std::sin (0.5 * w) / (0.5 * w); return s * s; });
    }

    void reset() noexcept
    {
        e = 0.0;
        x.fill (0.0);
        early = late = 0.0;
        passed.fill (0.0f);
        average.reset();
    }

    // As process(), but averaged over the time between samples, `averagedDelay` samples late.
    float processAveraged (float input, const SlewParams& s) noexcept
    {
        early = late = 0.0;
        run<true> (input, s);
        const float out = (float) (passed[2] + average.process (early, late));
        passed[2] = passed[1]; passed[1] = passed[0]; passed[0] = (float) x[2];
        return out;
    }

    float process (float input, const SlewParams& s) noexcept { return run<false> (input, s); }

private:
    // Simpson's rule for what the limiter adds, from time t0 to t1 (0..1) of this interval.
    void gather (double t0, double t1, double a0, double am, double a1) noexcept
    {
        const double h = (t1 - t0) * (1.0 / 6.0), tm = 0.5 * (t0 + t1);
        const double all = h * (a0 + 4.0 * am + a1), up = h * (a0 * t0 + 4.0 * am * tm + a1 * t1);
        late  += up;
        early += all - up;
    }

    template <bool averaged>
    float run (float input, const SlewParams& s) noexcept
    {
        for (size_t j = 5; j > 0; --j) x[j] = x[j - 1]; // newest first
        x[0] = input;
        const double now = averaged ? x[2] : x[0];       // the end of the interval being solved
        if (s.bypass)
        {
            e = 0.0;
            return (float) now;
        }
        knee.set (s.knee);

        // The input over the interval, as now + c1*u + c2*u^2 + ... with u from -1 to 0.
        // With two samples in hand, a curve through three samples either side of the
        // interval; otherwise a cubic through the last four.
        double c1, c2, c3, c4 = 0.0, c5 = 0.0;
        if constexpr (averaged)
        {
            const double p2 = x[0], p1 = x[1], m1 = x[3], m2 = x[4], m3 = x[5];
            c1 = (-3.0 * p2 + 30.0 * p1 + 20.0 * now - 60.0 * m1 + 15.0 * m2 - 2.0 * m3) * (1.0 / 60.0);
            c2 = (-p2 + 16.0 * p1 - 30.0 * now + 16.0 * m1 - m2) * (1.0 / 24.0);
            c3 = (p2 + p1 - 10.0 * now + 14.0 * m1 - 7.0 * m2 + m3) * (1.0 / 24.0);
            c4 = (p2 - 4.0 * p1 + 6.0 * now - 4.0 * m1 + m2) * (1.0 / 24.0);
            c5 = (p2 - 5.0 * p1 + 10.0 * now - 10.0 * m1 + 5.0 * m2 - m3) * (1.0 / 120.0);
        }
        else
        {
            c1 = (11.0 * now - 18.0 * x[1] + 9.0 * x[2] - 2.0 * x[3]) * (1.0 / 6.0);
            c2 = (2.0 * now - 5.0 * x[1] + 4.0 * x[2] - x[3]) * 0.5;
            c3 = (now - 3.0 * x[1] + 3.0 * x[2] - x[3]) * (1.0 / 6.0);
        }

        // From here on, time is in samples and rates are per sample.
        const double w = kSlewCatchUp / s.sampleRate;
        const double rise = s.riseRate / s.sampleRate, fall = s.fallRate / s.sampleRate;
        const double invRise = 1.0 / rise, invFall = 1.0 / fall;
        const double slower = std::max (invRise, invFall);
        const double steepest = std::abs (c1) + 2.0 * std::abs (c2) + 3.0 * std::abs (c3)
                              + 4.0 * std::abs (c4) + 5.0 * std::abs (c5);

        if ((steepest + w * std::abs (e)) * slower < knee.followBelow)
        {
            const double before = e;
            e *= std::exp (-w);
            if constexpr (averaged) gather (0.0, 1.0, -before, -before * std::exp (-0.5 * w), -e);
            if (std::abs (e) < 1.0e-12) e = 0.0;
            return (float) (now - e);
        }

        auto curve = [&] (double u) { return u * (c1 + u * (c2 + u * (c3 + u * (c4 + u * c5)))); };
        auto speed = [&] (double u) { return c1 + u * (2.0 * c2 + u * (3.0 * c3 + u * (4.0 * c4 + u * 5.0 * c5))); };
        auto drive = [&] (double u, double err)
        {
            const double z = speed (u) + w * err;
            return z * (z > 0.0 ? invRise : invFall);
        };
        auto rateFor = [&] (double g) { return (g > 0.0 ? rise : fall) * knee.shape (g); };

        // y is measured from `now`, so the arithmetic stays precise.
        double u = -1.0, y = curve (-1.0) - e;
        const double pace = w * (1.0 + steepest * slower);
        double added = -e;
        for (int step = 0; step < maxSteps && u < 0.0; ++step)
        {
            // Short steps near a corner, long ones while clearly limiting.
            const double g = drive (u, curve (u) - y);
            double h = stepSize * (1.0 + std::abs (g)) / pace;
            if (u + h > -1.0e-9 || step == maxSteps - 1) h = -u;
            else if (u + 2.0 * h > 0.0) h = -0.5 * u;

            const double mid = u + 0.5 * h, end = u + h;
            const double xm = curve (mid), xe = curve (end);
            const double k1 = rateFor (g);
            const double k2 = rateFor (drive (mid, xm - (y + 0.5 * h * k1)));
            const double k3 = rateFor (drive (mid, xm - (y + 0.5 * h * k2)));
            const double k4 = rateFor (drive (end, xe - (y + h * k3)));
            const double next = y + h * (1.0 / 6.0) * (k1 + 2.0 * (k2 + k3) + k4);
            if constexpr (averaged)
            {
                // Halfway value from both ends and the slopes there.
                const double middle = 0.5 * (y + next) + 0.125 * h * (k1 - k4), a1 = next - xe;
                gather (1.0 + u, 1.0 + end, added, middle - xm, a1);
                added = a1;
            }
            y = next;
            u = end;
        }

        e = -y;
        return (float) (now + y);
    }

    static constexpr double stepSize = 0.25;
    static constexpr int maxSteps = 200;

    SlewKnee knee;
    AddedAverage average;
    std::array<float, 3> passed {};
    std::array<double, 6> x {};
    double e = 0.0;
    double early = 0.0, late = 0.0;
};

//==============================================================================
// 5 Hz one-pole DC blocker for the asymmetric (even harmonic) curves.
class DCBlocker
{
public:
    void prepare (double sampleRate) noexcept { R = std::exp (-6.283185307179586 * 5.0 / sampleRate); }
    void reset() noexcept { x1 = y1 = 0.0; }

    // What process() will take off the next sample.
    double offset() const noexcept { return x1 - R * y1; }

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

//==============================================================================
// Plain delay of up to 32 samples.
class ShortDelay
{
public:
    void prepare (int samples) noexcept { length = (size_t) std::clamp (samples, 0, 32); reset(); }
    void reset() noexcept { data.fill (0.0f); pos = 0; }

    float process (float x) noexcept
    {
        if (length == 0) return x;
        const float out = data[pos];
        data[pos] = x;
        if (++pos == length) pos = 0;
        return out;
    }

private:
    std::array<float, 32> data {};
    size_t length = 0, pos = 0;
};

//==============================================================================
// Keeps peaks at or below 0 dBFS after down-sampling. It looks ahead and dips the level
// smoothly before each peak instead of cutting it, then holds and recovers slowly. A steady
// sound gets a steady level that way, so the guard adds very little aliasing.
// Anything that stays below 0 dBFS passes unchanged, `delay` samples late.
class PeakGuard
{
public:
    static constexpr int delay = 32;

    PeakGuard()
    {
        double sum = 0.0;
        for (size_t k = 0; k < length; ++k)
            sum += weight[k] = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) (k + 1) / (double) (length + 1));
        for (auto& w : weight) w /= sum;
        prepare (48000.0);
    }

    void prepare (double sampleRate) noexcept
    {
        holdLength = (int) (0.02 * sampleRate);
        recovery = 1.0 - std::exp (-1.0 / (0.06 * sampleRate));
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : held) c.fill (0.0f);
        needed.fill (1.0f);
        lowest.fill (1.0f);
        pos = 0;
        envelope = 1.0;
        holdLeft = active = 0;
    }

    // One sample per channel, in place. amount 0..1 fades the guard out (0 = only the delay).
    void process (float* samples, int numChannels, float amount) noexcept
    {
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peak = std::max (peak, std::abs (samples[ch]));

        needed[pos] = peak > 1.0f ? 1.0f / peak : 1.0f;
        if (peak > 1.0f || envelope < 1.0) active = 2 * (int) length; // until it has left both windows
        else if (active > 0) --active;

        // The lowest gain needed in the window (held, then recovering), then a weighted average
        // of that. The peak is inside every window the average covers, so the result is low
        // enough when it comes out.
        float gain = 1.0f;
        lowest[pos] = 1.0f;
        if (active > 0)
        {
            const double low = *std::min_element (needed.begin(), needed.end());
            if (low <= envelope && low < 1.0) { envelope = low; holdLeft = holdLength; }
            else if (holdLeft > 0)             --holdLeft;
            else
            {
                envelope = std::min (low, envelope + recovery * (1.0 - envelope));
                if (envelope > 0.99999) envelope = 1.0;
            }
            lowest[pos] = (float) envelope;

            double g = 0.0;
            for (size_t k = 0; k < length; ++k)
                g += weight[k] * lowest[(pos + length - k) % length];
            gain = 1.0f + amount * ((float) g - 1.0f);
        }

        const size_t oldest = (pos + 1) % length;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& h = held[(size_t) ch];
            h[pos] = samples[ch];
            samples[ch] = h[oldest] * gain;
            if (amount >= 1.0f) samples[ch] = std::clamp (samples[ch], -1.0f, 1.0f); // rounding only
        }
        pos = oldest;
    }

private:
    static constexpr size_t length = (size_t) delay + 1;
    std::array<double, length> weight {};
    std::array<std::array<float, length>, 2> held {};
    std::array<float, length> needed {}, lowest {};
    size_t pos = 0;
    double envelope = 1.0, recovery = 0.0; // float would stall just short of 1
    int holdLength = 0, holdLeft = 0, active = 0;
};

} // namespace sr
