#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <cstring>
#include <cstdio>
#include <memory>
#include <string_view>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;
constexpr int channels = 2;

std::unique_ptr<juce::AudioProcessor> makeProcessor()
{
    return std::unique_ptr<juce::AudioProcessor>(createPluginFilter());
}

void fillDeterministicInput(juce::AudioBuffer<float>& buffer)
{
    juce::Random random(0x51a7a);

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);
}

bool testPassthrough()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "passthrough: failed to create processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    juce::AudioBuffer<float> input(channels, blockSize);
    fillDeterministicInput(input);

    juce::AudioBuffer<float> output;
    output.makeCopyOf(input, true);

    juce::MidiBuffer midi;
    processor->processBlock(output, midi);
    processor->releaseResources();

    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* expected = input.getReadPointer(channel);
        const auto* actual = output.getReadPointer(channel);
        const auto byteCount = static_cast<size_t>(blockSize) * sizeof(float);

        if (std::memcmp(expected, actual, byteCount) != 0)
        {
            std::fprintf(stderr, "passthrough: channel %d is not bit-identical\n", channel);
            return false;
        }
    }

    return true;
}


juce::AudioProcessorParameter* findParameter(juce::AudioProcessor& processor, const juce::String& id)
{
    for (auto* parameter : processor.getParameters())
    {
        if (auto* hostedParameter = dynamic_cast<juce::HostedAudioProcessorParameter*>(parameter))
            if (hostedParameter->getParameterID() == id)
                return parameter;
    }

    return nullptr;
}

double measureRms(const juce::AudioBuffer<float>& buffer)
{
    double sumSquares = 0.0;
    int valueCount = 0;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        const auto* samples = buffer.getReadPointer(channel);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const auto value = static_cast<double>(samples[sample]);
            sumSquares += value * value;
            ++valueCount;
        }
    }

    return std::sqrt(sumSquares / static_cast<double>(valueCount));
}

bool testGlobalParams()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "global-params: failed to create processor\n");
        return false;
    }

    auto* inputGain = findParameter(*processor, "inputGain");

    if (inputGain == nullptr)
    {
        std::fprintf(stderr, "global-params: inputGain parameter not found\n");
        return false;
    }

    auto* rangedInputGain = dynamic_cast<juce::RangedAudioParameter*>(inputGain);

    if (rangedInputGain == nullptr)
    {
        std::fprintf(stderr, "global-params: inputGain is not ranged\n");
        return false;
    }

    inputGain->setValueNotifyingHost(rangedInputGain->convertTo0to1(6.0f));
    processor->prepareToPlay(sampleRate, blockSize);

    juce::AudioBuffer<float> input(channels, blockSize);
    fillDeterministicInput(input);

    juce::AudioBuffer<float> output(channels, blockSize);
    juce::MidiBuffer midi;

    for (int block = 0; block < 8; ++block)
    {
        output.makeCopyOf(input, true);
        processor->processBlock(output, midi);
    }

    processor->releaseResources();

    const auto inputRms = measureRms(input);
    const auto outputRms = measureRms(output);
    const auto measuredDb = juce::Decibels::gainToDecibels(outputRms / inputRms);
    const auto errorDb = std::abs(measuredDb - 6.0);

    if (errorDb > 0.01)
    {
        std::fprintf(stderr, "global-params: expected +6.00 dB, measured %.5f dB\n", measuredDb);
        return false;
    }

    return true;
}

struct TestCase
{
    std::string_view name;
    bool (*run)();
};

constexpr TestCase testCases[] = {
    { "passthrough", testPassthrough },
    { "global-params", testGlobalParams },
};
}

int main(int argc, char* argv[])
{
    std::string_view requested;

    for (int index = 1; index < argc; ++index)
    {
        constexpr std::string_view prefix = "--testcase=";
        const std::string_view argument(argv[index]);

        if (argument.starts_with(prefix))
            requested = argument.substr(prefix.size());
    }

    if (requested.empty())
    {
        std::fprintf(stderr, "usage: strata-tests --testcase=<name>\n");
        return 2;
    }

    for (const auto& testCase : testCases)
    {
        if (testCase.name == requested)
        {
            const auto passed = testCase.run();
            std::printf("%s %.*s\n", passed ? "PASS" : "FAIL",
                        static_cast<int>(testCase.name.size()), testCase.name.data());
            return passed ? 0 : 1;
        }
    }

    std::fprintf(stderr, "unknown testcase: %.*s\n",
                 static_cast<int>(requested.size()), requested.data());
    return 2;
}
