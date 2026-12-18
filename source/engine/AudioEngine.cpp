#include "AudioEngine.h"

#include <limits>


// ============================================================================
// Realtime support utilities
//
// Everything in this translation unit is written for the audio callback: no
// allocation, locking or blocking after prepare(). Parameter atomics are read
// once per block where possible, while sample accurate control movement is
// reconstructed with smoothers rather than by relying on host automation
// timestamps.
// ============================================================================

namespace
{
// Twenty milliseconds is short enough to feel immediate in the interface,
// yet long enough to hide block quantisation and prevent zipper noise when
// gains or mix controls are automated.
constexpr double smoothingSeconds = 0.02;

bool isSettledAt(const juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>& value,
                 float target)
{
    return ! value.isSmoothing() && juce::approximatelyEqual(value.getTargetValue(), target);
}

bool isSettledAt(const juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>& value,
                 float target)
{
    return ! value.isSmoothing() && juce::approximatelyEqual(value.getTargetValue(), target);
}

// Multiplicative smoothing is used for dB style gain parameters so equal
// control intervals produce perceptually even level movement. The settled
// fast path deliberately consumes one smoother value per block and applies a
// single vectorised gain instead of paying a per sample smoother cost forever.
template <typename SmoothedValueType>
void applySmoothedGain(juce::AudioBuffer<float>& buffer, SmoothedValueType& smoothedGain)
{
    if (smoothedGain.isSmoothing())
    {
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const auto gain = smoothedGain.getNextValue();

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                buffer.getWritePointer(channel)[sample] *= gain;
        }

        return;
    }

    const auto gain = smoothedGain.getNextValue();

    if (! juce::approximatelyEqual(gain, 1.0f))
        buffer.applyGain(gain);
}

enum class BandRouting
{
    stereo,
    mid,
    side,
    left,
    right
};

BandRouting routingFromParameter(float value) noexcept
{
    return static_cast<BandRouting>(juce::jlimit(0, 4, juce::roundToInt(value)));
}

bool routingUsesMidSide(BandRouting routing) noexcept
{
    return routing == BandRouting::mid || routing == BandRouting::side;
}

bool routingUsesLeftRight(BandRouting routing) noexcept
{
    return routing == BandRouting::left || routing == BandRouting::right;
}

int routedChannel(BandRouting routing) noexcept
{
    if (routing == BandRouting::mid || routing == BandRouting::left)
        return 0;

    if (routing == BandRouting::side || routing == BandRouting::right)
        return 1;

    return -1;
}

// Strata uses the unnormalised decode (mid + side, mid - side) after an
// encode scaled by one half. That pair is exactly unity, while keeping the
// side channel level consistent with the width conventions used by the
// routing controls.
void encodeMidSide(juce::AudioBuffer<float>& buffer, int numSamples)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto leftValue = left[sample];
        const auto rightValue = right[sample];
        left[sample] = (leftValue + rightValue) * 0.5f;
        right[sample] = (leftValue - rightValue) * 0.5f;
    }
}

void decodeMidSide(juce::AudioBuffer<float>& buffer, int numSamples)
{
    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto mid = left[sample];
        const auto side = right[sample];
        left[sample] = mid + side;
        right[sample] = mid - side;
    }
}

// Bands can operate in either stereo coordinates or mid/side coordinates.
// These helpers convert a band-local copy only when the band routing domain
// differs from the global processing domain, avoiding a matrix round trip
// (and its numerical noise) for the common case where they already agree.
void transformToRoutingDomain(juce::AudioBuffer<float>& buffer,
                              BandRouting routing,
                              bool processingMidSide,
                              int numSamples)
{
    if (routingUsesMidSide(routing) && ! processingMidSide)
        encodeMidSide(buffer, numSamples);
    else if (routingUsesLeftRight(routing) && processingMidSide)
        decodeMidSide(buffer, numSamples);
}

void transformFromRoutingDomain(juce::AudioBuffer<float>& buffer,
                                BandRouting routing,
                                bool processingMidSide,
                                int numSamples)
{
    if (routingUsesMidSide(routing) && ! processingMidSide)
        decodeMidSide(buffer, numSamples);
    else if (routingUsesLeftRight(routing) && processingMidSide)
        encodeMidSide(buffer, numSamples);
}

// Routed bands are extracted as a delta that is later added back to the
// full signal. Clearing the unused channel makes the excluded mid/side or
// left/right component exactly silent instead of relying on cancellation of
// small numerical residue.
void clearUnroutedChannel(juce::AudioBuffer<float>& buffer, BandRouting routing, int numSamples)
{
    const auto channelToKeep = routedChannel(routing);

    if (channelToKeep < 0 || buffer.getNumChannels() < 2)
        return;

    buffer.clear(1 - channelToKeep, 0, numSamples);
}

// Bypass gain matching uses mean square rather than peak level so dense
// programme material is not matched to a momentary transient. The result is
// intentionally approximate; it is a listening aid, not a measurement-grade
// loudness normaliser.
float measureMeanSquare(const juce::AudioBuffer<float>& buffer, int numSamples) noexcept
{
    const auto channels = juce::jmin(buffer.getNumChannels(), 2);
    const auto samples = juce::jmin(buffer.getNumSamples(), numSamples);

    if (channels <= 0 || samples <= 0)
        return 0.0f;

    auto sumSquares = 0.0;

    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* data = buffer.getReadPointer(channel);

        for (int sample = 0; sample < samples; ++sample)
        {
            const auto value = static_cast<double>(data[sample]);
            sumSquares += value * value;
        }
    }

    return static_cast<float>(sumSquares / static_cast<double>(channels * samples));
}
}

namespace strata
{
AudioEngine::AudioEngine(ProcessorParameterValues& parameterValues)
    : parameters(parameterValues)
{
}

void AudioEngine::setLatencyChangedCallback(std::function<void(int)> callback)
{
    latencyChangedCallback = std::move(callback);
}

void AudioEngine::reportLatencySamples(int latencySamples) noexcept
{
    if (latencyChangedCallback)
        latencyChangedCallback(latencySamples);
}

double AudioEngine::getCpuLoadPercentage() const noexcept
{
    return static_cast<double>(cpuLoadPercentage.load(std::memory_order_relaxed));
}

float AudioEngine::getRegionGainReductionDb(int index) const noexcept
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return 0.0f;

    const auto slot = static_cast<std::size_t>(index);

