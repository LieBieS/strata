#pragma once

#include <algorithm>
#include <cmath>

namespace strata
{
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

    float processSample(float input, TPTBellState& state) const noexcept
    {
        const auto inputDouble = static_cast<double>(input);
        const auto inputMinusLowState = inputDouble - state.integrator2;
        const auto band = a1 * state.integrator1 + a2 * inputMinusLowState;
        const auto low = state.integrator2 + a2 * state.integrator1 + a3 * inputMinusLowState;

        state.integrator1 = 2.0 * band - state.integrator1;
        state.integrator2 = 2.0 * low - state.integrator2;

        return static_cast<float>(inputDouble + bandGain * damping * band);
    }

private:
    void updateCoefficients() noexcept
    {
        static constexpr auto pi = 3.14159265358979323846264338327950288;

        const auto cappedFrequency = std::min(frequencyHz, sampleRate * 0.49);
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
