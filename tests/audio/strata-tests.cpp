#include <juce_audio_processors/juce_audio_processors.h>

#include "engine/BandModel.h"
#include "dsp/filters/TPTFilter.h"
#include "dsp/filters/AnalyticFilterResponse.h"
#include "dsp/filters/TPTShapeFilter.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "dsp/crossover/RegionExtractionFilter.h"
#include "dsp/dynamics/EnvelopeDetector.h"
#include "dsp/dynamics/GainComputer.h"
#include "dsp/dynamics/RegionDynamicsBand.h"
#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/panels/ControlStripComponent.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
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
            for (int sample = 0; sample < blockSize; ++sample)
            {
                if (std::memcmp(&expected[sample], &actual[sample], sizeof(float)) != 0)
                {
                    std::fprintf(stderr,
                                 "passthrough: channel %d sample %d expected %.9g actual %.9g delta %.9g\n",
                                 channel, sample, expected[sample], actual[sample],
                                 actual[sample] - expected[sample]);
                    break;
                }
            }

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


template <typename FilterType>
double measureFilterMagnitude(FilterType& filter, double frequencyHz)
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
            const auto measured = measureFilterMagnitude(filter, frequencyHz);
            const auto expected = strata::analyticBellMagnitude(frequencyHz,
                                                                 testCase.centreFrequencyHz,
                                                                 testCase.q,
                                                                 testCase.gainDb,
                                                                 sampleRate);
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


bool testTptShapes()
{
    struct Case
    {
        strata::TPTShape shape;
        double centreFrequencyHz;
        double q;
        double gainDb;
        double slopeDbPerOctave;
    };

    constexpr Case cases[] = {
        { strata::TPTShape::lowShelf, 500.0, 0.9, 6.0, 12.0 },
        { strata::TPTShape::highShelf, 2000.0, 0.8, -4.0, 12.0 },
        { strata::TPTShape::lowCut, 1000.0, 0.7071, 0.0, 6.0 },
        { strata::TPTShape::lowCut, 1000.0, 0.7071, 0.0, 24.0 },
        { strata::TPTShape::lowCut, 1000.0, 0.7071, 0.0, 42.0 },
        { strata::TPTShape::highCut, 1500.0, 0.7071, 0.0, 12.0 },
        { strata::TPTShape::highCut, 1500.0, 0.7071, 0.0, 48.0 },
        { strata::TPTShape::notch, 980.0, 2.0, 0.0, 12.0 },
        { strata::TPTShape::tilt, 1000.0, 1.0, 6.0, 12.0 },
        { strata::TPTShape::bandPass, 1000.0, 2.0, 0.0, 12.0 },
    };

    constexpr double testFrequencies[] = {
        20.0, 50.0, 100.0, 200.0, 500.0,
        1000.0, 2000.0, 5000.0, 10000.0, 20000.0
    };

    for (const auto& testCase : cases)
    {
        strata::TPTShapeFilter filter;
        filter.prepare(sampleRate);
        filter.setParameters(testCase.shape,
                             static_cast<float>(testCase.centreFrequencyHz),
                             static_cast<float>(testCase.q),
                             static_cast<float>(testCase.gainDb),
                             static_cast<int>(testCase.slopeDbPerOctave));

        for (const auto frequencyHz : testFrequencies)
        {
            const auto measured = measureFilterMagnitude(filter, frequencyHz);
            const auto expected = strata::analyticShapeMagnitude(testCase.shape,
                                                                  frequencyHz,
                                                                  testCase.centreFrequencyHz,
                                                                  testCase.q,
                                                                  testCase.gainDb,
                                                                  testCase.slopeDbPerOctave,
                                                                  sampleRate);
            const auto errorDb = std::abs(juce::Decibels::gainToDecibels(measured)
                                          - juce::Decibels::gainToDecibels(expected));

            if (errorDb >= 0.1)
            {
                std::fprintf(stderr,
                             "tpt-shapes: shape=%d fc=%.1f f=%.1f expected %.8f measured %.8f error %.5f dB\n",
                             static_cast<int>(testCase.shape), testCase.centreFrequencyHz,
                             frequencyHz, expected, measured, errorDb);
                return false;
            }
        }
    }

    strata::TPTShapeFilter lowCut;
    lowCut.prepare(sampleRate);
    lowCut.setParameters(strata::TPTShape::lowCut, 1000.0f, 0.7071f, 0.0f, 24);

    if (juce::Decibels::gainToDecibels(measureFilterMagnitude(lowCut, 20.0)) > -40.0
        || std::abs(juce::Decibels::gainToDecibels(measureFilterMagnitude(lowCut, 20000.0))) > 0.2)
    {
        std::fprintf(stderr, "tpt-shapes: low cut does not attenuate low frequencies\n");
        return false;
    }

    strata::TPTShapeFilter highCut;
    highCut.prepare(sampleRate);
    highCut.setParameters(strata::TPTShape::highCut, 1000.0f, 0.7071f, 0.0f, 24);

    if (std::abs(juce::Decibels::gainToDecibels(measureFilterMagnitude(highCut, 20.0))) > 0.2
        || juce::Decibels::gainToDecibels(measureFilterMagnitude(highCut, 20000.0)) > -40.0)
    {
        std::fprintf(stderr, "tpt-shapes: high cut does not attenuate high frequencies\n");
        return false;
    }

    return true;
}


