#pragma once

#include <algorithm>
#include <cmath>

namespace strata
{
enum class DetectorMode
{
    peak,
    rms
};

class EnvelopeDetector
{
public:
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::max(1000.0, newSampleRate);
        reset();
        updateCoefficients();
    }

    void setParameters(DetectorMode newMode, double newAttackMs, double newReleaseMs) noexcept
    {
        mode = newMode;
        attackMs = std::clamp(newAttackMs, 0.1, 100.0);
        releaseMs = std::clamp(newReleaseMs, 1.0, 2000.0);
        updateCoefficients();
    }

    void reset() noexcept
    {
        envelope = 0.0;
    }

    float processSample(float input) noexcept
    {
        const auto detected = mode == DetectorMode::rms
                              ? static_cast<double>(input) * static_cast<double>(input)
                              : std::abs(static_cast<double>(input));
        const auto coefficient = detected > envelope ? attackCoefficient : releaseCoefficient;
        envelope = detected + coefficient * (envelope - detected);

        if (mode == DetectorMode::rms)
            return static_cast<float>(std::sqrt(std::max(0.0, envelope)));

        return static_cast<float>(envelope);
    }

private:
    void updateCoefficients() noexcept
    {
        attackCoefficient = std::exp(-1.0 / (sampleRate * attackMs / 1000.0));
        releaseCoefficient = std::exp(-1.0 / (sampleRate * releaseMs / 1000.0));
    }

    double sampleRate = 48000.0;
    double attackMs = 10.0;
    double releaseMs = 100.0;
    double attackCoefficient = 0.0;
    double releaseCoefficient = 0.0;
    double envelope = 0.0;
    DetectorMode mode = DetectorMode::peak;
};
}
