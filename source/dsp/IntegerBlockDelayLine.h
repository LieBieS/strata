#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>

namespace strata
{
// Block oriented integer sample delay used for latency and lookahead
// alignment. It deliberately performs no interpolation: all engine latency
// quantities are exact whole samples, and copying blocks preserves bit exact
// timing without the amplitude error of fractional resampling.
class IntegerBlockDelayLine
{
public:
    void prepare(int numChannels, int maximumDelaySamples, int maximumBlockSize)
    {
        // The ring must hold both the maximum delay and the current block.
        // The extra two samples keep read and write positions unambiguous at
        // wrap boundaries without requiring a separate full/empty flag.
        ringSize = std::max(1, maximumDelaySamples + maximumBlockSize + 2);
        buffer.setSize(std::max(1, numChannels), ringSize, false, false, true);
        reset();
    }

    void reset() noexcept
    {
        buffer.clear();
        writePosition = 0;
    }

    void writeBlock(const juce::AudioBuffer<float>& input) noexcept
    {
        writeBlock(input, input.getNumSamples());
    }

    void writeBlock(const juce::AudioBuffer<float>& input, int numSamplesToWrite) noexcept
    {
        const auto numChannels = std::min(input.getNumChannels(), buffer.getNumChannels());
        const auto numSamples = std::min(numSamplesToWrite, std::min(input.getNumSamples(), ringSize));

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = input.getReadPointer(channel);
            auto* destination = buffer.getWritePointer(channel);
            const auto firstCount = std::min(numSamples, ringSize - writePosition);
            juce::FloatVectorOperations::copy(destination + writePosition, source, firstCount);

            if (const auto remaining = numSamples - firstCount; remaining > 0)
                juce::FloatVectorOperations::copy(destination, source + firstCount, remaining);
        }

        writePosition = (writePosition + numSamples) % ringSize;
    }

    void readBlock(int delaySamples, juce::AudioBuffer<float>& output, int numSamples) noexcept
    {
        const auto numChannels = std::min(output.getNumChannels(), buffer.getNumChannels());
        const auto numOutputSamples = std::min(numSamples, output.getNumSamples());
        auto firstReadPosition = (writePosition - delaySamples - numOutputSamples) % ringSize;

        if (firstReadPosition < 0)
            firstReadPosition += ringSize;

        for (int channel = 0; channel < numChannels; ++channel)
        {
            const auto* source = buffer.getReadPointer(channel);
            auto* destination = output.getWritePointer(channel);
            const auto firstCount = std::min(numOutputSamples, ringSize - firstReadPosition);
            juce::FloatVectorOperations::copy(destination, source + firstReadPosition, firstCount);

            if (const auto remaining = numOutputSamples - firstCount; remaining > 0)
                juce::FloatVectorOperations::copy(destination + firstCount, source, remaining);
        }
    }

private:
    juce::AudioBuffer<float> buffer;
    int ringSize = 1;
    int writePosition = 0;
};
}