double measureProcessorMagnitude(juce::AudioProcessor& processor, double frequencyHz)
{
    constexpr int settleSamples = 48000;
    constexpr int measuredSamples = 48000;
    constexpr int renderBlockSize = 480;
    constexpr double pi = juce::MathConstants<double>::pi;

    juce::AudioBuffer<float> buffer(channels, renderBlockSize);
    juce::MidiBuffer midi;
    double sinSum = 0.0;
    double cosSum = 0.0;
    int sampleIndex = 0;

    while (sampleIndex < settleSamples + measuredSamples)
    {
        for (int sample = 0; sample < renderBlockSize; ++sample)
        {
            const auto phase = 2.0 * pi * frequencyHz
                               * static_cast<double>(sampleIndex + sample) / sampleRate;
            const auto input = static_cast<float>(std::sin(phase));

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, input);
        }

        processor.processBlock(buffer, midi);

        for (int sample = 0; sample < renderBlockSize; ++sample)
        {
            const auto absoluteSample = sampleIndex + sample;

            if (absoluteSample >= settleSamples)
            {
                const auto phase = 2.0 * pi * frequencyHz
                                   * static_cast<double>(absoluteSample) / sampleRate;
                const auto output = static_cast<double>(buffer.getSample(0, sample));
                sinSum += output * std::sin(phase);
                cosSum += output * std::cos(phase);
            }
        }

        sampleIndex += renderBlockSize;
    }

    return 2.0 * std::sqrt(sinSum * sinSum + cosSum * cosSum)
           / static_cast<double>(measuredSamples);
}

bool testOneBandEq()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "one-band-eq: failed to create processor\n");
        return false;
    }

    auto* frequency = findParameter(*processor, "band0Frequency");
    auto* gain = findParameter(*processor, "band0Gain");
    auto* q = findParameter(*processor, "band0Q");

    if (frequency == nullptr || gain == nullptr || q == nullptr)
    {
        std::fprintf(stderr, "one-band-eq: band 0 frequency/gain/Q parameters not found\n");
        return false;
    }

    auto* rangedFrequency = dynamic_cast<juce::RangedAudioParameter*>(frequency);
    auto* rangedGain = dynamic_cast<juce::RangedAudioParameter*>(gain);
    auto* rangedQ = dynamic_cast<juce::RangedAudioParameter*>(q);

    if (rangedFrequency == nullptr || rangedGain == nullptr || rangedQ == nullptr)
    {
        std::fprintf(stderr, "one-band-eq: band 0 parameters are not ranged\n");
        return false;
    }

    frequency->setValueNotifyingHost(rangedFrequency->convertTo0to1(1000.0f));
    gain->setValueNotifyingHost(rangedGain->convertTo0to1(6.0f));
    q->setValueNotifyingHost(rangedQ->convertTo0to1(1.4f));
    processor->prepareToPlay(sampleRate, blockSize);

    const auto centreMagnitude = measureProcessorMagnitude(*processor, 1000.0);
    const auto lowMagnitude = measureProcessorMagnitude(*processor, 20.0);
    processor->releaseResources();

    const auto centreDb = juce::Decibels::gainToDecibels(centreMagnitude);
    const auto lowDb = juce::Decibels::gainToDecibels(lowMagnitude);
    const auto centreErrorDb = std::abs(centreDb - 6.0);
    const auto lowErrorDb = std::abs(lowDb);

    if (centreErrorDb > 0.1 || lowErrorDb > 0.05)
    {
        std::fprintf(stderr,
                     "one-band-eq: centre %.5f dB (error %.5f), 20 Hz %.5f dB (error %.5f)\n",
                     centreDb, centreErrorDb, lowDb, lowErrorDb);
        return false;
    }

    return true;
}


