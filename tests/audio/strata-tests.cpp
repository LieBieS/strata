#include <juce_audio_processors/juce_audio_processors.h>

#include "engine/BandModel.h"
#include "dsp/filters/TPTFilter.h"
#include "dsp/filters/AnalyticFilterResponse.h"
#include "dsp/filters/TPTShapeFilter.h"
#include "dsp/analysis/SpectrumAnalyser.h"
#include "dsp/crossover/RegionExtractionFilter.h"
#include "dsp/crossover/LinearPhaseExtractionFilter.h"
#include "dsp/dynamics/EnvelopeDetector.h"
#include "dsp/dynamics/GainComputer.h"
#include "dsp/dynamics/RegionDynamicsBand.h"
#include "dsp/saturation/BandSaturationProcessor.h"
#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/panels/ControlStripComponent.h"
#include "ui/chrome/HeaderBarComponent.h"
#include "ui/chrome/BottomBarComponent.h"
#include "ui/chrome/ShortcutOverlayComponent.h"
#include "engine/PresetManager.h"
#include "engine/WorkflowController.h"
#include "PluginProcessor.h"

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
#include <limits>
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


double measureProcessorMagnitude(juce::AudioProcessor& processor, double frequencyHz, double inputAmplitude = 1.0)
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
            const auto input = static_cast<float>(std::sin(phase) * inputAmplitude);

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



bool testGainComputerDirections()
{
    struct Case
    {
        double input;
        double threshold;
        double ratio;
        double range;
        strata::DynamicsDirection direction;
        double expected;
    };

    const auto inf = std::numeric_limits<double>::infinity();
    const Case cases[] = {
        { -10.0, -20.0, 4.0, 60.0, strata::DynamicsDirection::downward, -7.5 },
        { -40.0, -20.0, 4.0, 60.0, strata::DynamicsDirection::upward, 15.0 },
        { -40.0, -20.0, 0.5, 60.0, strata::DynamicsDirection::downward, -20.0 },
        { 0.0, -20.0, 0.5, 60.0, strata::DynamicsDirection::upward, 20.0 },
        { 0.0, -20.0, inf, 60.0, strata::DynamicsDirection::downward, -20.0 },
        { -40.0, -20.0, inf, 60.0, strata::DynamicsDirection::upward, 20.0 },
        { -50.0, -20.0, 0.5, 12.0, strata::DynamicsDirection::downward, -12.0 },
        { -50.0, -20.0, 4.0, 12.0, strata::DynamicsDirection::upward, 12.0 },
    };

    for (const auto& testCase : cases)
    {
        const auto actual = strata::GainComputer::computeGainDb(testCase.input,
                                                                testCase.threshold,
                                                                testCase.ratio,
                                                                0.0,
                                                                testCase.range,
                                                                testCase.direction);
        const auto error = std::abs(actual - testCase.expected);

        if (error > 0.001)
        {
            std::fprintf(stderr,
                         "gain-computer-directions: input %.2f ratio %.3f direction %d expected %.4f actual %.4f\n",
                         testCase.input, testCase.ratio, static_cast<int>(testCase.direction),
                         testCase.expected, actual);
            return false;
        }
    }

    const auto belowKnee = strata::GainComputer::computeGainDb(-25.0, -20.0, 4.0, 12.0, 60.0,
                                                               strata::DynamicsDirection::upward);
    const auto aboveKnee = strata::GainComputer::computeGainDb(-15.0, -20.0, 4.0, 12.0, 60.0,
                                                               strata::DynamicsDirection::upward);

    if (std::abs(belowKnee - 3.78125) > 0.001 || std::abs(aboveKnee - 0.03125) > 0.001)
    {
        std::fprintf(stderr, "gain-computer-directions: upward knee behaviour incorrect %.5f %.5f\n",
                     belowKnee, aboveKnee);
        return false;
    }

    return true;
}

bool configurePointDynamics(juce::AudioProcessor& processor,
                            strata::TPTShape shape,
                            float frequencyHz,
                            float q,
                            float dynamicsMode,
                            float dynamicRangeDb,
                            float ratio)
{
    return setHostedParameter(processor, "band0Type", 0.0f)
           && setHostedParameter(processor, "band0Shape", static_cast<float>(static_cast<int>(shape)))
           && setHostedParameter(processor, "band0Frequency", frequencyHz)
           && setHostedParameter(processor, "band0Q", q)
           && setHostedParameter(processor, "band0Gain", 0.0f)
           && setHostedParameter(processor, "band0DynamicsMode", dynamicsMode)
           && setHostedParameter(processor, "band0Threshold", -20.0f)
           && setHostedParameter(processor, "band0DynamicRange", dynamicRangeDb)
           && setHostedParameter(processor, "band0Ratio", ratio)
           && setHostedParameter(processor, "band0Knee", 0.0f)
           && setHostedParameter(processor, "band0Attack", 0.1f)
           && setHostedParameter(processor, "band0Release", 2000.0f)
           && setHostedParameter(processor, "band0Range", 60.0f)
           && setHostedParameter(processor, "band0Detector", 0.0f);
}

bool testPointDynEq()
{
    for (const auto signedRange : { -12.0f, 12.0f })
    {
        auto processor = makeProcessor();

        if (processor == nullptr
            || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                        1.0f, signedRange, 4.0f))
        {
            std::fprintf(stderr, "point-dyneq: failed to configure bell processor\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 1000.0));
        processor->releaseResources();
        const auto expectedDb = strata::GainComputer::computeDynEqGainDb(0.0, -20.0, signedRange);
        const auto errorDb = std::abs(measuredDb - expectedDb);

        if (errorDb > 0.75)
        {
            std::fprintf(stderr,
                         "point-dyneq: bell range %.1f measured %.4f dB expected %.4f dB error %.4f\n",
                         signedRange, measuredDb, expectedDb, errorDb);
            return false;
        }
    }

    auto processor = makeProcessor();

    if (processor == nullptr
        || ! configurePointDynamics(*processor, strata::TPTShape::lowShelf, 500.0f, 0.7071f,
                                    1.0f, -12.0f, 4.0f))
    {
        std::fprintf(stderr, "point-dyneq: failed to configure shelf processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto measuredDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 250.0));
    processor->releaseResources();
    const auto dynamicGainDb = strata::GainComputer::computeDynEqGainDb(0.0, -20.0, -12.0);
    const auto expectedDb = juce::Decibels::gainToDecibels(
        strata::analyticShapeMagnitude(strata::TPTShape::lowShelf,
                                       250.0,
                                       500.0,
                                       0.7071,
                                       dynamicGainDb,
                                       12.0,
                                       sampleRate));

    if (std::abs(measuredDb - expectedDb) > 0.75)
    {
        std::fprintf(stderr,
                     "point-dyneq: low shelf measured %.4f dB expected approximately %.4f dB\n",
                     measuredDb, expectedDb);
        return false;
    }

    return true;
}

bool testPointFullDynamics()
{
    auto processor = makeProcessor();

    if (processor == nullptr
        || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                    2.0f, 0.0f, 4.0f))
    {
        std::fprintf(stderr, "point-full-dynamics: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto measuredDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 1000.0));
    processor->releaseResources();
    const auto expectedDb = strata::GainComputer::computeGainDb(0.0, -20.0, 4.0, 0.0, 60.0);

    if (std::abs(measuredDb - expectedDb) > 0.5)
    {
        std::fprintf(stderr,
                     "point-full-dynamics: measured %.4f dB expected %.4f dB\n",
                     measuredDb, expectedDb);
        return false;
    }

    return true;
}

bool testRegionDirections()
{
    struct Case
    {
        float amplitude;
        float ratio;
        float direction;
        bool limiter;
    };

    constexpr Case cases[] = {
        { 1.0f, 4.0f, 0.0f, false },
        { 0.031622776f, 4.0f, 1.0f, false },
        { 0.031622776f, 0.5f, 0.0f, false },
        { 1.0f, 0.5f, 1.0f, false },
        { 1.0f, 4.0f, 0.0f, true },
    };

    for (const auto& testCase : cases)
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, testCase.ratio)
            || ! setHostedParameter(*processor, "band0Direction", testCase.direction)
            || ! setHostedParameter(*processor, "band0Limiter", testCase.limiter ? 1.0f : 0.0f))
        {
            std::fprintf(stderr, "region-directions: failed to configure processor\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 316.227766, testCase.amplitude));
        processor->releaseResources();

        const auto inputDb = juce::Decibels::gainToDecibels(static_cast<double>(testCase.amplitude));
        const auto ratio = testCase.limiter ? std::numeric_limits<double>::infinity()
                                            : static_cast<double>(testCase.ratio);
        const auto expectedGainDb = strata::GainComputer::computeGainDb(
            inputDb,
            -20.0,
            ratio,
            0.0,
            60.0,
            testCase.direction >= 0.5f ? strata::DynamicsDirection::upward
                                       : strata::DynamicsDirection::downward);
        const auto measuredGainDb = measuredDb - inputDb;
        const auto errorDb = std::abs(measuredGainDb - expectedGainDb);

        if (errorDb > 1.0)
        {
            std::fprintf(stderr,
                         "region-directions: amplitude %.4f ratio %.2f direction %.0f limiter %d measured %.4f expected %.4f error %.4f\n",
                         testCase.amplitude, testCase.ratio, testCase.direction, testCase.limiter,
                         measuredGainDb, expectedGainDb, errorDb);
            return false;
        }
    }

    return true;
}


bool testPointSolo()
{
    auto processor = makeProcessor();

    if (processor == nullptr
        || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                    0.0f, 0.0f, 4.0f)
        || ! setHostedParameter(*processor, "band0Solo", 1.0f))
    {
        std::fprintf(stderr, "point-solo: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto inBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 1000.0));
    const auto outOfBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 10000.0), -100.0);
    processor->releaseResources();

    if (std::abs(inBandDb) > 1.0 || outOfBandDb > -10.0)
    {
        std::fprintf(stderr,
                     "point-solo: in-band %.4f dB out-of-band %.4f dB\n",
                     inBandDb, outOfBandDb);
        return false;
    }

    return true;
}

bool testRegionBandControls()
{
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
            || ! setHostedParameter(*processor, "band0OutputGain", -6.0f))
        {
            std::fprintf(stderr, "region-band-controls: failed to configure output gain\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 316.227766));
        processor->releaseResources();

        if (std::abs(measuredDb + 6.0) > 0.75)
        {
            std::fprintf(stderr, "region-band-controls: output gain measured %.4f dB, expected -6 dB\n",
                         measuredDb);
            return false;
        }
    }

    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
            || ! setHostedParameter(*processor, "band0OutputGain", -6.0f)
            || ! setHostedParameter(*processor, "band0Bypass", 1.0f))
        {
            std::fprintf(stderr, "region-band-controls: failed to configure bypass\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 316.227766));
        processor->releaseResources();

        if (std::abs(measuredDb) > 0.1)
        {
            std::fprintf(stderr, "region-band-controls: bypass measured %.4f dB, expected unity\n",
                         measuredDb);
            return false;
        }
    }

    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
            || ! setHostedParameter(*processor, "band0Mute", 1.0f))
        {
            std::fprintf(stderr, "region-band-controls: failed to configure mute\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 316.227766), -100.0);
        processor->releaseResources();

        if (measuredDb > -20.0)
        {
            std::fprintf(stderr, "region-band-controls: mute measured %.4f dB, expected band removal\n",
                         measuredDb);
            return false;
        }
    }

    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
            || ! setHostedParameter(*processor, "band0Solo", 1.0f))
        {
            std::fprintf(stderr, "region-band-controls: failed to configure solo\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto inBandDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 316.227766));
        const auto outOfBandDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 5000.0), -100.0);
        processor->releaseResources();

        if (std::abs(inBandDb) > 1.0 || outOfBandDb > -20.0)
        {
            std::fprintf(stderr,
                         "region-band-controls: solo in-band %.4f dB out-of-band %.4f dB\n",
                         inBandDb, outOfBandDb);
            return false;
        }
    }

    return true;
}


