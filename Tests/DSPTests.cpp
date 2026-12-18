// Unit tests for the memoryless curves and the slew limiter.
#include "DSP/Shapers.h"

#include <cstdio>
#include <random>

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("FAIL %s:%d  ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

int main()
{
    using namespace sr;
    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> u01 (0.0f, 1.0f), big (-8.0f, 8.0f);

    // Neutral colour settings are a straight wire.
    {
        const auto c = makeColour ({});
        for (float x = -2.0f; x <= 2.0f; x += 0.01f)
            CHECK (std::abs (colour (x, c) - x) < 1.0e-6f, "neutral colour changed %f", x);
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
                CHECK ((double) (y - prev) <= lim.riseStep * 1.0001, "slew limit exceeded");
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

        // Asymmetry: slow rise means the rise step is smaller than the fall step.
        const auto asym = makeSlew (0.5f, -1.0f, 0.0f, fs);
        CHECK (asym.riseStep < asym.fallStep, "asymmetry direction");

        // Extreme inputs stay finite.
        const auto lim = makeSlew (1.0f, 0.3f, 0.2f, 44100.0);
        for (float x : { 1.0e6f, -1.0e6f, 0.0f, 1.0e-30f })
            CHECK (std::isfinite (s.process (x, lim)), "slew extreme");
    }

    if (failures == 0)
        std::printf ("All DSP tests passed\n");
    return failures == 0 ? 0 : 1;
}
