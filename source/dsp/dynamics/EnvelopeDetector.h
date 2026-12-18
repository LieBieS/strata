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

// One pole attack and release detector shared by point and region bands.
// A single stereo-linked envelope is intentional: independent channel gains
// would pull the stereo image towards whichever channel happened to contain
// the transient.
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

    void setAutoRelease(bool enabled) noexcept
    {
        autoReleaseEnabled = enabled;
    }

    void reset() noexcept
    {
        envelope = 0.0;
        shortAverage = 0.0;
        longAverage = 0.0;
        transientMeasure = 0.0;
    }

    float processSample(float input) noexcept
    {
        // RMS mode squares before smoothing and square roots after smoothing.
        // That ordering is important: it estimates power over the attack or
        // release interval, rather than merely smoothing rectified magnitude
        // and under-reading dense material.
        const auto detected = mode == DetectorMode::rms
                              ? static_cast<double>(input) * static_cast<double>(input)
                              : std::abs(static_cast<double>(input));
        auto effectiveReleaseCoefficient = releaseCoefficient;

        // Auto release compares short term activity with a slower long term
        // baseline. Transient dense material receives a faster recovery so
        // gain reduction can reset before the next hit, while steady material
        // receives a slower recovery that avoids pumping.
        if (autoReleaseEnabled)
        {
            shortAverage += shortAverageCoefficient * (detected - shortAverage);
            longAverage += longAverageCoefficient * (detected - longAverage);

            const auto activity = shortAverage / std::max(1.0e-9, longAverage);
            const auto rawTransient = std::clamp((activity - 1.25) * 0.75, 0.0, 1.0);
            // The transient measure attacks immediately but decays slowly.
            // A single hit therefore influences the following release tail
            // instead of causing only one sample of fast release.
            transientMeasure = rawTransient > transientMeasure
                             ? rawTransient
                             : rawTransient + transientDecayCoefficient * (transientMeasure - rawTransient);

            const auto fastReleaseMs = std::clamp(releaseMs * 0.25, 1.0, 2000.0);
            const auto slowReleaseMs = std::clamp(releaseMs * 4.0, 1.0, 2000.0);
            const auto effectiveReleaseMs = fastReleaseMs + (slowReleaseMs - fastReleaseMs) * (1.0 - transientMeasure);
            effectiveReleaseCoefficient = std::exp(-1.0 / (sampleRate * effectiveReleaseMs / 1000.0));
        }

        // Attack and release are selected by the direction of envelope
        // movement. This one pole form is inexpensive, stable under control
        // changes and has the musically expected exponential release shape.
        const auto coefficient = detected > envelope ? attackCoefficient : effectiveReleaseCoefficient;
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
        shortAverageCoefficient = 1.0 - std::exp(-1.0 / (sampleRate * 0.010));
        longAverageCoefficient = 1.0 - std::exp(-1.0 / (sampleRate * 0.200));
        transientDecayCoefficient = std::exp(-1.0 / (sampleRate * 0.100));
    }

    double sampleRate = 48000.0;
    double attackMs = 10.0;
    double releaseMs = 100.0;
    double attackCoefficient = 0.0;
    double releaseCoefficient = 0.0;
    double shortAverageCoefficient = 0.0;
    double longAverageCoefficient = 0.0;
    double transientDecayCoefficient = 0.0;
    double envelope = 0.0;
    double shortAverage = 0.0;
    double longAverage = 0.0;
    double transientMeasure = 0.0;
    bool autoReleaseEnabled = false;
    DetectorMode mode = DetectorMode::peak;
};
}