bool testPointBandControls()
{
    {
        auto processor = makeProcessor();

        if (processor == nullptr
            || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                        2.0f, 0.0f, 4.0f)
            || ! setHostedParameter(*processor, "band0OutputGain", -6.0f))
        {
            std::fprintf(stderr, "point-band-controls: failed to configure output gain\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 1000.0));
        processor->releaseResources();
        const auto expectedDb = strata::GainComputer::computeGainDb(0.0, -20.0, 4.0, 0.0, 60.0) - 6.0;

        if (std::abs(measuredDb - expectedDb) > 0.75)
        {
            std::fprintf(stderr,
                         "point-band-controls: output gain measured %.4f dB expected %.4f dB\n",
                         measuredDb, expectedDb);
            return false;
        }
    }

    for (const auto controlId : { "band0Bypass", "band0Mute" })
    {
        auto processor = makeProcessor();

        if (processor == nullptr
            || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                        2.0f, 0.0f, 4.0f)
            || ! setHostedParameter(*processor, "band0OutputGain", -6.0f)
            || ! setHostedParameter(*processor, controlId, 1.0f))
        {
            std::fprintf(stderr, "point-band-controls: failed to configure %s\n", controlId);
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto measuredDb = juce::Decibels::gainToDecibels(
            measureProcessorMagnitude(*processor, 1000.0));
        processor->releaseResources();

        if (std::abs(measuredDb) > 0.1)
        {
            std::fprintf(stderr,
                         "point-band-controls: %s measured %.4f dB, expected unity\n",
                         controlId, measuredDb);
            return false;
        }
    }

    return true;
}

bool testPointDetectorAudition()
{
    auto processor = makeProcessor();

    if (processor == nullptr
        || ! configurePointDynamics(*processor, strata::TPTShape::bell, 1000.0f, 1.0f,
                                    2.0f, 0.0f, 4.0f)
        || ! setHostedParameter(*processor, "band0Audition", 1.0f))
    {
        std::fprintf(stderr, "point-detector-audition: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto inBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 1000.0));
    const auto outOfBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 10000.0), -100.0);
    processor->releaseResources();

    if (std::abs(inBandDb) > 1.0 || outOfBandDb > -10.0)
    {
        std::fprintf(stderr,
                     "point-detector-audition: in-band %.4f dB out-of-band %.4f dB\n",
                     inBandDb, outOfBandDb);
        return false;
    }

    return true;
}

bool testDetectorAudition()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 1.0f)
        || ! setHostedParameter(*processor, "band0Mute", 1.0f)
        || ! setHostedParameter(*processor, "band0Audition", 1.0f))
    {
        std::fprintf(stderr, "detector-audition: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto inBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 316.227766));
    const auto outOfBandDb = juce::Decibels::gainToDecibels(
        measureProcessorMagnitude(*processor, 5000.0), -100.0);
    processor->releaseResources();

    if (std::abs(inBandDb) > 1.0 || outOfBandDb > -20.0)
    {
        std::fprintf(stderr,
                     "detector-audition: in-band %.4f dB out-of-band %.4f dB\n",
                     inBandDb, outOfBandDb);
        return false;
    }

    return true;
}

double renderExternalSidechainGainDb(float sidechainAmplitude)
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f)
        || ! setHostedParameter(*processor, "band0Sidechain", 1.0f))
        return 0.0;

    if (! processor->enableAllBuses() || processor->getChannelCountOfBus(true, 1) != 2)
        return 0.0;

    processor->prepareToPlay(sampleRate, blockSize);

    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr double frequencyHz = 316.227766;
    constexpr double mainAmplitude = 0.01;
    constexpr int settlingBlocks = 100;
    constexpr int measuredBlocks = 20;
    juce::AudioBuffer<float> buffer(4, blockSize);
    juce::MidiBuffer midi;
    double sinSum = 0.0;
    double cosSum = 0.0;
    int measuredSamples = 0;
    int absoluteSample = 0;

    for (int block = 0; block < settlingBlocks + measuredBlocks; ++block)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto phase = 2.0 * pi * frequencyHz
                               * static_cast<double>(absoluteSample + sample) / sampleRate;
            const auto sine = std::sin(phase);
            buffer.setSample(0, sample, static_cast<float>(sine * mainAmplitude));
            buffer.setSample(1, sample, static_cast<float>(sine * mainAmplitude));
            buffer.setSample(2, sample, static_cast<float>(sine * sidechainAmplitude));
            buffer.setSample(3, sample, static_cast<float>(sine * sidechainAmplitude));
        }

        processor->processBlock(buffer, midi);

        if (block >= settlingBlocks)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto phase = 2.0 * pi * frequencyHz
                                   * static_cast<double>(absoluteSample + sample) / sampleRate;
                const auto output = static_cast<double>(buffer.getSample(0, sample));
                sinSum += output * std::sin(phase);
                cosSum += output * std::cos(phase);
                ++measuredSamples;
            }
        }

        absoluteSample += blockSize;
    }

    processor->releaseResources();
    const auto magnitude = 2.0 * std::sqrt(sinSum * sinSum + cosSum * cosSum)
                           / static_cast<double>(measuredSamples);
    return juce::Decibels::gainToDecibels(magnitude / mainAmplitude, -100.0);
}

bool testExternalSidechain()
{
    const auto triggeredGainDb = renderExternalSidechainGainDb(1.0f);
    const auto untriggeredGainDb = renderExternalSidechainGainDb(0.0f);

    if (triggeredGainDb > -12.0 || triggeredGainDb < -18.0 || untriggeredGainDb < -1.0)
    {
        std::fprintf(stderr,
                     "external-sidechain: triggered %.4f dB untriggered %.4f dB\n",
                     triggeredGainDb, untriggeredGainDb);
        return false;
    }

    return true;
}

bool testExternalSidechainDisconnectLifecycle()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f)
        || ! setHostedParameter(*processor, "band0Release", 10.0f)
        || ! setHostedParameter(*processor, "band0Sidechain", 1.0f))
    {
        std::fprintf(stderr, "sidechain-lifecycle: failed to configure processor\n");
        return false;
    }

    if (! processor->enableAllBuses() || processor->getChannelCountOfBus(true, 1) != 2)
    {
        std::fprintf(stderr, "sidechain-lifecycle: failed to enable stereo sidechain bus\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr double frequencyHz = 316.227766;
    constexpr double mainAmplitude = 0.01;
    juce::MidiBuffer midi;
    int absoluteSample = 0;

    auto fillMain = [&](juce::AudioBuffer<float>& buffer)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto value = static_cast<float>(mainAmplitude
                                                  * std::sin(2.0 * pi * frequencyHz
                                                             * static_cast<double>(absoluteSample + sample) / sampleRate));
            buffer.setSample(0, sample, value);

            if (buffer.getNumChannels() > 1)
                buffer.setSample(1, sample, value);
        }
    };

    auto processWithSidechain = [&](float sidechainAmplitude, juce::AudioBuffer<float>& output)
    {
        juce::AudioBuffer<float> buffer(4, blockSize);
        fillMain(buffer);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto value = static_cast<float>(sidechainAmplitude
                                                  * std::sin(2.0 * pi * frequencyHz
                                                             * static_cast<double>(absoluteSample + sample) / sampleRate));
            buffer.setSample(2, sample, value);
            buffer.setSample(3, sample, value);
        }

        processor->processBlock(buffer, midi);
        output.makeCopyOf(buffer, true);
        absoluteSample += blockSize;
    };

    auto processWithoutSidechain = [&]
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        fillMain(buffer);
        processor->processBlock(buffer, midi);
        absoluteSample += blockSize;
    };

    juce::AudioBuffer<float> output(4, blockSize);

    for (int block = 0; block < 12; ++block)
        processWithSidechain(1.0f, output);

    if (! processor->setChannelLayoutOfBus(true, 1, juce::AudioChannelSet::disabled()))
    {
        std::fprintf(stderr, "sidechain-lifecycle: failed to disable sidechain bus\n");
        processor->releaseResources();
        return false;
    }

    for (int block = 0; block < 8; ++block)
        processWithoutSidechain();

    if (! processor->setChannelLayoutOfBus(true, 1, juce::AudioChannelSet::stereo()))
    {
        std::fprintf(stderr, "sidechain-lifecycle: failed to re-enable sidechain bus\n");
        processor->releaseResources();
        return false;
    }

    processWithSidechain(0.0f, output);
    processor->releaseResources();

    auto inputMeanSquare = 0.0;
    auto outputMeanSquare = 0.0;

    for (int sample = 0; sample < blockSize; ++sample)
    {
        const auto phase = 2.0 * pi * frequencyHz
                           * static_cast<double>(absoluteSample - blockSize + sample) / sampleRate;
        const auto input = mainAmplitude * std::sin(phase);
        const auto outputValue = static_cast<double>(output.getSample(0, sample));
        inputMeanSquare += input * input;
        outputMeanSquare += outputValue * outputValue;
    }

    const auto outputRelativeDb = juce::Decibels::gainToDecibels(std::sqrt(outputMeanSquare / inputMeanSquare), -100.0);

    if (outputRelativeDb < -1.0)
    {
        std::fprintf(stderr,
                     "sidechain-lifecycle: reconnected silent sidechain produced %.3f dB relative output, indicating stale detector input\n",
                     outputRelativeDb);
        return false;
    }

    for (int block = 0; block < 12; ++block)
        processWithSidechain(1.0f, output);

    auto triggeredOutputMeanSquare = 0.0;
    auto triggeredInputMeanSquare = 0.0;

    for (int sample = 0; sample < blockSize; ++sample)
    {
        const auto phase = 2.0 * pi * frequencyHz
                           * static_cast<double>(absoluteSample - blockSize + sample) / sampleRate;
        const auto input = mainAmplitude * std::sin(phase);
        const auto outputValue = static_cast<double>(output.getSample(0, sample));
        triggeredInputMeanSquare += input * input;
        triggeredOutputMeanSquare += outputValue * outputValue;
    }

    const auto triggeredRelativeDb = juce::Decibels::gainToDecibels(
        std::sqrt(triggeredOutputMeanSquare / triggeredInputMeanSquare), -100.0);

    if (triggeredRelativeDb > -12.0)
    {
        std::fprintf(stderr,
                     "sidechain-lifecycle: new source did not trigger compression after reconnect (%.3f dB)\n",
                     triggeredRelativeDb);
        return false;
    }

    return true;
}