    if (juce::roundToInt(parameters.bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1)
        return regionDynamicsBands[slot].getCurrentGainReductionDb();

    return pointDynamicsBands[slot].getCurrentGainReductionDb();
}

float AudioEngine::getRegionEnvelopeDb(int index) const noexcept
{
    if (index < 0 || index >= static_cast<int>(regionDynamicsBands.size()))
        return -100.0f;

    const auto slot = static_cast<std::size_t>(index);

    if (juce::roundToInt(parameters.bandTypeParameters[slot]->load(std::memory_order_relaxed)) == 1)
        return regionDynamicsBands[slot].getCurrentEnvelopeDb();

    return pointDynamicsBands[slot].getCurrentEnvelopeDb();
}

void AudioEngine::refreshCachedBandBits() noexcept
{
    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
        updateCachedBandBits(index);
}

bool AudioEngine::usesAnyDynamics(int changedBandIndex,
                                           BandParameterKind changedKind,
                                           float changedValue) const noexcept
{
    for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
    {
        const auto isChangedBand = static_cast<int>(index) == changedBandIndex;
        const auto activeValue = isChangedBand && changedKind == BandParameterKind::active
                                 ? changedValue
                                 : parameters.bandActiveParameters[index]->load(std::memory_order_relaxed);
        const auto dynamicsModeValue = isChangedBand && changedKind == BandParameterKind::dynamicsMode
                                       ? changedValue
                                       : parameters.bandDynamicsModeParameters[index]->load(std::memory_order_relaxed);
        const auto bypassed = parameters.bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto active = activeValue >= 0.5f;
        const auto dynamicsEnabled = juce::roundToInt(dynamicsModeValue) != 0;

        if (active && dynamicsEnabled && ! bypassed)
            return true;
    }

    return false;
}

bool AudioEngine::usesAnySaturation(int changedBandIndex,
                                             BandParameterKind changedKind,
                                             float changedValue) const noexcept
{
    for (std::size_t index = 0; index < saturationProcessors.size(); ++index)
    {
        const auto isChangedBand = static_cast<int>(index) == changedBandIndex;
        const auto activeValue = isChangedBand && changedKind == BandParameterKind::active
                                 ? changedValue
                                 : parameters.bandActiveParameters[index]->load(std::memory_order_relaxed);
        const auto enabledValue = isChangedBand && changedKind == BandParameterKind::latency
                                  ? changedValue
                                  : parameters.bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed);
        const auto bypassed = parameters.bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto active = activeValue >= 0.5f;
        const auto enabled = enabledValue >= 0.5f;

        if (active && enabled && ! bypassed)
            return true;
    }

    return false;
}

bool AudioEngine::usesLinearPhaseMode() const noexcept
{
    return juce::roundToInt(parameters.modeParameter->load(std::memory_order_relaxed)) == 1;
}

int AudioEngine::linearPhaseTapsFromParameter() const noexcept
{
    constexpr int tapCounts[] = { 1025, 2049, 4097 };
    const auto index = juce::jlimit(0, 2, juce::roundToInt(parameters.linearPhaseResolutionParameter->load(std::memory_order_relaxed)));
    return tapCounts[static_cast<std::size_t>(index)];
}

int AudioEngine::linearLatencySamplesForTaps(int numTaps) const noexcept
{
    return (numTaps - 1) / 2 + strata::linearphase::partitionSize;
}

int AudioEngine::latencySamplesForConfiguration(bool linearPhase, int taps) const noexcept
{
    return lookaheadLatencySamples + preparedSaturationLatencySamples.load(std::memory_order_relaxed)
           + (linearPhase ? linearLatencySamplesForTaps(taps) : 0);
}

void AudioEngine::commitModeTransition() noexcept
{
    currentProcessingMode = pendingProcessingMode;
    currentLinearPhaseTaps = pendingLinearPhaseTaps;
    reportLatencySamples(latencySamplesForConfiguration(currentProcessingMode == 1, currentLinearPhaseTaps));
    modeTransitionCommitted = true;
}

void AudioEngine::refreshLatencyConfiguration(int changedBandIndex,
                                                       BandParameterKind changedKind,
                                                       float changedValue,
                                     double fallbackSampleRate)
{
    const auto rate = preparedSampleRate > 0.0 ? preparedSampleRate : fallbackSampleRate;

    if (rate <= 0.0)
        return;

    maximumDynamicsLookaheadSamples = static_cast<int>(std::lround(rate * 0.02));
    lookaheadLatencySamples = usesAnyDynamics(changedBandIndex, changedKind, changedValue)
                              ? maximumDynamicsLookaheadSamples
                              : 0;
    preparedSaturationLatencySamples.store(usesAnySaturation(changedBandIndex, changedKind, changedValue)
                                           ? strata::BandSaturationProcessor::maximumLatencySamples
                                           : 0,
                                           std::memory_order_relaxed);

    if (modeTransitionPosition < 0)
        reportLatencySamples(latencySamplesForConfiguration(currentProcessingMode == 1, currentLinearPhaseTaps));
}

int AudioEngine::getOversamplingFactor() const noexcept
{
    auto factor = 1;

    for (std::size_t index = 0; index < parameters.bandSaturationEnabledParameters.size(); ++index)
        if (parameters.bandActiveParameters[index]->load(std::memory_order_relaxed) >= 0.5f
            && parameters.bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f)
            factor = juce::jmax(factor, saturationFactorFromParameter(
                parameters.bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)));

    return factor;
}

// ============================================================================
// Preparation and host visible latency
// ============================================================================

