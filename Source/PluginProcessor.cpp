#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    juce::String dbText (float v, bool showPlus)
    {
        if (std::abs (v) < 0.05f) v = 0.0f; // no "-0.0"
        return (showPlus && v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
    }

    juce::String pctText (float v) { return juce::String (juce::roundToInt (v)) + "%"; }

    float pct (std::atomic<float>* p) { return p->load() * 0.01f; }

    // JUCE's maximum-quality FIR stages, except for a steeper filter on the last
    // step back down to the session rate. Content just above Nyquist folds back
    // there, so that is the only step where steepness matters.
    std::unique_ptr<juce::dsp::Oversampling<float>> makeOversampler (int stages)
    {
        using Os = juce::dsp::Oversampling<float>;
        auto os = std::make_unique<Os> ((size_t) 2);
        if (stages > 0)
        {
            constexpr float finalWidth = 0.02f; // JUCE uses 0.06; costs 40 samples of latency
            os->clearOversamplingStages();
            for (int n = 0; n < stages; ++n)
                os->addOversamplingStage (Os::filterHalfBandFIREquiripple,
                                          n == 0 ? 0.05f : 0.10f, -90.0f + 10.0f * (float) n,
                                          n == 0 ? finalWidth : 0.12f, -75.0f + 10.0f * (float) n);
        }
        os->setUsingIntegerLatency (true);
        return os;
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SlewRateProcessor::createParameterLayout()
{
    using namespace juce;
    using Float = AudioParameterFloat;
    using Attr  = AudioParameterFloatAttributes;

    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto dbParam = [&] (const char* id, const char* name, float lo, float hi, float def, bool plus)
    {
        p.push_back (std::make_unique<Float> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.01f), def,
                                              Attr().withLabel ("dB").withStringFromValueFunction (
                                                  [plus] (float v, int) { return dbText (v, plus); })));
    };
    auto pctParam = [&] (const char* id, const char* name, float def)
    {
        p.push_back (std::make_unique<Float> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f, 0.1f), def,
                                              Attr().withLabel ("%").withStringFromValueFunction (
                                                  [] (float v, int) { return pctText (v); })));
    };

    // Input
    dbParam (ParamIDs::inDrive, "Input Drive", -12.0f, 12.0f, 0.0f, true);

    // Slew (Europa SPEED)
    p.push_back (std::make_unique<Float> (ParameterID { ParamIDs::slewAmount, 1 }, "Slew Amount",
                                          NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
                                          Attr().withStringFromValueFunction ([] (float v, int)
                                          {
                                              return v < 0.05f ? String ("Fast") : String (roundToInt (v));
                                          })));
    p.push_back (std::make_unique<Float> (ParameterID { ParamIDs::slewAsym, 1 }, "Rise/Fall",
                                          NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
                                          Attr().withStringFromValueFunction ([] (float v, int)
                                          {
                                              const int a = roundToInt (std::abs (v));
                                              if (a == 0) return String ("Even");
                                              return (v < 0 ? String ("Slow Rise ") : String ("Slow Fall ")) + String (a);
                                          })));
    pctParam (ParamIDs::slewKnee, "Slew Knee", 50.0f);

    // Colour (RA)
    pctParam (ParamIDs::top,      "Top",       0.0f);
    pctParam (ParamIDs::bottom,   "Bottom",    0.0f);
    pctParam (ParamIDs::lowLevel, "Low Level", 0.0f);
    pctParam (ParamIDs::peak,     "Peak",      0.0f);
    pctParam (ParamIDs::hardness, "Hardness", 50.0f);

    // Output
    pctParam (ParamIDs::mix, "Colour Mix", 100.0f); // blends the colour stage only
    dbParam (ParamIDs::outGain, "Output", -24.0f, 24.0f, 0.0f, true);

    // Clipper (last)
    dbParam (ParamIDs::clipDrive, "Clip Drive", 0.0f, 24.0f, 0.0f, true);
    p.push_back (std::make_unique<Float> (ParameterID { ParamIDs::ceiling, 1 }, "Ceiling",
                                          NormalisableRange<float> (-24.0f, 0.0f, 0.01f), -0.3f,
                                          Attr().withLabel ("dBFS").withStringFromValueFunction (
                                              [] (float v, int) { return String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dBFS"; })));
    pctParam (ParamIDs::softness, "Softness", 25.0f);

    // Global
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::oversampling, 1 }, "Oversampling",
                                                         StringArray { "1x", "2x", "4x", "8x", "16x" }, 2));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::autoGain, 1 }, "Auto Gain", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::delta, 1 }, "Delta", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::bypass, 1 }, "Bypass", false));

    // Added after 0.1.0. The version hint of 2 keeps the Audio Unit's older parameters in place.
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::strictCeiling, 2 }, "Strict Ceiling", false));

    return { p.begin(), p.end() };
}