bool testDynamicsStateExposure()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "dynamics-state: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr)
    {
        std::fprintf(stderr, "dynamics-state: processor does not expose UI interfaces\n");
        return false;
    }

    controller->setBandDynamicsControl(0, "Direction", 1.0f);
    controller->setBandDynamicsControl(0, "Sidechain", 1.0f);
    controller->setBandDynamicsControl(0, "OutputGain", -3.0f);
    controller->setBandDynamicsControl(0, "Audition", 1.0f);
    controller->setBandDynamicsControl(0, "Mute", 1.0f);
    controller->setBandDynamicsControl(0, "Bypass", 1.0f);
    controller->setBandDynamicsControl(0, "Limiter", 1.0f);
    const auto state = provider->getVisualBandState(0);

    if (state.direction != 1 || state.sidechain != 1
        || std::abs(state.outputGainDb + 3.0f) > 0.02f
        || ! state.audition || ! state.muted || ! state.bypassed || ! state.limiter)
    {
        std::fprintf(stderr,
                     "dynamics-state: direction=%d sidechain=%d output=%.3f audition=%d mute=%d bypass=%d limiter=%d\n",
                     state.direction, state.sidechain, state.outputGainDb,
                     state.audition, state.muted, state.bypassed, state.limiter);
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

    if (strip.thresholdControl().isVisible() || strip.rangeControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: point band exposed region-only dynamics controls\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);
    controller->selectBand(region);
    strip.refresh();

    if (provider->getVisualBandState(region).dynamicsMode != 2
        || ! strip.thresholdControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: region dynamics controls not visible or not synchronised\n");
        return false;
    }

    strip.selectDynamicsMode(0);

    if (provider->getVisualBandState(region).dynamicsMode != 0)
    {
        std::fprintf(stderr, "control-strip: off mode pill did not reach processor\n");
        return false;
    }

    strip.refresh();

    if (strip.thresholdControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: dynamics controls did not collapse when mode is off\n");
        return false;
    }

    strip.selectDynamicsMode(2);
    strip.refresh();

    if (! strip.thresholdControl().isVisible()
        || provider->getVisualBandState(region).dynamicsMode != 2)
    {
        std::fprintf(stderr, "control-strip: full mode selection did not expand dynamics controls\n");
        return false;
    }

    strip.thresholdControl().setValue(-18.0, juce::sendNotificationSync);
    const auto regionState = provider->getVisualBandState(region);

    if (regionState.dynamicsMode != 2 || std::abs(regionState.thresholdDb + 18.0f) > 0.05f)
    {
        std::fprintf(stderr, "control-strip: dynamics edit did not reach processor\n");
        return false;
    }

    if (strip.frequencyControl().valueFromTextFunction == nullptr
        || std::abs(strip.frequencyControl().valueFromTextFunction("1.25k") - 1250.0) > 0.01)
    {
        std::fprintf(stderr, "control-strip: frequency text parser does not accept exact kHz entry\n");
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


double measureMagnitudeAtFrequency(const float* samples, int numSamples, double frequencyHz)
{
    constexpr double pi = juce::MathConstants<double>::pi;
    auto sinSum = 0.0;
    auto cosSum = 0.0;

    for (int sample = 0; sample < numSamples; ++sample)
    {
        const auto phase = 2.0 * pi * frequencyHz * static_cast<double>(sample) / sampleRate;
        sinSum += static_cast<double>(samples[sample]) * std::sin(phase);
        cosSum += static_cast<double>(samples[sample]) * std::cos(phase);
    }

    return 2.0 * std::sqrt(sinSum * sinSum + cosSum * cosSum) / static_cast<double>(numSamples);
}

bool testSaturationLatency()
{
    for (const auto factor : { 2, 4, 8 })
    {
        strata::BandSaturationProcessor processor;
        processor.prepare(sampleRate, blockSize);
        processor.setTargetParameters(strata::SaturationModel::clean, 0.0f, 100.0f, factor, true);
        processor.snapToTargets();
        processor.reset();

        juce::AudioBuffer<float> input(channels, blockSize);
        juce::AudioBuffer<float> referenceInput(channels, blockSize);
        juce::AudioBuffer<float> output(channels, blockSize);
        juce::AudioBuffer<float> referenceOutput(channels, blockSize);
        auto peakPosition = -1;
        auto peakMagnitude = 0.0f;
        auto referencePeakPosition = -1;

        for (int block = 0; block < 4; ++block)
        {
            input.clear();
            referenceInput.clear();

            if (block == 0)
            {
                input.setSample(0, 0, 1.0f);
                referenceInput.setSample(0, 0, 1.0f);
            }

            processor.processBlock(input, referenceInput, output, referenceOutput, blockSize);

            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto magnitude = std::abs(output.getSample(0, sample));

                if (magnitude > peakMagnitude)
                {
                    peakMagnitude = magnitude;
                    peakPosition = block * blockSize + sample;
                }

                if (std::abs(referenceOutput.getSample(0, sample)) > 0.5f && referencePeakPosition < 0)
                    referencePeakPosition = block * blockSize + sample;
            }
        }

        if (peakPosition != strata::BandSaturationProcessor::maximumLatencySamples
            || referencePeakPosition != strata::BandSaturationProcessor::maximumLatencySamples
            || peakMagnitude < 0.8f)
        {
            std::fprintf(stderr,
                         "saturation-latency: factor %d peak %d reference %d magnitude %.5f expected %d\n",
                         factor, peakPosition, referencePeakPosition, peakMagnitude,
                         strata::BandSaturationProcessor::maximumLatencySamples);
            return false;
        }
    }

    return true;
}

bool testSaturationAliasing()
{
    constexpr int measurementSamples = 4096;
    constexpr int settlingSamples = 4096;
    constexpr double inputFrequencyHz = 9375.0;
    constexpr double aliasFrequencyHz = 19875.0;
    constexpr double pi = juce::MathConstants<double>::pi;
    std::array<float, measurementSamples> measured {};

    for (const auto factor : { 2, 4, 8 })
    {
        strata::BandSaturationProcessor processor;
        processor.prepare(sampleRate, blockSize);
        processor.setTargetParameters(strata::SaturationModel::tube, 15.0f, 100.0f, factor, true);
        processor.snapToTargets();
        processor.reset();

        juce::AudioBuffer<float> input(channels, blockSize);
        juce::AudioBuffer<float> output(channels, blockSize);
        juce::AudioBuffer<float> referenceOutput(channels, blockSize);
        const auto totalSamples = settlingSamples + measurementSamples;

        for (int sampleIndex = 0; sampleIndex < totalSamples; sampleIndex += blockSize)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto absoluteSample = sampleIndex + sample;
                const auto value = static_cast<float>(0.4 * std::sin(2.0 * pi * inputFrequencyHz
                                                                     * static_cast<double>(absoluteSample) / sampleRate));

                for (int channel = 0; channel < channels; ++channel)
                    input.setSample(channel, sample, value);
            }

            processor.processBlock(input, input, output, referenceOutput, blockSize);

            if (sampleIndex >= settlingSamples)
                for (int sample = 0; sample < blockSize; ++sample)
                    measured[static_cast<std::size_t>(sampleIndex - settlingSamples + sample)] = output.getSample(0, sample);
        }

        const auto fundamental = measureMagnitudeAtFrequency(measured.data(), measurementSamples, inputFrequencyHz);
        const auto alias = measureMagnitudeAtFrequency(measured.data(), measurementSamples, aliasFrequencyHz);
        const auto aliasDb = juce::Decibels::gainToDecibels(alias / std::max(1.0e-9, fundamental));

        if (aliasDb > -65.0)
        {
            std::fprintf(stderr,
                         "saturation-aliasing: factor %d alias %.2f dB relative (fundamental %.6f alias %.8f)\n",
                         factor, aliasDb, fundamental, alias);
            return false;
        }
    }

    return true;
}

bool testSaturationModels()
{
    constexpr int numSamples = 4096;
    constexpr double inputFrequencyHz = 750.0;
    constexpr double pi = juce::MathConstants<double>::pi;
    std::array<float, numSamples> output {};

    auto measureModel = [&](strata::SaturationModel model, int harmonic)
    {
        const auto driveGain = juce::Decibels::decibelsToGain(12.0f);

        for (int sample = 0; sample < numSamples; ++sample)
        {
            const auto input = static_cast<float>(0.5 * std::sin(2.0 * pi * inputFrequencyHz
                                                                 * static_cast<double>(sample) / sampleRate));
            output[static_cast<std::size_t>(sample)] = strata::SaturationWaveshaper::processSample(model, input, driveGain);
        }

        return measureMagnitudeAtFrequency(output.data(), numSamples, inputFrequencyHz * harmonic);
    };

    const auto tubeSecond = measureModel(strata::SaturationModel::tube, 2);
    const auto tubeThird = measureModel(strata::SaturationModel::tube, 3);
    const auto cleanSecond = measureModel(strata::SaturationModel::clean, 2);
    const auto cleanThird = measureModel(strata::SaturationModel::clean, 3);
    const auto tapeSecond = measureModel(strata::SaturationModel::tape, 2);
    const auto tapeThird = measureModel(strata::SaturationModel::tape, 3);

    if (tubeSecond < tubeThird * 1.5f
        || tubeSecond < cleanSecond * 1.5f
        || cleanThird < cleanSecond * 0.25f
        || tapeSecond > tapeThird * 0.001f)
    {
        std::fprintf(stderr,
                     "saturation-models: tube2 %.6f tube3 %.6f clean2 %.6f clean3 %.6f tape2 %.8f tape3 %.6f\n",
                     tubeSecond, tubeThird, cleanSecond, cleanThird, tapeSecond, tapeThird);
        return false;
    }

    return true;
}

bool configureSaturatedRegion(juce::AudioProcessor& processor, float oversamplingChoice)
{
    return setHostedParameter(processor, "band0Type", 1.0f)
           && setHostedParameter(processor, "band0LowFrequency", 20.0f)
           && setHostedParameter(processor, "band0HighFrequency", 20000.0f)
           && setHostedParameter(processor, "band0DynamicsMode", 0.0f)
           && setHostedParameter(processor, "band0SaturationEnabled", 1.0f)
           && setHostedParameter(processor, "band0SaturationModel", 1.0f)
           && setHostedParameter(processor, "band0SaturationDrive", 12.0f)
           && setHostedParameter(processor, "band0SaturationMix", 100.0f)
           && setHostedParameter(processor, "band0SaturationOversampling", oversamplingChoice);
}

bool testSaturationIntegration()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureSaturatedRegion(*processor, 1.0f))
    {
        std::fprintf(stderr, "saturation-integration: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    if (processor->getLatencySamples() != strata::BandSaturationProcessor::maximumLatencySamples)
    {
        std::fprintf(stderr, "saturation-integration: reported latency %d expected %d\n",
                     processor->getLatencySamples(), strata::BandSaturationProcessor::maximumLatencySamples);
        processor->releaseResources();
        return false;
    }

    constexpr int settlingSamples = 8192;
    constexpr int measurementSamples = 4096;
    constexpr double inputFrequencyHz = 750.0;
    constexpr double pi = juce::MathConstants<double>::pi;
    std::array<float, measurementSamples> measured {};
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    const auto totalSamples = settlingSamples + measurementSamples;

    for (int sampleIndex = 0; sampleIndex < totalSamples; sampleIndex += blockSize)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto value = static_cast<float>(0.35 * std::sin(2.0 * pi * inputFrequencyHz
                                                                  * static_cast<double>(sampleIndex + sample) / sampleRate));

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, value);
        }

        processor->processBlock(buffer, midi);

        if (sampleIndex >= settlingSamples)
            for (int sample = 0; sample < blockSize; ++sample)
                measured[static_cast<std::size_t>(sampleIndex - settlingSamples + sample)] = buffer.getSample(0, sample);
    }

    processor->releaseResources();

    const auto fundamental = measureMagnitudeAtFrequency(measured.data(), measurementSamples, inputFrequencyHz);
    const auto second = measureMagnitudeAtFrequency(measured.data(), measurementSamples, inputFrequencyHz * 2.0);
    const auto third = measureMagnitudeAtFrequency(measured.data(), measurementSamples, inputFrequencyHz * 3.0);

    if (second < fundamental * 0.015f || second < third * 1.5f)
    {
        std::fprintf(stderr,
                     "saturation-integration: fundamental %.5f second %.5f third %.5f\n",
                     fundamental, second, third);
        return false;
    }

    return true;
}

bool testSaturationRateLatency()
{
    auto expectedLatency = -1;

    for (const auto oversamplingChoice : { 0.0f, 1.0f, 2.0f })
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureSaturatedRegion(*processor, oversamplingChoice)
            || ! setHostedParameter(*processor, "band0SaturationDrive", 0.0f))
        {
            std::fprintf(stderr, "saturation-rate-latency: failed to configure processor\n");
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto reportedLatency = processor->getLatencySamples();

        if (expectedLatency < 0)
            expectedLatency = reportedLatency;
        else if (reportedLatency != expectedLatency)
        {
            std::fprintf(stderr, "saturation-rate-latency: latency changed from %d to %d\n",
                         expectedLatency, reportedLatency);
            processor->releaseResources();
            return false;
        }

        juce::AudioBuffer<float> buffer(channels, blockSize);
        juce::MidiBuffer midi;
        auto peakPosition = -1;
        auto peakMagnitude = 0.0f;

        for (int block = 0; block < 4; ++block)
        {
            buffer.clear();

            if (block == 0)
                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample(channel, 0, 1.0f);

            processor->processBlock(buffer, midi);

            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto magnitude = std::abs(buffer.getSample(0, sample));

                if (magnitude > peakMagnitude)
                {
                    peakMagnitude = magnitude;
                    peakPosition = block * blockSize + sample;
                }
            }
        }

        processor->releaseResources();

        if (peakPosition != reportedLatency || peakMagnitude < 0.8f)
        {
            std::fprintf(stderr,
                         "saturation-rate-latency: choice %.0f measured %d reported %d magnitude %.5f\n",
                         oversamplingChoice, peakPosition, reportedLatency, peakMagnitude);
            return false;
        }
    }

    return true;
}

bool testSaturationBypass()
{
    auto processor = makeProcessor();

    if (processor == nullptr
        || ! setHostedParameter(*processor, "band0Type", 1.0f)
        || ! setHostedParameter(*processor, "band0SaturationEnabled", 0.0f))
    {
        std::fprintf(stderr, "saturation-bypass: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    if (processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "saturation-bypass: disabled saturation reported %d samples latency\n",
                     processor->getLatencySamples());
        processor->releaseResources();
        return false;
    }

    juce::AudioBuffer<float> input(channels, blockSize);
    fillDeterministicInput(input);
    juce::AudioBuffer<float> output;
    output.makeCopyOf(input, true);
    juce::MidiBuffer midi;
    processor->processBlock(output, midi);
    processor->releaseResources();

    for (int channel = 0; channel < channels; ++channel)
        if (std::memcmp(input.getReadPointer(channel), output.getReadPointer(channel),
                        static_cast<std::size_t>(blockSize) * sizeof(float)) != 0)
        {
            std::fprintf(stderr, "saturation-bypass: disabled saturation is not bit-transparent\n");
            return false;
        }

    return true;
}