bool testProcessorShapes()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "processor-shapes: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());

    if (controller == nullptr)
    {
        std::fprintf(stderr, "processor-shapes: processor does not expose interaction controller\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    controller->setBandShape(0, strata::TPTShape::highShelf);
    controller->setBandFrequency(0, 2000.0f);
    controller->setBandQ(0, 0.8f);
    controller->setBandGain(0, 6.0f);

    for (const auto frequencyHz : { 20.0, 10000.0 })
    {
        const auto measured = measureProcessorMagnitude(*processor, frequencyHz);
        const auto expected = strata::analyticShapeMagnitude(strata::TPTShape::highShelf,
                                                             frequencyHz,
                                                             2000.0,
                                                             0.8,
                                                             6.0,
                                                             12.0,
                                                             sampleRate);
        const auto errorDb = std::abs(juce::Decibels::gainToDecibels(measured)
                                      - juce::Decibels::gainToDecibels(expected));

        if (errorDb > 0.15)
        {
            std::fprintf(stderr,
                         "processor-shapes: f=%.1f expected %.6f measured %.6f error %.5f dB\n",
                         frequencyHz, expected, measured, errorDb);
            processor->releaseResources();
            return false;
        }
    }

    processor->releaseResources();
    return true;
}


bool testZipper()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "zipper: failed to create processor\n");
        return false;
    }

    auto* frequency = findParameter(*processor, "band0Frequency");
    auto* gain = findParameter(*processor, "band0Gain");
    auto* q = findParameter(*processor, "band0Q");

    if (frequency == nullptr || gain == nullptr || q == nullptr)
    {
        std::fprintf(stderr, "zipper: band 0 frequency/gain/Q parameters not found\n");
        return false;
    }

    auto* rangedFrequency = dynamic_cast<juce::RangedAudioParameter*>(frequency);
    auto* rangedGain = dynamic_cast<juce::RangedAudioParameter*>(gain);
    auto* rangedQ = dynamic_cast<juce::RangedAudioParameter*>(q);

    if (rangedFrequency == nullptr || rangedGain == nullptr || rangedQ == nullptr)
    {
        std::fprintf(stderr, "zipper: band 0 parameters are not ranged\n");
        return false;
    }

    frequency->setValueNotifyingHost(rangedFrequency->convertTo0to1(20.0f));
    gain->setValueNotifyingHost(rangedGain->convertTo0to1(6.0f));
    q->setValueNotifyingHost(rangedQ->convertTo0to1(1.0f));

    const auto inputFrequencyHz = static_cast<double>(
        rangedFrequency->convertFrom0to1(frequency->getValue()));

    processor->prepareToPlay(sampleRate, blockSize);

    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr float inputAmplitude = 0.5f;
    constexpr int settlingBlocks = 16;
    constexpr int automatedBlocks = 80;
    constexpr int smoothingSamples = 960;
    constexpr double maximumAllowedResidual = 0.001;

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    std::int64_t inputSampleIndex = 0;
    double maximumResidual = 0.0;
    bool highGainTarget = true;
    float expectedCurrentDb = 6.0f;
    float expectedTargetDb = 6.0f;
    float expectedStepDb = 0.0f;
    int expectedCountdown = 0;

    for (int block = 0; block < settlingBlocks + automatedBlocks; ++block)
    {
        if (block >= settlingBlocks)
        {
            highGainTarget = ! highGainTarget;
            const auto targetDb = highGainTarget ? 6.0f : 0.0f;
            gain->setValueNotifyingHost(rangedGain->convertTo0to1(targetDb));

            if (! juce::approximatelyEqual(targetDb, expectedTargetDb))
            {
                expectedTargetDb = targetDb;
                expectedCountdown = smoothingSamples;
                expectedStepDb = (expectedTargetDb - expectedCurrentDb)
                                 / static_cast<float>(expectedCountdown);
            }
        }

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto phase = 2.0 * pi * inputFrequencyHz
                               * static_cast<double>(inputSampleIndex + sample) / sampleRate;
            const auto input = static_cast<float>(std::sin(phase)) * inputAmplitude;

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, input);
        }

        processor->processBlock(buffer, midi);

        if (block >= settlingBlocks)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                if (expectedCountdown > 0)
                {
                    --expectedCountdown;

                    if (expectedCountdown > 0)
                        expectedCurrentDb += expectedStepDb;
                    else
                        expectedCurrentDb = expectedTargetDb;
                }

                const auto absoluteSample = inputSampleIndex + sample;
                const auto phase = 2.0 * pi * inputFrequencyHz
                                   * static_cast<double>(absoluteSample) / sampleRate;
                const auto input = std::sin(phase) * inputAmplitude;
                const auto expectedGain = std::pow(10.0, static_cast<double>(expectedCurrentDb) / 20.0);
                const auto expectedOutput = input * expectedGain;
                const auto output = static_cast<double>(buffer.getSample(0, sample));
                maximumResidual = std::max(maximumResidual, std::abs(output - expectedOutput));
            }
        }

        inputSampleIndex += blockSize;
    }

    processor->releaseResources();

    if (maximumResidual > maximumAllowedResidual)
    {
        std::fprintf(stderr,
                     "zipper: maximum residual %.8f (%.2f dBFS) exceeds -60 dBFS\n",
                     maximumResidual, juce::Decibels::gainToDecibels(maximumResidual));
        return false;
    }

    return true;
}


bool testAnalyser()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "analyser: failed to create processor\n");
        return false;
    }

    auto* analyserProvider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());

    if (analyserProvider == nullptr)
    {
        std::fprintf(stderr, "analyser: processor does not expose SpectrumAnalyserProvider\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    constexpr double inputFrequencyHz = 1000.0;
    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr int renderBlocks = 80;

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    auto& analyser = analyserProvider->getSpectrumAnalyser();

    for (int block = 0; block < renderBlocks; ++block)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto phase = 2.0 * pi * inputFrequencyHz
                               * static_cast<double>(block * blockSize + sample) / sampleRate;
            const auto input = static_cast<float>(std::sin(phase)) * 0.5f;

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, input);
        }

        processor->processBlock(buffer, midi);
        analyser.processFifo();
    }

    processor->releaseResources();

    if (analyser.getFrameCount() == 0)
    {
        std::fprintf(stderr, "analyser: no spectrum frame produced\n");
        return false;
    }

    auto peakBin = 1;
    auto peakMagnitude = analyser.getMagnitude(1);

    for (int bin = 2; bin < analyser.getNumBins(); ++bin)
    {
        const auto magnitude = analyser.getMagnitude(bin);

        if (magnitude > peakMagnitude)
        {
            peakMagnitude = magnitude;
            peakBin = bin;
        }
    }

    const auto peakFrequency = analyser.getBinFrequency(peakBin);
    const auto binWidth = sampleRate / static_cast<double>(strata::SpectrumAnalyser::fftSize);
    const auto errorHz = std::abs(peakFrequency - inputFrequencyHz);

    if (errorHz > binWidth * 0.5)
    {
        std::fprintf(stderr,
                     "analyser: peak %.3f Hz in bin %d, expected 1000 Hz +/- %.3f Hz\n",
                     peakFrequency, peakBin, binWidth * 0.5);
        return false;
    }

    return true;
}


