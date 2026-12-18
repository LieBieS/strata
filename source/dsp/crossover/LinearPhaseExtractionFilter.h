#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <cmath>
#include <complex>

namespace strata
{
namespace linearphase
{
// Fixed convolution partition size. A smaller partition lowers algorithmic
// latency but increases FFT scheduling cost; 256 samples is the compromise
// used throughout the linear phase extraction engine.
constexpr int partitionSize = 256;
constexpr int fftSize = partitionSize * 2;
constexpr int fftOrder = 9;
constexpr int maximumTaps = 4097;
constexpr int maximumSegments = (maximumTaps + partitionSize - 1) / partitionSize;

// Designs a linear phase band-pass as the difference of two ideal sinc
// low-pass responses. Disabled edges degenerate to an impulse rather than a
// very wide filter, so full range extraction can remain numerically close to
// transparent even with a finite kernel.
inline void designWindowedSincBandPass(float lowFrequencyHz,
                                       float highFrequencyHz,
                                       int numTaps,
                                       double sampleRate,
                                       float* destination) noexcept
{
    const auto taps = std::max(3, numTaps | 1);
    const auto centre = (taps - 1) / 2;
    const auto nyquist = sampleRate * 0.5;
    const auto lowActive = lowFrequencyHz > 20.5f;
    const auto highActive = static_cast<double>(highFrequencyHz) < nyquist - 1.0e-6
                            && highFrequencyHz < 19999.5f;
    const auto low = std::clamp(static_cast<double>(lowFrequencyHz), 1.0, nyquist * 0.98);
    const auto high = std::clamp(static_cast<double>(highFrequencyHz), low * 1.001, nyquist * 0.995);
    constexpr auto pi = juce::MathConstants<double>::pi;

    for (int index = 0; index < taps; ++index)
    {
        const auto offset = index - centre;
        auto lowpassHigh = 0.0;
        auto lowpassLow = 0.0;

        if (highActive)
        {
            if (offset == 0)
                lowpassHigh = 2.0 * high / sampleRate;
            else
                lowpassHigh = std::sin(2.0 * pi * high * static_cast<double>(offset) / sampleRate)
                              / (pi * static_cast<double>(offset));
        }
        else
        {
            lowpassHigh = offset == 0 ? 1.0 : 0.0;
        }

        if (lowActive)
        {
            if (offset == 0)
                lowpassLow = 2.0 * low / sampleRate;
            else
                lowpassLow = std::sin(2.0 * pi * low * static_cast<double>(offset) / sampleRate)
                             / (pi * static_cast<double>(offset));
        }

        // Blackman windowing trades transition width for strong stopband
        // rejection. That trade is appropriate here because region leakage
        // is more audible than a slightly wider crossover transition.
        const auto window = 0.42
                            - 0.5 * std::cos(2.0 * pi * static_cast<double>(index) / static_cast<double>(taps - 1))
                            + 0.08 * std::cos(4.0 * pi * static_cast<double>(index) / static_cast<double>(taps - 1));
        destination[index] = static_cast<float>((lowpassHigh - lowpassLow) * window);
    }

    auto measurementFrequency = 0.0;

    if (lowActive && highActive)
        measurementFrequency = std::sqrt(low * high);
    else if (highActive)
        measurementFrequency = high * 0.5;
    else if (lowActive)
        measurementFrequency = std::sqrt(low * nyquist);

    // Windowed sinc truncation does not guarantee exact unity at any
    // particular frequency. Normalising at a representative in band frequency
    // keeps neutral region reconstruction centred around unity instead of
    // accumulating a broadband level error.
    if (measurementFrequency > 0.0 && measurementFrequency < nyquist)
    {
        auto real = 0.0;
        auto imaginary = 0.0;

        for (int index = 0; index < taps; ++index)
        {
            const auto phase = -2.0 * pi * measurementFrequency * static_cast<double>(index) / sampleRate;
            real += static_cast<double>(destination[index]) * std::cos(phase);
            imaginary += static_cast<double>(destination[index]) * std::sin(phase);
        }

        const auto magnitude = std::sqrt(real * real + imaginary * imaginary);

        if (magnitude > 1.0e-9)
        {
            const auto scale = static_cast<float>(1.0 / magnitude);

            for (int index = 0; index < taps; ++index)
                destination[index] *= scale;
        }
    }
}

// Frequency domain representation of one long kernel split into fixed size
// partitions. Pre-transforming the kernel once per design removes that FFT
// cost from the steady state sample loop.
class PartitionedFilterSpectrum
{
public:
    void setImpulse(const float* impulse, int length) noexcept
    {
        segments.fill({});
        timeFrame.fill({});
        numSegments = std::min(maximumSegments, (length + partitionSize - 1) / partitionSize);

        for (int segment = 0; segment < numSegments; ++segment)
        {
            timeFrame.fill({});
            const auto firstTap = segment * partitionSize;
            const auto count = std::min(partitionSize, length - firstTap);

            for (int index = 0; index < count; ++index)
                timeFrame[static_cast<std::size_t>(index)] = impulse[firstTap + index];

            fft.perform(timeFrame.data(), segments.data() + static_cast<std::size_t>(segment) * fftSize, false);
        }
    }