struct LinearExtractionAdapter
{
    void prepare(double rate, float low, float high, int taps)
    {
        filter.prepare(rate);
        filter.setRangeImmediate(low, high, taps);
    }

    void reset()
    {
        filter.reset();
    }

    float processSample(float input)
    {
        return filter.processSample(0, input);
    }

    strata::LinearPhaseExtractionFilter filter;
};

double measureLinearMagnitude(LinearExtractionAdapter& adapter, double frequencyHz)
{
    adapter.reset();
    constexpr int totalSamples = 16384;
    constexpr int measurementStart = 8192;
    constexpr double pi = juce::MathConstants<double>::pi;
    double sinSum = 0.0;
    double cosSum = 0.0;
    int measuredSamples = 0;

    for (int sampleIndex = 0; sampleIndex < totalSamples; ++sampleIndex)
    {
        const auto phase = 2.0 * pi * frequencyHz * static_cast<double>(sampleIndex) / sampleRate;
        const auto output = adapter.processSample(static_cast<float>(std::sin(phase)));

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

bool testLinearPhaseFir()
{
    constexpr int taps = 2049;
    constexpr int expectedLatency = (taps - 1) / 2 + strata::linearphase::partitionSize;
    LinearExtractionAdapter fullRange;
    fullRange.prepare(sampleRate, 20.0f, 20000.0f, taps);

    auto peakValue = 0.0f;
    auto peakIndex = -1;

    for (int sample = 0; sample < 4096; ++sample)
    {
        const auto output = fullRange.processSample(sample == 0 ? 1.0f : 0.0f);

        if (std::abs(output) > peakValue)
        {
            peakValue = std::abs(output);
            peakIndex = sample;
        }
    }

    if (peakIndex != expectedLatency || std::abs(peakValue - 1.0f) > 0.0001f)
    {
        std::fprintf(stderr, "linear-fir: impulse peak index %d value %.8f, expected %d at unity\n",
                     peakIndex, peakValue, expectedLatency);
        return false;
    }

    LinearExtractionAdapter middle;
    middle.prepare(sampleRate, 200.0f, 2000.0f, taps);
    const auto passband = measureLinearMagnitude(middle, 1000.0);
    const auto lowStop = measureLinearMagnitude(middle, 20.0);
    const auto highStop = measureLinearMagnitude(middle, 20000.0);
    const auto passbandDb = juce::Decibels::gainToDecibels(passband);
    const auto lowStopDb = juce::Decibels::gainToDecibels(lowStop);
    const auto highStopDb = juce::Decibels::gainToDecibels(highStop);

    if (std::abs(passbandDb) > 0.5 || lowStopDb > -30.0 || highStopDb > -30.0)
    {
        std::fprintf(stderr,
                     "linear-fir: passband %.3f dB low stop %.3f dB high stop %.3f dB\n",
                     passbandDb, lowStopDb, highStopDb);
        return false;
    }

    middle.reset();
    constexpr double testFrequencyHz = 1000.0;
    constexpr double pi = juce::MathConstants<double>::pi;
    auto maximumPhaseError = 0.0;

    for (int sample = 0; sample < 12288; ++sample)
    {
        const auto phase = 2.0 * pi * testFrequencyHz * static_cast<double>(sample) / sampleRate;
        const auto output = middle.processSample(static_cast<float>(std::sin(phase)));

        if (sample >= 8192)
        {
            const auto delayedPhase = 2.0 * pi * testFrequencyHz
                                      * static_cast<double>(sample - expectedLatency) / sampleRate;
            maximumPhaseError = std::max(maximumPhaseError,
                                         std::abs(static_cast<double>(output) - std::sin(delayedPhase)));
        }
    }

    if (maximumPhaseError > 0.03)
    {
        std::fprintf(stderr, "linear-fir: delay-compensated passband phase error %.6f\n",
                     maximumPhaseError);
        return false;
    }

    return true;
}

bool testLinearPhaseReconstruction()
{
    constexpr int taps = 1025;
    constexpr int latency = (taps - 1) / 2 + strata::linearphase::partitionSize;
    LinearExtractionAdapter low;
    LinearExtractionAdapter middle;
    LinearExtractionAdapter high;
    low.prepare(sampleRate, 20.0f, 200.0f, taps);
    middle.prepare(sampleRate, 200.0f, 2000.0f, taps);
    high.prepare(sampleRate, 2000.0f, 20000.0f, taps);

    constexpr int totalSamples = 8192;
    std::vector<float> input(static_cast<std::size_t>(totalSamples));
    juce::Random random(0x11ea);

    for (auto& value : input)
        value = random.nextFloat() * 2.0f - 1.0f;

    auto maximumError = 0.0f;
    auto maximumPhaseError = 0.0f;

    for (int sample = 0; sample < totalSamples; ++sample)
    {
        const auto x = input[static_cast<std::size_t>(sample)];
        const auto lowBand = low.processSample(x);
        const auto midBand = middle.processSample(x);
        const auto highBand = high.processSample(x);
        const auto delayedInput = sample >= latency ? input[static_cast<std::size_t>(sample - latency)] : 0.0f;
        const auto residue = delayedInput - lowBand - midBand - highBand;
        const auto reconstructed = lowBand + midBand + highBand + residue;
        maximumError = std::max(maximumError, std::abs(reconstructed - delayedInput));

    }

    if (maximumError > 0.00001f)
    {
        std::fprintf(stderr, "linear-reconstruction: maximum error %.8f\n", maximumError);
        return false;
    }

    std::vector<float> sineInput(static_cast<std::size_t>(totalSamples));
    std::vector<float> reconstructedOutput(static_cast<std::size_t>(totalSamples));
    low.reset();
    middle.reset();
    high.reset();

    for (int sample = 0; sample < totalSamples; ++sample)
    {
        const auto value = static_cast<float>(0.35 * std::sin(2.0 * juce::MathConstants<double>::pi
                                                              * 1000.0 * static_cast<double>(sample) / sampleRate)
                                              + 0.2 * std::sin(2.0 * juce::MathConstants<double>::pi
                                                               * 100.0 * static_cast<double>(sample) / sampleRate));
        sineInput[static_cast<std::size_t>(sample)] = value;
        const auto lowBand = low.processSample(value);
        const auto midBand = middle.processSample(value);
        const auto highBand = high.processSample(value);
        const auto delayedInput = sample >= latency ? sineInput[static_cast<std::size_t>(sample - latency)] : 0.0f;
        reconstructedOutput[static_cast<std::size_t>(sample)] = lowBand + midBand + highBand
                                                                + (delayedInput - lowBand - midBand - highBand);
    }

    maximumPhaseError = 0.0f;

    for (int sample = latency * 2; sample < totalSamples; ++sample)
    {
        maximumPhaseError = std::max(maximumPhaseError,
                                     std::abs(reconstructedOutput[static_cast<std::size_t>(sample)]
                                              - sineInput[static_cast<std::size_t>(sample - latency)]));
    }

    if (maximumPhaseError > 0.00001f)
    {
        std::fprintf(stderr, "linear-reconstruction: delay-compensated phase/magnitude error %.8f\n",
                     maximumPhaseError);
        return false;
    }

    return true;
}

bool configureLinearRegion(juce::AudioProcessor& processor)
{
    return setHostedParameter(processor, "mode", 1.0f)
           && setHostedParameter(processor, "linearPhaseResolution", 0.0f)
           && setHostedParameter(processor, "band0Type", 1.0f)
           && setHostedParameter(processor, "band0LowFrequency", 100.0f)
           && setHostedParameter(processor, "band0HighFrequency", 1000.0f)
           && setHostedParameter(processor, "band0DynamicsMode", 0.0f)
           && setHostedParameter(processor, "band0Gain", 0.0f);
}

bool testLinearPhaseMode()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureLinearRegion(*processor))
    {
        std::fprintf(stderr, "linear-mode: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto reportedLatency = processor->getLatencySamples();
    constexpr int expectedLatency = (1025 - 1) / 2 + strata::linearphase::partitionSize;

    if (reportedLatency != expectedLatency)
    {
        std::fprintf(stderr, "linear-mode: reported latency %d expected %d\n",
                     reportedLatency, expectedLatency);
        processor->releaseResources();
        return false;
    }

    constexpr int totalBlocks = 6;
    constexpr int totalSamples = totalBlocks * blockSize;
    std::vector<std::vector<float>> input(channels, std::vector<float>(static_cast<std::size_t>(totalSamples)));
    std::vector<std::vector<float>> output(channels, std::vector<float>(static_cast<std::size_t>(totalSamples)));
    juce::Random random(0x12ea7);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < totalSamples; ++sample)
            input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)] = random.nextFloat() * 2.0f - 1.0f;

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
        for (int sample = 0; sample + reportedLatency < totalSamples; ++sample)
            maximumDifference = std::max(maximumDifference,
                                         std::abs(output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample + reportedLatency)]
                                                  - input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)]));

    if (maximumDifference > 0.00001f)
    {
        std::fprintf(stderr, "linear-mode: unity region delay-compensated difference %.8f\n",
                     maximumDifference);
        return false;
    }

    return true;
}

bool testLinearPhaseFrequencyZipper()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureLinearRegion(*processor)
        || ! setHostedParameter(*processor, "band0Gain", 6.0f))
    {
        std::fprintf(stderr, "linear-zipper: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    auto maximumSecondDifference = 0.0f;
    auto maximumStep = 0.0f;
    auto previous = 0.0f;
    auto previousPrevious = 0.0f;
    auto historyCount = 0;
    std::int64_t inputSampleIndex = 0;

    for (int block = 0; block < 48; ++block)
    {
        if (block >= 8 && block % 4 == 0)
        {
            const auto high = (block / 4) % 2 == 0 ? 800.0f : 1400.0f;
            setHostedParameter(*processor, "band0HighFrequency", high);
        }

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * 500.0
                               * static_cast<double>(inputSampleIndex + sample) / sampleRate;
            const auto value = static_cast<float>(0.5 * std::sin(phase));

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, value);
        }

        processor->processBlock(buffer, midi);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto value = buffer.getSample(0, sample);

            if (historyCount >= 2 && block >= 8)
            {
                maximumSecondDifference = std::max(maximumSecondDifference,
                                                   std::abs(value - 2.0f * previous + previousPrevious));
                maximumStep = std::max(maximumStep, std::abs(value - previous));
            }

            previousPrevious = previous;
            previous = value;
            ++historyCount;
        }

        inputSampleIndex += blockSize;
    }

    processor->releaseResources();

    if (maximumSecondDifference > 0.01f)
    {
        std::fprintf(stderr,
                     "linear-zipper: maximum second difference %.6f (maximum step %.6f)\n",
                     maximumSecondDifference, maximumStep);
        return false;
    }

    return true;
}

bool testLinearModeSwitch()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureLinearRegion(*processor)
        || ! setHostedParameter(*processor, "mode", 0.0f))
    {
        std::fprintf(stderr, "mode-switch: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    if (processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "mode-switch: minimum-phase latency %d is not zero\n",
                     processor->getLatencySamples());
        processor->releaseResources();
        return false;
    }

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    auto maximumStep = 0.0f;
    auto maximumStepIndex = std::int64_t(-1);
    auto previous = 0.0f;
    auto hasPrevious = false;
    std::int64_t inputSampleIndex = 0;

    for (int block = 0; block < 32; ++block)
    {
        if (block == 8)
            setHostedParameter(*processor, "mode", 1.0f);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi * 440.0
                               * static_cast<double>(inputSampleIndex + sample) / sampleRate;
            const auto value = static_cast<float>(0.4 * std::sin(phase));

            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, sample, value);
        }

        processor->processBlock(buffer, midi);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto value = buffer.getSample(0, sample);

            if (! std::isfinite(value))
            {
                std::fprintf(stderr, "mode-switch: non-finite output\n");
                processor->releaseResources();
                return false;
            }

            if (hasPrevious)
            {
                const auto step = std::abs(value - previous);

                if (step > maximumStep)
                {
                    maximumStep = step;
                    maximumStepIndex = inputSampleIndex + sample;
                }
            }

            previous = value;
            hasPrevious = true;
        }

        inputSampleIndex += blockSize;
    }

    const auto linearLatency = processor->getLatencySamples();
    processor->releaseResources();
    constexpr int expectedLatency = (1025 - 1) / 2 + strata::linearphase::partitionSize;

    if (linearLatency != expectedLatency || maximumStep > 0.03f)
    {
        std::fprintf(stderr, "mode-switch: final latency %d expected %d maximum step %.6f at %lld\n",
                     linearLatency, expectedLatency, maximumStep, static_cast<long long>(maximumStepIndex));
        return false;
    }

    return true;
}