void AudioEngine::prepare(double sampleRate, int samplesPerBlock, int outputChannels)
{
    // All work buffers are allocated here because process() must remain
    // allocation free. Channel count is capped at stereo even if a host
    // exposes more output channels; Strata is fundamentally a stereo processor.
    preparedSampleRate = sampleRate;
    millisecondsPerSample = 1000.0 / sampleRate;
    levelSmoothingAmount = static_cast<float>(juce::jlimit(0.01, 1.0, samplesPerBlock / sampleRate * 10.0));
    inputGainSmoothed.reset(sampleRate, smoothingSeconds);
    outputGainSmoothed.reset(sampleRate, smoothingSeconds);
    wetSmoothed.reset(sampleRate, smoothingSeconds);
    bypassMixSmoothed.reset(sampleRate, smoothingSeconds);
    bypassCompensationSmoothed.reset(sampleRate, smoothingSeconds);

    inputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(parameters.inputGainParameter->load()));
    outputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(parameters.outputGainParameter->load()));
    wetSmoothed.setCurrentAndTargetValue(parameters.dryWetParameter->load() / 100.0f);
    bypassMixSmoothed.setCurrentAndTargetValue(parameters.bypassParameter->load(std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);
    bypassCompensationSmoothed.setCurrentAndTargetValue(1.0f);
    bands.prepare(sampleRate, samplesPerBlock);
    preSpectrumAnalyser.prepare(sampleRate);
    postSpectrumAnalyser.prepare(sampleRate);

    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        pointDynamicsBands[index].prepare(sampleRate, smoothingSeconds);
        pointDynamicsBands[index].setCurrentAndTargetSettings(pointSettingsForBand(static_cast<int>(index)));
        regionDynamicsBands[index].prepare(sampleRate, smoothingSeconds);
        regionDynamicsBands[index].reset();
        auto& saturation = saturationProcessors[index];
        saturation.prepare(sampleRate, samplesPerBlock);
        saturation.setTargetParameters(saturationModelFromParameter(parameters.bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                       parameters.bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                       parameters.bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                       saturationFactorFromParameter(parameters.bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                       parameters.bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
        saturation.snapToTargets();
        saturation.reset();
    }

    const auto processingChannels = juce::jmax(1, juce::jmin(2, outputChannels));
    inputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    dryBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    regionInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    detectorInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    untouchedBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    regionSourceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointDetectorBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    auditionBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    sidechainInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    linearInputBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointWorkBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    pointReferenceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationProcessedBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationReferenceBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);
    saturationDeltaBuffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    for (auto& buffer : regionBandBuffers)
        buffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    for (auto& buffer : regionDetectorBuffers)
        buffer.setSize(processingChannels, samplesPerBlock, false, false, true);

    // The shared history delay is sized for the worst combination of
    // lookahead, saturation and linear phase latency. Allocating for the
    // maximum once means later feature switches never resize memory on the
    // audio thread.
    maximumDynamicsLookaheadSamples = static_cast<int>(std::lround(sampleRate * 0.02));
    currentProcessingMode = usesLinearPhaseMode() ? 1 : 0;
    pendingProcessingMode = currentProcessingMode;
    currentLinearPhaseTaps = linearPhaseTapsFromParameter();
    pendingLinearPhaseTaps = currentLinearPhaseTaps;
    modeTransitionPosition = -1;
    modeTransitionCommitted = true;
    modeCrossfadeSamples = juce::jmin(samplesPerBlock, juce::jmax(32, static_cast<int>(std::lround(sampleRate * 0.005))));
    lookaheadLatencySamples = 0;
    preparedSaturationLatencySamples.store(0, std::memory_order_relaxed);
    refreshLatencyConfiguration(-1, BandParameterKind::none, 0.0f, sampleRate);

    const auto maximumLatencySamples = maximumDynamicsLookaheadSamples
                                       + linearLatencySamplesForTaps(strata::linearphase::maximumTaps)
                                       + strata::BandSaturationProcessor::maximumLatencySamples;
    lookaheadDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    sidechainDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    bypassDelayLine.prepare(processingChannels, maximumLatencySamples, samplesPerBlock);
    inputLevelMeanSquare = 0.0f;
    outputLevelMeanSquare = 0.0f;
    measuredBypassCompensation = 1.0f;
    smoothedCpuLoad = 0.0;
    cpuLoadPercentage.store(0.0f, std::memory_order_relaxed);
}

// Parameter listener callbacks can arrive on the message thread while audio
// is running. These bit masks are the audio thread's cheap snapshot of which
// bands need consideration; the optional changed value lets a listener pass
// the new value before the parameter atomic is guaranteed to be visible here.
void AudioEngine::updateCachedBandBits(int index,
                                                BandParameterKind changedKind,
                                                float changedValue) noexcept
{
    if (index < 0 || index >= static_cast<int>(strata::BandModel::maxBands))
        return;

    const auto slot = static_cast<std::size_t>(index);
    const auto bit = static_cast<std::uint32_t>(1) << slot;
    const auto activeValue = changedKind == BandParameterKind::active
                             ? changedValue
                             : parameters.bandActiveParameters[slot]->load(std::memory_order_relaxed);
    const auto typeValue = changedKind == BandParameterKind::type
                           ? changedValue
                           : parameters.bandTypeParameters[slot]->load(std::memory_order_relaxed);
    const auto shapeValue = changedKind == BandParameterKind::shape
                            ? changedValue
                            : parameters.bandShapeParameters[slot]->load(std::memory_order_relaxed);
    const auto gainDb = changedKind == BandParameterKind::gain
                        ? changedValue
                        : parameters.bandGainParameters[slot]->load(std::memory_order_relaxed);
    const auto active = activeValue >= 0.5f;
    const auto isRegion = juce::roundToInt(typeValue) == 1;
    const auto shape = shapeFromParameter(shapeValue);
    const auto shapeIsNonUnity = shape == strata::TPTShape::lowCut
                                 || shape == strata::TPTShape::highCut
                                 || shape == strata::TPTShape::notch
                                 || shape == strata::TPTShape::bandPass;
    const auto staticParametersNeedProcessing = active && ! isRegion
                                                && (shapeIsNonUnity || std::abs(gainDb) > 0.0001f);

    if (active)
        cachedActiveBandBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedActiveBandBits.fetch_and(~bit, std::memory_order_relaxed);

    if (active && isRegion)
        cachedRegionBandBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedRegionBandBits.fetch_and(~bit, std::memory_order_relaxed);

    if (staticParametersNeedProcessing)
        cachedStaticParameterBits.fetch_or(bit, std::memory_order_relaxed);
    else
        cachedStaticParameterBits.fetch_and(~bit, std::memory_order_relaxed);
}

// Settings are copied into plain PODs once per band per block. That keeps
// repeated atomic parameter loads and enum decoding out of the inner sample
// loops and gives the DSP object one coherent view of the controls.
strata::RegionDynamicsSettings AudioEngine::regionSettingsForBand(int index) const noexcept
{
    const auto slot = static_cast<std::size_t>(index);
    strata::RegionDynamicsSettings settings;
    settings.lowFrequencyHz = parameters.bandLowFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.highFrequencyHz = parameters.bandHighFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.lowSlopeDbPerOctave = slopeFromParameter(parameters.bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    settings.highSlopeDbPerOctave = settings.lowSlopeDbPerOctave;
    settings.staticGainDb = parameters.bandGainParameters[slot]->load(std::memory_order_relaxed);
    settings.thresholdDb = parameters.bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    settings.ratio = parameters.bandRatioParameters[slot]->load(std::memory_order_relaxed);
    settings.kneeDb = parameters.bandKneeParameters[slot]->load(std::memory_order_relaxed);
    settings.attackMs = parameters.bandAttackParameters[slot]->load(std::memory_order_relaxed);
    settings.releaseMs = parameters.bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    settings.autoRelease = parameters.bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.rangeDb = parameters.bandRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.dynamicRangeDb = parameters.bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.outputGainDb = parameters.bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    settings.detectorMode = juce::roundToInt(parameters.bandDetectorParameters[slot]->load(std::memory_order_relaxed)) == 1
                            ? strata::DetectorMode::rms
                            : strata::DetectorMode::peak;
    settings.direction = juce::roundToInt(parameters.bandDirectionParameters[slot]->load(std::memory_order_relaxed)) == 1
                         ? strata::DynamicsDirection::upward
                         : strata::DynamicsDirection::downward;
    settings.dynamicsMode = juce::roundToInt(parameters.bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    settings.dynamicsEnabled = settings.dynamicsMode != 0;
    settings.bypassed = parameters.bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.muted = parameters.bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.soloed = parameters.bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.audition = parameters.bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.externalSidechain = juce::roundToInt(parameters.bandSidechainParameters[slot]->load(std::memory_order_relaxed)) == 1;

    if (parameters.bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f)
    {
        settings.ratio = std::numeric_limits<float>::infinity();
        settings.direction = strata::DynamicsDirection::downward;
    }

    settings.linearPhaseTaps = currentLinearPhaseTaps > 0 ? currentLinearPhaseTaps : 2049;
    return settings;
}

strata::PointDynamicsSettings AudioEngine::pointSettingsForBand(int index) const noexcept
{
    const auto slot = static_cast<std::size_t>(index);
    strata::PointDynamicsSettings settings;
    settings.shape = shapeFromParameter(parameters.bandShapeParameters[slot]->load(std::memory_order_relaxed));
    settings.frequencyHz = parameters.bandFrequencyParameters[slot]->load(std::memory_order_relaxed);
    settings.q = parameters.bandQParameters[slot]->load(std::memory_order_relaxed);
    settings.slopeDbPerOctave = slopeFromParameter(parameters.bandSlopeParameters[slot]->load(std::memory_order_relaxed));
    settings.staticGainDb = parameters.bandGainParameters[slot]->load(std::memory_order_relaxed);
    settings.dynamicRangeDb = parameters.bandDynamicRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.thresholdDb = parameters.bandThresholdParameters[slot]->load(std::memory_order_relaxed);
    settings.ratio = parameters.bandRatioParameters[slot]->load(std::memory_order_relaxed);
    settings.kneeDb = parameters.bandKneeParameters[slot]->load(std::memory_order_relaxed);
    settings.attackMs = parameters.bandAttackParameters[slot]->load(std::memory_order_relaxed);
    settings.releaseMs = parameters.bandReleaseParameters[slot]->load(std::memory_order_relaxed);
    settings.autoRelease = parameters.bandAutoReleaseParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.rangeDb = parameters.bandRangeParameters[slot]->load(std::memory_order_relaxed);
    settings.outputGainDb = parameters.bandOutputGainParameters[slot]->load(std::memory_order_relaxed);
    settings.detectorMode = juce::roundToInt(parameters.bandDetectorParameters[slot]->load(std::memory_order_relaxed)) == 1
                            ? strata::DetectorMode::rms
                            : strata::DetectorMode::peak;
    settings.direction = juce::roundToInt(parameters.bandDirectionParameters[slot]->load(std::memory_order_relaxed)) == 1
                         ? strata::DynamicsDirection::upward
                         : strata::DynamicsDirection::downward;
    settings.dynamicsMode = juce::roundToInt(parameters.bandDynamicsModeParameters[slot]->load(std::memory_order_relaxed));
    settings.bypassed = parameters.bandBypassParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.muted = parameters.bandMuteParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.soloed = parameters.bandSoloParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.audition = parameters.bandAuditionParameters[slot]->load(std::memory_order_relaxed) >= 0.5f;
    settings.externalSidechain = juce::roundToInt(parameters.bandSidechainParameters[slot]->load(std::memory_order_relaxed)) == 1;

    if (parameters.bandLimiterParameters[slot]->load(std::memory_order_relaxed) >= 0.5f)
    {
        settings.ratio = std::numeric_limits<float>::infinity();
        settings.direction = strata::DynamicsDirection::downward;
    }

    return settings;
}

void AudioEngine::updateSmoothedControlTargets()
{
    const auto inputGain = juce::Decibels::decibelsToGain(parameters.inputGainParameter->load());
    const auto outputGain = juce::Decibels::decibelsToGain(parameters.outputGainParameter->load());
    const auto wet = parameters.dryWetParameter->load() / 100.0f;

    inputGainSmoothed.setTargetValue(inputGain);
    outputGainSmoothed.setTargetValue(outputGain);
    wetSmoothed.setTargetValue(wet);
    bypassMixSmoothed.setTargetValue(parameters.bypassParameter->load(std::memory_order_relaxed) >= 0.5f ? 1.0f : 0.0f);

}

// Linear phase mode changes latency and convolution kernel length. They are
// therefore not hard switched: a pending configuration is faded down, committed
// at silence, then faded back in. Host visible latency is reported only at the
// commit point so the host never compensates for a configuration that has not
// actually reached the output yet.
void AudioEngine::updatePendingProcessingMode() noexcept
{
    const auto targetProcessingMode = usesLinearPhaseMode() ? 1 : 0;
    const auto targetLinearPhaseTaps = linearPhaseTapsFromParameter();

    if (targetProcessingMode == 0 && currentProcessingMode == 0 && modeTransitionPosition < 0)
    {
        pendingProcessingMode = 0;
        pendingLinearPhaseTaps = targetLinearPhaseTaps;
        currentLinearPhaseTaps = targetLinearPhaseTaps;
    }
    else if (targetProcessingMode != pendingProcessingMode || targetLinearPhaseTaps != pendingLinearPhaseTaps)
    {
        pendingProcessingMode = targetProcessingMode;
        pendingLinearPhaseTaps = targetLinearPhaseTaps;

        if (modeTransitionPosition < 0)
        {
            modeTransitionPosition = 0;
            modeTransitionCommitted = false;
        }
    }
    else if (modeTransitionPosition < 0
             && (pendingProcessingMode != currentProcessingMode || pendingLinearPhaseTaps != currentLinearPhaseTaps))
    {
        modeTransitionPosition = 0;
        modeTransitionCommitted = false;
    }

}

// Solo state is computed once per block because it changes routing behaviour
// for every band. Audition is deliberately independent of solo: auditioning
// means listening to the detector material, whereas soloing means listening
// to the processed band itself.
AudioEngine::PlaybackState AudioEngine::analysePlaybackState(std::uint32_t activeBandBits, std::uint32_t regionBandBits) const noexcept
{
    auto regionSoloActive = false;
    auto pointSoloActive = false;
    auto auditionActive = false;

    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        const auto bit = static_cast<std::uint32_t>(1) << index;

        if ((activeBandBits & bit) == 0)
            continue;

        const auto dynamicsEnabled = juce::roundToInt(parameters.bandDynamicsModeParameters[index]->load(std::memory_order_relaxed)) != 0;
        const auto bypassed = parameters.bandBypassParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto soloed = parameters.bandSoloParameters[index]->load(std::memory_order_relaxed) >= 0.5f;
        const auto isRegion = (regionBandBits & bit) != 0;

        auditionActive = auditionActive || (dynamicsEnabled && ! bypassed
                                            && parameters.bandAuditionParameters[index]->load(std::memory_order_relaxed) >= 0.5f);

        if (soloed && ! bypassed)
        {
            regionSoloActive = regionSoloActive || isRegion;
            pointSoloActive = pointSoloActive || ! isRegion;
        }
    }

    return { auditionActive, regionSoloActive || pointSoloActive };
}

// The sidechain is captured into engine owned memory before any processing.
// Host bus buffers may be reused or disappear between callbacks, so no DSP
// path is allowed to retain pointers to them. A missing sidechain is written
// as silence rather than left as stale audio.
void AudioEngine::captureSidechain(const juce::AudioBuffer<float>* sidechainBuffer, const AudioEngine::ProcessingFrame& frame)
{
    if (frame.externalSidechainAvailable && sidechainBuffer != nullptr)
    {
        const auto sidechainChannels = sidechainBuffer->getNumChannels();

        for (int channel = 0; channel < frame.numChannels; ++channel)
        {
            const auto sourceChannel = juce::jmin(channel, sidechainChannels - 1);
            sidechainInputBuffer.copyFrom(channel, 0, *sidechainBuffer, sourceChannel, 0, frame.numSamples);
        }
    }
    else
    {
        sidechainInputBuffer.clear(0, frame.numSamples);
    }

    sidechainDelayLine.writeBlock(sidechainInputBuffer);
}

// The main signal is first moved into the host latency coordinate system.
// The shared delay line still retains newer input, which lets detector and
// extraction paths deliberately read less delay in order to implement
// lookahead while remaining sample aligned at the output.
void AudioEngine::prepareMainInput(const AudioEngine::ProcessingFrame& frame)
{
    if (frame.inputGainActive)
        applySmoothedGain(frame.mainBuffer, inputGainSmoothed);

    lookaheadDelayLine.writeBlock(frame.mainBuffer);

    if (frame.totalLatencySamples > 0)
        lookaheadDelayLine.readBlock(frame.totalLatencySamples, frame.mainBuffer, frame.numSamples);

    if (frame.wetActive)
    {
        const auto dryChannels = juce::jmin(frame.mainBuffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto drySamples = juce::jmin(frame.numSamples, dryBuffer.getNumSamples());

        for (int channel = 0; channel < dryChannels; ++channel)
            dryBuffer.copyFrom(channel, 0, frame.mainBuffer, channel, 0, drySamples);
    }

    if (frame.midSideActive)
        encodeMidSide(frame.mainBuffer, frame.numSamples);

    for (int channel = 0; channel < frame.numChannels; ++channel)
        regionSourceBuffer.copyFrom(channel, 0, frame.mainBuffer, channel, 0, frame.numSamples);

    if (frame.auditionActive)
        auditionBuffer.clear(0, frame.numSamples);

    if (frame.soloActive)
        for (int channel = 0; channel < frame.numChannels; ++channel)
            frame.mainBuffer.clear(channel, 0, frame.numSamples);

}

// ============================================================================
// Audio callback pipeline
//
// The order is load bearing:
//   1. retain the untouched input for bypass and analyser taps
//   2. move the main path into the reported latency coordinate system
//   3. extract and process region bands as additive deltas
//   4. process point bands serially in the remaining full spectrum
//   5. restore audition, stereo and dry/wet routing domains
//   6. perform any linear phase mode transition at silence
//   7. apply output gain and latency aligned bypass
//
// Region processing must happen first because regions reconstruct their
// spectral slices by subtraction. Point bands then operate on the already
// updated full bandwidth signal. Reordering those stages would change both
// detector behaviour and the interaction between overlapping bands.
// ============================================================================

void AudioEngine::process(juce::AudioBuffer<float>& mainBuffer,
                          const juce::AudioBuffer<float>* sidechainBuffer,
                          bool externalSidechainAvailable,
                          int reportedLatencySamples)
{
    // Denormals are disabled for the whole callback. The recursive filters
    // and one pole envelopes can otherwise decay into the denormal range and
    // cause large, input dependent CPU spikes on some processors.
    juce::ScopedNoDenormals noDenormals;
    strata::BandModel::AudioCallbackScope audioCallbackScope(bands);
    bands.publishActiveBandMask();

    const auto numSamples = mainBuffer.getNumSamples();
    const auto numChannels = juce::jmin(mainBuffer.getNumChannels(), regionInputBuffer.getNumChannels());

    for (int channel = 0; channel < numChannels; ++channel)
        inputBuffer.copyFrom(channel, 0, mainBuffer, channel, 0, numSamples);

    // inputBuffer is deliberately captured before input gain, filtering,
    // saturation or mid/side conversion. Bypass means the host input, not a
    // partially processed approximation of it.
    bypassDelayLine.writeBlock(inputBuffer);

    const auto startTime = juce::Time::getHighResolutionTicks();

    // The analyser tap is outside the processing path. Pushing samples here
    // only fills a lock free fifo; the FFT itself is performed later on a
    // non realtime caller so display work cannot extend this callback.
    preSpectrumAnalyser.pushSamples(mainBuffer);

    const auto msEncode = parameters.msEncodeParameter->load() >= 0.5f;

    updateSmoothedControlTargets();

    const bool inputGainActive = ! isSettledAt(inputGainSmoothed, 1.0f);
    const bool outputGainActive = ! isSettledAt(outputGainSmoothed, 1.0f);
    const bool wetActive = ! isSettledAt(wetSmoothed, 1.0f);
    const bool midSideActive = msEncode && mainBuffer.getNumChannels() >= 2;

    updatePendingProcessingMode();

    const auto linearPhaseActive = currentProcessingMode == 1;
    const auto linearLatencySamples = linearPhaseActive ? linearLatencySamplesForTaps(currentLinearPhaseTaps) : 0;
    const auto saturationLatencySamples = preparedSaturationLatencySamples.load(std::memory_order_relaxed);
    const auto totalLatencySamples = reportedLatencySamples;

    const auto activeBandBits = cachedActiveBandBits.load(std::memory_order_relaxed);
    const auto regionBandBits = cachedRegionBandBits.load(std::memory_order_relaxed);
    const auto playbackState = analysePlaybackState(activeBandBits, regionBandBits);
    const ProcessingFrame frame {
        mainBuffer,
        numSamples,
        numChannels,
        inputGainActive,
        midSideActive,
        wetActive,
        linearPhaseActive,
        playbackState.auditionActive,
        playbackState.soloActive,
        totalLatencySamples,
        linearLatencySamples,
        saturationLatencySamples,
        activeBandBits,
        regionBandBits,
        externalSidechainAvailable
    };

    // From this point onward the ProcessingFrame value is immutable. Every
    // stage uses the same latency, routing and playback decisions for the
    // entire block, avoiding half applied parameter changes inside a block.
    captureSidechain(sidechainBuffer, frame);

    prepareMainInput(frame);

    processRegionBands(frame);

    processPointBands(frame);

    if (playbackState.auditionActive)
        for (int channel = 0; channel < numChannels; ++channel)
            mainBuffer.copyFrom(channel, 0, auditionBuffer, channel, 0, numSamples);

    if (midSideActive)
        decodeMidSide(mainBuffer, numSamples);

    applyDryWetMix(frame);

    applyModeTransition(frame);

    if (outputGainActive)
        applySmoothedGain(mainBuffer, outputGainSmoothed);

    if (totalLatencySamples > 0)
        bypassDelayLine.readBlock(totalLatencySamples, inputBuffer, numSamples);

    applyBypassMix(frame);

    postSpectrumAnalyser.pushSamples(mainBuffer);

    updateCpuLoadMeasurement(numSamples, startTime);
}

// ============================================================================
// Region bands
//
// A region band is not inserted as an isolated crossover chain. Instead its
// extracted slice is processed, the unprocessed slice is subtracted, and the
// resulting delta is added to the main signal. This additive reconstruction
// preserves unity when controls are neutral and allows overlapping regions
// without routing the whole mix through a fixed crossover order.
// ============================================================================

void AudioEngine::processRegionBands(const AudioEngine::ProcessingFrame& frame)
{
    const auto hasActiveRegion = (frame.activeBandBits & frame.regionBandBits) != 0;

    if (hasActiveRegion)
    {
        for (std::size_t index = 0; index < regionDynamicsBands.size(); ++index)
        {
            const auto bit = static_cast<std::uint32_t>(1) << index;

            if ((frame.activeBandBits & bit) == 0 || (frame.regionBandBits & bit) == 0)
                continue;

            auto& regionBand = regionDynamicsBands[index];
            auto& regionBuffer = regionBandBuffers[index];
            auto& detectorBuffer = regionDetectorBuffers[index];
            const auto settings = regionSettingsForBand(static_cast<int>(index));

            if (settings.bypassed)
                continue;

            const auto audibleSolo = frame.soloActive && settings.soloed;

            if (frame.soloActive && ! audibleSolo)
                continue;

            auto& saturation = saturationProcessors[index];
            saturation.setTargetParameters(saturationModelFromParameter(parameters.bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                           parameters.bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                           parameters.bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                           saturationFactorFromParameter(parameters.bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                           parameters.bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
            const auto saturationActive = saturation.requiresProcessing();
            // Extraction uses the coordinate of the wet processing path. If
            // this band saturates, saturation's own reference compensation
            // accounts for the maximum saturation latency; otherwise the
            // extraction must be delayed by that shared compensation amount.
            const auto extractionDelaySamples = lookaheadLatencySamples + (saturationActive ? 0 : frame.saturationLatencySamples);

            lookaheadDelayLine.readBlock(extractionDelaySamples, regionInputBuffer, frame.numSamples);

            if (frame.midSideActive)
                encodeMidSide(regionInputBuffer, frame.numSamples);

            regionBand.setSettings(settings);
            const auto routing = routingFromParameter(parameters.bandRoutingParameters[index]->load(std::memory_order_relaxed));
            transformToRoutingDomain(regionInputBuffer, routing, frame.midSideActive, frame.numSamples);
            clearUnroutedChannel(regionInputBuffer, routing, frame.numSamples);

            // The detector is read from an earlier point in the same delay
            // history than the audio it controls. That time offset is the
            // lookahead: the envelope can react before the corresponding
            // main-path sample reaches the gain computation.
            const auto lookaheadMs = lookaheadMsFromParameter(parameters.bandLookaheadParameters[index]->load(std::memory_order_relaxed));
            const auto lookaheadSamples = static_cast<int>(std::lround(preparedSampleRate * lookaheadMs / 1000.0f));
            const auto detectorDelaySamples = extractionDelaySamples - std::min(lookaheadSamples, extractionDelaySamples);
            const auto useAdvancedDetector = extractionDelaySamples > 0 && detectorDelaySamples < extractionDelaySamples;
            const auto useExternalSidechain = settings.externalSidechain && frame.externalSidechainAvailable;

            if (useExternalSidechain)
            {
                sidechainDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, frame.numSamples);

                if (frame.midSideActive)
                    encodeMidSide(detectorInputBuffer, frame.numSamples);

                transformToRoutingDomain(detectorInputBuffer, routing, frame.midSideActive, frame.numSamples);
                clearUnroutedChannel(detectorInputBuffer, routing, frame.numSamples);
            }
            else if (useAdvancedDetector)
            {
                lookaheadDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, frame.numSamples);

                if (frame.midSideActive)
                    encodeMidSide(detectorInputBuffer, frame.numSamples);

                transformToRoutingDomain(detectorInputBuffer, routing, frame.midSideActive, frame.numSamples);
                clearUnroutedChannel(detectorInputBuffer, routing, frame.numSamples);
            }

            // Audio and detector extraction are separate filter instances so
            // their states cannot contaminate each other when external or
            // time shifted detector material is selected.
            const auto& detectorInput = useExternalSidechain || useAdvancedDetector ? detectorInputBuffer : regionInputBuffer;
            regionBand.extractBlock(regionInputBuffer, regionBuffer,
                                    detectorInput, detectorBuffer,
                                    frame.numSamples, frame.linearPhaseActive);

            for (int channel = 0; channel < frame.numChannels; ++channel)
                untouchedBuffer.copyFrom(channel, 0, regionBuffer, channel, 0, frame.numSamples);

            const auto effectivelyMuted = settings.muted && ! audibleSolo;

            if (! effectivelyMuted)
                regionBand.processBlock(detectorBuffer, regionBuffer, frame.numSamples);

            // Audition taps the detector-domain slice before gain processing.
            // It intentionally answers "what is controlling this band?" rather
            // than "what does the processed output sound like?".
            if (settings.audition)
            {
                transformFromRoutingDomain(detectorBuffer, routing, frame.midSideActive, frame.numSamples);

                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = detectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                        audition[sample] += detector[sample];
                }
            }

            // Region solo contributes the complete processed slice directly.
            // The normal delta path is skipped because every unsoloed band has
            // already been suppressed and there is no remaining full signal
            // from which a delta needs to be reconstructed.
            if (audibleSolo)
            {
                transformFromRoutingDomain(regionBuffer, routing, frame.midSideActive, frame.numSamples);

                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* output = frame.mainBuffer.getWritePointer(channel);
                    const auto* processed = regionBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                        output[sample] += processed[sample];
                }

                continue;
            }

            // Saturation is applied to the extracted band slice, while the
            // dynamics delta is delayed separately and reinserted afterwards.
            // That keeps a non linear but latency compensated saturation path
            // aligned with the linear dynamics delta instead of treating the
            // two as one inseparable nonlinear state.
            if (saturationActive)
            {
                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* delta = saturationDeltaBuffer.getWritePointer(channel);
                    const auto* processed = regionBuffer.getReadPointer(channel);
                    const auto* unprocessed = untouchedBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                        delta[sample] = processed[sample] - unprocessed[sample];
                }

                saturation.processBlock(regionBuffer, regionBuffer,
                                        saturationProcessedBuffer, saturationReferenceBuffer,
                                        frame.numSamples, &saturationDeltaBuffer);

                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* processed = saturationProcessedBuffer.getWritePointer(channel);
                    const auto* unprocessed = saturationReferenceBuffer.getReadPointer(channel);

                    // Muting is represented as negative reconstruction of
                    // the extracted slice: the slice is removed and no
                    // replacement is added. This keeps mute phase aligned even
                    // when the extraction chain introduces latency.
                    for (int sample = 0; sample < frame.numSamples; ++sample)
                    {
                        if (effectivelyMuted)
                            processed[sample] = -unprocessed[sample];
                        else
                            processed[sample] -= unprocessed[sample];
                    }
                }

                for (int channel = 0; channel < frame.numChannels; ++channel)
                    regionBuffer.copyFrom(channel, 0, saturationProcessedBuffer, channel, 0, frame.numSamples);
            }
            else
            {
                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* processed = regionBuffer.getWritePointer(channel);
                    const auto* unprocessed = untouchedBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                    {
                        if (effectivelyMuted)
                            processed[sample] = -unprocessed[sample];
                        else
                            processed[sample] -= unprocessed[sample];
                    }
                }
            }

            transformFromRoutingDomain(regionBuffer, routing, frame.midSideActive, frame.numSamples);

            for (int channel = 0; channel < frame.numChannels; ++channel)
            {
                auto* output = frame.mainBuffer.getWritePointer(channel);
                const auto* delta = regionBuffer.getReadPointer(channel);

                    // Most samples in a narrow region are exact zero after
                    // reconstruction. Skipping them avoids adding signed zero
                    // or tiny numerical residue into the full mix.
                for (int sample = 0; sample < frame.numSamples; ++sample)
                    if (delta[sample] > 0.0f || delta[sample] < 0.0f)
                        output[sample] += delta[sample];
            }
        }
    }

}