    int getNumSegments() const noexcept
    {
        return numSegments;
    }

    const std::complex<float>* getSegment(int segment) const noexcept
    {
        return segments.data() + static_cast<std::size_t>(segment) * fftSize;
    }

private:
    std::array<std::complex<float>, fftSize * maximumSegments> segments {};
    std::array<std::complex<float>, fftSize> timeFrame {};
    juce::dsp::FFT fft { fftOrder };
    int numSegments = 0;
};

// One stateful partitioned convolution stream.
//
// Input spectra are retained in a ring so each output partition can multiply
// several current and historical input blocks by successive kernel segments.
// This spreads the cost of a kernel up to 4097 taps across small 512 point
// transforms instead of requiring one very large convolution per block.
class PartitionedConvolutionStream
{
public:
    void prepare() noexcept
    {
        reset();
    }

    void reset() noexcept
    {
        inputSpectra.fill({});
        inputTimeFrame.fill({});
        outputSpectrum.fill({});
        outputTimeFrame.fill({});
        outputQueue.fill(0.0f);
        inputFill = 0;
        inputSpectrumWrite = 0;
        inputBlocksStored = 0;
        queueRead = 0;
        queueWrite = partitionSize;
        queueCount = partitionSize;
    }

    float processSample(float input, const PartitionedFilterSpectrum& filter) noexcept
    {
        auto output = 0.0f;

        // The queue is preloaded with one partition of zeros at reset. That
        // fixed offset is the algorithmic latency reported in addition to
        // half the kernel length, and it keeps FFT block production aligned
        // with sample consumption.
        if (queueCount > 0)
        {
            output = outputQueue[static_cast<std::size_t>(queueRead)];
            queueRead = (queueRead + 1) % outputQueueSize;
            --queueCount;
        }

        inputTimeFrame[static_cast<std::size_t>(partitionSize + inputFill)] = input;
        ++inputFill;

        if (inputFill == partitionSize)
        {
            writeInputSpectrum();
            produceOutputPartition(filter);
            copyRecentInputToOverlap();
            inputFill = 0;
        }

        return output;
    }

    // Maintains input history for a stream whose output is not currently
    // needed. This is essential during non transitioning operation: the
    // inactive lane must already contain the correct recent input if a range
    // crossfade starts later.
    float processInputOnly(float input) noexcept
    {
        if (queueCount > 0)
        {
            queueRead = (queueRead + 1) % outputQueueSize;
            --queueCount;
        }

        inputTimeFrame[static_cast<std::size_t>(partitionSize + inputFill)] = input;
        ++inputFill;

        if (inputFill == partitionSize)
        {
            writeInputSpectrum();
            inputSpectrumWrite = (inputSpectrumWrite + 1) % maximumSegments;
            discardOutputPartition();
            copyRecentInputToOverlap();
            inputFill = 0;
        }

        return 0.0f;
    }

    // Drops queued output belonging to an older kernel. Without this step a
    // range change would crossfade into a tail of the previous filter rather
    // than into output genuinely produced by the new kernel.
    void invalidateQueuedOutput() noexcept
    {
        for (int index = 0; index < queueCount; ++index)
            outputQueue[static_cast<std::size_t>((queueRead + index) % outputQueueSize)] = 0.0f;
    }

    static constexpr int getAlgorithmLatency() noexcept
    {
        return partitionSize;
    }

private:
    static constexpr int outputQueueSize = partitionSize * 4;

