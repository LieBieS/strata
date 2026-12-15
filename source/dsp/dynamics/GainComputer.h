#pragma once

#include <algorithm>

namespace strata
{
class GainComputer
{
public:
    static double computeGainDb(double inputDb,
                                double thresholdDb,
                                double ratio,
                                double kneeDb,
                                double rangeDb) noexcept
    {
        if (ratio <= 0.0)
            return 0.0;

        double outputDb = inputDb;
        const auto halfKnee = std::max(0.0, kneeDb) * 0.5;

        if (halfKnee > 0.0 && std::abs(inputDb - thresholdDb) <= halfKnee)
        {
            const auto kneePosition = inputDb - thresholdDb + halfKnee;
            const auto compressedSlope = 1.0 / ratio;
            outputDb = inputDb + (compressedSlope - 1.0) * kneePosition * kneePosition / (2.0 * kneeDb);
        }
        else if (inputDb > thresholdDb)
        {
            outputDb = thresholdDb + (inputDb - thresholdDb) / ratio;
        }

        auto gainDb = outputDb - inputDb;

        if (ratio < 1.0 && inputDb < thresholdDb)
        {
            const auto expansionGain = (inputDb - thresholdDb) * (1.0 / ratio - 1.0);
            gainDb = std::max(gainDb, expansionGain);
        }

        const auto negativeRange = -std::abs(rangeDb);
        const auto positiveRange = std::abs(rangeDb);
        return std::clamp(gainDb, negativeRange, positiveRange);
    }
};
}
