#pragma once

#include <algorithm>
#include <cmath>

namespace strata
{
enum class DynamicsDirection
{
    downward,
    upward
};

// Pure static dynamics transfer functions. Keeping them separate from
// envelope state makes the compressor, expander and dynamic EQ behaviour
// directly testable against the DSP specification.
class GainComputer
{
public:
    static double computeGainDb(double inputDb,
                                double thresholdDb,
                                double ratio,
                                double kneeDb,
                                double rangeDb,
                                DynamicsDirection direction = DynamicsDirection::downward) noexcept
    {
        if (ratio <= 0.0)
            return 0.0;

        const auto inverseRatio = std::isinf(ratio) ? 0.0 : 1.0 / ratio;
        const auto compressive = ratio >= 1.0;
        // Compression and expansion use the same ratio equation but act on
        // opposite sides of threshold. The direction control selects which
        // side is processed, so this sign algebra is the single source of
        // the downward/upward distinction.
        const auto processesAboveThreshold = (direction == DynamicsDirection::downward) == compressive;
        const auto sideSign = processesAboveThreshold ? 1.0 : -1.0;
        const auto distanceIntoProcessedSide = sideSign * (inputDb - thresholdDb);
        const auto knee = std::max(0.0, kneeDb);
        const auto halfKnee = knee * 0.5;
        const auto slopeError = inverseRatio - 1.0;
        auto gainDb = 0.0;

        if (halfKnee > 0.0 && distanceIntoProcessedSide > -halfKnee && distanceIntoProcessedSide < halfKnee)
        {
            const auto kneePosition = distanceIntoProcessedSide + halfKnee;
            // Inside the knee a quadratic interpolation joins the unity and
            // ratio slopes. This avoids a hard gain slope discontinuity,
            // which would be audible as roughness on material hovering near
            // threshold.
            gainDb = sideSign * slopeError * kneePosition * kneePosition / (2.0 * knee);
        }
        else if (distanceIntoProcessedSide >= halfKnee)
        {
            gainDb = sideSign * slopeError * distanceIntoProcessedSide;
        }

        const auto range = std::abs(rangeDb);
        return std::clamp(gainDb, -range, range);
    }

    static double computeDynEqGainDb(double inputDb,
                                     double thresholdDb,
                                     double signedRangeDb) noexcept
    {
        const auto overThresholdDb = inputDb - thresholdDb;

        if (overThresholdDb <= 0.0 || signedRangeDb == 0.0)
            return 0.0;

        // DynEQ reaches its signed target after 24 dB of exceedance. A fixed
        // overshoot scale makes positive and negative ranges comparably
        // controllable without exposing another abstract ratio parameter.
        constexpr double fullRangeOvershootDb = 24.0;
        constexpr double kneeDb = 6.0;
        const auto linearAmount = std::clamp(overThresholdDb / fullRangeOvershootDb, 0.0, 1.0);
        const auto kneeAmount = std::clamp((overThresholdDb + kneeDb * 0.5) / kneeDb, 0.0, 1.0);
        // Smoothstep softens the first 6 dB around threshold. It has zero
        // slope at both ends, unlike a linear clamp, so slow material does
        // not toggle abruptly between no movement and modulation.
        const auto smoothedAmount = kneeAmount * kneeAmount * (3.0 - 2.0 * kneeAmount);
        return signedRangeDb * linearAmount * smoothedAmount;
    }
};
}
