#include <juce_audio_processors/juce_audio_processors.h>

#include "engine/BandModel.h"
#include "dsp/filters/TPTFilter.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>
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


int addBandWithRetry(strata::BandController& controller, const strata::BandSpec& spec)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);

    while (std::chrono::steady_clock::now() < deadline)
    {
        if (const auto index = controller.addBand(spec); index >= 0)
            return index;

        std::this_thread::yield();
    }

    return -1;
}

bool testBandLifecycle()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "band-lifecycle: failed to create processor\n");
        return false;
    }

    auto* bandController = dynamic_cast<strata::BandController*>(processor.get());

    if (bandController == nullptr)
    {
        std::fprintf(stderr, "band-lifecycle: processor does not expose BandController\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    juce::AudioBuffer<float> renderBuffer(channels, blockSize);
    juce::MidiBuffer midi;
    std::atomic<bool> renderThreadReady { false };
    std::atomic<bool> startRendering { false };
    std::atomic<bool> mutationsDone { false };
    double maxDelta = 0.0;

    std::thread audioThread([&] {
        renderThreadReady.store(true, std::memory_order_release);

        while (! startRendering.load(std::memory_order_acquire))
            std::this_thread::yield();

        std::array<float, 2> previousOutput {};
        bool hasPreviousOutput = false;
        std::uint64_t firstSampleIndex = 0;

        while (! mutationsDone.load(std::memory_order_acquire))
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto timeSeconds = static_cast<double>(firstSampleIndex + static_cast<std::uint64_t>(sample)) / sampleRate;
                const auto value = static_cast<float>(0.5 * std::sin(2.0 * juce::MathConstants<double>::pi * 10.0 * timeSeconds));

                for (int channel = 0; channel < channels; ++channel)
                    renderBuffer.setSample(channel, sample, value);
            }

            firstSampleIndex += static_cast<std::uint64_t>(blockSize);
            processor->processBlock(renderBuffer, midi);

            for (int channel = 0; channel < channels; ++channel)
            {
                const auto* output = renderBuffer.getReadPointer(channel);

                for (int sample = 0; sample < blockSize; ++sample)
                {
                    if (sample == 0 && ! hasPreviousOutput)
                        continue;

                    const auto previous = sample == 0 ? previousOutput[static_cast<size_t>(channel)]
                                                       : output[sample - 1];
                    const auto delta = std::abs(static_cast<double>(output[sample])
                                                - static_cast<double>(previous));
                    maxDelta = juce::jmax(maxDelta, delta);
                }

                previousOutput[static_cast<size_t>(channel)] = output[blockSize - 1];
            }

            hasPreviousOutput = true;
        }
    });

    while (! renderThreadReady.load(std::memory_order_acquire))
        std::this_thread::yield();

    startRendering.store(true, std::memory_order_release);

    std::string mutationError;
    std::vector<int> liveBands;

    for (int round = 0; round < 4 && mutationError.empty(); ++round)
    {
        for (int band = 0; band < 8; ++band)
        {
            const auto type = (band % 2) == 0 ? strata::BandType::point : strata::BandType::region;
            const auto spec = strata::BandSpec {
                type,
                type == strata::BandType::point ? strata::BandShape::bell : strata::BandShape::plateau,
                0.0f,
                250.0f * static_cast<float>(band + 1),
                100.0f * static_cast<float>(band + 1),
                400.0f * static_cast<float>(band + 1),
                true
            };

            const auto index = addBandWithRetry(*bandController, spec);

            if (index < 0)
            {
                mutationError = "timed out adding band";
                break;
            }

            if (! bandController->isBandActive(index))
            {
                mutationError = "added band was not published active";
                break;
            }

            liveBands.push_back(index);
        }

        for (const auto index : liveBands)
        {
            if (! bandController->removeBand(index))
            {
                mutationError = "failed to remove band";
                break;
            }

            if (bandController->isBandActive(index))
            {
                mutationError = "removed band remained active";
                break;
            }
        }

        liveBands.clear();
    }

    mutationsDone.store(true, std::memory_order_release);
    audioThread.join();
    processor->releaseResources();

    if (! mutationError.empty())
    {
        std::fprintf(stderr, "band-lifecycle: %s\n", mutationError.c_str());
        return false;
    }

    constexpr double clickThreshold = 0.001;

    if (maxDelta > clickThreshold)
    {
        std::fprintf(stderr, "band-lifecycle: click discontinuity %.6f exceeds %.6f\n",
                     maxDelta, clickThreshold);
        return false;
    }

    return true;
}