class DisplayTestBandProvider final : public strata::BandVisualStateProvider
{
public:
    explicit DisplayTestBandProvider(bool activeBand, bool regionBand = false)
        : active(activeBand), region(regionBand)
    {
    }

    int getNumVisualBands() const override
    {
        return 1;
    }

    strata::BandVisualState getVisualBandState(int) const override
    {
        strata::BandVisualState state;
        state.active = active;
        state.frequencyHz = 1000.0f;
        state.gainDb = 6.0f;
        state.q = 1.0f;
        state.isRegion = region;
        state.lowFrequencyHz = 100.0f;
        state.highFrequencyHz = 1000.0f;
        state.dynamicsMode = 2;
        state.gainReductionDb = -8.0f;
        return state;
    }

private:
    bool active = false;
    bool region = false;
};




bool setHostedParameter(juce::AudioProcessor& processor, const char* id, float value)
{
    auto* parameter = findParameter(processor, id);

    if (parameter == nullptr)
        return false;

    auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);

    if (ranged == nullptr)
        return false;

    parameter->setValueNotifyingHost(ranged->convertTo0to1(value));
    return true;
}

bool configureRegionCompressor(juce::AudioProcessor& processor, float ratio)
{
    return setHostedParameter(processor, "band0Type", 1.0f)
           && setHostedParameter(processor, "band0LowFrequency", 100.0f)
           && setHostedParameter(processor, "band0HighFrequency", 1000.0f)
           && setHostedParameter(processor, "band0Slope", 3.0f)
           && setHostedParameter(processor, "band0DynamicsMode", 2.0f)
           && setHostedParameter(processor, "band0Threshold", -20.0f)
           && setHostedParameter(processor, "band0Ratio", ratio)
           && setHostedParameter(processor, "band0Knee", 0.0f)
           && setHostedParameter(processor, "band0Attack", 0.1f)
           && setHostedParameter(processor, "band0Release", 2000.0f)
           && setHostedParameter(processor, "band0Range", 60.0f)
           && setHostedParameter(processor, "band0Detector", 0.0f);
}

bool testRegionComp()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f))
    {
        std::fprintf(stderr, "region-comp: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto measured = measureProcessorMagnitude(*processor, 316.227766);

    const auto measuredDb = juce::Decibels::gainToDecibels(measured);
    const auto inputDb = 0.0;
    const auto expectedDb = (-20.0 + (inputDb + 20.0) / 4.0) - inputDb;
    const auto errorDb = std::abs(measuredDb - expectedDb);
    processor->releaseResources();

    if (errorDb > 0.2)
    {
        std::fprintf(stderr,
                     "region-comp: measured %.4f dB predicted %.4f dB error %.4f dB\n",
                     measuredDb, expectedDb, errorDb);
        return false;
    }

    auto* meterProvider = dynamic_cast<strata::RegionDynamicsMeterProvider*>(processor.get());
    const auto meteredGainReduction = meterProvider != nullptr ? meterProvider->getRegionGainReductionDb(0) : 0.0f;

    if (meteredGainReduction > -3.0f || meteredGainReduction < -20.0f)
    {
        std::fprintf(stderr, "region-comp: meter FIFO reported %.3f dB gain reduction\n",
                     meteredGainReduction);
        return false;
    }

    return true;
}

bool testDynEqRegion()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f)
        || ! setHostedParameter(*processor, "band0DynamicsMode", 1.0f)
        || ! setHostedParameter(*processor, "band0DynamicRange", -12.0f))
    {
        std::fprintf(stderr, "dyneq-region: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto measuredDb = juce::Decibels::gainToDecibels(measureProcessorMagnitude(*processor, 316.227766));
    processor->releaseResources();

    if (measuredDb > -4.0 || measuredDb < -12.5)
    {
        std::fprintf(stderr, "dyneq-region: measured %.3f dB, expected negative dynamic EQ gain within range\n",
                     measuredDb);
        return false;
    }

    return true;
}

bool testUntouchedPassthrough()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f))
    {
        std::fprintf(stderr, "untouched-passthrough: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto latency = processor->getLatencySamples();
    constexpr int totalBlocks = 5;
    constexpr int totalSamples = blockSize * totalBlocks;
    std::vector<std::vector<float>> input(channels, std::vector<float>(totalSamples));
    std::vector<std::vector<float>> output(channels, std::vector<float>(totalSamples));
    juce::Random random(0x51a7a);

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < totalSamples; ++sample)
            input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)] = random.nextFloat() * 2.0f - 1.0f;

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;

    for (int block = 0; block < totalBlocks; ++block)
    {
        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                buffer.setSample(channel, sample, input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)]);

        processor->processBlock(buffer, midi);

        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)] = buffer.getSample(channel, sample);
    }

    processor->releaseResources();

    auto maximumDifference = 0.0f;

    for (int channel = 0; channel < channels; ++channel)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto outputIndex = sample + latency;
            maximumDifference = std::max(maximumDifference,
                                         std::abs(output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(outputIndex)]
                                                  - input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)]));
        }
    }

    if (maximumDifference > 0.00001f)
    {
        std::fprintf(stderr, "untouched-passthrough: maximum difference %.8f\n", maximumDifference);
        return false;
    }

    return true;
}


struct ReconstructionNetwork
{
    void reset()
    {
        for (auto* filter : { &lowBand, &midBand, &highBand })
            filter->reset();
    }