//==============================================================================
SlewRateProcessor::SlewRateProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SlewRateState", createParameterLayout())
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    raw.inDrive      = get (ParamIDs::inDrive);
    raw.slewAmount   = get (ParamIDs::slewAmount);
    raw.slewAsym     = get (ParamIDs::slewAsym);
    raw.slewKnee     = get (ParamIDs::slewKnee);
    raw.top          = get (ParamIDs::top);
    raw.bottom       = get (ParamIDs::bottom);
    raw.lowLevel     = get (ParamIDs::lowLevel);
    raw.peak         = get (ParamIDs::peak);
    raw.hardness     = get (ParamIDs::hardness);
    raw.mix          = get (ParamIDs::mix);
    raw.outGain      = get (ParamIDs::outGain);
    raw.clipDrive    = get (ParamIDs::clipDrive);
    raw.ceiling      = get (ParamIDs::ceiling);
    raw.softness     = get (ParamIDs::softness);
    raw.oversampling = get (ParamIDs::oversampling);
    raw.autoGain     = get (ParamIDs::autoGain);
    raw.delta        = get (ParamIDs::delta);
    raw.bypass       = get (ParamIDs::bypass);
    raw.strictCeiling = get (ParamIDs::strictCeiling);
}

bool SlewRateProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

juce::AudioProcessorParameter* SlewRateProcessor::getBypassParameter() const
{
    return apvts.getParameter (ParamIDs::bypass);
}

//==============================================================================
void SlewRateProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    baseRate = sampleRate;
    maxBlock = juce::jmax (1, samplesPerBlock);

    for (size_t i = 0; i < oversamplers.size(); ++i)
    {
        oversamplers[i] = makeOversampler ((int) i);
        oversamplers[i]->initProcessing ((size_t) maxBlock);
    }

    dryOs.setSize (2, maxBlock * (1 << (numOversamplingChoices - 1)), false, true, false);
    visInMid.assign ((size_t) maxBlock, 0.0f);

    visOutMid.assign ((size_t) maxBlock, 0.0f);

    envDry = envWet = 0.0;
    agGain = 1.0;

    currentOs = -1;
    switchOversampling (juce::jlimit (0, numOversamplingChoices - 1, (int) raw.oversampling->load()));
    resetSmoothers (true);
}

void SlewRateProcessor::switchOversampling (int index)
{
    currentOs = index;
    osRate = baseRate * (double) (1 << index);

    oversamplers[(size_t) index]->reset();
    for (auto& s : slew)    s.reset();
    for (auto& d : dcBlock) { d.prepare (osRate); d.reset(); }

    agEnvCoeff  = 1.0 - std::exp (-1.0 / (0.4 * osRate));
    agGainCoeff = 1.0 - std::exp (-1.0 / (0.25 * osRate));

    setLatencySamples (juce::roundToInt (oversamplers[(size_t) index]->getLatencyInSamples()));
    resetSmoothers (false);
}

void SlewRateProcessor::resetSmoothers (bool jumpToTarget)
{
    for (auto* s : { &sDrive, &sSlewAmt, &sSlewAsym, &sSlewKnee, &sTop, &sBottom, &sLow, &sPeak, &sHard,
                     &sMix, &sOut, &sClipDrive, &sCeiling, &sSoft, &sDelta, &sBypass })
    {
        const float current = s->getCurrentValue();
        s->reset (osRate, 0.03);
        s->setCurrentAndTargetValue (current);
    }

    if (jumpToTarget)
    {
        setSmootherTargets();
        for (auto* s : { &sDrive, &sSlewAmt, &sSlewAsym, &sSlewKnee, &sTop, &sBottom, &sLow, &sPeak, &sHard,
                         &sMix, &sOut, &sClipDrive, &sCeiling, &sSoft, &sDelta, &sBypass })
            s->setCurrentAndTargetValue (s->getTargetValue());
    }
}

