#pragma once

#include <algorithm>
#include <cmath>

namespace strata
{
// Topology preserving transform filters integrate the analogue prototype
// with the trapezoidal rule while preserving the feedback topology. Unlike a
// direct form biquad, they remain stable and well behaved when coefficients
// are modulated rapidly, which is essential for dynamic EQ.
struct TPTBellState
{
    double integrator1 = 0.0;
    double integrator2 = 0.0;

    void reset() noexcept
    {
        integrator1 = 0.0;
        integrator2 = 0.0;
    }
};

class TPTBellCoefficients
{
public:
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::max(1000.0, newSampleRate);
        updateCoefficients();
    }

    void setParameters(double newFrequencyHz, double newQ, double newGainDb) noexcept
    {
        frequencyHz = std::clamp(newFrequencyHz, 1.0, sampleRate * 0.49);
        q = std::clamp(newQ, 0.05, 128.0);
        gainDb = std::clamp(newGainDb, -60.0, 60.0);
        updateCoefficients();
    }

    // The bell is formed as input plus a scaled band output. That topology
    // reaches exactly unity away from the centre frequency and makes neutral
    // gain collapse numerically to a bypass rather than merely approximating
    // it through cancellation.
    float processSample(float input, TPTBellState& state) const noexcept
    {
        const auto inputDouble = static_cast<double>(input);
        const auto inputMinusLowState = inputDouble - state.integrator2;
        const auto band = a1 * state.integrator1 + a2 * inputMinusLowState;
        const auto low = state.integrator2 + a2 * state.integrator1 + a3 * inputMinusLowState;

        // The doubled output minus previous state form is the zero delay
        // feedback integrator update. It embeds the trapezoidal integration
        // step without introducing an extra unit of feedback latency.
        state.integrator1 = 2.0 * band - state.integrator1;
        state.integrator2 = 2.0 * low - state.integrator2;

        return static_cast<float>(inputDouble + bandGain * damping * band);
    }

private:
    void updateCoefficients() noexcept
    {
        static constexpr auto pi = 3.14159265358979323846264338327950288;

        const auto cappedFrequency = std::min(frequencyHz, sampleRate * 0.49);
        // The tangent term is bilinear frequency prewarping. It places the
        // centre frequency correctly near the top of the band instead of
        // letting the discrete time frequency response compress towards
        // Nyquist as an unprewarped design would.
        const auto g = std::tan(pi * cappedFrequency / sampleRate);

        damping = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + damping));
        a2 = g * a1;
        a3 = g * a2;
        bandGain = std::pow(10.0, gainDb / 20.0) - 1.0;
    }

    double sampleRate = 48000.0;
    double frequencyHz = 1000.0;
    double q = 1.0;
    double gainDb = 0.0;
    double damping = 1.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;
    double bandGain = 0.0;
};

// Stateful single channel convenience wrapper. Coefficients and state are
// kept separate above so multichannel code can share coefficient calculation
// while preserving independent integrator memory per channel.
class TPTBellFilter
{
public:
    void prepare(double newSampleRate) noexcept
    {
        coefficients.prepare(newSampleRate);
        reset();
    }

    void setParameters(float newFrequencyHz, float newQ, float newGainDb) noexcept
    {
        coefficients.setParameters(static_cast<double>(newFrequencyHz),
                                   static_cast<double>(newQ),
                                   static_cast<double>(newGainDb));
    }

    void reset() noexcept
    {
        state.reset();
    }

    float processSample(float input) noexcept
    {
        return coefficients.processSample(input, state);
    }

    void processBlock(float* samples, int numSamples) noexcept
    {
        for (int sample = 0; sample < numSamples; ++sample)
            samples[sample] = processSample(samples[sample]);
    }

private:
    TPTBellCoefficients coefficients;
    TPTBellState state;
};
}