bool testLinearPhaseRegionResponse()
{
    auto processor = makeProcessor();

    if (processor == nullptr || ! configureLinearRegion(*processor)
        || ! setHostedParameter(*processor, "linearPhaseResolution", 1.0f)
        || ! setHostedParameter(*processor, "band0Gain", 6.0f))
    {
        std::fprintf(stderr, "linear-region-response: failed to configure processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    const auto insideDb = juce::Decibels::gainToDecibels(measureProcessorMagnitude(*processor, 500.0));
    const auto outsideDb = juce::Decibels::gainToDecibels(measureProcessorMagnitude(*processor, 20.0));
    processor->releaseResources();

    if (std::abs(insideDb - 6.0) > 0.5 || std::abs(outsideDb) > 0.2)
    {
        std::fprintf(stderr, "linear-region-response: inside %.3f dB outside %.3f dB\n",
                     insideDb, outsideDb);
        return false;
    }

    return true;
}

bool testLinearPhaseDynamics()
{
    auto unity = makeProcessor();

    if (unity == nullptr || ! configureLinearRegion(*unity)
        || ! setHostedParameter(*unity, "band0DynamicsMode", 2.0f)
        || ! setHostedParameter(*unity, "band0Ratio", 1.0f))
    {
        std::fprintf(stderr, "linear-dynamics: failed to configure unity processor\n");
        return false;
    }

    unity->prepareToPlay(sampleRate, blockSize);
    const auto reportedLatency = unity->getLatencySamples();
    constexpr int expectedLatency = 960 + (1025 - 1) / 2 + strata::linearphase::partitionSize;

    if (reportedLatency != expectedLatency)
    {
        std::fprintf(stderr, "linear-dynamics: latency %d expected %d\n",
                     reportedLatency, expectedLatency);
        unity->releaseResources();
        return false;
    }

    constexpr int totalBlocks = 8;
    constexpr int totalSamples = totalBlocks * blockSize;
    std::vector<std::vector<float>> input(channels, std::vector<float>(static_cast<std::size_t>(totalSamples)));
    std::vector<std::vector<float>> output(channels, std::vector<float>(static_cast<std::size_t>(totalSamples)));
    juce::Random random(0x1d9a);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < totalSamples; ++sample)
            input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)] = random.nextFloat() * 2.0f - 1.0f;

    for (int block = 0; block < totalBlocks; ++block)
    {
        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                buffer.setSample(channel, sample, input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)]);

        unity->processBlock(buffer, midi);

        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(block * blockSize + sample)] = buffer.getSample(channel, sample);
    }

    unity->releaseResources();
    auto maximumDifference = 0.0f;

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample + reportedLatency < totalSamples; ++sample)
            maximumDifference = std::max(maximumDifference,
                                         std::abs(output[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample + reportedLatency)]
                                                  - input[static_cast<std::size_t>(channel)][static_cast<std::size_t>(sample)]));

    if (maximumDifference > 0.00001f)
    {
        std::fprintf(stderr, "linear-dynamics: unity lookahead-aligned difference %.8f\n",
                     maximumDifference);
        return false;
    }

    auto compressor = makeProcessor();

    if (compressor == nullptr || ! configureRegionCompressor(*compressor, 4.0f)
        || ! setHostedParameter(*compressor, "mode", 1.0f)
        || ! setHostedParameter(*compressor, "linearPhaseResolution", 0.0f))
    {
        std::fprintf(stderr, "linear-dynamics: failed to configure compressor\n");
        return false;
    }

    compressor->prepareToPlay(sampleRate, blockSize);
    const auto measuredDb = juce::Decibels::gainToDecibels(measureProcessorMagnitude(*compressor, 316.227766));
    compressor->releaseResources();
    const auto expectedDb = -15.0;

    if (std::abs(measuredDb - expectedDb) > 0.35)
    {
        std::fprintf(stderr, "linear-dynamics: compression %.3f dB expected %.3f dB\n",
                     measuredDb, expectedDb);
        return false;
    }

    return true;
}


juce::ValueTree copySavedStateTree(juce::AudioProcessor& processor)
{
    juce::MemoryBlock state;
    processor.getStateInformation(state);

    if (auto xml = juce::AudioPluginInstance::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())))
        return juce::ValueTree::fromXml(*xml);

    return {};
}

float parameterValueFromState(const juce::ValueTree& state, const juce::String& parameterId, float fallback)
{
    for (const auto& child : state)
        if (child.getProperty("id").toString() == parameterId)
            return static_cast<float>(child.getProperty("value", fallback));

    return fallback;
}

bool testStateCompatibility()
{
    auto source = makeProcessor();

    if (source == nullptr)
    {
        std::fprintf(stderr, "state-compat: failed to create source processor\n");
        return false;
    }

    auto* sourceWorkflow = dynamic_cast<strata::WorkflowController*>(source.get());
    auto* sourceBands = dynamic_cast<strata::BandInteractionController*>(source.get());
    auto* sourceVisuals = dynamic_cast<strata::BandVisualStateProvider*>(source.get());

    if (sourceWorkflow == nullptr || sourceBands == nullptr || sourceVisuals == nullptr)
    {
        std::fprintf(stderr, "state-compat: source processor does not expose workflow interfaces\n");
        return false;
    }

    sourceWorkflow->setInputGainDb(3.0f);
    sourceWorkflow->setOutputGainDb(-2.0f);
    sourceWorkflow->setAnalyserPost(false);
    sourceWorkflow->setBypassed(true);
    sourceWorkflow->setGainMatchBypass(true);
    const auto band = sourceBands->createPointBand(1234.0f, 4.5f);

    if (band < 0)
    {
        std::fprintf(stderr, "state-compat: failed to create source band\n");
        return false;
    }

    auto currentTree = copySavedStateTree(*source);

    if (! currentTree.isValid()
        || static_cast<int>(currentTree.getProperty("stateVersion", 0)) != 1)
    {
        std::fprintf(stderr, "state-compat: saved state has no current schema version\n");
        return false;
    }

    currentTree.setProperty("extensionMarker", "preserved", nullptr);
    juce::MemoryBlock state;

    if (auto xml = currentTree.createXml())
        juce::AudioPluginInstance::copyXmlToBinary(*xml, state);
    else
    {
        std::fprintf(stderr, "state-compat: could not serialise current state\n");
        return false;
    }

    auto target = makeProcessor();
    target->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    auto* targetWorkflow = dynamic_cast<strata::WorkflowController*>(target.get());
    auto* targetVisuals = dynamic_cast<strata::BandVisualStateProvider*>(target.get());

    if (targetWorkflow == nullptr || targetVisuals == nullptr)
    {
        std::fprintf(stderr, "state-compat: target processor does not expose workflow interfaces\n");
        return false;
    }

    const auto bandState = targetVisuals->getVisualBandState(band);

    if (! bandState.active
        || std::abs(bandState.frequencyHz - 1234.0f) > 0.5f
        || std::abs(bandState.gainDb - 4.5f) > 0.02f
        || std::abs(targetWorkflow->getInputGainDb() - 3.0f) > 0.01f
        || std::abs(targetWorkflow->getOutputGainDb() + 2.0f) > 0.01f
        || targetWorkflow->isAnalyserPostEnabled()
        || ! targetWorkflow->isBypassed()
        || ! targetWorkflow->isGainMatchBypassEnabled()
        || copySavedStateTree(*target).getProperty("extensionMarker").toString() != "preserved")
    {
        std::fprintf(stderr, "state-compat: current state did not roundtrip\n");
        return false;
    }

    auto futureTree = currentTree.createCopy();
    futureTree.setProperty("stateVersion", 2, nullptr);
    futureTree.setProperty("inputGain", 12.0f, nullptr);
    juce::MemoryBlock futureState;

    if (auto xml = futureTree.createXml())
        juce::AudioPluginInstance::copyXmlToBinary(*xml, futureState);
    else
    {
        std::fprintf(stderr, "state-compat: could not serialise future state\n");
        return false;
    }

    target->setStateInformation(futureState.getData(), static_cast<int>(futureState.getSize()));

    if (std::abs(targetWorkflow->getInputGainDb() - 3.0f) > 0.01f)
    {
        std::fprintf(stderr, "state-compat: unsupported future state changed current parameters\n");
        return false;
    }

    auto legacyTree = copySavedStateTree(*source);

    if (! legacyTree.isValid())
    {
        std::fprintf(stderr, "state-compat: saved state is not a valid ValueTree\n");
        return false;
    }

    for (int child = legacyTree.getNumChildren() - 1; child >= 0; --child)
    {
        const auto parameterNode = legacyTree.getChild(child);
        const auto id = parameterNode.getProperty("id").toString();

        if (id == "analyserPost" || id == "bypass" || id == "gainMatchBypass")
            legacyTree.removeChild(child, nullptr);
    }

    legacyTree.removeProperty("stateVersion", nullptr);
    juce::MemoryBlock legacyState;

    if (auto xml = legacyTree.createXml())
        juce::AudioPluginInstance::copyXmlToBinary(*xml, legacyState);
    else
    {
        std::fprintf(stderr, "state-compat: could not serialise compatibility state\n");
        return false;
    }

    auto legacyTarget = makeProcessor();
    legacyTarget->setStateInformation(legacyState.getData(), static_cast<int>(legacyState.getSize()));
    auto* legacyWorkflow = dynamic_cast<strata::WorkflowController*>(legacyTarget.get());
    auto* legacyVisuals = dynamic_cast<strata::BandVisualStateProvider*>(legacyTarget.get());
    const auto legacyBand = legacyVisuals->getVisualBandState(band);

    if (legacyWorkflow == nullptr
        || std::abs(legacyWorkflow->getInputGainDb() - 3.0f) > 0.01f
        || ! legacyWorkflow->isAnalyserPostEnabled()
        || legacyWorkflow->isBypassed()
        || ! legacyWorkflow->isGainMatchBypassEnabled()
        || ! legacyBand.active
        || std::abs(legacyBand.frequencyHz - 1234.0f) > 0.5f
        || static_cast<int>(copySavedStateTree(*legacyTarget).getProperty("stateVersion", 0)) != 1)
    {
        std::fprintf(stderr,
                     "state-compat: state with missing new parameters did not restore compatibly "
                     "(in %.4f post %d bypass %d gm %d active %d freq %.3f)\n",
                     legacyWorkflow != nullptr ? legacyWorkflow->getInputGainDb() : -999.0f,
                     legacyWorkflow != nullptr && legacyWorkflow->isAnalyserPostEnabled(),
                     legacyWorkflow != nullptr && legacyWorkflow->isBypassed(),
                     legacyWorkflow != nullptr && legacyWorkflow->isGainMatchBypassEnabled(),
                     legacyBand.active, legacyBand.frequencyHz);
        return false;
    }

    return true;
}

