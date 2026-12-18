#pragma once

#include "../filters/TPTShapeFilter.h"
#include "EnvelopeDetector.h"
#include "GainComputer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <atomic>

namespace strata
{
// Plain block scoped settings for one point band. Copying scalar parameters
// into this structure keeps atomic parameter access and conversion logic out
// of the inner DSP loop.
struct PointDynamicsSettings
{
    TPTShape shape = TPTShape::bell;
    float frequencyHz = 1000.0f;
    float q = 1.0f;
    int slopeDbPerOctave = 12;
    float staticGainDb = 0.0f;
    float dynamicRangeDb = 0.0f;
    float thresholdDb = -24.0f;
    float ratio = 4.0f;
    float kneeDb = 6.0f;
    float attackMs = 10.0f;
    float releaseMs = 100.0f;
    float rangeDb = 60.0f;
    float outputGainDb = 0.0f;
    bool autoRelease = false;
    DetectorMode detectorMode = DetectorMode::peak;
    DynamicsDirection direction = DynamicsDirection::downward;
    int dynamicsMode = 0;
    bool bypassed = false;
    bool muted = false;
    bool soloed = false;
    bool audition = false;
    bool externalSidechain = false;
};

// One stereo point EQ node with optional dynamic modulation.
//
// The object deliberately owns several independent filter families: audio
// filters shape the main signal, detector filters define what the dynamics
// hears, solo extractors provide diagnostic monitoring, and dynamic
// extractors isolate the spectral portion used by full dynamics processing.
// Sharing state between those roles would couple detector tails into the
// audible output and make bypass or solo behaviour unpredictable.
class PointDynamicsBand
{
public:
    static constexpr int maximumChannels = 2;

    void prepare(double sampleRate, double smoothingSeconds) noexcept
    {
        frequencySmoothed.reset(sampleRate, smoothingSeconds);
        qSmoothed.reset(sampleRate, smoothingSeconds);
        staticGainSmoothed.reset(sampleRate, smoothingSeconds);
        outputGainSmoothed.reset(sampleRate, smoothingSeconds);

        for (auto& filter : audioFilters)
            filter.prepare(sampleRate);

        for (auto& filter : detectorFilters)
            filter.prepare(sampleRate);

        for (auto& filter : soloExtractors)
            filter.prepare(sampleRate);

        for (auto& filter : dynamicExtractors)
            filter.prepare(sampleRate);

        detector.prepare(sampleRate);
        meterAttackCoefficient = std::exp(-1.0 / (sampleRate * 0.010));
        meterReleaseCoefficient = std::exp(-1.0 / (sampleRate * 0.150));
        resetStates();
    }

    void setCurrentAndTargetSettings(const PointDynamicsSettings& settings) noexcept
    {
        currentSettings = settings;
        frequencySmoothed.setCurrentAndTargetValue(settings.frequencyHz);
        qSmoothed.setCurrentAndTargetValue(settings.q);
        staticGainSmoothed.setCurrentAndTargetValue(settings.staticGainDb);
        outputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(settings.outputGainDb));
        updateDetectorSettings(settings);
    }