void SlewRateProcessor::setSmootherTargets()
{
    sDrive.setTargetValue     (sr::dbToGain (raw.inDrive->load()));
    sSlewAmt.setTargetValue   (pct (raw.slewAmount));
    sSlewAsym.setTargetValue  (pct (raw.slewAsym));
    sSlewKnee.setTargetValue  (pct (raw.slewKnee));
    sTop.setTargetValue       (pct (raw.top));
    sBottom.setTargetValue    (pct (raw.bottom));
    sLow.setTargetValue       (pct (raw.lowLevel));
    sPeak.setTargetValue      (pct (raw.peak));
    sHard.setTargetValue      (pct (raw.hardness));
    sMix.setTargetValue       (pct (raw.mix));
    sOut.setTargetValue       (sr::dbToGain (raw.outGain->load()));
    sClipDrive.setTargetValue (sr::dbToGain (raw.clipDrive->load()));
    sCeiling.setTargetValue   (sr::dbToGain (raw.ceiling->load()));
    sSoft.setTargetValue      (pct (raw.softness));
    sDelta.setTargetValue     (raw.delta->load() > 0.5f ? 1.0f : 0.0f);
    sBypass.setTargetValue    (raw.bypass->load() > 0.5f ? 1.0f : 0.0f);
}

//==============================================================================
void SlewRateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels(), 2);
    for (int ch = numCh; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    if (numCh == 0 || currentOs < 0)
        return;

    const int wantOs = juce::jlimit (0, numOversamplingChoices - 1, (int) raw.oversampling->load());
    if (wantOs != currentOs)
        switchOversampling (wantOs);

    setSmootherTargets();

    const int n = buffer.getNumSamples();
    for (int start = 0; start < n; start += maxBlock)
    {
        const int len = juce::jmin (maxBlock, n - start);
        float* chans[2] = { buffer.getWritePointer (0, start),
                            numCh > 1 ? buffer.getWritePointer (1, start) : nullptr };
        processChunk (chans, numCh, len);
    }
}

