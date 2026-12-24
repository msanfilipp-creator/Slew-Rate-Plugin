// Loads the built Slew Rate VST3 the way a DAW would and checks it end to end:
// default settings are near-transparent, the ceiling holds, latency follows
// oversampling, Delta of a neutral setting is silent, and nothing blows up.
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>
#include <limits>

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::printf ("FAIL: %s\n", msg); } } while (0)

namespace
{
    juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& p, const juce::String& name)
    {
        for (auto* prm : p.getParameters())
            if (prm->getName (64) == name)
                return prm;
        std::printf ("missing parameter %s\n", name.toRawUTF8());
        ++failures;
        return nullptr;
    }

    void setValue (juce::AudioPluginInstance& p, const juce::String& name, float normalised)
    {
        if (auto* prm = findParam (p, name))
            prm->setValueNotifyingHost (normalised);
    }

    // Level of one frequency in the last n samples of left, in dBFS (Hann window).
    double levelAt (const std::vector<float>& x, double fs, double freq)
    {
        double re = 0.0, im = 0.0;
        const double n = (double) x.size();
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / n);
            const double ph = juce::MathConstants<double>::twoPi * freq * (double) i / fs;
            re += w * x[i] * std::cos (ph);
            im += w * x[i] * std::sin (ph);
        }
        return 20.0 * std::log10 (std::sqrt (re * re + im * im) * 4.0 / n + 1.0e-12);
    }

    // One second of the left output of a sine, after half a second of settling.
    std::vector<float> capture (juce::AudioPluginInstance& p, double fs, int block, float amp, double freq)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        std::vector<float> out;
        for (int pos = 0; (int) out.size() < (int) fs; pos += block)
        {
            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (pos + i) / fs));
            p.processBlock (buf, midi);
            if (pos > (int) (fs * 0.5))
                for (int i = 0; i < block && (int) out.size() < (int) fs; ++i)
                    out.push_back (buf.getSample (0, i));
        }
        return out;
    }

    // Runs `seconds` of a sine through the plug-in; returns the output peak over
    // the last half second (earlier output is left out so smoothing can settle).
    float run (juce::AudioPluginInstance& p, double fs, int block, float amp, float freq, float seconds,
               float* maxAbsDiff = nullptr)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;

        // One silent block applies pending parameter changes (e.g. oversampling),
        // then let the host-side latency update arrive on the message thread.
        buf.clear();
        p.processBlock (buf, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);

        const int total = (int) (seconds * fs);
        const int latency = p.getLatencySamples();
        std::vector<float> input ((size_t) total + (size_t) block);
        float peak = 0.0f, diff = 0.0f;
        int pos = 0;

        while (pos < total)
        {
            for (int i = 0; i < block; ++i)
            {
                const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (pos + i) / fs);
                input[(size_t) (pos + i)] = v;
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            p.processBlock (buf, midi);

            for (int i = 0; i < block; ++i)
            {
                const int n = pos + i;
                const float o = buf.getSample (0, i);
                if (! std::isfinite (o)) { ++failures; std::printf ("FAIL: non-finite output\n"); return 0.0f; }
                if (n > total - (int) (fs * 0.5))
                {
                    peak = juce::jmax (peak, std::abs (o));
                    if (n - latency >= 0)
                        diff = juce::jmax (diff, std::abs (o - input[(size_t) (n - latency)]));
                }
            }
            pos += block;
        }
        if (maxAbsDiff != nullptr) *maxAbsDiff = diff;
        return peak;
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: SlewRateHostTest <path to Slew Rate.vst3>\n");
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI init;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, juce::String::fromUTF8 (argv[1]));
    if (found.isEmpty())
    {
        std::printf ("FAIL: could not find a plug-in in %s\n", argv[1]);
        return 1;
    }

    const double fs = 48000.0;
    const int block = 512;
    juce::String error;
    auto plugin = format.createInstanceFromDescription (*found[0], fs, block, error);
    if (plugin == nullptr)
    {
        std::printf ("FAIL: could not load: %s\n", error.toRawUTF8());
        return 1;
    }

    std::printf ("Loaded %s by %s, %d parameters\n", plugin->getName().toRawUTF8(),
                 found[0]->manufacturerName.toRawUTF8(), (int) plugin->getParameters().size());

    plugin->setPlayConfigDetails (2, 2, fs, block);
    plugin->prepareToPlay (fs, block);

    // Defaults: slew off, colour off, ceiling -0.3 dBFS. A -12 dBFS sine passes
    // essentially unchanged (only the oversampling filters touch it).
    float diff = 0.0f;
    run (*plugin, fs, block, 0.25f, 1000.0f, 1.0f, &diff);
    std::printf ("default: latency %d, max diff vs input %.6f\n", plugin->getLatencySamples(), diff);
    CHECK (diff < 0.003f, "defaults are not transparent");

    if (auto* strict = findParam (*plugin, "Strict Ceiling"))
        CHECK (strict->getValue() < 0.5f, "Strict Ceiling should be off by default");

    if (auto* slew = findParam (*plugin, "Slew Amount"))
        CHECK (slew->getValue() < 1.0e-6f && slew->getText (slew->getValue(), 64) == "Off", "Slew should be off by default");

    // The defaults leave loud audio alone too, right up to the ceiling.
    run (*plugin, fs, block, 0.95f, 1000.0f, 1.0f, &diff);
    std::printf ("default at -0.4 dBFS: max diff vs input %.6f\n", diff);
    CHECK (diff < 0.006f, "defaults change loud audio");

    // One invalid sample must not leave the plug-in silent, stuck or invalid.
    for (float os : { 0.0f, 0.25f, 0.5f, 1.0f })
        for (float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e30f })
        {
            setValue (*plugin, "Oversampling", os);
            setValue (*plugin, "Slew Amount", 0.5f);
            setValue (*plugin, "Auto Gain", 1.0f);
            juce::AudioBuffer<float> buf (2, block);
            juce::MidiBuffer midi;
            buf.clear();
            buf.setSample (0, 100, bad);
            plugin->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    CHECK (std::isfinite (buf.getSample (ch, i)), "invalid sample got through");
            setValue (*plugin, "Slew Amount", 0.0f);
            setValue (*plugin, "Auto Gain", 0.0f);
            run (*plugin, fs, block, 0.25f, 1000.0f, 6.0f, &diff);
            CHECK (diff < 0.003f, "did not recover from an invalid sample");
        }

    // Strict Ceiling off, default ceiling, driven hard: still never above 0 dBFS.
    for (float os : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        for (float driveDb : { 3.0f, 12.0f, 24.0f })
        {
            setValue (*plugin, "Oversampling", os);
            setValue (*plugin, "Clip Drive", driveDb / 24.0f);
            juce::Random rng (11);
            juce::AudioBuffer<float> buf (2, block);
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int b = 0; b < 200; ++b)
            {
                for (int i = 0; i < block; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        buf.setSample (ch, i, 1.8f * (rng.nextFloat() - 0.5f));
                plugin->processBlock (buf, midi);
                peak = juce::jmax (peak, buf.getMagnitude (0, block));
            }
            CHECK (peak <= 1.0f, "output passed 0 dBFS");
            CHECK (peak > 0.9f, "output is too quiet");
        }
    setValue (*plugin, "Clip Drive", 0.0f);

    // Holding peaks at 0 dBFS must not add aliasing. 4999 Hz lands differently on the samples
    // in every cycle, which is the hard case.
    setValue (*plugin, "Oversampling", 0.5f);
    setValue (*plugin, "Clip Drive", 0.5f);
    {
        const auto out = capture (*plugin, fs, block, 0.5f, 4999.0);
        const double tone = levelAt (out, fs, 4999.0);
        double worst = -200.0;
        for (int h = 5; h < 60; ++h)
        {
            double f = std::fmod (4999.0 * h, fs);
            if (f > fs / 2) f = fs - f;
            if (f < 20000.0) worst = juce::jmax (worst, levelAt (out, fs, f) - tone);
        }
        std::printf ("held at 0 dBFS: worst alias %.1f dB below the tone\n", -worst);
        CHECK (worst < -80.0, "holding peaks at 0 dBFS adds aliasing");
    }
    setValue (*plugin, "Clip Drive", 0.0f);

    // Changing oversampling while a low tone plays must not click. A click is a sudden
    // bend: the tone's own is about 0.0001 per sample.
    for (int size : { 32, 512 })
    {
        juce::AudioBuffer<float> buf (2, size);
        juce::MidiBuffer midi;
        float a = 0.0f, b = 0.0f, worst = 0.0f, endPeak = 0.0f;
        const int perChange = 9600 / size, blocks = 10 * perChange;
        for (int k = 0; k < blocks; ++k)
        {
            const float choices[] = { 0.5f, 0.75f, 0.0f, 1.0f, 0.25f };
            setValue (*plugin, "Oversampling", choices[(k / perChange) % 5]);
            for (int i = 0; i < size; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * (k * size + i) / fs));
            plugin->processBlock (buf, midi);
            for (int i = 0; i < size; ++i)
            {
                const float v = buf.getSample (0, i);
                if (k * size > 4800) worst = juce::jmax (worst, std::abs (v - 2.0f * b + a));
                a = b; b = v;
            }
            if (k >= blocks - perChange / 2) endPeak = juce::jmax (endPeak, buf.getMagnitude (0, size));
        }
        std::printf ("changing oversampling, block %d: sharpest bend %.5f, level after %.3f\n", size, worst, endPeak);
        CHECK (worst < 0.002f, "changing oversampling clicks");
        CHECK (endPeak > 0.49f, "no sound after changing oversampling");
    }

    // Aliasing: a hard-clipped 5 kHz sine at 16x. Folded harmonics land at 3, 7, 13
    // and 23 kHz. With Strict Ceiling off they must be far down.
    setValue (*plugin, "Oversampling", 1.0f);
    setValue (*plugin, "Clip Drive", 1.0f);
    for (float strict : { 0.0f, 1.0f })
    {
        setValue (*plugin, "Strict Ceiling", strict);
        const auto out = capture (*plugin, fs, block, 0.5f, 5001.0);
        double worst = -200.0;
        for (double f : { 2991.0, 7011.0, 12993.0, 22995.0 })
            worst = juce::jmax (worst, levelAt (out, fs, f));
        float peak = 0.0f;
        for (float v : out) peak = juce::jmax (peak, std::abs (v));
        std::printf ("strict %s: worst alias %.1f dBFS, peak %+.2f dB over ceiling\n", strict > 0.5f ? "on" : "off", worst,
                     juce::Decibels::gainToDecibels (peak) + 0.3);
        if (strict < 0.5f) CHECK (worst < -75.0, "aliasing too high with Strict Ceiling off");
        else               CHECK (peak <= juce::Decibels::decibelsToGain (-0.3f) + 1.0e-5f, "Strict Ceiling exceeded");
    }

    // The slew stage alone, fully slow, at 16x: folded harmonics must stay far down.
    setValue (*plugin, "Strict Ceiling", 0.0f);
    setValue (*plugin, "Clip Drive", 0.0f);
    setValue (*plugin, "Slew Amount", 1.0f);
    {
        const auto out = capture (*plugin, fs, block, 0.5f, 5001.0);
        double worst = -200.0;
        for (double f : { 693.0, 2847.0, 7155.0, 2991.0, 12993.0, 22995.0 })
            worst = juce::jmax (worst, levelAt (out, fs, f));
        std::printf ("slew fully slow: worst alias %.1f dBFS\n", worst);
        CHECK (worst < -90.0, "aliasing too high in the slew stage");
    }
    // The same at 4x, where the averaging between samples does the work. (Plain 4x gave
    // about -41 dB for the clipper and -59 dB for slew.)
    setValue (*plugin, "Oversampling", 0.5f);
    for (bool slewOn : { true, false })
    {
        setValue (*plugin, "Slew Amount", slewOn ? 1.0f : 0.0f);
        setValue (*plugin, "Clip Drive", slewOn ? 0.0f : 1.0f);
        const auto out = capture (*plugin, fs, block, 0.5f, 5001.0);
        const double tone = levelAt (out, fs, 5001.0);
        double worst = -200.0;
        for (double f : { 3039.0, 6963.0, 13041.0, 16965.0, 23043.0 }) // where harmonics fold at 4x
            worst = juce::jmax (worst, levelAt (out, fs, f) - tone);
        std::printf ("4x %s: worst alias %.1f dB below the tone\n", slewOn ? "slew" : "clip", -worst);
        CHECK (worst < -78.0, "aliasing too high at 4x");
    }

    // Changing controls and oversampling while playing stays finite and sensible.
    {
        juce::Random rng (3);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        for (int b = 0; b < 1500; ++b)
        {
            for (auto* name : { "Slew Amount", "Slew Knee", "Rise/Fall", "Top", "Bottom", "Low Level", "Peak", "Hardness", "Softness", "Clip Drive" })
                if (rng.nextInt (8) == 0) setValue (*plugin, name, rng.nextFloat());
            if (b % 50 == 0) setValue (*plugin, "Oversampling", (float) rng.nextInt (5) / 4.0f);
            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, 0.5f * (float) std::sin (0.05 * (b * block + i)));
            plugin->processBlock (buf, midi);
            for (int i = 0; i < block; ++i)
                if (! std::isfinite (buf.getSample (0, i))) { CHECK (false, "non-finite while automating"); b = 1500; break; }
            peak = juce::jmax (peak, buf.getMagnitude (0, block));
        }
        std::printf ("controls moving: peak %.3f\n", peak);
        CHECK (peak < 1.5f, "level jumped while automating");
        for (auto* name : { "Slew Amount", "Top", "Bottom", "Low Level", "Peak" }) setValue (*plugin, name, 0.0f);
        for (auto* name : { "Slew Knee", "Rise/Fall", "Hardness" }) setValue (*plugin, name, 0.5f);
        setValue (*plugin, "Softness", 0.25f);
        setValue (*plugin, "Oversampling", 1.0f);
    }
    setValue (*plugin, "Slew Amount", 0.0f);
    setValue (*plugin, "Clip Drive", 1.0f);

    // For information: how far clipped noise goes over the ceiling with the switch off.
    setValue (*plugin, "Strict Ceiling", 0.0f);
    for (float driveDb : { 6.0f, 12.0f, 24.0f })
    {
        setValue (*plugin, "Clip Drive", driveDb / 24.0f);
        juce::Random rng (7);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        for (int b = 0; b < 1000; ++b)
        {
            for (int i = 0; i < block; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buf.setSample (ch, i, rng.nextFloat() - 0.5f);
            plugin->processBlock (buf, midi);
            if (b > 50) peak = juce::jmax (peak, buf.getMagnitude (0, block));
        }
        std::printf ("noise, clip drive +%.0f dB, strict off: peak %+.2f dB over ceiling\n", driveDb,
                     juce::Decibels::gainToDecibels (peak) + 0.3);
    }
    setValue (*plugin, "Strict Ceiling", 1.0f);

    // Ceiling holds with Strict Ceiling on and heavy clip drive at every oversampling factor
    int prevLatency = -1;
    for (int os = 0; os < 5; ++os)
    {
        setValue (*plugin, "Oversampling", (float) os / 4.0f);
        setValue (*plugin, "Clip Drive", 1.0f);        // +24 dB
        setValue (*plugin, "Ceiling", 1.0f - 6.0f / 24.0f); // -6 dBFS
        setValue (*plugin, "Softness", 0.0f);
        const float peak = run (*plugin, fs, block, 0.5f, 200.0f, 1.0f);
        std::printf ("os %dx: latency %d, peak %.4f (ceiling %.4f)\n", 1 << os, plugin->getLatencySamples(), peak,
                     juce::Decibels::decibelsToGain (-6.0f));
        CHECK (peak <= juce::Decibels::decibelsToGain (-6.0f) + 1.0e-5f, "ceiling exceeded");
        CHECK (plugin->getLatencySamples() >= prevLatency, "latency should grow with oversampling");
        prevLatency = plugin->getLatencySamples();
    }

    // Everything at maximum stays finite and bounded.
    for (auto* name : { "Input Drive", "Slew Amount", "Slew Knee", "Top", "Bottom", "Low Level", "Peak", "Hardness" })
        setValue (*plugin, name, 1.0f);
    setValue (*plugin, "Oversampling", 0.5f);
    setValue (*plugin, "Auto Gain", 1.0f);
    const float hot = run (*plugin, fs, block, 1.0f, 3000.0f, 1.0f);
    std::printf ("all max: peak %.4f\n", hot);
    CHECK (hot <= juce::Decibels::decibelsToGain (-6.0f) + 1.0e-5f, "all-max output above ceiling");

    // Delta with everything neutral and the clipper far away is (nearly) silent.
    for (auto* name : { "Input Drive", "Rise/Fall", "Output" })
        setValue (*plugin, name, 0.5f);
    for (auto* name : { "Slew Amount", "Top", "Bottom", "Low Level", "Peak", "Clip Drive", "Auto Gain" })
        setValue (*plugin, name, 0.0f);
    setValue (*plugin, "Ceiling", 1.0f);
    setValue (*plugin, "Delta", 1.0f);
    for (int os = 2; os < 5; ++os)
    {
        setValue (*plugin, "Oversampling", (float) os / 4.0f);
        const float hf = run (*plugin, fs, block, 0.25f, 15000.0f, 3.0f);
        std::printf ("delta (neutral, 15 kHz, %dx): peak %.6f\n", 1 << os, hf);
        CHECK (hf < 0.001f, "dry and wet are not lined up");
    }
    setValue (*plugin, "Oversampling", 0.5f);
    const float deltaPeak = run (*plugin, fs, block, 0.25f, 1000.0f, 3.0f); // lets auto-gain glide back to unity
    std::printf ("delta (neutral): peak %.6f\n", deltaPeak);
    CHECK (deltaPeak < 0.003f, "delta of a neutral setting is not silent");

    // State round trip.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    setValue (*plugin, "Delta", 0.0f);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    if (auto* d = findParam (*plugin, "Delta"))
        CHECK (d->getValue() > 0.5f, "state did not restore");

    plugin->releaseResources();
    plugin.reset();

    std::printf (failures == 0 ? "All host tests passed\n" : "%d host test failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