    float processSample(float input)
    {
        const auto low = lowBand.processSample(input);
        const auto mid = midBand.processSample(input);
        const auto high = highBand.processSample(input);
        const auto untouched = input - low - mid - high;
        return low + mid + high + untouched;
    }

    strata::RegionExtractionFilter lowBand;
    strata::RegionExtractionFilter midBand;
    strata::RegionExtractionFilter highBand;
};

bool testLrReconstruction()
{
    ReconstructionNetwork network;
    network.lowBand.prepare(sampleRate);
    network.midBand.prepare(sampleRate);
    network.highBand.prepare(sampleRate);
    network.lowBand.setRange(20.0f, 200.0f, 24, 24);
    network.midBand.setRange(200.0f, 2000.0f, 24, 24);
    network.highBand.setRange(2000.0f, 20000.0f, 24, 24);

    for (const auto frequencyHz : { 20.0, 100.0, 500.0, 1000.0, 5000.0, 20000.0 })
    {
        const auto magnitude = measureFilterMagnitude(network, frequencyHz);
        const auto errorDb = std::abs(juce::Decibels::gainToDecibels(magnitude));

        if (errorDb >= 0.1)
        {
            std::fprintf(stderr, "lr-reconstruction: f=%.1f magnitude %.8f error %.5f dB\n",
                         frequencyHz, magnitude, errorDb);
            return false;
        }
    }

    strata::RegionExtractionFilter middle;
    middle.prepare(sampleRate);
    middle.setRange(200.0f, 2000.0f, 24, 24);

    if (juce::Decibels::gainToDecibels(measureFilterMagnitude(middle, 1000.0)) < -2.0
        || juce::Decibels::gainToDecibels(measureFilterMagnitude(middle, 20.0)) > -30.0
        || juce::Decibels::gainToDecibels(measureFilterMagnitude(middle, 20000.0)) > -30.0)
    {
        std::fprintf(stderr, "lr-reconstruction: middle extraction band shape incorrect\n");
        return false;
    }

    return true;
}

bool testDetector()
{
    constexpr auto attackMs = 10.0;
    constexpr auto releaseMs = 100.0;
    strata::EnvelopeDetector detector;
    detector.prepare(sampleRate);
    detector.setParameters(strata::DetectorMode::peak, attackMs, releaseMs);

    auto measureAttack = [&]
    {
        detector.reset();
        constexpr int maximumSamples = 48000;

        for (int sample = 0; sample < maximumSamples; ++sample)
        {
            const auto envelope = detector.processSample(1.0f);

            if (envelope >= 0.63f)
                return static_cast<double>(sample) / sampleRate * 1000.0;
        }

        return -1.0;
    };

    auto measureRelease = [&]
    {
        detector.reset();

        for (int sample = 0; sample < 48000; ++sample)
            detector.processSample(1.0f);

        for (int sample = 0; sample < 48000; ++sample)
        {
            const auto envelope = detector.processSample(0.0f);

            if (envelope <= 0.37f)
                return static_cast<double>(sample) / sampleRate * 1000.0;
        }

        return -1.0;
    };

    const auto measuredAttack = measureAttack();
    const auto measuredRelease = measureRelease();

    if (measuredAttack < 0.0 || std::abs(measuredAttack - attackMs) > attackMs * 0.05
        || measuredRelease < 0.0 || std::abs(measuredRelease - releaseMs) > releaseMs * 0.05)
    {
        std::fprintf(stderr, "detector: attack %.4f ms release %.4f ms\n", measuredAttack, measuredRelease);
        return false;
    }

    return true;
}


double measureDetectorReleaseAfterTone(strata::EnvelopeDetector& detector, double toneSeconds)
{
    detector.reset();
    detector.setParameters(strata::DetectorMode::peak, 0.1, 100.0);
    detector.setAutoRelease(true);

    const auto toneSamples = static_cast<int>(toneSeconds * sampleRate);

    for (int sample = 0; sample < toneSamples; ++sample)
        detector.processSample(1.0f);

    for (int sample = 0; sample < static_cast<int>(sampleRate); ++sample)
    {
        const auto envelope = detector.processSample(0.0f);

        if (envelope <= 0.37f)
            return static_cast<double>(sample) / sampleRate * 1000.0;
    }

    return -1.0;
}



bool testMSRouting()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f)
        || ! setHostedParameter(*processor, "band0Routing", 1.0f))
    {
        std::fprintf(stderr, "ms-routing: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto latency = processor->getLatencySamples();
    constexpr int totalBlocks = 5;
    constexpr int totalSamples = totalBlocks * blockSize;
    constexpr double pi = juce::MathConstants<double>::pi;
    std::vector<std::vector<float>> input(channels, std::vector<float>(totalSamples));
    std::vector<std::vector<float>> output(channels, std::vector<float>(totalSamples));

    for (int sampleIndex = 0; sampleIndex < totalSamples; ++sampleIndex)
    {
        const auto value = static_cast<float>(0.5 * std::sin(2.0 * pi * 316.227766 * sampleIndex / sampleRate));
        input[0][static_cast<std::size_t>(sampleIndex)] = value;
        input[1][static_cast<std::size_t>(sampleIndex)] = -value;
    }

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;

    for (int block = 0; block < totalBlocks; ++block)
    {
        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                buffer.setSample(channel, sample, input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)]);

        processor->processBlock(buffer, midi);

        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)] = buffer.getSample(channel, sample);
    }

    processor->releaseResources();

    for (int channel = 0; channel < channels; ++channel)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto outputIndex = sample + latency;

            const auto outputValue = output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(outputIndex)];
            const auto inputValue = input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)];

            if (std::memcmp(&outputValue, &inputValue, sizeof(float)) != 0)
            {
                std::fprintf(stderr, "ms-routing: side channel is not bit-identical ch%d sample%d in %.9g out %.9g diff %.9g\n",
                             channel, sample, inputValue, outputValue, outputValue - inputValue);
                return false;
            }
        }
    }

    return true;
}