// ============================================================================
// Point bands
//
// Point bands are conventional serial EQ nodes, optionally modulated by a
// detector and optionally saturated. Unlike regions they process the full
// signal in place, so bypassed or muted nodes explicitly reset their filter
// state. That prevents an old resonance or detector tail from reappearing
// when the node is re-enabled.
// ============================================================================

void AudioEngine::processPointBands(const AudioEngine::ProcessingFrame& frame)
{
    for (std::size_t index = 0; index < pointDynamicsBands.size(); ++index)
    {
        const auto bit = static_cast<std::uint32_t>(1) << index;
        const auto active = (frame.activeBandBits & bit) != 0;
        const auto isRegion = (frame.regionBandBits & bit) != 0;

        if (isRegion)
            continue;

        auto& pointBand = pointDynamicsBands[index];
        const auto settings = pointSettingsForBand(static_cast<int>(index));
        const auto audibleSolo = frame.soloActive && settings.soloed;
        const auto effectivelyMuted = settings.muted && ! audibleSolo;
        const auto suppressedBySolo = frame.soloActive && ! audibleSolo;

        // Inactive point bands are reset rather than merely skipped. Their
        // filters are recursive, so stale state would otherwise become a
        // hidden tail or a click when the band is made audible again.
        if (! active || settings.bypassed || effectivelyMuted || suppressedBySolo)
        {
            pointBand.resetStates();
            continue;
        }

        pointBand.setSettings(settings);

        auto& saturation = saturationProcessors[index];
        saturation.setTargetParameters(saturationModelFromParameter(parameters.bandSaturationModelParameters[index]->load(std::memory_order_relaxed)),
                                       parameters.bandSaturationDriveParameters[index]->load(std::memory_order_relaxed),
                                       parameters.bandSaturationMixParameters[index]->load(std::memory_order_relaxed),
                                       saturationFactorFromParameter(parameters.bandSaturationOversamplingParameters[index]->load(std::memory_order_relaxed)),
                                       parameters.bandSaturationEnabledParameters[index]->load(std::memory_order_relaxed) >= 0.5f);
        const auto saturationActive = saturation.requiresProcessing();

        // A neutral bell at unity gain is mathematically transparent. Taking
        // this bypass path still advances the smoothers inside
        // processUnityBypass(), avoiding a parameter jump when the band later
        // becomes audible.
        if (! audibleSolo && ! saturationActive && ! pointBand.requiresProcessing())
        {
            pointBand.processUnityBypass();
            continue;
        }

        auto* processingBuffer = &frame.mainBuffer;

        // Saturated point bands need an unprocessed parallel copy because
        // saturation is mixed as a latency compensated difference. Without a
        // separate reference the in-place point EQ would have already
        // destroyed the dry comparison signal.
        if (saturationActive)
        {
            const auto pointInputDelaySamples = lookaheadLatencySamples + frame.linearLatencySamples;
            lookaheadDelayLine.readBlock(pointInputDelaySamples, pointWorkBuffer, frame.numSamples);

            if (frame.midSideActive)
                encodeMidSide(pointWorkBuffer, frame.numSamples);

            for (int channel = 0; channel < frame.numChannels; ++channel)
                pointReferenceBuffer.copyFrom(channel, 0, pointWorkBuffer, channel, 0, frame.numSamples);

            processingBuffer = &pointWorkBuffer;
        }

        const auto dynamicsActive = settings.dynamicsMode != 0;
        const auto lookaheadMs = lookaheadMsFromParameter(parameters.bandLookaheadParameters[index]->load(std::memory_order_relaxed));
        const auto lookaheadSamples = static_cast<int>(std::lround(preparedSampleRate * lookaheadMs / 1000.0f));
        // Saturated bands are processed from the shared pre-linear history
        // rather than the current in-place buffer, so their detector timing is
        // expressed in that earlier coordinate system. Unsaturated bands use
        // the final reported latency coordinate of the main buffer.
        const auto inputCoordinateLatency = saturationActive ? lookaheadLatencySamples + frame.linearLatencySamples
                                                             : frame.totalLatencySamples;
        const auto detectorDelaySamples = inputCoordinateLatency - std::min(lookaheadSamples, inputCoordinateLatency);
        const auto useAdvancedDetector = inputCoordinateLatency > 0 && detectorDelaySamples < inputCoordinateLatency;
        const auto useExternalSidechain = settings.externalSidechain && frame.externalSidechainAvailable;

        if (useExternalSidechain)
            sidechainDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, frame.numSamples);
        else if (useAdvancedDetector)
            lookaheadDelayLine.readBlock(detectorDelaySamples, detectorInputBuffer, frame.numSamples);
        else
            for (int channel = 0; channel < frame.numChannels; ++channel)
                detectorInputBuffer.copyFrom(channel, 0, *processingBuffer, channel, 0, frame.numSamples);

        if ((useExternalSidechain || useAdvancedDetector) && frame.midSideActive)
            encodeMidSide(detectorInputBuffer, frame.numSamples);

        // Solo uses the extracted point band rather than the full serially
        // processed signal. That makes solo a diagnostic view of the band's
        // contribution and prevents unrelated upstream or downstream bands
        // from masking what the user is inspecting.
        if (audibleSolo)
        {
            pointBand.extractDetectorBlock(detectorInputBuffer, pointDetectorBuffer, frame.numSamples);
            pointBand.extractSoloBlock(saturationActive ? *processingBuffer : regionSourceBuffer,
                                       regionInputBuffer, frame.numSamples);

            if (settings.audition)
                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = pointDetectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                        audition[sample] += detector[sample];
                }

            pointBand.processBlock(pointDetectorBuffer, regionInputBuffer, frame.numSamples, true);

            if (saturationActive)
                saturation.processBlock(regionInputBuffer, regionInputBuffer,
                                        saturationProcessedBuffer, saturationReferenceBuffer,
                                        frame.numSamples);

            const auto& soloBuffer = saturationActive ? saturationProcessedBuffer : regionInputBuffer;

            for (int channel = 0; channel < frame.numChannels; ++channel)
            {
                auto* output = frame.mainBuffer.getWritePointer(channel);
                const auto* soloed = soloBuffer.getReadPointer(channel);

                for (int sample = 0; sample < frame.numSamples; ++sample)
                    output[sample] += soloed[sample];
            }

            continue;
        }

        if (dynamicsActive)
        {
            pointBand.extractDetectorBlock(detectorInputBuffer, pointDetectorBuffer, frame.numSamples);

            if (settings.audition)
                for (int channel = 0; channel < frame.numChannels; ++channel)
                {
                    auto* audition = auditionBuffer.getWritePointer(channel);
                    const auto* detector = pointDetectorBuffer.getReadPointer(channel);

                    for (int sample = 0; sample < frame.numSamples; ++sample)
                        audition[sample] += detector[sample];
                }

            pointBand.processBlock(pointDetectorBuffer, *processingBuffer, frame.numSamples);
        }
        else
        {
            pointBand.processBlock(*processingBuffer, *processingBuffer, frame.numSamples);
        }

        // The point EQ delta is supplied to saturation separately. The
        // saturation processor can therefore align that already computed
        // linear change with its own nonlinear output instead of rediscovering
        // it after oversampling.
        if (saturationActive)
        {
            for (int channel = 0; channel < frame.numChannels; ++channel)
            {
                auto* delta = saturationDeltaBuffer.getWritePointer(channel);
                const auto* processed = processingBuffer->getReadPointer(channel);
                const auto* unprocessed = pointReferenceBuffer.getReadPointer(channel);

                for (int sample = 0; sample < frame.numSamples; ++sample)
                    delta[sample] = processed[sample] - unprocessed[sample];
            }

            saturation.processBlock(*processingBuffer, *processingBuffer,
                                    saturationProcessedBuffer, saturationReferenceBuffer,
                                    frame.numSamples, &saturationDeltaBuffer);

            for (int channel = 0; channel < frame.numChannels; ++channel)
            {
                auto* output = frame.mainBuffer.getWritePointer(channel);
                const auto* processed = saturationProcessedBuffer.getReadPointer(channel);
                const auto* reference = saturationReferenceBuffer.getReadPointer(channel);

                for (int sample = 0; sample < frame.numSamples; ++sample)
                    output[sample] += processed[sample] - reference[sample];
            }
        }
    }

}