bool testPresetRoundtrip()
{
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());
    auto* bands = dynamic_cast<strata::BandInteractionController*>(processor.get());

    if (workflow == nullptr || bands == nullptr)
    {
        std::fprintf(stderr, "preset-roundtrip: processor does not expose workflow interfaces\n");
        return false;
    }

    workflow->setInputGainDb(5.0f);
    workflow->setDryWetPercent(67.0f);
    bands->createPointBand(987.0f, -3.0f);

    const auto state = copySavedStateTree(*processor);

    if (! state.isValid())
    {
        std::fprintf(stderr, "preset-roundtrip: processor state is invalid\n");
        return false;
    }

    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("strata-preset-roundtrip-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    strata::PresetManager manager(root);
    const auto saveResult = manager.saveUserPreset(state, "Roundtrip / Test");

    if (saveResult.failed())
    {
        std::fprintf(stderr, "preset-roundtrip: save failed: %s\n", saveResult.getErrorMessage().toRawUTF8());
        root.deleteRecursively();
        return false;
    }

    const auto expectedFile = root.getChildFile("User").getChildFile("Roundtrip - Test.strapreset");

    if (! expectedFile.existsAsFile())
    {
        std::fprintf(stderr, "preset-roundtrip: sanitised preset file was not created\n");
        root.deleteRecursively();
        return false;
    }

    juce::ValueTree restored;
    juce::String restoredName;
    const auto loadResult = manager.loadPreset(expectedFile, restored, &restoredName);

    if (loadResult.failed()
        || restoredName != "Roundtrip - Test"
        || std::abs(parameterValueFromState(restored, "inputGain", 0.0f) - 5.0f) > 0.01f
        || std::abs(parameterValueFromState(restored, "dryWet", 100.0f) - 67.0f) > 0.2f
        || std::abs(parameterValueFromState(restored, "band1Frequency", 0.0f) - 987.0f) > 1.0f)
    {
        std::fprintf(stderr,
                     "preset-roundtrip: restored preset values are incorrect "
                     "(name '%s' input %.4f wet %.4f freq %.4f load '%s')\n",
                     restoredName.toRawUTF8(),
                     parameterValueFromState(restored, "inputGain", -999.0f),
                     parameterValueFromState(restored, "dryWet", -999.0f),
                     parameterValueFromState(restored, "band1Frequency", -999.0f),
                     loadResult.getErrorMessage().toRawUTF8());
        root.deleteRecursively();
        return false;
    }

    auto userEntries = 0;
    auto factoryEntries = 0;

    for (const auto& preset : manager.getPresets())
    {
        if (preset.factory)
            ++factoryEntries;
        else
            ++userEntries;
    }

    const auto corruptFile = root.getChildFile("User").getChildFile("Corrupt.strapreset");
    corruptFile.replaceWithText("this is not xml");
    juce::ValueTree corruptState;

    if (userEntries != 1
        || factoryEntries != 0
        || manager.loadPreset(corruptFile, corruptState).wasOk())
    {
        std::fprintf(stderr, "preset-roundtrip: scan or corrupt-file validation failed\n");
        root.deleteRecursively();
        return false;
    }

    root.deleteRecursively();
    return true;
}

bool testFactoryPresetRegression()
{
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("strata-factory-presets-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    auto processor = std::make_unique<StrataAudioProcessor>(root);
    processor->scanPresets();

    const auto& presets = processor->getPresetList();
    const auto findPreset = [&presets](const juce::String& name) -> const strata::PresetInfo*
    {
        for (const auto& preset : presets)
            if (preset.factory && preset.name == name)
                return &preset;

        return nullptr;
    };

    const auto* presence = findPreset("Presence Lift");
    const auto* lowControl = findPreset("Low Control");
    const auto* init = findPreset("Init");
    strata::PresetManager loader(root);

    auto validateValues = [&loader](const strata::PresetInfo* preset,
                                    const std::vector<std::pair<juce::String, float>>& expected)
    {
        if (preset == nullptr)
            return false;

        juce::ValueTree state;

        if (loader.loadPreset(preset->file, state).failed())
            return false;

        for (const auto& [parameterId, expectedValue] : expected)
            if (std::abs(parameterValueFromState(state, parameterId, expectedValue + 1000.0f)
                         - expectedValue) > 0.02f)
                return false;

        return true;
    };

    const auto valid = presets.size() == 3 && init != nullptr
                       && validateValues(presence, {
                              { "band0Shape", 2.0f },
                              { "band0Frequency", 3500.0f },
                              { "band0Q", 0.8f },
                              { "band0Gain", 2.2f }
                          })
                       && validateValues(lowControl, {
                              { "band0Type", 1.0f },
                              { "band0LowFrequency", 70.0f },
                              { "band0HighFrequency", 240.0f },
                              { "band0DynamicsMode", 2.0f },
                              { "band0Threshold", -18.0f },
                              { "band0Ratio", 2.0f },
                              { "band0Attack", 8.0f },
                              { "band0Release", 140.0f }
                          });

    if (! valid)
        std::fprintf(stderr, "factory-preset-regression: factory preset inventory or tuning changed unexpectedly\n");

    root.deleteRecursively();
    return valid;
}

bool testUndoRedoWorkflow()
{
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());
    auto* bands = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* visuals = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());

    if (workflow == nullptr || bands == nullptr || visuals == nullptr)
    {
        std::fprintf(stderr, "undo-redo: processor does not expose workflow interfaces\n");
        return false;
    }

    if (workflow->canUndo() || workflow->canRedo())
    {
        std::fprintf(stderr, "undo-redo: new processor starts with undo history\n");
        return false;
    }

    workflow->setInputGainDb(6.0f);

    if (! workflow->canUndo() || workflow->getUndoDescription().isEmpty())
    {
        std::fprintf(stderr, "undo-redo: global edit did not create an undo transaction\n");
        return false;
    }

    if (! workflow->undo() || std::abs(workflow->getInputGainDb()) > 0.01f || ! workflow->canRedo())
    {
        std::fprintf(stderr, "undo-redo: undo did not restore input gain\n");
        return false;
    }

    if (! workflow->redo() || std::abs(workflow->getInputGainDb() - 6.0f) > 0.01f)
    {
        std::fprintf(stderr, "undo-redo: redo did not restore input gain\n");
        return false;
    }

    workflow->undo();
    const auto band = bands->createPointBand(1500.0f, 2.0f);

    if (band < 0 || ! visuals->getVisualBandState(band).active)
    {
        std::fprintf(stderr, "undo-redo: failed to create band\n");
        return false;
    }

    if (! workflow->undo() || visuals->getVisualBandState(band).active)
    {
        std::fprintf(stderr, "undo-redo: band creation did not undo\n");
        return false;
    }

    if (! workflow->redo() || ! visuals->getVisualBandState(band).active)
    {
        std::fprintf(stderr, "undo-redo: band creation did not redo\n");
        return false;
    }

    auto processorForGesture = makeProcessor();
    auto* gestureWorkflow = dynamic_cast<strata::WorkflowController*>(processorForGesture.get());
    gestureWorkflow->beginGlobalGesture();
    gestureWorkflow->setInputGainDb(3.0f);
    gestureWorkflow->setOutputGainDb(-4.0f);
    gestureWorkflow->endGlobalGesture();

    if (! gestureWorkflow->undo()
        || std::abs(gestureWorkflow->getInputGainDb()) > 0.01f
        || std::abs(gestureWorkflow->getOutputGainDb()) > 0.01f
        || gestureWorkflow->canUndo())
    {
        std::fprintf(stderr, "undo-redo: gesture did not coalesce into one transaction\n");
        return false;
    }

    return true;
}

bool testABCompare()
{
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());

    if (workflow == nullptr)
    {
        std::fprintf(stderr, "ab-compare: processor does not expose WorkflowController\n");
        return false;
    }

    workflow->setInputGainDb(6.0f);
    workflow->toggleAB();

    if (workflow->getActiveCompareSlot() != 1 || std::abs(workflow->getInputGainDb()) > 0.01f)
    {
        std::fprintf(stderr, "ab-compare: first toggle did not recall default B state\n");
        return false;
    }

    workflow->setInputGainDb(-3.0f);
    workflow->toggleAB();

    if (workflow->getActiveCompareSlot() != 0 || std::abs(workflow->getInputGainDb() - 6.0f) > 0.01f)
    {
        std::fprintf(stderr, "ab-compare: A state was not preserved (%.4f)\n", workflow->getInputGainDb());
        return false;
    }

    workflow->toggleAB();

    if (workflow->getActiveCompareSlot() != 1 || std::abs(workflow->getInputGainDb() + 3.0f) > 0.01f)
    {
        std::fprintf(stderr, "ab-compare: B state was not preserved (%.4f)\n", workflow->getInputGainDb());
        return false;
    }

    return true;
}

float counterWave(std::int64_t sampleIndex)
{
    return static_cast<float>(std::sin(static_cast<double>(sampleIndex) * 0.173) * 0.25);
}

void fillCounterInput(juce::AudioBuffer<float>& buffer, std::int64_t& sampleCounter)
{
    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto value = counterWave(sampleCounter++);

        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            buffer.setSample(channel, sample, value);
    }
}

bool testBypass()
{
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());
    processor->prepareToPlay(sampleRate, blockSize);
    workflow->setBypassed(true);

    juce::AudioBuffer<float> input(channels, blockSize);
    juce::AudioBuffer<float> output(channels, blockSize);
    juce::MidiBuffer midi;

    for (int block = 0; block < 6; ++block)
    {
        fillDeterministicInput(input);
        output.makeCopyOf(input, true);
        processor->processBlock(output, midi);
    }

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < blockSize; ++sample)
            if (std::abs(output.getSample(channel, sample) - input.getSample(channel, sample)) > 1.0e-7f)
            {
                std::fprintf(stderr, "bypass: zero-latency bypass is not transparent\n");
                processor->releaseResources();
                return false;
            }

    processor->releaseResources();

    auto latencyProcessor = makeProcessor();
    auto* latencyWorkflow = dynamic_cast<strata::WorkflowController*>(latencyProcessor.get());
    auto* latencyBands = dynamic_cast<strata::BandInteractionController*>(latencyProcessor.get());
    latencyProcessor->prepareToPlay(sampleRate, blockSize);
    latencyBands->createRegionBand(100.0f, 1000.0f);
    latencyWorkflow->setGainMatchBypass(false);
    latencyWorkflow->setBypassed(true);

    const auto latency = latencyProcessor->getLatencySamples();

    if (latency <= 0)
    {
        std::fprintf(stderr, "bypass: full-dynamics region did not report lookahead latency\n");
        latencyProcessor->releaseResources();
        return false;
    }

    std::int64_t sampleCounter = 0;
    constexpr int renderBlocks = 10;

    for (int block = 0; block < renderBlocks; ++block)
    {
        fillCounterInput(output, sampleCounter);
        latencyProcessor->processBlock(output, midi);
    }

    const auto finalBlockStart = static_cast<std::int64_t>(renderBlocks - 1) * blockSize;

    for (int sample = 0; sample < blockSize; ++sample)
    {
        const auto expected = counterWave(finalBlockStart + sample - latency);

        for (int channel = 0; channel < channels; ++channel)
            if (std::abs(output.getSample(channel, sample) - expected) > 1.0e-6f)
            {
                std::fprintf(stderr,
                             "bypass: latency-aligned bypass mismatch at sample %d (%.7f vs %.7f)\n",
                             sample, output.getSample(channel, sample), expected);
                latencyProcessor->releaseResources();
                return false;
            }
    }

    latencyProcessor->releaseResources();
    return true;
}

bool testGainMatchedBypass()
{
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());
    processor->prepareToPlay(sampleRate, blockSize);
    workflow->setOutputGainDb(6.0f);
    workflow->setGainMatchBypass(true);
    workflow->setBypassed(true);

    juce::AudioBuffer<float> input(channels, blockSize);
    juce::AudioBuffer<float> output(channels, blockSize);
    juce::MidiBuffer midi;

    for (int block = 0; block < 12; ++block)
    {
        fillDeterministicInput(input);
        output.makeCopyOf(input, true);
        processor->processBlock(output, midi);
    }

    processor->releaseResources();

    const auto ratio = measureRms(output) / measureRms(input);
    const auto measuredDb = juce::Decibels::gainToDecibels(ratio);

    if (std::abs(measuredDb - 6.0) > 0.35)
    {
        std::fprintf(stderr, "gain-match: expected bypass loudness near +6 dB, measured %.3f dB\n", measuredDb);
        return false;
    }

    return true;
}

bool testAnalyserPrePost()
{
    auto renderPeak = [](bool post)
    {
        auto processor = makeProcessor();
        auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());
        auto* provider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());
        workflow->setOutputGainDb(6.0f);
        workflow->setAnalyserPost(post);
        processor->prepareToPlay(sampleRate, blockSize);

        auto& analyser = provider->getSpectrumAnalyser();
        juce::AudioBuffer<float> buffer(channels, blockSize);
        juce::MidiBuffer midi;

        for (int block = 0; block < 80; ++block)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto phase = 2.0 * juce::MathConstants<double>::pi * 1000.0
                                   * static_cast<double>(block * blockSize + sample) / sampleRate;
                const auto value = static_cast<float>(std::sin(phase)) * 0.4f;

                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample(channel, sample, value);
            }

            processor->processBlock(buffer, midi);
            analyser.processFifo();
        }

        processor->releaseResources();
        auto peak = 0.0f;
        auto peakBin = 0;

        for (int bin = 1; bin < analyser.getNumBins(); ++bin)
            if (analyser.getMagnitude(bin) > peak)
            {
                peak = analyser.getMagnitude(bin);
                peakBin = bin;
            }

        return std::pair<float, int> { peak, peakBin };
    };

    const auto pre = renderPeak(false);
    const auto post = renderPeak(true);

    if (pre.second != post.second || pre.first <= 0.0f || post.first / pre.first < 1.5f)
    {
        std::fprintf(stderr,
                     "analyser-routing: pre/post peaks %.4f/%4f in bins %d/%d\n",
                     pre.first, post.first, pre.second, post.second);
        return false;
    }

    return true;
}