    void writeInputSpectrum() noexcept
    {
        fft.perform(inputTimeFrame.data(),
                    inputSpectra.data() + static_cast<std::size_t>(inputSpectrumWrite) * fftSize,
                    false);
        ++inputBlocksStored;
    }

    void produceOutputPartition(const PartitionedFilterSpectrum& filter) noexcept
    {
        outputSpectrum.fill({});
        const auto segmentsToUse = std::min(filter.getNumSegments(), maximumSegments);

        for (int segment = 0; segment < segmentsToUse; ++segment)
        {
            if (inputBlocksStored <= segment)
                break;

            const auto inputSlot = (inputSpectrumWrite - segment + maximumSegments) % maximumSegments;
            const auto* inputSpectrum = inputSpectra.data() + static_cast<std::size_t>(inputSlot) * fftSize;
            const auto* filterSpectrum = filter.getSegment(segment);

            for (int bin = 0; bin < fftSize; ++bin)
            {
                const auto inputValue = inputSpectrum[bin];
                const auto filterValue = filterSpectrum[bin];
                auto& outputValue = outputSpectrum[static_cast<std::size_t>(bin)];
                outputValue = { outputValue.real() + inputValue.real() * filterValue.real()
                                               - inputValue.imag() * filterValue.imag(),
                                outputValue.imag() + inputValue.real() * filterValue.imag()
                                               + inputValue.imag() * filterValue.real() };
            }
        }

        inputSpectrumWrite = (inputSpectrumWrite + 1) % maximumSegments;
        fft.perform(outputSpectrum.data(), outputTimeFrame.data(), true);

        for (int index = 0; index < partitionSize; ++index)
        {
            if (queueCount == outputQueueSize)
            {
                queueRead = (queueRead + 1) % outputQueueSize;
                --queueCount;
            }

            outputQueue[static_cast<std::size_t>(queueWrite)] = outputTimeFrame[static_cast<std::size_t>(partitionSize + index)].real();
            queueWrite = (queueWrite + 1) % outputQueueSize;
            ++queueCount;
        }
    }

    void discardOutputPartition() noexcept
    {
        for (int index = 0; index < partitionSize; ++index)
        {
            if (queueCount == outputQueueSize)
            {
                queueRead = (queueRead + 1) % outputQueueSize;
                --queueCount;
            }

            outputQueue[static_cast<std::size_t>(queueWrite)] = 0.0f;
            queueWrite = (queueWrite + 1) % outputQueueSize;
            ++queueCount;
        }
    }

    void copyRecentInputToOverlap() noexcept
    {
        for (int index = 0; index < partitionSize; ++index)
        {
            inputTimeFrame[static_cast<std::size_t>(index)] = inputTimeFrame[static_cast<std::size_t>(partitionSize + index)];
            inputTimeFrame[static_cast<std::size_t>(partitionSize + index)] = {};
        }
    }

    std::array<std::complex<float>, fftSize * maximumSegments> inputSpectra {};
    std::array<std::complex<float>, fftSize> inputTimeFrame {};
    std::array<std::complex<float>, fftSize> outputSpectrum {};
    std::array<std::complex<float>, fftSize> outputTimeFrame {};
    std::array<float, outputQueueSize> outputQueue {};
    juce::dsp::FFT fft { fftOrder };
    int inputFill = 0;
    int inputSpectrumWrite = 0;
    int inputBlocksStored = 0;
    int queueRead = 0;
    int queueWrite = 0;
    int queueCount = 0;
};

// Multi-stream linear phase region extractor with click safe kernel changes.
//
// Two complete filter lanes are maintained. While one lane sounds, the other
// is fed input only; a range change can therefore crossfade to an already
// warmed convolution instead of restarting from silence. Four streams cover
// stereo audio plus stereo detector extraction.
class LinearPhaseExtractionFilter
{
public:
    static constexpr int maximumStreams = 4;

