#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace strata
{
class SpectrumAnalyser
{
public:
    static constexpr int fftOrder = 11;
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int numSpectrumBins = fftSize / 2 + 1;
    static constexpr int fifoCapacity = fftSize * 4;
    static constexpr int hopSize = fftSize / 2;

    SpectrumAnalyser() = default;

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::max(1000.0, newSampleRate);
        fifo.reset();
        recentSamples.fill(0.0f);
        fftBuffer.fill(0.0f);
        magnitudes.fill(0.0f);
        smoothedMagnitudes.fill(0.0f);
        recentWriteIndex = 0;
        samplesCaptured = 0;
        samplesSinceFrame = 0;
        hasFirstFrame = false;
        frameCount.store(0, std::memory_order_relaxed);
    }

    void pushSamples(const juce::AudioBuffer<float>& buffer, int maximumSamples = -1) noexcept
    {
        const auto numSamples = maximumSamples >= 0 ? std::min(buffer.getNumSamples(), maximumSamples)
                                                    : buffer.getNumSamples();
        const auto numChannels = buffer.getNumChannels();

        if (numSamples <= 0 || numChannels <= 0)
            return;

        auto write = fifo.write(numSamples);
        int sourceSample = 0;

        write.forEach([&](int destination) {
            auto mixed = 0.0f;
            const auto reciprocalChannelCount = 1.0f / static_cast<float>(numChannels);

            for (int channel = 0; channel < numChannels; ++channel)
                mixed += buffer.getReadPointer(channel)[sourceSample] * reciprocalChannelCount;

            fifoData[static_cast<std::size_t>(destination)] = mixed;
            ++sourceSample;
        });
    }

    void processFifo() noexcept
    {
        auto numNewSamples = 0;

        for (;;)
        {
            const auto numReady = fifo.getNumReady();

            if (numReady <= 0)
                break;

            auto read = fifo.read(numReady);
            numNewSamples += read.blockSize1 + read.blockSize2;

            read.forEach([&](int source) {
                recentSamples[static_cast<std::size_t>(recentWriteIndex)] = fifoData[static_cast<std::size_t>(source)];
                recentWriteIndex = (recentWriteIndex + 1) % fftSize;
            });
        }

        if (numNewSamples <= 0)
            return;

        samplesCaptured = std::min(samplesCaptured + numNewSamples, fftSize);
        samplesSinceFrame += numNewSamples;

        if (samplesCaptured < fftSize || samplesSinceFrame < hopSize)
            return;

        samplesSinceFrame = 0;
        produceFrame();
    }

    int getNumBins() const noexcept
    {
        return numSpectrumBins;
    }

    float getMagnitude(int bin) const noexcept
    {
        return smoothedMagnitudes[static_cast<std::size_t>(std::clamp(bin, 0, numSpectrumBins - 1))];
    }

    double getBinFrequency(int bin) const noexcept
    {
        return static_cast<double>(bin) * sampleRate / static_cast<double>(fftSize);
    }

    std::uint64_t getFrameCount() const noexcept
    {
        return frameCount.load(std::memory_order_relaxed);
    }

private:
    void produceFrame() noexcept
    {
        for (int index = 0; index < fftSize; ++index)
        {
            const auto sourceIndex = (recentWriteIndex + index) % fftSize;
            fftBuffer[static_cast<std::size_t>(index)] = recentSamples[static_cast<std::size_t>(sourceIndex)];
        }

        std::fill(fftBuffer.begin() + fftSize, fftBuffer.end(), 0.0f);
        window.multiplyWithWindowingTable(fftBuffer.data(), static_cast<std::size_t>(fftSize));
        fft.performRealOnlyForwardTransform(fftBuffer.data(), true);

        constexpr float smoothingAmount = 0.35f;

        for (int bin = 0; bin < numSpectrumBins; ++bin)
        {
            const auto real = fftBuffer[static_cast<std::size_t>(bin * 2)];
            const auto imaginary = fftBuffer[static_cast<std::size_t>(bin * 2 + 1)];
            const auto magnitude = std::sqrt(real * real + imaginary * imaginary)
                                   / static_cast<float>(fftSize / 2);
            auto& smoothed = smoothedMagnitudes[static_cast<std::size_t>(bin)];
            smoothed = hasFirstFrame ? smoothed + (magnitude - smoothed) * smoothingAmount
                                     : magnitude;
            magnitudes[static_cast<std::size_t>(bin)] = magnitude;
        }

        hasFirstFrame = true;
        frameCount.fetch_add(1, std::memory_order_relaxed);
    }

    double sampleRate = 48000.0;
    juce::AbstractFifo fifo { fifoCapacity };
    std::array<float, fifoCapacity> fifoData {};
    std::array<float, fftSize> recentSamples {};
    std::array<float, fftSize * 2> fftBuffer {};
    std::array<float, numSpectrumBins> magnitudes {};
    std::array<float, numSpectrumBins> smoothedMagnitudes {};
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { static_cast<std::size_t>(fftSize),
                                                 juce::dsp::WindowingFunction<float>::hann };
    int recentWriteIndex = 0;
    int samplesCaptured = 0;
    int samplesSinceFrame = 0;
    bool hasFirstFrame = false;
    std::atomic<std::uint64_t> frameCount { 0 };
};

class SpectrumAnalyserProvider
{
public:
    virtual ~SpectrumAnalyserProvider() = default;
    virtual SpectrumAnalyser& getSpectrumAnalyser() = 0;
    virtual SpectrumAnalyser& getPreSpectrumAnalyser() { return getSpectrumAnalyser(); }
    virtual SpectrumAnalyser& getPostSpectrumAnalyser() { return getSpectrumAnalyser(); }
};
}