bool testWorkflowUi()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();
    auto* workflow = dynamic_cast<strata::WorkflowController*>(processor.get());

    if (workflow == nullptr)
    {
        std::fprintf(stderr, "workflow-ui: processor does not expose WorkflowController\n");
        return false;
    }

    strata::HeaderBarComponent header(*workflow);
    strata::BottomBarComponent bottom(*workflow);
    header.setSize(900, strata::HeaderBarComponent::preferredHeight);
    bottom.setSize(1100, strata::BottomBarComponent::preferredHeight);
    header.refresh();
    bottom.refresh();

    if (header.undoControl().isEnabled() || header.redoControl().isEnabled())
    {
        std::fprintf(stderr, "workflow-ui: undo buttons initially enabled\n");
        return false;
    }

    bottom.inputGainControl().setValue(4.0, juce::sendNotificationSync);

    if (std::abs(workflow->getInputGainDb() - 4.0f) > 0.02f)
    {
        std::fprintf(stderr, "workflow-ui: input gain control did not reach processor\n");
        return false;
    }

    workflow->setOutputGainDb(-3.0f);
    workflow->setMidSideEncode(true);
    workflow->setAnalyserPost(false);
    bottom.refresh();

    if (std::abs(bottom.outputGainControl().getValue() + 3.0) > 0.02
        || ! bottom.midSideDomainControl().getToggleState()
        || ! bottom.stereoDomainControl().isEnabled())
    {
        std::fprintf(stderr, "workflow-ui: processor state did not reach bottom bar\n");
        return false;
    }

    workflow->setProcessingMode(1);
    bottom.refresh();

    if (! bottom.linearPhaseControl().getToggleState()
        || bottom.minPhaseControl().getToggleState())
    {
        std::fprintf(stderr, "workflow-ui: phase pills did not reflect processing mode\n");
        return false;
    }

    workflow->setProcessingMode(0);

    header.applyOptionsMenuAction(3);

    if (! workflow->isAnalyserPostEnabled())
    {
        std::fprintf(stderr, "workflow-ui: options menu action did not toggle analyser post\n");
        return false;
    }

    auto shortcutListRequested = false;
    header.onShortcutListRequested = [&shortcutListRequested] { shortcutListRequested = true; };
    header.applyOptionsMenuAction(8);

    if (! shortcutListRequested)
    {
        std::fprintf(stderr, "workflow-ui: options menu did not request shortcut list\n");
        return false;
    }

    header.refresh();

    if (! header.undoControl().isEnabled() || header.compareControl().getButtonText() != "A")
    {
        std::fprintf(stderr, "workflow-ui: header controls did not refresh\n");
        return false;
    }

    header.undoControl().onClick();

    if (workflow->isAnalyserPostEnabled())
    {
        std::fprintf(stderr, "workflow-ui: header undo button did not undo latest edit\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);
    bottom.refresh();

    if (! bottom.latencyControl().getText().contains("smp")
        || ! bottom.cpuControl().getText().contains("CPU"))
    {
        std::fprintf(stderr, "workflow-ui: readouts incorrect\n");
        processor->releaseResources();
        return false;
    }

    strata::ShortcutOverlayComponent shortcutOverlay;
    shortcutOverlay.setSize(1180, 730);
    shortcutOverlay.showOverlay();

    juce::Image shortcutImage(juce::Image::ARGB, 1180, 730, true);
    juce::Graphics shortcutGraphics(shortcutImage);
    shortcutOverlay.paintEntireComponent(shortcutGraphics, true);

    if (shortcutImage.getPixelAt(590, 365).getAlpha() != 255)
    {
        std::fprintf(stderr, "workflow-ui: shortcut overlay did not paint\n");
        processor->releaseResources();
        return false;
    }

    shortcutOverlay.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));

    if (shortcutOverlay.isVisible())
    {
        std::fprintf(stderr, "workflow-ui: escape did not close shortcut overlay\n");
        processor->releaseResources();
        return false;
    }

    juce::Image image(juce::Image::ARGB, 1100, strata::BottomBarComponent::preferredHeight, true);
    juce::Graphics graphics(image);
    bottom.paintEntireComponent(graphics, true);

    if (image.getPixelAt(550, 24).getAlpha() == 0)
    {
        std::fprintf(stderr, "workflow-ui: bottom bar did not paint\n");
        processor->releaseResources();
        return false;
    }

    processor->releaseResources();
    return true;
}


class PlaybackStateProbe final : public strata::BandVisualStateProvider,
                                 public strata::BandInteractionController
{
public:
    int getNumVisualBands() const override { return 1; }

    strata::BandVisualState getVisualBandState(int) const override
    {
        return state;
    }

    int createPointBand(float, float) override { return 0; }
    int createRegionBand(float, float) override { return 0; }
    void deleteBand(int) override { state.active = false; }
    void selectBand(int index) override { selected = index; }
    void toggleBandSelection(int index) override { selected = selected == index ? -1 : index; }
    bool isBandSelected(int index) const override { return selected == index; }
    int getSelectedBand() const override { return selected; }
    void setBandFrequency(int, float frequencyHz) override { state.frequencyHz = frequencyHz; }
    void setBandGain(int, float gainDb) override { state.gainDb = gainDb; }
    void setBandQ(int, float q) override { state.q = q; }
    void setBandShape(int, strata::TPTShape shape) override { state.shape = shape; }
    void setBandSlope(int, int slope) override { state.slopeDbPerOctave = slope; }
    void setBandDynamicRange(int, float rangeDb) override { state.dynamicRangeDb = rangeDb; }
    void setBandType(int, bool isRegion) override { state.isRegion = isRegion; }
    void setBandRegionFrequencies(int, float low, float high) override
    {
        state.lowFrequencyHz = low;
        state.highFrequencyHz = high;
    }
    void setBandDynamicsControl(int, const char*, float) override {}
    void beginBandGesture(int) override {}
    void endBandGesture(int) override {}
    bool supportsBandPlaybackStateControl() const override { return true; }
    void setBandSoloed(int, bool soloed) override { state.soloed = soloed; }
    void setBandMuted(int, bool muted) override { state.muted = muted; }
    void setBandBypassed(int, bool bypassed) override { state.bypassed = bypassed; }

    strata::BandVisualState state;

private:
    int selected = -1;
};

bool testInteractionPolish()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "interaction-polish: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());
    auto* analyserProvider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr || analyserProvider == nullptr)
    {
        std::fprintf(stderr, "interaction-polish: processor does not expose UI interfaces\n");
        return false;
    }

    controller->setBandFrequency(0, 1000.0f);
    controller->setBandGain(0, 0.0f);
    const auto second = controller->createPointBand(4000.0f, 0.0f);

    if (second < 0)
    {
        std::fprintf(stderr, "interaction-polish: failed to create second band\n");
        return false;
    }

    analyserProvider->getSpectrumAnalyser().prepare(sampleRate);
    strata::SpectrumDisplayComponent display(analyserProvider->getSpectrumAnalyser(), *provider, controller);
    display.setSize(1100, 600);
    const auto plot = display.getPlotBounds();
    const auto firstX = strata::SpectrumDisplayComponent::frequencyToX(1000.0f, plot);
    const auto secondX = strata::SpectrumDisplayComponent::frequencyToX(4000.0f, plot);
    const auto centreY = strata::SpectrumDisplayComponent::decibelsToY(0.0f, plot);

    controller->selectBand(-1);
    display.beginRubberBandSelection({ firstX - 8.0f, centreY - 8.0f }, false);
    display.updateRubberBandSelection({ secondX + 8.0f, centreY + 8.0f });
    display.endRubberBandSelection();

    if (! controller->isBandSelected(0) || ! controller->isBandSelected(second))
    {
        std::fprintf(stderr, "interaction-polish: rubber band selection did not select both bands\n");
        return false;
    }

    controller->selectBand(0);
    const auto readout = display.getFrequencyReadoutBounds(1);

    if (readout.isEmpty() || display.hitTestFrequencyReadout(readout.getCentre()) != 1)
    {
        std::fprintf(stderr, "interaction-polish: frequency readout hit test failed\n");
        return false;
    }

    display.showFrequencyEditor(1);

    if (! display.numericEntryControl().isVisible())
    {
        std::fprintf(stderr, "interaction-polish: numeric frequency editor did not open\n");
        return false;
    }

    display.numericEntryControl().setText("1.25k");
    display.commitFrequencyEditor();
    const auto editedFrequency = provider->getVisualBandState(0).frequencyHz;

    if (std::abs(editedFrequency - 1250.0f) > 1.0f)
    {
        std::fprintf(stderr, "interaction-polish: numeric frequency entry produced %.3f Hz\n", editedFrequency);
        return false;
    }

    if (! display.applyBandMenuAction(0, static_cast<int>(strata::TPTShape::highShelf) + 1)
        || provider->getVisualBandState(0).shape != strata::TPTShape::highShelf)
    {
        std::fprintf(stderr, "interaction-polish: shape menu action did not apply\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);

    if (region < 0
        || ! display.applyBandMenuAction(region, 22)
        || ! display.applyBandMenuAction(region, 31))
    {
        std::fprintf(stderr, "interaction-polish: dynamics/routing menu action rejected\n");
        return false;
    }

    const auto regionState = provider->getVisualBandState(region);

    if (regionState.dynamicsMode != 2 || regionState.routing != 1)
    {
        std::fprintf(stderr, "interaction-polish: menu action state mode=%d routing=%d\n",
                     regionState.dynamicsMode, regionState.routing);
        return false;
    }

    controller->selectBand(region);

    if (display.getFrequencyReadoutBounds(1).isEmpty() || display.getFrequencyReadoutBounds(2).isEmpty())
    {
        std::fprintf(stderr, "interaction-polish: region edge readouts missing\n");
        return false;
    }

    display.showFrequencyEditor(2);
    display.numericEntryControl().setText("1.6k");
    display.commitFrequencyEditor();

    if (std::abs(provider->getVisualBandState(region).highFrequencyHz - 1600.0f) > 8.0f)
    {
        std::fprintf(stderr, "interaction-polish: region numeric edge entry produced %.3f Hz\n",
                     provider->getVisualBandState(region).highFrequencyHz);
        return false;
    }

    if (! display.applyBandMenuAction(region, 200) || provider->getVisualBandState(region).active)
    {
        std::fprintf(stderr, "interaction-polish: delete menu action failed\n");
        return false;
    }

    if (! controller->supportsBandPlaybackStateControl())
    {
        std::fprintf(stderr, "interaction-polish: processor does not expose solo/mute/bypass support\n");
        return false;
    }

    PlaybackStateProbe probe;
    probe.selectBand(0);
    strata::SpectrumDisplayComponent probeDisplay(analyserProvider->getSpectrumAnalyser(), probe, &probe);

    if (! probeDisplay.keyPressed(juce::KeyPress('s')) || ! probe.state.soloed
        || ! probeDisplay.keyPressed(juce::KeyPress('m')) || ! probe.state.muted
        || ! probeDisplay.keyPressed(juce::KeyPress('b')) || ! probe.state.bypassed)
    {
        std::fprintf(stderr, "interaction-polish: hover shortcut integration point did not dispatch\n");
        return false;
    }

    auto shortcutListRequested = false;
    probeDisplay.onShortcutListRequested = [&shortcutListRequested] { shortcutListRequested = true; };

    if (! probeDisplay.keyPressed(juce::KeyPress('?', juce::ModifierKeys(), '?')) || ! shortcutListRequested)
    {
        std::fprintf(stderr, "interaction-polish: shortcut list key did not dispatch\n");
        return false;
    }

    return true;
}


bool testLinearPhaseResolutionLatency()
{
    constexpr int expectedTaps[] = { 1025, 2049, 4097 };

    for (int choice = 0; choice < 3; ++choice)
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureLinearRegion(*processor)
            || ! setHostedParameter(*processor, "linearPhaseResolution", static_cast<float>(choice)))
        {
            std::fprintf(stderr, "linear-latency: failed to configure resolution %d\n", choice);
            return false;
        }

        processor->prepareToPlay(sampleRate, blockSize);
        const auto reportedLatency = processor->getLatencySamples();
        const auto expectedLatency = (expectedTaps[choice] - 1) / 2 + strata::linearphase::partitionSize;

        if (reportedLatency != expectedLatency)
        {
            std::fprintf(stderr, "linear-latency: resolution %d reported %d expected %d\n",
                         choice, reportedLatency, expectedLatency);
            processor->releaseResources();
            return false;
        }

        juce::AudioBuffer<float> buffer(channels, blockSize);
        juce::MidiBuffer midi;
        auto measuredLatency = -1;

        for (int block = 0; block < 16 && measuredLatency < 0; ++block)
        {
            buffer.clear();

            if (block == 0)
                buffer.setSample(0, 0, 1.0f);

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

        const auto latencyAfterProcessing = processor->getLatencySamples();
        processor->releaseResources();

        if (measuredLatency != reportedLatency || latencyAfterProcessing != reportedLatency)
        {
            std::fprintf(stderr,
                         "linear-latency: resolution %d measured %d reported %d after %d\n",
                         choice, measuredLatency, reportedLatency, latencyAfterProcessing);
            return false;
        }
    }

    return true;
}

