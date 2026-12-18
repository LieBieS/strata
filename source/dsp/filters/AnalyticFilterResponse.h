#pragma once

#include "TPTShapeFilter.h"

#include <cmath>
#include <complex>

namespace strata
{
// Frequency ratio in the bilinear warped domain. Tests compare the runtime
// TPT filters against this oracle because it models the same prewarped
// topology rather than a merely similar RBJ biquad approximation.
inline double warpedFrequencyRatio(double frequencyHz,
                                   double centreFrequencyHz,
                                   double sampleRate) noexcept
{
    constexpr double pi = 3.14159265358979323846264338327950288;
    return std::tan(pi * frequencyHz / sampleRate)
           / std::tan(pi * centreFrequencyHz / sampleRate);
}

inline std::complex<double> svfLow(double ratio, double q) noexcept
{
    return 1.0 / std::complex<double>(1.0 - ratio * ratio, ratio / q);
}

inline std::complex<double> svfBand(double ratio, double q) noexcept
{
    return std::complex<double>(0.0, ratio)
           / std::complex<double>(1.0 - ratio * ratio, ratio / q);
}

inline std::complex<double> svfHigh(double ratio, double q) noexcept
{
    return std::complex<double>(-ratio * ratio, 0.0)
           / std::complex<double>(1.0 - ratio * ratio, ratio / q);
}

inline int orderFromSlope(double slopeDbPerOctave) noexcept
{
    return std::clamp(static_cast<int>(std::lround(slopeDbPerOctave / 6.0)), 1, 8);
}

// Closed form magnitude of the additive band topology used by the runtime
// bell. Deriving the oracle from the same topology catches implementation
// errors that comparison against a generic cookbook bell would mask.
inline double analyticBellMagnitude(double frequencyHz,
                                    double centreFrequencyHz,
                                    double q,
                                    double gainDb,
                                    double sampleRate) noexcept
{
    const auto frequencyRatio = warpedFrequencyRatio(frequencyHz, centreFrequencyHz, sampleRate);
    const auto centreGain = std::pow(10.0, gainDb / 20.0);
    const auto realDenominator = 1.0 - frequencyRatio * frequencyRatio;
    const auto imaginaryDenominator = frequencyRatio / q;
    const auto denominatorMagnitudeSquared = realDenominator * realDenominator
                                             + imaginaryDenominator * imaginaryDenominator;
    const auto bandReal = imaginaryDenominator * imaginaryDenominator
                          / denominatorMagnitudeSquared;
    const auto bandImaginary = imaginaryDenominator * realDenominator
                               / denominatorMagnitudeSquared;
    const auto responseReal = 1.0 + (centreGain - 1.0) * bandReal;
    const auto responseImaginary = -(centreGain - 1.0) * bandImaginary;

    return std::sqrt(responseReal * responseReal + responseImaginary * responseImaginary);
}

// Measurement oracle for automated tests. These functions are intentionally
// independent of the recursive runtime state so tests validate the intended
// frequency response, not just that the implementation agrees with itself.
inline double analyticShapeMagnitude(TPTShape shape,
                                     double frequencyHz,
                                     double centreFrequencyHz,
                                     double q,
                                     double gainDb,
                                     double slopeDbPerOctave,
                                     double sampleRate) noexcept
{
    const auto ratio = warpedFrequencyRatio(frequencyHz, centreFrequencyHz, sampleRate);
    const auto centreGain = std::pow(10.0, gainDb / 20.0);
    std::complex<double> response;

    switch (shape)
    {
        case TPTShape::lowShelf:
            response = svfHigh(ratio, q)
                       + (std::sqrt(centreGain) / q) * svfBand(ratio, q)
                       + centreGain * svfLow(ratio, q);
            break;

        case TPTShape::highShelf:
            response = centreGain * svfHigh(ratio, q)
                       + (std::sqrt(centreGain) / q) * svfBand(ratio, q)
                       + svfLow(ratio, q);
            break;

        case TPTShape::lowCut:
        {
            const auto order = orderFromSlope(slopeDbPerOctave);
            return std::pow(ratio, order) / std::sqrt(1.0 + std::pow(ratio, 2 * order));
        }

        case TPTShape::highCut:
        {
            const auto order = orderFromSlope(slopeDbPerOctave);
            return 1.0 / std::sqrt(1.0 + std::pow(ratio, 2 * order));
        }

        case TPTShape::notch:
            response = svfHigh(ratio, q) + svfLow(ratio, q);
            break;

        case TPTShape::tilt:
        {
            const auto tiltGain = std::pow(10.0, gainDb / 40.0);
            const auto low = 1.0 / std::complex<double>(1.0, ratio);
            const auto high = std::complex<double>(0.0, ratio) / std::complex<double>(1.0, ratio);
            response = tiltGain * low + (1.0 / tiltGain) * high;
            break;
        }

        case TPTShape::bandPass:
            response = svfBand(ratio, q) / q;
            break;

        case TPTShape::bell:
            return analyticBellMagnitude(frequencyHz, centreFrequencyHz, q, gainDb, sampleRate);
    }

    return std::abs(response);
}
}
