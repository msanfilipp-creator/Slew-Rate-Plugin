// Renders the Slew Rate editor to a PNG with some audio through it.
// Used to check the interface without a DAW and to make docs/screenshot.png.
//   SlewRateSnapshot <out.png> [scale] [--audio] [--collapsed] [--zoom=<seconds>] [--buttons-on]
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstdio>
#include <random>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: SlewRateSnapshot <out.png> [scale]\n");
        return 2;
    }
    const float scale = argc > 2 ? (float) std::atof (argv[2]) : 1.0f;

    juce::ScopedJuceInitialiser_GUI init;
    SlewRateProcessor proc;

    auto set = [&] (const char* id, float value)
    {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    set (ParamIDs::inDrive, 4.0f);
    set (ParamIDs::slewAmount, 45.0f);
    set (ParamIDs::top, 35.0f);
    set (ParamIDs::lowLevel, 40.0f);
    set (ParamIDs::peak, 30.0f);
    set (ParamIDs::hardness, 50.0f);
    set (ParamIDs::clipDrive, 4.0f);
    set (ParamIDs::ceiling, -1.0f);
    set (ParamIDs::softness, 40.0f);
    for (int a = 3; a < argc; ++a)
        if (juce::String (argv[a]) == "--buttons-on") // show the lit top-bar buttons
            for (auto* id : { ParamIDs::autoGain, ParamIDs::delta, ParamIDs::bypass })
                set (id, 1.0f);

    const double fs = 48000.0;
    const int block = 256;
    proc.setPlayConfigDetails (2, 2, fs, block);
    proc.prepareToPlay (fs, block);

    // A rough drum-and-tone loop: decaying noise hits over a low sine.
    std::mt19937 rng (7);
    std::normal_distribution<float> noise (0.0f, 0.35f);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    bool withAudio = false;
    for (int a = 3; a < argc; ++a) withAudio = withAudio || juce::String (argv[a]) == "--audio";
    const int total = withAudio ? (int) (fs * 2.4) : 0;
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const int n = pos + i;
            const double t = n / fs;
            const double hitT = std::fmod (t, 0.3);
            const float env = (float) std::exp (-hitT * 18.0);
            const float v = 0.55f * env * noise (rng)
                          + 0.35f * (float) std::sin (juce::MathConstants<double>::twoPi * 82.0 * t) * (0.6f + 0.4f * env);
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }
        proc.processBlock (buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setSize (juce::roundToInt (1100 * scale), juce::roundToInt (640 * scale));
    for (int a = 3; a < argc; ++a)
        if (auto* e = dynamic_cast<SlewRateEditor*> (editor.get()))
        {
            const juce::String arg (argv[a]);
            if (arg == "--collapsed")         e->setAllPanelsCollapsed (true);
            if (arg.startsWith ("--zoom="))   e->setDisplayZoomSeconds (arg.fromFirstOccurrenceOf ("=", false, false).getDoubleValue());
        }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300); // lets the UI timer pull the data

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1])));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    const bool ok = stream.openedOk() && png.writeImageToStream (image, stream);
    std::printf (ok ? "Wrote %s\n" : "Could not write %s\n", out.getFullPathName().toRawUTF8());

    editor.reset();
    proc.releaseResources();
    return ok ? 0 : 1;
}