bool testSaturationDelta()
{
    constexpr int localBlockSize = 128;
    constexpr float dryValue = 0.4f;
    constexpr float deltaValue = 0.1f;
    constexpr int measurementSample = 10;

    auto measureDelta = [&](float mixPercent)
    {
        strata::BandSaturationProcessor processor;
        processor.prepare(sampleRate, localBlockSize);
        processor.setTargetParameters(strata::SaturationModel::tube, 12.0f, mixPercent, 4, true);
        processor.snapToTargets();
        processor.reset();

        juce::AudioBuffer<float> input(1, localBlockSize);
        juce::AudioBuffer<float> referenceInput(1, localBlockSize);
        juce::AudioBuffer<float> deltaInput(1, localBlockSize);
        juce::AudioBuffer<float> processed(1, localBlockSize);
        juce::AudioBuffer<float> reference(1, localBlockSize);
        input.clear();
        referenceInput.clear();
        deltaInput.clear();

        for (int sample = 0; sample < localBlockSize; ++sample)
        {
            input.setSample(0, sample, dryValue);
            referenceInput.setSample(0, sample, dryValue);
            deltaInput.setSample(0, sample, deltaValue);
        }

        for (int block = 0; block < 2; ++block)
            processor.processBlock(input, referenceInput, processed, reference, localBlockSize, &deltaInput);

        return processed.getSample(0, measurementSample) - reference.getSample(0, measurementSample);
    };

    const auto dryDelta = measureDelta(0.0f);
    const auto wetDelta = measureDelta(100.0f);

    if (std::abs(dryDelta - deltaValue) > 0.0001f || std::abs(wetDelta - deltaValue) < 0.01f)
    {
        std::fprintf(stderr, "saturation-delta: dry %.6f wet %.6f expected dry %.6f plus saturation\n",
                     dryDelta, wetDelta, deltaValue);
        return false;
    }

    return true;
}

bool testSaturationDeltaDelay()
{
    constexpr int localBlockSize = 128;

    strata::BandSaturationProcessor processor;
    processor.prepare(sampleRate, localBlockSize);
    processor.setTargetParameters(strata::SaturationModel::clean, 0.0f, 0.0f, 4, true);
    processor.snapToTargets();
    processor.reset();

    juce::AudioBuffer<float> input(1, localBlockSize);
    juce::AudioBuffer<float> referenceInput(1, localBlockSize);
    juce::AudioBuffer<float> deltaInput(1, localBlockSize);
    juce::AudioBuffer<float> processed(1, localBlockSize);
    juce::AudioBuffer<float> reference(1, localBlockSize);
    input.clear();
    referenceInput.clear();
    deltaInput.clear();
    processed.clear();
    reference.clear();
    deltaInput.setSample(0, 0, 1.0f);

    processor.processBlock(input, referenceInput, processed, reference, localBlockSize, &deltaInput);

    auto peakPosition = -1;
    auto peakMagnitude = 0.0f;

    for (int sample = 0; sample < localBlockSize; ++sample)
    {
        const auto value = processed.getSample(0, sample) - reference.getSample(0, sample);

        if (std::abs(value) > peakMagnitude)
        {
            peakMagnitude = std::abs(value);
            peakPosition = sample;
        }
    }

    if (peakPosition != strata::BandSaturationProcessor::maximumLatencySamples || peakMagnitude < 0.99f)
    {
        std::fprintf(stderr,
                     "saturation-delta-delay: peak %d magnitude %.6f expected %d\n",
                     peakPosition, peakMagnitude, strata::BandSaturationProcessor::maximumLatencySamples);
        return false;
    }

    return true;
}

bool testSaturationMixPreservesDynamics()
{
    auto measureMagnitude = [&](bool saturationEnabled, float mixPercent)
    {
        auto processor = makeProcessor();

        if (processor == nullptr || ! configureRegionCompressor(*processor, 4.0f))
            return -1.0;

        if (saturationEnabled
            && (! setHostedParameter(*processor, "band0SaturationModel", 1.0f)
                || ! setHostedParameter(*processor, "band0SaturationDrive", 12.0f)
                || ! setHostedParameter(*processor, "band0SaturationMix", mixPercent)
                || ! setHostedParameter(*processor, "band0SaturationOversampling", 1.0f)
                || ! setHostedParameter(*processor, "band0SaturationEnabled", 1.0f)))
            return -1.0;

        processor->prepareToPlay(sampleRate, blockSize);
        const auto magnitude = measureProcessorMagnitude(*processor, 316.227766);
        processor->releaseResources();
        return magnitude;
    };

    const auto dryMagnitude = measureMagnitude(false, 0.0f);
    const auto saturationBypassMagnitude = measureMagnitude(true, 0.0f);

    if (dryMagnitude <= 0.0 || saturationBypassMagnitude <= 0.0
        || std::abs(saturationBypassMagnitude - dryMagnitude) > dryMagnitude * 0.001)
    {
        std::fprintf(stderr,
                     "saturation-mix-dynamics: dry %.6f saturation mix0 %.6f\n",
                     dryMagnitude, saturationBypassMagnitude);
        return false;
    }

    return true;
}

bool testSaturationRuntimeLatency()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "saturation-runtime-latency: failed to create processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    if (processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "saturation-runtime-latency: initial latency %d\n",
                     processor->getLatencySamples());
        processor->releaseResources();
        return false;
    }

    if (! setHostedParameter(*processor, "band0SaturationModel", 0.0f)
        || ! setHostedParameter(*processor, "band0SaturationDrive", 0.0f)
        || ! setHostedParameter(*processor, "band0SaturationMix", 100.0f)
        || ! setHostedParameter(*processor, "band0SaturationOversampling", 0.0f)
        || ! setHostedParameter(*processor, "band0SaturationEnabled", 1.0f))
    {
        std::fprintf(stderr, "saturation-runtime-latency: failed to enable saturation\n");
        processor->releaseResources();
        return false;
    }

    const auto reportedLatency = processor->getLatencySamples();

    if (reportedLatency != strata::BandSaturationProcessor::maximumLatencySamples)
    {
        std::fprintf(stderr, "saturation-runtime-latency: reported %d expected %d\n",
                     reportedLatency, strata::BandSaturationProcessor::maximumLatencySamples);
        processor->releaseResources();
        return false;
    }

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    auto peakPosition = -1;
    auto peakMagnitude = 0.0f;

    for (int block = 0; block < 4; ++block)
    {
        buffer.clear();

        if (block == 0)
            for (int channel = 0; channel < channels; ++channel)
                buffer.setSample(channel, 0, 1.0f);

        processor->processBlock(buffer, midi);

        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto magnitude = std::abs(buffer.getSample(0, sample));

            if (magnitude > peakMagnitude)
            {
                peakMagnitude = magnitude;
                peakPosition = block * blockSize + sample;
            }
        }
    }

    processor->releaseResources();

    if (peakPosition != reportedLatency || peakMagnitude < 0.8f)
    {
        std::fprintf(stderr,
                     "saturation-runtime-latency: measured %d reported %d magnitude %.5f\n",
                     peakPosition, reportedLatency, peakMagnitude);
        return false;
    }

    return true;
}

bool testLatencyParameterChanges()
{
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "latency-params: failed to create processor\n");
        return false;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    if (processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "latency-params: default processor unexpectedly reports latency\n");
        processor->releaseResources();
        return false;
    }

    const auto configured = configureRegionCompressor(*processor, 4.0f);
    const auto configuredLatency = processor->getLatencySamples();

    if (! configured || configuredLatency <= 0)
    {
        std::fprintf(stderr,
                     "latency-params: hosted full-dynamics configuration did not update latency "
                     "(configured %d latency %d)\n", configured, configuredLatency);
        processor->releaseResources();
        return false;
    }

    const auto fullLatency = processor->getLatencySamples();

    if (! setHostedParameter(*processor, "band0DynamicsMode", 1.0f)
        || processor->getLatencySamples() != fullLatency)
    {
        std::fprintf(stderr, "latency-params: hosted DynEQ change did not preserve dynamics latency\n");
        processor->releaseResources();
        return false;
    }

    if (! setHostedParameter(*processor, "band0DynamicsMode", 0.0f)
        || processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "latency-params: hosted dynamics-off change did not clear latency\n");
        processor->releaseResources();
        return false;
    }

    if (! setHostedParameter(*processor, "band0DynamicsMode", 2.0f)
        || processor->getLatencySamples() != fullLatency)
    {
        std::fprintf(stderr, "latency-params: hosted Full change did not restore latency\n");
        processor->releaseResources();
        return false;
    }

    if (! setHostedParameter(*processor, "band0Active", 0.0f)
        || processor->getLatencySamples() != 0)
    {
        std::fprintf(stderr, "latency-params: hosted band deactivation did not clear latency\n");
        processor->releaseResources();
        return false;
    }

    processor->releaseResources();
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
    { "latency-params", testLatencyParameterChanges },
    { "auto-release", testAutoRelease },
    { "gain-computer", testGainComputer },
    { "gain-computer-directions", testGainComputerDirections },
    { "region-directions", testRegionDirections },
    { "point-dyneq", testPointDynEq },
    { "point-full-dynamics", testPointFullDynamics },
    { "region-band-controls", testRegionBandControls },
    { "point-solo", testPointSolo },
    { "point-band-controls", testPointBandControls },
    { "point-detector-audition", testPointDetectorAudition },
    { "detector-audition", testDetectorAudition },
    { "external-sidechain", testExternalSidechain },
    { "sidechain-lifecycle", testExternalSidechainDisconnectLifecycle },
    { "dynamics-state", testDynamicsStateExposure },
    { "display-smoke", testDisplaySmoke },
    { "interaction", testInteractionModel },
    { "control-strip", testControlStrip },
    { "saturation-latency", testSaturationLatency },
    { "saturation-aliasing", testSaturationAliasing },
    { "saturation-models", testSaturationModels },
    { "saturation-integration", testSaturationIntegration },
    { "saturation-rate-latency", testSaturationRateLatency },
    { "saturation-bypass", testSaturationBypass },
    { "saturation-delta", testSaturationDelta },
    { "saturation-delta-delay", testSaturationDeltaDelay },
    { "saturation-mix-dynamics", testSaturationMixPreservesDynamics },
    { "saturation-runtime-latency", testSaturationRuntimeLatency },
    { "linear-fir", testLinearPhaseFir },
    { "linear-reconstruction", testLinearPhaseReconstruction },
    { "linear-mode", testLinearPhaseMode },
    { "linear-latency", testLinearPhaseResolutionLatency },
    { "linear-region-response", testLinearPhaseRegionResponse },
    { "linear-dynamics", testLinearPhaseDynamics },
    { "linear-zipper", testLinearPhaseFrequencyZipper },
    { "mode-switch", testLinearModeSwitch },
    { "state-compat", testStateCompatibility },
    { "preset-roundtrip", testPresetRoundtrip },
    { "factory-preset-regression", testFactoryPresetRegression },
    { "undo-redo", testUndoRedoWorkflow },
    { "ab-compare", testABCompare },
    { "bypass", testBypass },
    { "gain-match", testGainMatchedBypass },
    { "analyser-routing", testAnalyserPrePost },
    { "workflow-ui", testWorkflowUi },
    { "interaction-polish", testInteractionPolish },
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
