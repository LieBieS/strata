#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace strata
{
class IntegerBlockDelayLine
{
public:
    void prepare(int numChannels, int maximumDelaySamples, int maximumBlockSize)
    {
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
        const auto numChannels = std::min(input.getNumChannels(), buffer.getNumChannels());
        const auto numSamples = input.getNumSamples();

        for (int sample = 0; sample < numSamples; ++sample)
        {
            for (int channel = 0; channel < numChannels; ++channel)
                buffer.setSample(channel, writePosition, input.getSample(channel, sample));

            writePosition = (writePosition + 1) % ringSize;
        }
    }

    void readBlock(int delaySamples, juce::AudioBuffer<float>& output, int numSamples) noexcept
    {
        const auto numChannels = std::min(output.getNumChannels(), buffer.getNumChannels());
        const auto numOutputSamples = std::min(numSamples, output.getNumSamples());

        for (int sample = 0; sample < numOutputSamples; ++sample)
        {
            auto readPosition = (writePosition - delaySamples - numOutputSamples + sample) % ringSize;

            if (readPosition < 0)
                readPosition += ringSize;

            for (int channel = 0; channel < numChannels; ++channel)
                output.setSample(channel, sample, buffer.getSample(channel, readPosition));
        }
    }

private:
    juce::AudioBuffer<float> buffer;
    int ringSize = 1;
    int writePosition = 0;
};
}