bool testLatency()
{
    auto expectedLatency = -1;

    for (const auto lookaheadChoice : { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f })
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
            || ! setHostedParameter(*processor, "band0Lookahead", lookaheadChoice))
        {
            std::fprintf(stderr, "latency: failed to configure processor\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto reportedLatency = processor->getLatencySamples();

        if (expectedLatency < 0)
            expectedLatency = reportedLatency;
        else if (reportedLatency != expectedLatency)
        {
            std::fprintf(stderr, "latency: reported latency changed from %d to %d\n",
                         expectedLatency, reportedLatency);
            return false;
        }

        juce::AudioBuffer<float> buffer(channels, blockSize);
        juce::MidiBuffer midi;
        auto measuredLatency = -1;

        for (int block = 0; block < 8 && measuredLatency < 0; ++block)
        {
            buffer.clear();

            if (block == 0)
                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample(channel, 0, 1.0f);

            processor->processBlock(buffer, midi);

            for (int sample = 0; sample < blockSize; ++sample)
            {
                if (std::abs(buffer.getSample(0, sample)) > 0.5f)
                {
                    measuredLatency = block * blockSize + sample;
                    break;
                }
            }
        }

        processor->releaseResources();

        if (measuredLatency != reportedLatency)
        {
            std::fprintf(stderr,
                         "latency: choice %.0f measured %d reported %d\n",
                         lookaheadChoice, measuredLatency, reportedLatency);
            return false;
        }
    }

    return true;
}

bool testAutoRelease()
{
    strata::EnvelopeDetector detector;
    detector.prepare(sampleRate);

    const auto transientReleaseMs = measureDetectorReleaseAfterTone(detector, 0.010);
    const auto sustainedReleaseMs = measureDetectorReleaseAfterTone(detector, 0.500);

    if (transientReleaseMs < 0.0 || sustainedReleaseMs < 0.0
        || transientReleaseMs > sustainedReleaseMs * 0.5
        || transientReleaseMs > 60.0
        || sustainedReleaseMs < 150.0)
    {
        std::fprintf(stderr,
                     "auto-release: transient %.3f ms sustained %.3f ms\n",
                     transientReleaseMs, sustainedReleaseMs);
        return false;
    }

    return true;
}

bool testGainComputer()
{
    struct Case
    {
        double input;
        double threshold;
        double ratio;
        double knee;
        double range;
        double expected;
    };

    constexpr Case cases[] = {
        { -10.0, -20.0, 4.0, 0.0, 60.0, -7.5 },
        { 0.0, -20.0, 4.0, 0.0, 60.0, -15.0 },
        { -30.0, -20.0, 4.0, 0.0, 60.0, 0.0 },
        { -10.0, -20.0, 4.0, 0.0, 6.0, -6.0 },
    };

    for (const auto& testCase : cases)
    {
        const auto actual = strata::GainComputer::computeGainDb(testCase.input,
                                                                testCase.threshold,
                                                                testCase.ratio,
                                                                testCase.knee,
                                                                testCase.range);
        const auto error = std::abs(actual - testCase.expected);

        if (error >= 0.1)
        {
            std::fprintf(stderr,
                         "gain-computer: input %.2f expected %.4f actual %.4f error %.4f\n",
                         testCase.input, testCase.expected, actual, error);
            return false;
        }
    }

    const auto insideKnee = strata::GainComputer::computeGainDb(-20.0, -20.0, 4.0, 12.0, 60.0);
    const auto belowKnee = strata::GainComputer::computeGainDb(-25.0, -20.0, 4.0, 12.0, 60.0);
    const auto aboveKnee = strata::GainComputer::computeGainDb(-13.0, -20.0, 4.0, 12.0, 60.0);

    if (insideKnee >= 0.0 || belowKnee >= 0.0 || std::abs(aboveKnee + 5.25) > 0.1)
    {
        std::fprintf(stderr, "gain-computer: knee behaviour incorrect %.4f %.4f %.4f\n",
                     insideKnee, belowKnee, aboveKnee);
        return false;
    }

    return true;
}


