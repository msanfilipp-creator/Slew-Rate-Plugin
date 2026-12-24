// Unit tests for the memoryless curves and the slew limiter.
#include "DSP/Shapers.h"

#include <cstdio>
#include <random>
#include <vector>

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

int main()
{
    using namespace sr;
    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> u01 (0.0f, 1.0f), big (-8.0f, 8.0f);

    // The fast tanh matches the real one.
    for (float x = -12.0f; x <= 12.0f; x += 0.0007f)
        CHECK (std::abs ((double) fastTanh (x) - std::tanh ((double) x)) < 2.0e-7 * std::min (1.0, std::abs ((double) x) + 1.0e-3), "fastTanh is off at %f: %g", x, fastTanh (x) - std::tanh (x));

    // Neutral colour settings are a straight wire.
    {
        const auto c = makeColour ({});
        for (float x = -2.0f; x <= 2.0f; x += 0.01f)
            CHECK (std::abs (colour (x, c) - x) < 1.0e-6f, "neutral colour changed %f", x);
    }

    // The grouped version gives the same values as the single one.
    for (int trial = 0; trial < 2000; ++trial)
    {
        const auto c = makeColour ({ u01 (rng), u01 (rng), u01 (rng), u01 (rng), u01 (rng) });
        std::array<float, 8> in, out;
        for (auto& v : in) v = big (rng);
        out = in;
        colour (out, c);
        for (size_t k = 0; k < in.size(); ++k)
            CHECK (std::abs (out[k] - colour (in[k], c)) < 1.0e-6f, "grouped colour differs at %f", in[k]);
    }

    // Colour curves are monotonic and finite for any settings.
    for (int trial = 0; trial < 200; ++trial)
    {
        ColourParams p { u01 (rng), u01 (rng), u01 (rng), u01 (rng), u01 (rng) };
        const auto c = makeColour (p);
        float prev = colour (-8.0f, c);
        for (float x = -8.0f; x <= 8.0f; x += 0.005f)
        {
            const float y = colour (x, c);
            CHECK (std::isfinite (y), "colour not finite");
            CHECK (y >= prev - 1.0e-6f, "colour not monotonic at x=%f", x);
            prev = y;
        }
    }

    // Top rounds only the positive half; Bottom only the negative half.
    {
        const auto t = makeColour ({ 1.0f, 0.0f, 0.0f, 0.0f, 0.5f });
        CHECK (colour (0.8f, t) < 0.8f && std::abs (colour (-0.8f, t) + 0.8f) < 1.0e-6f, "top asymmetry");
        const auto b = makeColour ({ 0.0f, 1.0f, 0.0f, 0.0f, 0.5f });
        CHECK (colour (-0.8f, b) > -0.8f && std::abs (colour (0.8f, b) - 0.8f) < 1.0e-6f, "bottom asymmetry");
    }

    // Low Level lifts quiet signals and leaves 0 dBFS at unity.
    {
        const auto c = makeColour ({ 0.0f, 0.0f, 1.0f, 0.0f, 0.5f });
        CHECK (colour (0.01f, c) > 0.019f, "low level gain too small: %f", colour (0.01f, c));
        CHECK (std::abs (colour (1.0f, c) - 1.0f) < 1.0e-5f, "low level not unity at 0 dBFS");
    }

    // Peak/Hardness limits: soft ~ -3 dBFS, hard ~ -10 dBFS.
    {
        const auto soft = makeColour ({ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f });
        const auto hard = makeColour ({ 0.0f, 0.0f, 0.0f, 1.0f, 1.0f });
        CHECK (colour (10.0f, soft) <= dbToGain (-3.0f) + 1.0e-4f, "soft peak limit");
        CHECK (colour (10.0f, hard) <= dbToGain (-10.0f) + 1.0e-4f, "hard peak limit");
        CHECK (std::abs (colour (0.05f, hard) - 0.05f) < 1.0e-6f, "peak touched low-level signal");
    }

    // Clipper never exceeds the ceiling and is transparent below the knee.
    for (int trial = 0; trial < 100000; ++trial)
    {
        const float ceil = dbToGain (-24.0f * u01 (rng));
        const float soft = u01 (rng);
        const float y = clipper (big (rng), ceil, soft);
        CHECK (std::abs (y) <= ceil + 1.0e-6f, "clip exceeded ceiling");
    }
    CHECK (clipper (0.5f, 1.0f, 0.0f) == 0.5f, "hard clip not transparent below ceiling");
    CHECK (clipper (1.0e9f, 1.0f, 1.0f) <= 1.0f, "huge input");

    // Slew: bypass is a wire, the limit is respected, quiet signals pass.
    {
        SlewLimiter s;
        const auto off = makeSlew (0.0f, 0.0f, 0.5f, 48000.0);
        for (float x : { 0.3f, -0.9f, 0.1f })
            CHECK (s.process (x, off) == x, "slew bypass");

        const double fs = 192000.0;
        for (float knee : { 0.0f, 0.5f, 1.0f })
        {
            const auto lim = makeSlew (1.0f, 0.0f, knee, fs);
            s.reset();
            float prev = 0.0f;
            for (int i = 0; i < 2000; ++i)
            {
                const float y = s.process (1.0f, lim); // a step
                CHECK ((double) (y - prev) <= lim.riseRate / fs * 1.0001, "slew limit exceeded");
                CHECK (std::isfinite (y), "slew not finite");
                prev = y;
            }

            // A quiet 1 kHz sine (-40 dBFS) is barely touched even at full amount.
            s.reset();
            double err = 0.0;
            for (int i = 0; i < 4000; ++i)
            {
                const float x = 0.01f * (float) std::sin (6.283185307 * 1000.0 * i / fs);
                err = std::max (err, (double) std::abs (s.process (x, lim) - x));
            }
            CHECK (err < 0.0025, "quiet signal changed too much (knee %.1f): %f", knee, err);
        }

        // A slewed 5 kHz sine must not fold back: everything below 24 kHz that is not a
        // harmonic of the tone stays far below it, and the third harmonic is the same
        // at every rate.
        double thirdAt4x = 0.0;
        for (int os : { 4, 8, 16 })
            for (float knee : { 0.0f, 0.5f, 1.0f })
            {
                const int n = 4800 * os, k = 499; // 4990 Hz, whole cycles in n samples
                const auto lim = makeSlew (1.0f, 0.0f, knee, 48000.0 * os);
                s.reset();
                std::vector<double> y;
                for (int i = 0; i < 3 * n; ++i)
                {
                    const float out = s.process (0.5f * (float) std::sin (6.283185307179586 * (double) (((long long) i * k) % n) / n), lim);
                    if (i >= 2 * n) y.push_back (out);
                }
                auto level = [&] (int bin)
                {
                    double re = 0.0, im = 0.0;
                    const double c = std::cos (6.283185307179586 * bin / n), d = std::sin (6.283185307179586 * bin / n);
                    double wr = 1.0, wi = 0.0;
                    for (double v : y)
                    {
                        re += v * wr; im += v * wi;
                        const double t = wr * c - wi * d; wi = wr * d + wi * c; wr = t;
                    }
                    return re * re + im * im;
                };
                double alias = 0.0;
                for (int bin = 1; bin < 2400; ++bin)
                    if (bin % k != 0) alias += level (bin);
                const double one = level (k);
                const double aliasDb = 10.0 * std::log10 (alias / one), third = 10.0 * std::log10 (level (3 * k) / one);
                std::printf ("slew %2dx knee %.1f: aliasing %.1f dB, third harmonic %.2f dB\n", os, knee, aliasDb, third);
                CHECK (aliasDb < (os == 4 ? -52.0 : -70.0), "slew aliasing too high");
                if (os == 4) thirdAt4x = third; else if (knee == 1.0f) CHECK (std::abs (third - thirdAt4x) < 0.1, "slew sound depends on oversampling");
            }

        // Asymmetry: slow rise means the rise step is smaller than the fall step.
        const auto asym = makeSlew (0.5f, -1.0f, 0.0f, fs);
        CHECK (asym.riseRate < asym.fallRate, "asymmetry direction");

        // Extreme inputs stay finite.
        const auto lim = makeSlew (1.0f, 0.3f, 0.2f, 44100.0);
        for (float x : { 1.0e6f, -1.0e6f, 0.0f, 1.0e-30f })
            CHECK (std::isfinite (s.process (x, lim)), "slew extreme");
    }

    // Averaging between samples (used from 4x up).
    {
        const double fs = 192000.0, twoPi = 6.283185307179586;
        for (int points : { 2, 4, 8 })
        {
            // Nothing added: the signal comes back exactly, only later.
            BetweenSampleShaper b;
            b.prepare (points);
            SlewLimiter s;
            const auto off = makeSlew (0.0f, 0.0f, 0.5f, fs);
            std::vector<float> in;
            for (int i = 0; i < 1000; ++i)
            {
                in.push_back (big (rng));
                const float a = b.process (in.back(), 1.0f, [] (const auto&, auto& out) { out.fill (0.0f); });
                const float c = s.processAveraged (in.back(), off);
                if (i >= BetweenSampleShaper::delay) CHECK (a == in[(size_t) (i - BetweenSampleShaper::delay)], "shaper changed a neutral signal");
                if (i >= SlewLimiter::averagedDelay) CHECK (c == in[(size_t) (i - SlewLimiter::averagedDelay)], "slew changed a neutral signal");
            }

            // The averaging must not dull the treble: a curve that is just "half the level".
            for (double f : { 100.0, 5000.0, 10000.0, 15000.0, 20000.0 })
            {
                b.reset();
                double re = 0.0, im = 0.0;
                for (int i = 0; i < 19200 + 1920; ++i)
                {
                    const double y = b.process ((float) std::sin (twoPi * f * i / fs), 1.0f, [] (const auto& v, auto& out) { for (size_t k = 0; k < v.size(); ++k) out[k] = -0.5f * v[k]; });
                    if (i >= 1920) { re += y * std::sin (twoPi * f * (i - b.delay) / fs); im += y * std::cos (twoPi * f * (i - b.delay) / fs); }
                }
                const double db = 20.0 * std::log10 (std::sqrt (re * re + im * im) / 9600.0 / 0.5);
                CHECK (std::abs (db) < 0.005, "averaging changed the level at %.0f Hz by %.4f dB", f, db);
                CHECK (std::abs (im) < 1.0e-3 * std::abs (re), "averaging delay is wrong at %.0f Hz", f);
            }
        }
    }

    // The peak guard only delays quiet audio, holds loud peaks at 0 dBFS, and does nothing when faded out.
    {
        PeakGuard quiet, loud, off;
        std::vector<float> in;
        for (int i = 0; i < 20000; ++i)
        {
            in.push_back (big (rng) / 8.0f);
            float a[2] = { in.back(), -in.back() };
            quiet.process (a, 2, 1.0f);
            float b[2] = { in.back() * 1.9f, 0.5f * in.back() };
            loud.process (b, 2, 1.0f);
            float c[1] = { in.back() * 3.0f };
            off.process (c, 1, 0.0f);
            if (i < PeakGuard::delay) continue;
            const float was = in[(size_t) (i - PeakGuard::delay)];
            CHECK (a[0] == was && a[1] == -was, "peak guard changed quiet audio");
            CHECK (std::abs (b[0]) <= 1.0f && std::abs (b[1]) <= std::abs (0.5f * was) + 1.0e-6f, "peak guard let a peak through");
            CHECK (c[0] == was * 3.0f, "peak guard was not off");
        }

        // A lone peak lands at 0 dBFS, not below it, and without help from the safety clamp.
        PeakGuard one;
        for (int i = 0; i < 60000; ++i)
        {
            float x[1] = { i >= 100 && i < 103 ? 1.5f : 0.5f };
            one.process (x, 1, 0.99999f);
            if (i == 101 + PeakGuard::delay) CHECK (std::abs (x[0] - 1.0f) < 1.0e-4f, "peak guard gain is wrong: %f", x[0]);
            if (i > 48000) CHECK (x[0] == 0.5f, "peak guard did not let go");
        }
    }

    if (failures == 0)
        std::printf ("All DSP tests passed\n");
    return failures == 0 ? 0 : 1;
}