// Dry/wet is mixed after all band processing but before mode transition and
// output trim. The dry copy was captured after latency alignment, so parallel
// paths sum coherently even when linear phase or saturation latency is active.
void AudioEngine::applyDryWetMix(const AudioEngine::ProcessingFrame& frame)
{
    if (frame.wetActive)
    {
        const auto wetChannels = juce::jmin(frame.mainBuffer.getNumChannels(), dryBuffer.getNumChannels());
        const auto wetSamples = juce::jmin(frame.numSamples, dryBuffer.getNumSamples());

        if (wetSmoothed.isSmoothing())
        {
            for (int sample = 0; sample < wetSamples; ++sample)
            {
                const auto wetGain = wetSmoothed.getNextValue();
                const auto dryGain = 1.0f - wetGain;

                for (int channel = 0; channel < wetChannels; ++channel)
                {
                    auto* output = frame.mainBuffer.getWritePointer(channel);
                    const auto dry = dryBuffer.getReadPointer(channel)[sample];
                    output[sample] = output[sample] * wetGain + dry * dryGain;
                }
            }
        }
        else
        {
            const auto wetGain = wetSmoothed.getNextValue();
            const auto dryGain = 1.0f - wetGain;

            for (int channel = 0; channel < wetChannels; ++channel)
            {
                auto* output = frame.mainBuffer.getWritePointer(channel);
                const auto* dry = dryBuffer.getReadPointer(channel);

                for (int sample = 0; sample < wetSamples; ++sample)
                    output[sample] = output[sample] * wetGain + dry[sample] * dryGain;
            }
        }
    }

}

