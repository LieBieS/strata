#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace strata::measurement
{
inline double magnitudeAtFrequency(const float* samples,
                                   int numSamples,
                                   double frequencyHz,
                                   double sampleRate,
                                   double inputAmplitude = 1.0) noexcept
{
    if (samples == nullptr || numSamples <= 0 || inputAmplitude <= 0.0)
        return 0.0;

    constexpr double pi = juce::MathConstants<double>::pi;
    auto sinSum = 0.0;
    auto cosSum = 0.0;

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto phase = 2.0 * pi * frequencyHz * static_cast<double>(sample) / sampleRate;
        sinSum += static_cast<double>(samples[sample]) * std::sin(phase);
        cosSum += static_cast<double>(samples[sample]) * std::cos(phase);
    }

    const auto magnitude = 2.0 * std::sqrt(sinSum * sinSum + cosSum * cosSum)
                           / static_cast<double>(numSamples);
    return magnitude / inputAmplitude;
}

template <typename Filter>
double measureFilterMagnitude(Filter& filter,
                              double frequencyHz,
                              double sampleRate,
                              int settlingSamples = 8192,
                              int measuredSamples = 8192,
                              double inputAmplitude = 0.5)
{
    filter.reset();
    constexpr double pi = juce::MathConstants<double>::pi;
    std::vector<float> measured(static_cast<std::size_t>(measuredSamples), 0.0f);

    for (int sample = 0; sample < settlingSamples + measuredSamples; ++sample)
    {
        const auto phase = 2.0 * pi * frequencyHz * static_cast<double>(sample) / sampleRate;
        const auto input = static_cast<float>(inputAmplitude * std::sin(phase));
        const auto output = filter.processSample(input);

        if (sample >= settlingSamples)
            measured[static_cast<std::size_t>(sample - settlingSamples)] = output;
    }

    return magnitudeAtFrequency(measured.data(), measuredSamples, frequencyHz, sampleRate, inputAmplitude);
}

inline double gainToDb(double gain, double floorDb = -140.0) noexcept
{
    return juce::Decibels::gainToDecibels(gain, floorDb);
}

inline double rmsDb(const float* samples, int numSamples) noexcept
{
    if (samples == nullptr || numSamples <= 0)
        return -140.0;

    auto sumSquares = 0.0;

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto value = static_cast<double>(samples[sample]);
        sumSquares += value * value;
    }

    return gainToDb(std::sqrt(sumSquares / static_cast<double>(numSamples)));
}

inline double maximumAbsoluteErrorDb(const std::vector<float>& input,
                                     const std::vector<float>& output,
                                     int delaySamples) noexcept
{
    if (input.size() != output.size() || input.empty())
        return 0.0;

    auto maximumError = 0.0;

    for (std::size_t sample = static_cast<std::size_t>(std::max(0, delaySamples)); sample < input.size(); ++sample)
    {
        const auto expected = input[sample - static_cast<std::size_t>(delaySamples)];
        maximumError = std::max(maximumError,
                                static_cast<double>(std::abs(output[sample] - expected)));
    }

    return gainToDb(maximumError);
}

inline std::vector<float> makeSeededNoise(std::size_t numSamples, std::uint32_t seed, float amplitude = 0.5f)
{
    std::vector<float> noise(numSamples, 0.0f);
    juce::Random random(static_cast<std::int64_t>(seed));

    for (auto& sample : noise)
        sample = (random.nextFloat() * 2.0f - 1.0f) * amplitude;

    return noise;
}

inline bool writeCsvRows(const juce::File& file, const juce::StringArray& rows)
{
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(rows.joinIntoString("\n") + "\n", true, true);
}
}