    void setSettings(const PointDynamicsSettings& settings) noexcept
    {
        currentSettings = settings;

        if (! requiresProcessing())
        {
            frequencySmoothed.setCurrentAndTargetValue(settings.frequencyHz);
            qSmoothed.setCurrentAndTargetValue(settings.q);
            staticGainSmoothed.setCurrentAndTargetValue(settings.staticGainDb);
        }
        else
        {
            frequencySmoothed.setTargetValue(settings.frequencyHz);
            qSmoothed.setTargetValue(settings.q);
            staticGainSmoothed.setTargetValue(settings.staticGainDb);
        }

        outputGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(settings.outputGainDb));
        updateDetectorSettings(settings);
    }

    // A band can be bypassed cheaply only when its shape is transparent,
    // every gain is unity and all control smoothing has settled. Including
    // smoother state here prevents premature bypass in the middle of a
    // parameter transition, which would cause a jump when processing resumes.
    bool requiresProcessing() const noexcept
    {
        return shapeIsNonUnity(currentSettings.shape)
               || frequencySmoothed.isSmoothing()
               || qSmoothed.isSmoothing()
               || staticGainSmoothed.isSmoothing()
               || outputGainSmoothed.isSmoothing()
               || ! juce::approximatelyEqual(staticGainSmoothed.getTargetValue(), 0.0f)
               || ! juce::approximatelyEqual(outputGainSmoothed.getTargetValue(), 1.0f)
               || currentSettings.dynamicsMode != 0;
    }

    void processUnityBypass() noexcept
    {
        if (! statesAreClean)
            resetStates();
    }

    // Detector extraction approximates the frequency region that the EQ
    // shape affects. Shelves use complementary cuts because their affected
    // energy lies beyond the corner, while most other shapes use a band-pass
    // centred on the node.
    void extractDetectorBlock(const juce::AudioBuffer<float>& input,
                              juce::AudioBuffer<float>& output,
                              int maximumNumSamples) noexcept
    {
        const auto numChannels = std::min({ input.getNumChannels(), output.getNumChannels(), maximumChannels });
        const auto numSamples = std::min({ input.getNumSamples(), output.getNumSamples(), maximumNumSamples });

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = input.getReadPointer(channel);
            auto* destination = output.getWritePointer(channel);
            auto& filter = detectorFilters[static_cast<std::size_t>(channel)];
            configureDetectorFilter(filter);

            for (int sample = 0; sample < numSamples; ++sample)
                destination[sample] = filter.processSample(source[sample]);
        }
    }

    void extractSoloBlock(const juce::AudioBuffer<float>& input,
                          juce::AudioBuffer<float>& output,
                          int maximumNumSamples) noexcept
    {
        const auto numChannels = std::min({ input.getNumChannels(), output.getNumChannels(), maximumChannels });
        const auto numSamples = std::min({ input.getNumSamples(), output.getNumSamples(), maximumNumSamples });

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = input.getReadPointer(channel);
            auto* destination = output.getWritePointer(channel);
            auto& filter = soloExtractors[static_cast<std::size_t>(channel)];
            configureDetectorFilter(filter);

            for (int sample = 0; sample < numSamples; ++sample)
                destination[sample] = filter.processSample(source[sample]);
        }
    }

    // Main per sample path. Filter parameters are recalculated only while
    // they are moving or when DynEQ gain is part of the filter; in the fixed
    // case coefficients are set once per block. This is a significant cost
    // saving because coefficient calculation involves trigonometry and
    // division, while the state update itself is comparatively cheap.
    void processBlock(const juce::AudioBuffer<float>& detectorBuffer,
                      juce::AudioBuffer<float>& audioBuffer,
                      int maximumNumSamples,
                      bool inputIsExtracted = false) noexcept
    {
        if (! requiresProcessing())
        {
            skipSmoothers(maximumNumSamples);
            processUnityBypass();
            return;
        }

        statesAreClean = false;
        const auto numChannels = std::min({ detectorBuffer.getNumChannels(), audioBuffer.getNumChannels(), maximumChannels });
        const auto numSamples = std::min({ detectorBuffer.getNumSamples(), audioBuffer.getNumSamples(), maximumNumSamples });
        const auto dynamicsActive = currentSettings.dynamicsMode != 0;
        const auto filterParametersFixed = ! frequencySmoothed.isSmoothing()
                                           && ! qSmoothed.isSmoothing()
                                           && ! staticGainSmoothed.isSmoothing()
                                           && currentSettings.dynamicsMode != 1;
        auto latestEnvelopeDb = -100.0f;

        if (filterParametersFixed)
        {
            for (auto& filter : audioFilters)
                filter.setParameters(currentSettings.shape,
                                     frequencySmoothed.getTargetValue(),
                                     qSmoothed.getTargetValue(),
                                     staticGainSmoothed.getTargetValue(),
                                     currentSettings.slopeDbPerOctave);
        }

        if (filterParametersFixed && currentSettings.dynamicsMode == 2)
        {
            for (auto& filter : dynamicExtractors)
                configureDetectorFilter(filter,
                                        frequencySmoothed.getTargetValue(),
                                        qSmoothed.getTargetValue());
        }

        for (int sample = 0; sample < numSamples; ++sample)
        {
            auto dynamicGainDb = 0.0;
            auto fullDynamicsGainDb = 0.0;

            // Stereo channels are combined before the envelope detector.
            // One shared gain decision preserves the stereo image even when
            // the transient exists in only one channel.
            if (dynamicsActive)
            {
                const auto detectorInput = readDetectorInput(detectorBuffer, sample, numChannels);
                const auto envelope = detector.processSample(detectorInput);
                const auto envelopeDb = juce::Decibels::gainToDecibels(envelope, -100.0f);
                latestEnvelopeDb = envelopeDb;

                // Mode 2 is full dynamic processing: the static EQ remains
                // fixed and an additional gain is applied to the extracted
                // spectral contribution. Keeping that contribution separate
                // avoids scaling unrelated full bandwidth content.
                if (currentSettings.dynamicsMode == 2)
                {
                    fullDynamicsGainDb = GainComputer::computeGainDb(envelopeDb,
                                                                     currentSettings.thresholdDb,
                                                                     currentSettings.ratio,
                                                                     currentSettings.kneeDb,
                                                                     currentSettings.rangeDb,
                                                                     currentSettings.direction);
                }
                // Mode 1 is DynEQ: detector exceedance modulates the signed
                // gain of the EQ shape itself. Only bell and shelf families
                // expose a meaningful gain parameter, so cut like shapes do
                // not take this path.
                else if (shapeSupportsDynEq(currentSettings.shape))
                {
                    dynamicGainDb = GainComputer::computeDynEqGainDb(envelopeDb,
                                                                     currentSettings.thresholdDb,
                                                                     currentSettings.dynamicRangeDb);
                }
            }

            const auto frequencyHz = frequencySmoothed.getNextValue();
            const auto q = qSmoothed.getNextValue();
            const auto staticGainDb = staticGainSmoothed.getNextValue();
            const auto outputGain = outputGainSmoothed.getNextValue();
            const auto filterGainDb = staticGainDb + static_cast<float>(dynamicGainDb);
            const auto fullDynamicsGain = juce::Decibels::decibelsToGain(static_cast<float>(fullDynamicsGainDb));
            const auto meterTarget = static_cast<float>(currentSettings.dynamicsMode == 2 ? fullDynamicsGainDb : dynamicGainDb);
            // Metering is smoothed independently of the audio gain. Fast
            // attack preserves visible transient reduction, while slower
            // release prevents the display flickering at the detector rate.
            const auto meterCoefficient = meterTarget < meteredGainReductionDb ? meterAttackCoefficient : meterReleaseCoefficient;
            meteredGainReductionDb = meterTarget + static_cast<float>(meterCoefficient) * (meteredGainReductionDb - meterTarget);

            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto* samples = audioBuffer.getWritePointer(channel);
                auto& filter = audioFilters[static_cast<std::size_t>(channel)];
                if (! filterParametersFixed)
                    filter.setParameters(currentSettings.shape,
                                         frequencyHz,
                                         q,
                                         filterGainDb,
                                         currentSettings.slopeDbPerOctave);

                const auto input = samples[sample];
                auto output = filter.processSample(input);

                if (currentSettings.dynamicsMode == 2)
                {
                    if (inputIsExtracted)
                    {
                        output *= fullDynamicsGain;
                    }
                    else
                    {
                        auto& extractor = dynamicExtractors[static_cast<std::size_t>(channel)];

                        if (! filterParametersFixed)
                            configureDetectorFilter(extractor, frequencyHz, q);

                        const auto extracted = extractor.processSample(input);
                        output += (fullDynamicsGain - 1.0f) * extracted;
                    }
                }

                samples[sample] = output * outputGain;
            }
        }

        if (numSamples > 0)
            pushMeterReading(meteredGainReductionDb, latestEnvelopeDb);
    }

    void resetAudioStates() noexcept
    {
        for (auto& filter : audioFilters)
            filter.reset();
    }

    void resetStates() noexcept
    {
        for (auto& filter : audioFilters)
            filter.reset();

        for (auto& filter : detectorFilters)
            filter.reset();

        for (auto& filter : soloExtractors)
            filter.reset();

        for (auto& filter : dynamicExtractors)
            filter.reset();

        detector.reset();
        statesAreClean = true;
        meteredGainReductionDb = 0.0f;
    }

    void snapToTargets() noexcept
    {
        frequencySmoothed.setCurrentAndTargetValue(frequencySmoothed.getTargetValue());
        qSmoothed.setCurrentAndTargetValue(qSmoothed.getTargetValue());
        staticGainSmoothed.setCurrentAndTargetValue(staticGainSmoothed.getTargetValue());
        outputGainSmoothed.setCurrentAndTargetValue(outputGainSmoothed.getTargetValue());
    }

    float getCurrentGainReductionDb() const noexcept
    {
        updateMeterCache();
        return currentGainReductionDb.load(std::memory_order_relaxed);
    }

    float getCurrentEnvelopeDb() const noexcept
    {
        updateMeterCache();
        return currentEnvelopeDb.load(std::memory_order_relaxed);
    }