// A processing mode change is a fade out, commit, fade in sequence rather
// than a direct crossfade between minimum and linear phase output. The two
// structures have different latency and state trajectories, so a simultaneous
// crossfade would not be phase coherent. Fading through silence is slightly
// more conservative but robust and click free.
void AudioEngine::applyModeTransition(const AudioEngine::ProcessingFrame& frame)
{
    if (modeTransitionPosition >= 0)
    {
        for (int sample = 0; sample < frame.numSamples; ++sample)
        {
            auto transitionGain = 1.0f;

            if (! modeTransitionCommitted)
                transitionGain = modeTransitionPosition < modeCrossfadeSamples
                                 ? 1.0f - static_cast<float>(modeTransitionPosition) / static_cast<float>(modeCrossfadeSamples)
                                 : 0.0f;
            else
                transitionGain = std::min(1.0f, static_cast<float>(modeTransitionPosition) / static_cast<float>(modeCrossfadeSamples));

            for (int channel = 0; channel < frame.numChannels; ++channel)
                frame.mainBuffer.getWritePointer(channel)[sample] *= transitionGain;

            ++modeTransitionPosition;
        }

        if (! modeTransitionCommitted && modeTransitionPosition >= modeCrossfadeSamples)
        {
            commitModeTransition();
            modeTransitionPosition = 0;
        }
        else if (modeTransitionCommitted && modeTransitionPosition >= modeCrossfadeSamples)
        {
            modeTransitionPosition = -1;
            modeTransitionCommitted = true;
        }
    }

}