    void prepare(double sampleRateToUse) noexcept
    {
        sampleRate = sampleRateToUse;
        crossfadeLength = std::max(64, static_cast<int>(std::lround(sampleRateToUse * 0.010)));

        for (auto& lane : lanes)
            for (auto& stream : lane.streams)
                stream.prepare();

        hasCurrentRange = false;
        hasPendingRange = false;
        transitionActive = false;
        streamFades.fill(1.0f);
        streamWarmupSamples.fill(0);
        streamSeen.fill(false);
        streamComplete.fill(false);
        seenStreamCount = 0;
        completedStreamCount = 0;
        transitionSamples = 0;
    }

    void reset() noexcept
    {
        for (auto& lane : lanes)
            for (auto& stream : lane.streams)
                stream.reset();
    }

    void setRangeImmediate(float lowFrequencyHz, float highFrequencyHz, int numTaps) noexcept
    {
        designIntoLane(0, lowFrequencyHz, highFrequencyHz, numTaps);
        activeLane = 0;
        transitionActive = false;
        streamFades.fill(1.0f);
        streamWarmupSamples.fill(0);
        streamSeen.fill(false);
        streamComplete.fill(false);
        seenStreamCount = 0;
        completedStreamCount = 0;
        transitionSamples = 0;
        hasPendingRange = false;
        currentLowFrequencyHz = lowFrequencyHz;
        currentHighFrequencyHz = highFrequencyHz;
        currentNumTaps = normaliseTaps(numTaps);
        hasCurrentRange = true;
        reset();
    }

    void setRange(float lowFrequencyHz, float highFrequencyHz, int numTaps) noexcept
    {
        const auto taps = normaliseTaps(numTaps);

        if (! hasCurrentRange)
        {
            setRangeImmediate(lowFrequencyHz, highFrequencyHz, taps);
            return;
        }

        if (approximatelyEqual(lowFrequencyHz, currentLowFrequencyHz)
            && approximatelyEqual(highFrequencyHz, currentHighFrequencyHz)
            && taps == currentNumTaps
            && ! hasPendingRange)
            return;

        if (transitionActive)
        {
            pendingLowFrequencyHz = lowFrequencyHz;
            pendingHighFrequencyHz = highFrequencyHz;
            pendingNumTaps = taps;
            hasPendingRange = true;
            return;
        }

        startCrossfade(lowFrequencyHz, highFrequencyHz, taps);
    }

    float processSample(int streamIndex, float input) noexcept
    {
        const auto stream = static_cast<std::size_t>(std::clamp(streamIndex, 0, maximumStreams - 1));

        // Outside transitions the inactive lane deliberately discards output
        // after updating input spectra. That halves inverse transform cost
        // while preserving the history needed for a later click safe switch.
        if (! transitionActive)
        {
            auto& activeStream = lanes[static_cast<std::size_t>(activeLane)].streams[stream];
            auto& inactiveStream = lanes[static_cast<std::size_t>(1 - activeLane)].streams[stream];
            const auto activeOutput = activeStream.processSample(input,
                                                                 lanes[static_cast<std::size_t>(activeLane)].filter);
            inactiveStream.processInputOnly(input);
            return activeOutput;
        }

        const auto sourceLane = activeLane;
        const auto targetLane = 1 - activeLane;
        auto& sourceStream = lanes[static_cast<std::size_t>(sourceLane)].streams[stream];
        auto& targetStream = lanes[static_cast<std::size_t>(targetLane)].streams[stream];

        if (stream == 0)
            ++transitionSamples;

        const auto sourceOutput = sourceStream.processSample(input, lanes[static_cast<std::size_t>(sourceLane)].filter);
        const auto targetOutput = targetStream.processSample(input, lanes[static_cast<std::size_t>(targetLane)].filter);

        if (! streamSeen[stream])
        {
            streamSeen[stream] = true;
            ++seenStreamCount;
        }

        // A new convolution cannot produce valid output immediately because
        // its overlap history is still being built. Source output is used
        // during warmup instead of crossfading towards zeros.
        if (streamWarmupSamples[stream] > 0)
        {
            --streamWarmupSamples[stream];
            return sourceOutput;
        }

        const auto targetAmount = streamFades[stream];
        const auto sourceAmount = 1.0f - targetAmount;
        const auto output = sourceOutput * sourceAmount + targetOutput * targetAmount;
        streamFades[stream] = std::min(1.0f, streamFades[stream] + 1.0f / static_cast<float>(crossfadeLength));

        if (streamFades[stream] >= 1.0f && ! streamComplete[stream])
        {
            streamComplete[stream] = true;
            ++completedStreamCount;
        }

        // Streams can be exercised in different orders or not at all during
        // a transition. The timeout prevents one unseen detector stream from
        // pinning the extractor in transition state forever.
        const auto transitionTimedOut = transitionSamples
                                        >= partitionSize * 2 + crossfadeLength + partitionSize * 4;

        if ((completedStreamCount == seenStreamCount) || transitionTimedOut)
            completeTransition();

        return output;
    }

