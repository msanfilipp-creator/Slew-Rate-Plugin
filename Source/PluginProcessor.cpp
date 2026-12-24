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

    // FIR oversampling filters. The slew stage reacts to steepness, so it exaggerates any
    // ultrasonic residue the up-sampling filters leave behind: 60 dB of rejection at the
    // last step (JUCE's maximum quality) is not enough, and every step here gets about 110.
    // After the first step the audio fills only a small part of the band, so the filters
    // can be wide, which keeps them short.
    // The last step down to the session rate is steeper than JUCE's, because content just
    // above Nyquist folds back there. That adds 40 samples of latency.
    std::unique_ptr<juce::dsp::Oversampling<float>> makeOversampler (int stages)
    {
        using Os = juce::dsp::Oversampling<float>;
        auto os = std::make_unique<Os> ((size_t) 2);
        if (stages > 0)
        {
            constexpr float up[]   = { 0.05f, 0.20f, 0.30f, 0.30f };
            constexpr float down[] = { 0.02f, 0.20f, 0.30f, 0.30f };
            os->clearOversamplingStages();
            for (int n = 0; n < stages; ++n)
                os->addOversamplingStage (Os::filterHalfBandFIREquiripple,
                                          up[n],   n == 0 ? -100.0f : -110.0f,
                                          down[n], n == 0 ? -80.0f  : -110.0f);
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
                                              return v < 0.05f ? String ("Off") : String (roundToInt (v));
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
    pctParam (ParamIDs::softness, "Softness", 0.0f); // hard, so the defaults leave everything below the ceiling alone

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

    fadeLength = fadePos = juce::jmax (1, juce::roundToInt (sampleRate * 0.005));
    muteLeft = 0;
    leavingOs = false;
    justPrepared = true;
    guardAmount = 1.0f;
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

    // 2x is too low a rate for the averaging: it would dull the treble too much.
    averaging = index >= 2;
    int extraLatency = 0;
    if (averaging)
    {
        const int factor = 1 << index;
        const int needed = sr::SlewLimiter::averagedDelay + sr::BetweenSampleShaper::delay;
        extraLatency = (needed + factor - 1) / factor;
        for (auto& s : shaper)   s.prepare (juce::jmax (2, 32 / factor)); // 8, 4, 2 points at 4x, 8x, 16x
        for (auto& d : dryDelay) d.prepare (extraLatency * factor);
        for (auto& d : wetDelay) d.prepare (extraLatency * factor - needed);
    }

    peakGuard.prepare (baseRate);
    if (index > 0)
        extraLatency += sr::PeakGuard::delay;

    setLatencySamples (juce::roundToInt (oversamplers[(size_t) index]->getLatencyInSamples()) + extraLatency);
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
    setSmootherTargets();

    const int n = buffer.getNumSamples();
    for (int start = 0; start < n;)
    {
        // Nothing has played yet right after prepareToPlay, so no fade is needed there.
        if (wantOs != currentOs && (justPrepared || fadePos == 0))
        {
            switchOversampling (wantOs);
            muteLeft = justPrepared ? 0 : getLatencySamples();
        }
        leavingOs = wantOs != currentOs;

        int len = juce::jmin (maxBlock, n - start);
        if (leavingOs)         len = juce::jmin (len, fadePos);
        else if (muteLeft > 0) len = juce::jmin (len, muteLeft);

        float* chans[2] = { buffer.getWritePointer (0, start),
                            numCh > 1 ? buffer.getWritePointer (1, start) : nullptr };
        processChunk (chans, numCh, len);
        start += len;
        justPrepared = false;
    }
}

void SlewRateProcessor::applySwitchFade (float* const* channels, int numCh, int n)
{
    if (! leavingOs && muteLeft == 0 && fadePos == fadeLength)
        return;

    for (int i = 0; i < n; ++i)
    {
        if (leavingOs)                 fadePos = juce::jmax (0, fadePos - 1);
        else if (muteLeft > 0)         --muteLeft;
        else if (fadePos < fadeLength) ++fadePos;

        const float t = (float) fadePos / (float) fadeLength;
        const float gain = t * t * (3.0f - 2.0f * t);
        for (int ch = 0; ch < numCh; ++ch)
            channels[ch][i] *= gain;
    }
}

void SlewRateProcessor::processChunk (float* const* channels, int numCh, int n)
{
    // ---- one invalid sample (NaN or infinity) from another plug-in would stay in the
    // filters for good, and an absurdly large one would overflow, so neither gets in.
    for (int ch = 0; ch < numCh; ++ch)
        for (int i = 0; i < n; ++i)
        {
            float& x = channels[ch][i];
            x = std::isfinite (x) ? juce::jlimit (-1000.0f, 1000.0f, x) : 0.0f;
        }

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

        // ---- wet chain: drive -> slew -> colour -> DC block -> output gain -> clip
        float dry[2] = { 0.0f, 0.0f }, wet[2] = { 0.0f, 0.0f }, clipped[2] = { 0.0f, 0.0f };
        double pDry = 0.0, pWet = 0.0;

        // Clipper, plus the meter reading of how much it takes off.
        auto clip = [&] (float m)
        {
            const float c = sr::clipper (m, ceil, soft);
            const float a = std::abs (m);
            if (a > 1.0e-4f)
                minRatio = juce::jmin (minRatio, std::abs (c) / a);
            return c;
        };
        // Colour Mix blends colour with the slewed signal.
        auto coloured = [&] (float w) { return w + mix * (sr::colour (w, cc) - w); };

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto c = (size_t) ch;
            const float x = dryOs.getSample (ch, i);
            pDry += (double) x * x;

            if (averaging)
            {
                const float w = slew[c].processAveraged (x * drive, sp);
                const float g = (float) agGain * outG * clipG;
                const float dc = (float) dcBlock[c].offset();
                float mean = 0.0f, power = 0.0f;
                const float y = shaper[c].process (w, g, [&] (const auto& v, auto& out)
                {
                    // Local copies, so the compiler can see that they stay put in the loops.
                    const size_t count = v.size();
                    const float blend = mix, top = ceil, bend = soft, off = dc, gain = g;
                    auto shaped = v, squares = v;
                    sr::colour (shaped, cc);
                    for (size_t j = 0; j < count; ++j) shaped[j] = v[j] + blend * (shaped[j] - v[j]);
                    for (size_t j = 0; j < count; ++j)
                    {
                        const float level = shaped[j] - off;
                        squares[j] = level * level;
                        out[j] = sr::clipper (level * gain, top, bend) - v[j] * gain;
                    }
                    clip ((shaped[0] - dc) * g); // meter reading
                    mean  = sr::BetweenSampleShaper::sum (shaped.data(), count) / (float) count;
                    power = sr::BetweenSampleShaper::sum (squares.data(), count) / (float) count;
                });
                dcBlock[c].process (mean);
                pWet += (double) power;
                clipped[ch] = wetDelay[c].process (y);
                dry[ch] = dryDelay[c].process (x);
            }
            else
            {
                wet[ch] = dcBlock[c].process (coloured (slew[c].process (x * drive, sp)));
                pWet += (double) wet[ch] * wet[ch];
                dry[ch] = x;
            }
        }

        // ---- auto gain: slow loudness match of the wet chain to the dry input
        envDry += agEnvCoeff * (pDry - envDry);
        envWet += agEnvCoeff * (pWet - envWet);
        double target = 1.0;
        if (autoOn)
            target = envDry > 1.0e-9 ? juce::jlimit (0.125, 8.0, std::sqrt (envDry / juce::jmax (envWet, 1.0e-12)))
                                     : agGain;
        agGain += agGainCoeff * (target - agGain);

        // ---- delta / bypass
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float x = dry[ch];
            const float c = averaging ? clipped[ch] : clip (wet[ch] * (float) agGain * outG * clipG);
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

    // Without it, that ringing may pass the ceiling but never 0 dBFS. Bypass and Delta
    // play as they are.
    const float guardTarget = (1.0f - byp) * (1.0f - deltaAmt);
    if (currentOs > 0)
    {
        const float step = (guardTarget - guardAmount) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            float frame[2] = { channels[0][i], numCh > 1 ? channels[1][i] : 0.0f };
            peakGuard.process (frame, numCh, i == n - 1 ? guardTarget : guardAmount + step * (float) (i + 1));
            for (int ch = 0; ch < numCh; ++ch)
                channels[ch][i] = frame[ch];
        }
    }
    guardAmount = guardTarget;

    applySwitchFade (channels, numCh, n);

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