bool testDisplaySmoke()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    strata::SpectrumAnalyser analyser;
    analyser.prepare(sampleRate);
    DisplayTestBandProvider emptyProvider(false);
    DisplayTestBandProvider activeProvider(true);
    strata::SpectrumDisplayComponent emptyDisplay(analyser, emptyProvider);
    strata::SpectrumDisplayComponent activeDisplay(analyser, activeProvider);
    emptyDisplay.setSize(1100, 600);
    activeDisplay.setSize(1100, 600);

    juce::Image emptyImage(juce::Image::ARGB, 1100, 600, true);
    juce::Image activeImage(juce::Image::ARGB, 1100, 600, true);
    {
        juce::Graphics graphics(emptyImage);
        emptyDisplay.paint(graphics);
    }
    {
        juce::Graphics graphics(activeImage);
        activeDisplay.paint(graphics);
    }

    if (activeImage.getPixelAt(550, 300).getAlpha() == 0)
    {
        std::fprintf(stderr, "display-smoke: component did not paint into image\n");
        return false;
    }

    auto differentPixels = 0;

    for (int y = 0; y < activeImage.getHeight(); y += 2)
    {
        for (int x = 0; x < activeImage.getWidth(); x += 2)
            if (activeImage.getPixelAt(x, y) != emptyImage.getPixelAt(x, y))
                ++differentPixels;
    }

    if (differentPixels < 100)
    {
        std::fprintf(stderr, "display-smoke: active band did not visibly change render (%d pixels)\n",
                     differentPixels);
        return false;
    }

    const auto centreDb = strata::SpectrumDisplayComponent::bellMagnitudeDb(1000.0, 1000.0, 1.0, 6.0, sampleRate);

    if (std::abs(centreDb - 6.0) > 0.1)
    {
        std::fprintf(stderr, "display-smoke: centre response %.4f dB, expected 6 dB\n", centreDb);
        return false;
    }

    DisplayTestBandProvider regionProvider(true, true);
    strata::SpectrumDisplayComponent regionDisplay(analyser, regionProvider);
    regionDisplay.setSize(1100, 600);
    juce::Image regionImage(juce::Image::ARGB, 1100, 600, true);
    {
        juce::Graphics graphics(regionImage);
        regionDisplay.paint(graphics);
    }

    auto regionDifferentPixels = 0;

    for (int y = 0; y < regionImage.getHeight(); y += 2)
        for (int x = 0; x < regionImage.getWidth(); x += 2)
            if (regionImage.getPixelAt(x, y) != emptyImage.getPixelAt(x, y))
                ++regionDifferentPixels;

    if (regionDifferentPixels < 100)
    {
        std::fprintf(stderr, "display-smoke: region band did not visibly change render (%d pixels)\n",
                     regionDifferentPixels);
        return false;
    }

    return true;
}



