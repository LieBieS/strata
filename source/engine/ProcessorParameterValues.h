#pragma once

#include <JuceHeader.h>

#include "BandModel.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace strata
{
enum class BandParameterKind : std::uint8_t
{
    none,
    active,
    gain,
    shape,
    type,
    dynamicsMode,
    latency
};

struct ProcessorParameterValues
{
    std::atomic<float>* inputGainParameter = nullptr;
    std::atomic<float>* outputGainParameter = nullptr;
    std::atomic<float>* dryWetParameter = nullptr;
    std::atomic<float>* modeParameter = nullptr;
    std::atomic<float>* msEncodeParameter = nullptr;
    std::atomic<float>* analyserPostParameter = nullptr;
    std::atomic<float>* bypassParameter = nullptr;
    std::atomic<float>* gainMatchBypassParameter = nullptr;
    std::atomic<float>* linearPhaseResolutionParameter = nullptr;

    std::array<std::atomic<float>*, BandModel::maxBands> bandActiveParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandFrequencyParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandGainParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandQParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandShapeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSlopeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandDynamicRangeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandTypeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandLowFrequencyParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandHighFrequencyParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandDynamicsModeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandThresholdParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandRatioParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandKneeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandAttackParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandReleaseParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandAutoReleaseParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandRangeParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandDetectorParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandLookaheadParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandRoutingParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandDirectionParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSidechainParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandAuditionParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandMuteParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSoloParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandBypassParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandOutputGainParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandLimiterParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSaturationEnabledParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSaturationModelParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSaturationDriveParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSaturationMixParameters {};
    std::array<std::atomic<float>*, BandModel::maxBands> bandSaturationOversamplingParameters {};
};
}
