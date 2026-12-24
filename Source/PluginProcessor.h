#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <memory>

#include "DSP/Shapers.h"
#include "VisFifo.h"

namespace ParamIDs
{
    inline constexpr auto inDrive      = "inDrive";
    inline constexpr auto slewAmount   = "slewAmount";
    inline constexpr auto slewAsym     = "slewAsym";
    inline constexpr auto slewKnee     = "slewKnee";
    inline constexpr auto top          = "top";
    inline constexpr auto bottom       = "bottom";
    inline constexpr auto lowLevel     = "lowLevel";
    inline constexpr auto peak         = "peak";
    inline constexpr auto hardness     = "hardness";
    inline constexpr auto mix          = "mix";
    inline constexpr auto outGain      = "outGain";
    inline constexpr auto clipDrive    = "clipDrive";
    inline constexpr auto ceiling      = "ceiling";
    inline constexpr auto softness     = "softness";
    inline constexpr auto oversampling = "oversampling";
    inline constexpr auto autoGain     = "autoGain";
    inline constexpr auto delta        = "delta";
    inline constexpr auto bypass       = "bypass";
    inline constexpr auto strictCeiling = "strictCeiling";
}

class SlewRateProcessor : public juce::AudioProcessor
{
public:
    SlewRateProcessor();
    ~SlewRateProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    //==========================================================================
    // For the editor (read on the message thread).
    juce::AudioProcessorValueTreeState apvts;
    VisFifo visFifo;
    std::atomic<float> inPeak { 0.0f };      // linear, max since last read
    std::atomic<float> outPeakL { 0.0f }, outPeakR { 0.0f }; // linear, max since last read
    std::atomic<float> clipRatio { 1.0f };   // min output/input of the clipper since last read
    std::atomic<float> autoGainLin { 1.0f }; // current auto-gain compensation

    // Static (memoryless) part of the chain, for the transfer-curve display.
    // The slew stage depends on rate of change, so it is not part of the curve.
    float evalStaticCurve (float x) const;
    float getCeilingGain() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void processChunk (float* const* channels, int numChannels, int numSamples);
    void switchOversampling (int index);
    void resetSmoothers (bool jumpToTarget);
    void setSmootherTargets();

    static constexpr int numOversamplingChoices = 5; // 1x, 2x, 4x, 8x, 16x

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, numOversamplingChoices> oversamplers;
    int currentOs = -1;
    double baseRate = 44100.0, osRate = 44100.0;
    int maxBlock = 512;

    juce::AudioBuffer<float> dryOs;
    std::vector<float> visInMid, visOutMid;

    std::array<sr::SlewLimiter, 2> slew;
    std::array<sr::DCBlocker, 2> dcBlock;

    // From 4x up, slew, colour and clip are averaged between samples (see Shapers.h).
    // That delays the wet signal, so it is topped up to a whole number of session-rate
    // samples and the dry signal is delayed to match.
    bool averaging = false;
    std::array<sr::BetweenSampleShaper, 2> shaper;
    std::array<sr::ShortDelay, 2> dryDelay, wetDelay;

    // Holds peaks at 0 dBFS after down-sampling (not needed at 1x, which can't overshoot).
    sr::PeakGuard peakGuard;
    float guardAmount = 1.0f;

    // Changing oversampling restarts the filters, so the output fades out before the
    // change, stays silent until the new filters have filled, and fades back in.
    void applySwitchFade (float* const* channels, int numChannels, int numSamples);
    int fadeLength = 1, fadePos = 1;  // fadePos == fadeLength: full level
    int muteLeft = 0;
    bool leavingOs = false, justPrepared = true;

    double envDry = 0.0, envWet = 0.0, agGain = 1.0, agEnvCoeff = 0.0, agGainCoeff = 0.0;

    using Smooth = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    Smooth sDrive, sSlewAmt, sSlewAsym, sSlewKnee, sTop, sBottom, sLow, sPeak, sHard,
           sMix, sOut, sClipDrive, sCeiling, sSoft, sDelta, sBypass;

    struct Raw
    {
        std::atomic<float>* inDrive {}; std::atomic<float>* slewAmount {}; std::atomic<float>* slewAsym {};
        std::atomic<float>* slewKnee {}; std::atomic<float>* top {};        std::atomic<float>* bottom {};
        std::atomic<float>* lowLevel {}; std::atomic<float>* peak {};       std::atomic<float>* hardness {};
        std::atomic<float>* mix {};      std::atomic<float>* outGain {};    std::atomic<float>* clipDrive {};
        std::atomic<float>* ceiling {};  std::atomic<float>* softness {};   std::atomic<float>* oversampling {};
        std::atomic<float>* autoGain {}; std::atomic<float>* delta {};      std::atomic<float>* bypass {};
        std::atomic<float>* strictCeiling {};
    } raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlewRateProcessor)
};