// Bypass is implemented inside the processor rather than by relying on host
// bypass because the host cannot know how to align Strata's feature dependent
// latency. The delayed input and processed output are crossfaded in the same
// time coordinate, and gain matching is continuously estimated from smoothed
// mean square levels rather than instantaneously chasing transients.
void AudioEngine::applyBypassMix(const AudioEngine::ProcessingFrame& frame)
{
    const auto measurementSamples = juce::jmin(frame.numSamples, inputBuffer.getNumSamples());
    const auto inputMeanSquare = measureMeanSquare(inputBuffer, measurementSamples);
    const auto outputMeanSquare = measureMeanSquare(frame.mainBuffer, measurementSamples);
    inputLevelMeanSquare += (inputMeanSquare - inputLevelMeanSquare) * levelSmoothingAmount;
    outputLevelMeanSquare += (outputMeanSquare - outputLevelMeanSquare) * levelSmoothingAmount;

    constexpr float minimumMeasuredLevel = 1.0e-8f;

    if (inputLevelMeanSquare > minimumMeasuredLevel && outputLevelMeanSquare > minimumMeasuredLevel)
        measuredBypassCompensation = juce::jlimit(0.25f, 4.0f,
                                                  std::sqrt(outputLevelMeanSquare / inputLevelMeanSquare));

    bypassCompensationSmoothed.setTargetValue(parameters.gainMatchBypassParameter->load(std::memory_order_relaxed) >= 0.5f
                                              ? measuredBypassCompensation : 1.0f);

    if (! isSettledAt(bypassMixSmoothed, 0.0f))
    {
        for (int sample = 0; sample < frame.numSamples; ++sample)
        {
            const auto bypassMix = bypassMixSmoothed.getNextValue();
            const auto compensation = bypassCompensationSmoothed.getNextValue();
            const auto processedMix = 1.0f - bypassMix;

            for (int channel = 0; channel < frame.numChannels; ++channel)
            {
                auto* output = frame.mainBuffer.getWritePointer(channel);
                const auto dry = inputBuffer.getReadPointer(channel)[sample] * compensation;
                output[sample] = output[sample] * processedMix + dry * bypassMix;
            }
        }
    }
    else
    {
        bypassMixSmoothed.getNextValue();
        bypassCompensationSmoothed.getNextValue();
    }

}

// CPU load is relative to the duration of the current block and heavily
// smoothed. The result is a stability indicator for the UI, not a precise
// profiler measurement; instantaneous values would be dominated by timer
// resolution and operating system scheduling jitter.
void AudioEngine::updateCpuLoadMeasurement(int numSamples, std::int64_t startTime) noexcept
{
    const auto elapsedMs = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - startTime) * 1000.0;
    const auto bufferDurationMs = numSamples * millisecondsPerSample;

    if (bufferDurationMs > 0.0)
    {
        const auto instantaneousLoad = juce::jlimit(0.0, 100.0, elapsedMs / bufferDurationMs * 100.0);
        smoothedCpuLoad += (instantaneousLoad - smoothedCpuLoad) * 0.10;
        cpuLoadPercentage.store(static_cast<float>(smoothedCpuLoad), std::memory_order_relaxed);
    }
}



}