bool testInteractionModel()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "interaction: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());
    auto* analyserProvider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr || analyserProvider == nullptr)
    {
        std::fprintf(stderr, "interaction: processor does not expose UI interfaces\n");
        return false;
    }

    const auto created = controller->createPointBand(2000.0f, -3.0f);

    if (created < 0)
    {
        std::fprintf(stderr, "interaction: failed to create point band\n");
        return false;
    }

    auto state = provider->getVisualBandState(created);

    if (! state.active
        || std::abs(state.frequencyHz - 2000.0f) > 0.5f
        || std::abs(state.gainDb + 3.0f) > 0.01f)
    {
        std::fprintf(stderr,
                     "interaction: created state active=%d frequency=%.3f gain=%.3f\n",
                     state.active, state.frequencyHz, state.gainDb);
        return false;
    }

    controller->setBandFrequency(created, 1500.0f);
    controller->setBandGain(created, 4.0f);
    controller->setBandQ(created, 2.5f);
    controller->setBandShape(created, strata::TPTShape::highShelf);
    controller->setBandSlope(created, 24);
    controller->setBandDynamicRange(created, -6.0f);
    state = provider->getVisualBandState(created);

    if (std::abs(state.frequencyHz - 1500.0f) > 0.5f
        || std::abs(state.gainDb - 4.0f) > 0.01f
        || std::abs(state.q - 2.5f) > 0.01f
        || state.shape != strata::TPTShape::highShelf
        || state.slopeDbPerOctave != 24
        || std::abs(state.dynamicRangeDb + 6.0f) > 0.01f)
    {
        std::fprintf(stderr,
                     "interaction: edited state f=%.3f g=%.3f q=%.3f shape=%d slope=%d range=%.3f\n",
                     state.frequencyHz, state.gainDb, state.q, static_cast<int>(state.shape),
                     state.slopeDbPerOctave, state.dynamicRangeDb);
        return false;
    }

    analyserProvider->getSpectrumAnalyser().prepare(sampleRate);
    strata::SpectrumDisplayComponent display(analyserProvider->getSpectrumAnalyser(), *provider, controller);
    display.setSize(1100, 600);
    const auto plotBounds = display.getPlotBounds();
    const auto bandCentre = juce::Point<float>(
        strata::SpectrumDisplayComponent::frequencyToX(1500.0f, plotBounds),
        strata::SpectrumDisplayComponent::decibelsToY(4.0f, plotBounds));

    if (display.hitTestBand(bandCentre) != created)
    {
        std::fprintf(stderr, "interaction: blob hit test missed created band\n");
        return false;
    }

    if (display.hitTestBand(plotBounds.getBottomRight() - juce::Point<float>(2.0f, 2.0f)) != -1)
    {
        std::fprintf(stderr, "interaction: empty display hit a band\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);

    if (region < 0)
    {
        std::fprintf(stderr, "interaction: failed to create region band\n");
        return false;
    }

    auto regionState = provider->getVisualBandState(region);

    if (! regionState.active || ! regionState.isRegion
        || std::abs(regionState.lowFrequencyHz - 100.0f) > 1.0f
        || std::abs(regionState.highFrequencyHz - 1000.0f) > 1.0f)
    {
        std::fprintf(stderr, "interaction: region state incorrect\n");
        return false;
    }

    controller->setBandRegionFrequencies(region, 200.0f, 1600.0f);
    regionState = provider->getVisualBandState(region);

    if (std::abs(regionState.lowFrequencyHz - 200.0f) > 1.0f
        || std::abs(regionState.highFrequencyHz - 1600.0f) > 1.0f)
    {
        std::fprintf(stderr, "interaction: region edge edit did not reach processor\n");
        return false;
    }

    controller->deleteBand(created);
    state = provider->getVisualBandState(created);

    if (state.active)
    {
        std::fprintf(stderr, "interaction: deleted band remained active\n");
        return false;
    }

    return true;
}



bool testControlStrip()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "control-strip: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr)
    {
        std::fprintf(stderr, "control-strip: processor does not expose UI interfaces\n");
        return false;
    }

    strata::ControlStripComponent strip(*provider, *controller);
    strip.setSize(900, strata::ControlStripComponent::preferredHeight);
    strip.refresh();

    controller->selectBand(0);
    strip.gainControl().setValue(4.0, juce::sendNotificationSync);

    if (std::abs(provider->getVisualBandState(0).gainDb - 4.0f) > 0.02f)
    {
        std::fprintf(stderr, "control-strip: gain edit did not reach processor (%.4f)\n",
                     provider->getVisualBandState(0).gainDb);
        return false;
    }

    controller->setBandGain(0, -2.0f);
    strip.refresh();

    if (std::abs(strip.gainControl().getValue() + 2.0) > 0.02)
    {
        std::fprintf(stderr, "control-strip: processor edit did not reach strip (%.4f)\n",
                     strip.gainControl().getValue());
        return false;
    }

    const auto second = controller->createPointBand(2000.0f, -3.0f);

    if (second < 0)
    {
        std::fprintf(stderr, "control-strip: failed to create second band\n");
        return false;
    }

    controller->setBandGain(0, 0.0f);
    controller->selectBand(second);
    controller->toggleBandSelection(0);

    if (! controller->isBandSelected(0) || ! controller->isBandSelected(second))
    {
        std::fprintf(stderr, "control-strip: multi-selection state incorrect\n");
        return false;
    }

    strip.refresh();
    strip.gainControl().setValue(2.0, juce::sendNotificationSync);

    const auto firstGain = provider->getVisualBandState(0).gainDb;
    const auto secondGain = provider->getVisualBandState(second).gainDb;

    if (std::abs(firstGain - 2.0f) > 0.03f || std::abs(secondGain + 1.0f) > 0.03f)
    {
        std::fprintf(stderr,
                     "control-strip: relative multi-edit produced %.3f and %.3f, expected 2 and -1\n",
                     firstGain, secondGain);
        return false;
    }

    strip.shapeControl().setSelectedItemIndex(static_cast<int>(strata::TPTShape::highShelf),
                                               juce::sendNotificationSync);

    if (provider->getVisualBandState(0).shape != strata::TPTShape::highShelf
        || provider->getVisualBandState(second).shape != strata::TPTShape::highShelf)
    {
        std::fprintf(stderr, "control-strip: shape edit did not apply to selection\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);
    controller->selectBand(region);
    strip.refresh();
    strip.dynamicsModeControl().setSelectedItemIndex(2, juce::sendNotificationSync);
    strip.thresholdControl().setValue(-18.0, juce::sendNotificationSync);
    const auto regionState = provider->getVisualBandState(region);

    if (regionState.dynamicsMode != 2 || std::abs(regionState.thresholdDb + 18.0f) > 0.05f)
    {
        std::fprintf(stderr, "control-strip: dynamics edit did not reach processor\n");
        return false;
    }

    strip.frequencyControl().setValue(200.0, juce::sendNotificationSync);
    strip.qControl().setValue(1600.0, juce::sendNotificationSync);
    const auto edgeState = provider->getVisualBandState(region);

    if (std::abs(edgeState.lowFrequencyHz - 200.0f) > 2.0f
        || std::abs(edgeState.highFrequencyHz - 1600.0f) > 10.0f)
    {
        std::fprintf(stderr, "control-strip: numeric edge edit produced %.1f..%.1f Hz\n",
                     edgeState.lowFrequencyHz, edgeState.highFrequencyHz);
        return false;
    }

    controller->setBandDynamicsControl(region, "Threshold", -30.0f);
    strip.refresh();

    if (std::abs(strip.thresholdControl().getValue() + 30.0) > 0.05)
    {
        std::fprintf(stderr, "control-strip: processor dynamics edit did not reach strip\n");
        return false;
    }

    juce::Image image(juce::Image::ARGB, 900, strata::ControlStripComponent::preferredHeight, true);
    juce::Graphics graphics(image);
    strip.paintEntireComponent(graphics, true);

    if (image.getPixelAt(450, 60).getAlpha() == 0)
    {
        std::fprintf(stderr, "control-strip: component did not paint\n");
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
    { "band-lifecycle", testBandLifecycle },
    { "tpt-bell", testTptBell },
    { "tpt-shapes", testTptShapes },
    { "one-band-eq", testOneBandEq },
    { "processor-shapes", testProcessorShapes },
    { "zipper", testZipper },
    { "analyser", testAnalyser },
    { "region-comp", testRegionComp },
    { "dyneq-region", testDynEqRegion },
    { "untouched-passthrough", testUntouchedPassthrough },
    { "lr-reconstruction", testLrReconstruction },
    { "detector", testDetector },
    { "ms-routing", testMSRouting },
    { "latency", testLatency },
    { "auto-release", testAutoRelease },
    { "gain-computer", testGainComputer },
    { "display-smoke", testDisplaySmoke },
    { "interaction", testInteractionModel },
    { "control-strip", testControlStrip },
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
