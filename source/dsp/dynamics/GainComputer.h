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

        constexpr double fullRangeOvershootDb = 24.0;
        constexpr double kneeDb = 6.0;
        const auto linearAmount = std::clamp(overThresholdDb / fullRangeOvershootDb, 0.0, 1.0);
        const auto kneeAmount = std::clamp((overThresholdDb + kneeDb * 0.5) / kneeDb, 0.0, 1.0);
        const auto smoothedAmount = kneeAmount * kneeAmount * (3.0 - 2.0 * kneeAmount);
        return signedRangeDb * linearAmount * smoothedAmount;
    }
};
}