private:
    static constexpr int meterFifoCapacity = 128;

    static bool shapeIsNonUnity(TPTShape shape) noexcept
    {
        return shape == TPTShape::lowCut
               || shape == TPTShape::highCut
               || shape == TPTShape::notch
               || shape == TPTShape::bandPass;
    }

    static bool shapeSupportsDynEq(TPTShape shape) noexcept
    {
        return shape == TPTShape::bell
               || shape == TPTShape::lowShelf
               || shape == TPTShape::highShelf;
    }

    static TPTShape detectorShapeForBand(TPTShape shape) noexcept
    {
        if (shape == TPTShape::lowShelf)
            return TPTShape::highCut;

        if (shape == TPTShape::highShelf)
            return TPTShape::lowCut;

        return TPTShape::bandPass;
    }

    void updateDetectorSettings(const PointDynamicsSettings& settings) noexcept
    {
        detector.setParameters(settings.detectorMode, settings.attackMs, settings.releaseMs);
        detector.setAutoRelease(settings.autoRelease || settings.dynamicsMode == 1);
    }

    void configureDetectorFilter(TPTShapeFilter& filter,
                                 float frequencyHz,
                                 float q) noexcept
    {
        filter.setParameters(detectorShapeForBand(currentSettings.shape),
                             frequencyHz,
                             currentSettings.shape == TPTShape::bell ? q : 0.7071f,
                             0.0f,
                             12);
    }

    void configureDetectorFilter(TPTShapeFilter& filter) noexcept
    {
        configureDetectorFilter(filter,
                                frequencySmoothed.getTargetValue(),
                                qSmoothed.getTargetValue());
    }

    float readDetectorInput(const juce::AudioBuffer<float>& detectorBuffer,
                            int sample,
                            int numChannels) const noexcept
    {
        if (currentSettings.detectorMode == DetectorMode::rms)
        {
            auto sumSquares = 0.0f;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                const auto value = detectorBuffer.getSample(channel, sample);
                sumSquares += value * value;
            }

            return std::sqrt(sumSquares / static_cast<float>(std::max(1, numChannels)));
        }

        auto peak = 0.0f;

        for (int channel = 0; channel < numChannels; ++channel)
            peak = std::max(peak, std::abs(detectorBuffer.getSample(channel, sample)));

        return peak;
    }

    void skipSmoothers(int numSamples) noexcept
    {
        if (frequencySmoothed.isSmoothing())
            frequencySmoothed.skip(numSamples);

        if (qSmoothed.isSmoothing())
            qSmoothed.skip(numSamples);

        if (staticGainSmoothed.isSmoothing())
            staticGainSmoothed.skip(numSamples);

        if (outputGainSmoothed.isSmoothing())
            outputGainSmoothed.skip(numSamples);
    }

    // Meter readings cross from audio thread to UI through a tiny single
    // producer ring. Dropping a reading when full is preferable to blocking
    // the audio thread; only the newest visual state matters.
    void pushMeterReading(float gainReductionDb, float envelopeDb) noexcept
    {
        const auto write = meterFifoWriteIndex.load(std::memory_order_relaxed);
        const auto nextWrite = (write + 1) % meterFifoCapacity;

        if (nextWrite == meterFifoReadIndex.load(std::memory_order_acquire))
            return;

        meterFifoData[static_cast<std::size_t>(write)] = { gainReductionDb, envelopeDb };
        meterFifoWriteIndex.store(nextWrite, std::memory_order_release);
    }

    void updateMeterCache() const noexcept
    {
        auto read = meterFifoReadIndex.load(std::memory_order_relaxed);
        const auto write = meterFifoWriteIndex.load(std::memory_order_acquire);
        auto hasReading = false;
        float gainReductionDb = 0.0f;
        float envelopeDb = -100.0f;

        while (read != write)
        {
            const auto reading = meterFifoData[static_cast<std::size_t>(read)];
            gainReductionDb = reading.gainReductionDb;
            envelopeDb = reading.envelopeDb;
            hasReading = true;
            read = (read + 1) % meterFifoCapacity;
        }

        if (! hasReading)
            return;

        meterFifoReadIndex.store(read, std::memory_order_release);
        currentGainReductionDb.store(gainReductionDb, std::memory_order_relaxed);
        currentEnvelopeDb.store(envelopeDb, std::memory_order_relaxed);
    }

    struct MeterReading
    {
        float gainReductionDb = 0.0f;
        float envelopeDb = -100.0f;
    };

    std::array<TPTShapeFilter, maximumChannels> audioFilters;
    std::array<TPTShapeFilter, maximumChannels> detectorFilters;
    std::array<TPTShapeFilter, maximumChannels> soloExtractors;
    std::array<TPTShapeFilter, maximumChannels> dynamicExtractors;
    EnvelopeDetector detector;
    PointDynamicsSettings currentSettings;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> frequencySmoothed { 1000.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> qSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> staticGainSmoothed { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGainSmoothed { 1.0f };
    double meterAttackCoefficient = 0.0;
    double meterReleaseCoefficient = 0.0;
    float meteredGainReductionDb = 0.0f;
    bool statesAreClean = true;
    mutable std::atomic<float> currentGainReductionDb { 0.0f };
    mutable std::atomic<float> currentEnvelopeDb { -100.0f };
    std::array<MeterReading, meterFifoCapacity> meterFifoData {};
    std::atomic<int> meterFifoWriteIndex { 0 };
    mutable std::atomic<int> meterFifoReadIndex { 0 };
};
}