double measureTptMagnitude(strata::TPTBellFilter& filter, double frequencyHz)
{
    filter.reset();

    constexpr int totalSamples = 96000;
    constexpr int measurementStart = totalSamples / 2;
    constexpr double pi = juce::MathConstants<double>::pi;

    double sinSum = 0.0;
    double cosSum = 0.0;
    int measuredSamples = 0;

    for (int sampleIndex = 0; sampleIndex < totalSamples; ++sampleIndex)
    {
        const auto phase = 2.0 * pi * frequencyHz * static_cast<double>(sampleIndex) / sampleRate;
        const auto input = std::sin(phase);
        const auto output = filter.processSample(static_cast<float>(input));

        if (sampleIndex >= measurementStart)
        {
            sinSum += static_cast<double>(output) * std::sin(phase);
            cosSum += static_cast<double>(output) * std::cos(phase);
            ++measuredSamples;
        }
    }

    return 2.0 * std::sqrt(sinSum * sinSum + cosSum * cosSum)
           / static_cast<double>(measuredSamples);
}

double analyticBellMagnitude(double frequencyHz,
                             double centreFrequencyHz,
                             double q,
                             double gainDb)
{
    constexpr double pi = juce::MathConstants<double>::pi;
    const auto frequencyRatio = std::tan(pi * frequencyHz / sampleRate)
                                / std::tan(pi * centreFrequencyHz / sampleRate);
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

bool testTptBell()
{
    struct Case
    {
        double centreFrequencyHz;
        double q;
        double gainDb;
    };

    constexpr Case cases[] = {
        { 1000.0, 1.4, 6.0 },
        { 1000.0, 2.5, -6.0 },
        { 120.0, 0.8, 9.0 },
    };

    constexpr double testFrequencies[] = {
        20.0, 50.0, 100.0, 200.0, 500.0,
        1000.0, 2000.0, 5000.0, 10000.0, 20000.0
    };

    for (const auto& testCase : cases)
    {
        strata::TPTBellFilter filter;
        filter.prepare(sampleRate);
        filter.setParameters(static_cast<float>(testCase.centreFrequencyHz),
                             static_cast<float>(testCase.q),
                             static_cast<float>(testCase.gainDb));

        for (const auto frequencyHz : testFrequencies)
        {
            const auto measured = measureTptMagnitude(filter, frequencyHz);
            const auto expected = analyticBellMagnitude(frequencyHz,
                                                        testCase.centreFrequencyHz,
                                                        testCase.q,
                                                        testCase.gainDb);
            const auto errorDb = std::abs(juce::Decibels::gainToDecibels(measured)
                                          - juce::Decibels::gainToDecibels(expected));

            if (errorDb >= 0.1)
            {
                std::fprintf(stderr,
                             "tpt-bell: fc=%.1f q=%.2f gain=%.1f f=%.1f expected %.6f measured %.6f error %.5f dB\n",
                             testCase.centreFrequencyHz, testCase.q, testCase.gainDb,
                             frequencyHz, expected, measured, errorDb);
                return false;
            }
        }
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
    { "band-lifecycle", testBandLifecycle },
    { "tpt-bell", testTptBell },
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
        auto allPassed = true;

        for (const auto& testCase : testCases)
        {
            const auto passed = testCase.run();
            std::printf("%s %.*s\n", passed ? "PASS" : "FAIL",
                        static_cast<int>(testCase.name.size()), testCase.name.data());
            allPassed = allPassed && passed;
        }

        return allPassed ? 0 : 1;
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
