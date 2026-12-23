// Loads the built Slew Rate VST3 the way a DAW would and checks it end to end:
// default settings are near-transparent, the ceiling holds, latency follows
// oversampling, Delta of a neutral setting is silent, and nothing blows up.
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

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