    static constexpr int getAlgorithmLatency() noexcept
    {
        return PartitionedConvolutionStream::getAlgorithmLatency();
    }

    static constexpr int getMaximumTaps() noexcept
    {
        return maximumTaps;
    }

private:
    struct Lane
    {
        PartitionedFilterSpectrum filter;
        std::array<PartitionedConvolutionStream, maximumStreams> streams;
    };

    static constexpr bool approximatelyEqual(float first, float second) noexcept
    {
        const auto diff = first - second;
        return (diff < 0.0f ? -diff : diff) <= 0.0001f;
    }

    static constexpr int normaliseTaps(int numTaps) noexcept
    {
        return std::min(maximumTaps, std::max(65, numTaps | 1));
    }

    void designIntoLane(int laneIndex,
                        float lowFrequencyHz,
                        float highFrequencyHz,
                        int numTaps) noexcept
    {
        designWindowedSincBandPass(lowFrequencyHz,
                                   highFrequencyHz,
                                   normaliseTaps(numTaps),
                                   sampleRate,
                                   impulseScratch.data());
        lanes[static_cast<std::size_t>(laneIndex)].filter.setImpulse(impulseScratch.data(), normaliseTaps(numTaps));
    }

    void startCrossfade(float lowFrequencyHz, float highFrequencyHz, int numTaps) noexcept
    {
        const auto targetLane = 1 - activeLane;
        designIntoLane(targetLane, lowFrequencyHz, highFrequencyHz, numTaps);

        for (auto& stream : lanes[static_cast<std::size_t>(targetLane)].streams)
            stream.invalidateQueuedOutput();

        streamFades.fill(0.0f);
        streamWarmupSamples.fill(partitionSize * 2);
        streamSeen.fill(false);
        streamComplete.fill(false);
        seenStreamCount = 0;
        completedStreamCount = 0;
        transitionSamples = 0;
        transitionActive = true;
        currentLowFrequencyHz = lowFrequencyHz;
        currentHighFrequencyHz = highFrequencyHz;
        currentNumTaps = normaliseTaps(numTaps);
    }

    void completeTransition() noexcept
    {
        activeLane = 1 - activeLane;
        transitionActive = false;
        streamSeen.fill(false);
        streamComplete.fill(false);
        seenStreamCount = 0;
        completedStreamCount = 0;
        transitionSamples = 0;

        if (! hasPendingRange)
            return;

        const auto low = pendingLowFrequencyHz;
        const auto high = pendingHighFrequencyHz;
        const auto taps = pendingNumTaps;
        hasPendingRange = false;

        if (! approximatelyEqual(low, currentLowFrequencyHz)
            || ! approximatelyEqual(high, currentHighFrequencyHz)
            || taps != currentNumTaps)
            startCrossfade(low, high, taps);
    }

    std::array<Lane, 2> lanes;
    std::array<float, maximumTaps> impulseScratch {};
    double sampleRate = 48000.0;
    int crossfadeLength = 480;
    int activeLane = 0;
    int seenStreamCount = 0;
    int completedStreamCount = 0;
    int transitionSamples = 0;
    std::array<float, maximumStreams> streamFades {};
    std::array<int, maximumStreams> streamWarmupSamples {};
    std::array<bool, maximumStreams> streamSeen {};
    std::array<bool, maximumStreams> streamComplete {};
    bool transitionActive = false;
    bool hasCurrentRange = false;
    float currentLowFrequencyHz = 20.0f;
    float currentHighFrequencyHz = 20000.0f;
    int currentNumTaps = 2049;
    bool hasPendingRange = false;
    float pendingLowFrequencyHz = 20.0f;
    float pendingHighFrequencyHz = 20000.0f;
    int pendingNumTaps = 2049;
};
}
using LinearPhaseExtractionFilter = linearphase::LinearPhaseExtractionFilter;
}