void SlewRateProcessor::processChunk (float* const* channels, int numCh, int n)
{
    // ---- input metering and capture for the display
    float inPk = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float l = channels[0][i];
        const float r = numCh > 1 ? channels[1][i] : l;
        visInMid[(size_t) i] = 0.5f * (l + r);
        inPk = juce::jmax (inPk, std::abs (l), std::abs (r));
    }
    inPeak.store (juce::jmax (inPeak.load(), inPk));

    // ---- up-sample. The up-sampled input is also the time-aligned dry signal.
    juce::dsp::AudioBlock<float> block (channels, (size_t) numCh, (size_t) n);
    auto& os = *oversamplers[(size_t) currentOs];
    auto up = os.processSamplesUp (block);
    const int osN = (int) up.getNumSamples();

    for (int ch = 0; ch < numCh; ++ch)
        dryOs.copyFrom (ch, 0, up.getChannelPointer ((size_t) ch), osN);

    const bool autoOn = raw.autoGain->load() > 0.5f;
    float minRatio = 1.0f;

    sr::SlewParams sp;
    sr::ColourCoeffs cc;
    float mix = 1.0f, outG = 1.0f, clipG = 1.0f, ceil = 1.0f, soft = 0.0f, deltaAmt = 0.0f, byp = 0.0f, drive = 1.0f;

    constexpr int controlRate = 16; // shape coefficients are refreshed every 16 samples

    for (int i = 0; i < osN; ++i)
    {
        if (i % controlRate == 0)
        {
            const float amt  = sSlewAmt.skip (controlRate);
            const float asym = sSlewAsym.skip (controlRate);
            const float knee = sSlewKnee.skip (controlRate);
            sp = sr::makeSlew (amt, asym, knee, osRate);

            sr::ColourParams cp;
            cp.top      = sTop.skip (controlRate);
            cp.bottom   = sBottom.skip (controlRate);
            cp.low      = sLow.skip (controlRate);
            cp.peak     = sPeak.skip (controlRate);
            cp.hardness = sHard.skip (controlRate);
            cc = sr::makeColour (cp);

            soft = sSoft.skip (controlRate);
        }

        drive    = sDrive.getNextValue();
        mix      = sMix.getNextValue();
        outG     = sOut.getNextValue();
        clipG    = sClipDrive.getNextValue();
        ceil     = sCeiling.getNextValue();
        deltaAmt = sDelta.getNextValue();
        byp      = sBypass.getNextValue();

        // ---- wet chain: drive -> slew -> colour -> DC block
        float wet[2] = { 0.0f, 0.0f };
        double pDry = 0.0, pWet = 0.0;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float x = dryOs.getSample (ch, i);
            float w = x * drive;
            w = slew[(size_t) ch].process (w, sp);
            w += mix * (sr::colour (w, cc) - w); // Colour Mix: blends colour with the slewed signal
            w = dcBlock[(size_t) ch].process (w);
            wet[ch] = w;
            pDry += (double) x * x;
            pWet += (double) w * w;
        }

        // ---- auto gain: slow loudness match of the wet chain to the dry input
        envDry += agEnvCoeff * (pDry - envDry);
        envWet += agEnvCoeff * (pWet - envWet);
        double target = 1.0;
        if (autoOn)
            target = envDry > 1.0e-9 ? juce::jlimit (0.125, 8.0, std::sqrt (envDry / juce::jmax (envWet, 1.0e-12)))
                                     : agGain;
        agGain += agGainCoeff * (target - agGain);

        // ---- output gain -> clip drive -> clipper (last) -> delta / bypass
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float x = dryOs.getSample (ch, i);
            const float w = wet[ch] * (float) agGain;
            const float m = w * outG * clipG;
            const float c = sr::clipper (m, ceil, soft);

            const float a = std::abs (m);
            if (a > 1.0e-4f)
                minRatio = juce::jmin (minRatio, std::abs (c) / a);

            float o = c + deltaAmt * ((c - x) - c);
            o += byp * (x - o);
            up.setSample (ch, i, o);
        }
    }

    os.processSamplesDown (block);

    // The down-sampling filter can ring a little above a hard-clipped peak.
    // Strict Ceiling clamps it at the base rate, which keeps the ceiling exact but
    // adds aliasing that oversampling can't remove, so it is optional (and skipped
    // while bypassed or listening to Delta).
    if (raw.strictCeiling->load() > 0.5f && byp < 0.5f && deltaAmt < 0.5f)
        for (int ch = 0; ch < numCh; ++ch)
            juce::FloatVectorOperations::clip (channels[ch], channels[ch], -ceil, ceil, n);

    clipRatio.store (juce::jmin (clipRatio.load(), minRatio));
    autoGainLin.store ((float) agGain);

    // ---- output metering and display capture
    float outPkL = 0.0f, outPkR = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float l = channels[0][i];
        const float r = numCh > 1 ? channels[1][i] : l;
        outPkL = juce::jmax (outPkL, std::abs (l));
        outPkR = juce::jmax (outPkR, std::abs (r));

        visOutMid[(size_t) i] = 0.5f * (l + r);
    }
    visFifo.push (visInMid.data(), visOutMid.data(), n);
    outPeakL.store (juce::jmax (outPeakL.load(), outPkL));
    outPeakR.store (juce::jmax (outPeakR.load(), outPkR));
}

//==============================================================================
float SlewRateProcessor::getCeilingGain() const
{
    return sr::dbToGain (raw.ceiling->load());
}

float SlewRateProcessor::evalStaticCurve (float x) const
{
    if (raw.bypass->load() > 0.5f)
        return x;

    sr::ColourParams cp;
    cp.top      = pct (raw.top);
    cp.bottom   = pct (raw.bottom);
    cp.low      = pct (raw.lowLevel);
    cp.peak     = pct (raw.peak);
    cp.hardness = pct (raw.hardness);
    const auto cc = sr::makeColour (cp);

    const float d = x * sr::dbToGain (raw.inDrive->load());
    const float w = (d + pct (raw.mix) * (sr::colour (d, cc) - d)) * autoGainLin.load();
    const float m = w * sr::dbToGain (raw.outGain->load()) * sr::dbToGain (raw.clipDrive->load());
    const float c = sr::clipper (m, getCeilingGain(), pct (raw.softness));
    return raw.delta->load() > 0.5f ? c - x : c;
}

//==============================================================================
void SlewRateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SlewRateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* SlewRateProcessor::createEditor()
{
    return new SlewRateEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SlewRateProcessor();
}
