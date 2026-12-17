#pragma once

#include "../IntegerBlockDelayLine.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace strata
{
enum class SaturationModel
{
    clean = 0,
    tube = 1,
    tape = 2
};

// Memoryless nonlinearities used inside the oversampled chain. Keeping the
// shapers memoryless makes aliasing behaviour dominated by the oversampling
// design rather than by hidden recursive state, and keeps every model safe
// to crossfade sample by sample.
class SaturationWaveshaper
{
public:
    static float processSample(SaturationModel model, float input, float driveGain) noexcept
    {
        // Unity drive is a true bypass. Besides saving work, this avoids
        // introducing small normalisation or approximation error when the
        // user has effectively asked for no saturation.
        if (driveGain <= 1.000001f)
            return input;

        switch (model)
        {
            case SaturationModel::clean:
            {
                const auto effectiveDrive = 1.0f + (driveGain - 1.0f) * 0.20f;
                const auto driven = input * effectiveDrive;
                return shapeClean(driven) / normalisation(shapeClean(effectiveDrive));
            }

            case SaturationModel::tube:
            {
                const auto driven = input * driveGain;
                return shapeTube(driven) / normalisation(shapeTube(driveGain));
            }

            case SaturationModel::tape:
            {
                const auto driven = input * driveGain;
                return shapeTape(driven) / normalisation(shapeTape(driveGain));
            }
        }

        return input;
    }

private:
    // Rational tanh approximation clamped to its accurate centre region.
    // It is much cheaper than libm tanh in a per sample oversampled loop,
    // while the clamp prevents the polynomial denominator behaviour from
    // becoming the dominant nonlinearity at extreme inputs.
    static float fastTanh(float value) noexcept
    {
        const auto x = std::clamp(value, -3.0f, 3.0f);
        const auto x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    // Clean adds a small even component to a mostly odd curve. That produces
    // restrained harmonic enrichment rather than the obviously asymmetric
    // character of the tube model.
    static float shapeClean(float value) noexcept
    {
        const auto odd = fastTanh(value);
        return odd + 0.055f * odd * odd;
    }

    // Tube uses different positive and negative curvature. The asymmetry is
    // deliberate: it creates even harmonics associated with single ended
    // valve stages instead of only the odd harmonics of a symmetric clipper.
    static float shapeTube(float value) noexcept
    {
        return value >= 0.0f
               ? fastTanh(0.50f * value)
               : 0.30f * fastTanh(value);
    }

    // Tape is a cubic soft clip saturating at two thirds full scale. The
    // polynomial is exact below the corner and constant beyond it, avoiding
    // a discontinuous first derivative at the transition.
    static float shapeTape(float value) noexcept
    {
        constexpr float twoThirds = 2.0f / 3.0f;
        const auto magnitude = std::abs(value);

        if (magnitude >= 1.0f)
            return std::copysign(twoThirds, value);

        return value - value * value * value / 3.0f;
    }

    static float normalisation(float positiveFullScale) noexcept
    {
        return std::max(0.05f, std::abs(positiveFullScale));
    }
};

namespace detail
{
// Compile time style Kaiser window support. The truncated power series is
// accurate for the fixed small beta values used here and avoids pulling a
// special functions dependency into the audio target.
inline double besselI0(double value) noexcept
{
    auto sum = 1.0;
    auto term = 1.0;
    const auto x2Over4 = value * value * 0.25;

    for (int index = 1; index < 40; ++index)
    {
        term *= x2Over4 / (static_cast<double>(index) * static_cast<double>(index));
        sum += term;

        if (term < 1.0e-15)
            break;
    }

    return sum;
}

// Designs a 65 tap Kaiser windowed half band filter. Half band symmetry
// makes every even coefficient away from centre zero, so only the odd
// coefficients are stored and multiplied. This roughly halves convolution
// cost in both interpolation and decimation.
inline void computeHalfBandCoefficients(std::array<float, 32>& oddCoefficients,
                                        double outputScale) noexcept
{
    constexpr int numTaps = 65;
    constexpr int centreTap = numTaps / 2;
    constexpr double pi = juce::MathConstants<double>::pi;
    constexpr double beta = 8.6;
    const auto denominator = besselI0(beta);
    std::array<double, 32> unnormalised {};
    auto oddSum = 0.0;

    for (int coefficientIndex = 0; coefficientIndex < 32; ++coefficientIndex)
    {
        const auto tapIndex = coefficientIndex * 2 + 1;
        const auto offset = static_cast<double>(tapIndex - centreTap);
        const auto sinc = std::sin(0.5 * pi * offset) / (pi * offset);
        const auto windowPosition = static_cast<double>(tapIndex) / static_cast<double>(numTaps - 1);
        const auto windowArgument = beta * std::sqrt(std::max(0.0, 1.0 - (2.0 * windowPosition - 1.0)
                                                                        * (2.0 * windowPosition - 1.0)));
        const auto window = besselI0(windowArgument) / denominator;
        unnormalised[static_cast<std::size_t>(coefficientIndex)] = sinc * window;
        oddSum += unnormalised[static_cast<std::size_t>(coefficientIndex)];
    }

    const auto scale = outputScale * 0.5 / oddSum;

    for (int coefficientIndex = 0; coefficientIndex < 32; ++coefficientIndex)
        oddCoefficients[static_cast<std::size_t>(coefficientIndex)] =
            static_cast<float>(unnormalised[static_cast<std::size_t>(coefficientIndex)] * scale);
}
}

// Polyphase half band interpolation stage. Original samples pass through
// the centre tap phase while intervening samples are reconstructed with the
// odd coefficient phase; this split is what makes the filter efficient.
class HalfBandInterpolator
{
public:
    static constexpr int numTaps = 65;
    static constexpr int centreTap = numTaps / 2;
    static constexpr int numOddCoefficients = centreTap;
    static constexpr int groupDelaySamples = centreTap;

    void prepare() noexcept
    {
        detail::computeHalfBandCoefficients(coefficients, 2.0);
        reset();
    }

    void reset() noexcept
    {
        history.fill(0.0f);
        writePosition = 0;
    }

    void processBlock(const float* input, float* output, int numInputSamples) noexcept
    {
        for (int sample = 0; sample < numInputSamples; ++sample)
        {
            history[static_cast<std::size_t>(writePosition)] = input[sample];

            auto interpolated = 0.0f;

            for (int coefficientIndex = 0; coefficientIndex < numOddCoefficients; ++coefficientIndex)
                interpolated += coefficients[static_cast<std::size_t>(coefficientIndex)]
                                * readHistory(coefficientIndex);

            output[sample * 2] = readHistory(centreTap / 2);
            output[sample * 2 + 1] = interpolated;
            writePosition = (writePosition + 1) % static_cast<int>(history.size());
        }
    }

private:
    float readHistory(int age) const noexcept
    {
        auto position = writePosition - age;

        while (position < 0)
            position += static_cast<int>(history.size());

        return history[static_cast<std::size_t>(position)];
    }

    std::array<float, numOddCoefficients> coefficients {};
    std::array<float, numTaps> history {};
    int writePosition = 0;
};

// Complementary half band decimation stage. Filtering occurs before sample
// discarding so nonlinear harmonics above the destination Nyquist are
// attenuated instead of folding directly back into the audible band.
class HalfBandDecimator
{
public:
    static constexpr int numTaps = 65;
    static constexpr int centreTap = numTaps / 2;
    static constexpr int numOddCoefficients = centreTap;
    static constexpr int groupDelaySamples = centreTap;

    void prepare() noexcept
    {
        detail::computeHalfBandCoefficients(coefficients, 1.0);
        reset();
    }

    void reset() noexcept
    {
        history.fill(0.0f);
        writePosition = 0;
    }

    void processBlock(const float* input, float* output, int numInputSamples) noexcept
    {
        for (int sample = 0; sample < numInputSamples; ++sample)
        {
            history[static_cast<std::size_t>(writePosition)] = input[sample];
            writePosition = (writePosition + 1) % static_cast<int>(history.size());

            if ((sample & 1) != 0)
                continue;

            auto filtered = 0.5f * readHistory(centreTap);

            for (int coefficientIndex = 0; coefficientIndex < numOddCoefficients; ++coefficientIndex)
                filtered += coefficients[static_cast<std::size_t>(coefficientIndex)]
                            * readHistory(coefficientIndex * 2 + 1);

            output[sample / 2] = filtered;
        }
    }

private:
    float readHistory(int age) const noexcept
    {
        auto position = writePosition - 1 - age;

        while (position < 0)
            position += static_cast<int>(history.size());

        return history[static_cast<std::size_t>(position)];
    }

    std::array<float, numOddCoefficients> coefficients {};
    std::array<float, numTaps> history {};
    int writePosition = 0;
};

// Oversampled saturation engine for one band.
//
// The processor always compensates paths to the maximum 8x latency even
// when a lower factor is selected. That fixed total delay lets oversampling
// quality change without changing host visible latency or losing alignment
// against unsaturated band material.
class BandSaturationProcessor
{
public:
    static constexpr int maximumChannels = 2;
    static constexpr int maximumFactor = 8;
    static constexpr int latency2xSamples = HalfBandInterpolator::groupDelaySamples / 2
                                            + HalfBandDecimator::groupDelaySamples / 2;
    static constexpr int latency4xSamples = latency2xSamples
                                            + (HalfBandInterpolator::groupDelaySamples
                                               + HalfBandDecimator::groupDelaySamples) / 4;
    static constexpr int latency8xSamples = latency4xSamples
                                            + (HalfBandInterpolator::groupDelaySamples
                                               + HalfBandDecimator::groupDelaySamples) / 8;
    static constexpr int maximumLatencySamples = latency8xSamples;

    void prepare(double sampleRate, int maximumBlockSize)
    {
        for (auto& channelInterpolators : interpolators)
            for (auto& interpolator : channelInterpolators)
                interpolator.prepare();

        for (auto& channelDecimators : decimators)
            for (auto& decimator : channelDecimators)
                decimator.prepare();

        rate2Buffer.setSize(maximumChannels, maximumBlockSize * 2, false, false, true);
        rate4Buffer.setSize(maximumChannels, maximumBlockSize * 4, false, false, true);
        rate8Buffer.setSize(maximumChannels, maximumBlockSize * 8, false, false, true);
        baseRateBuffer.setSize(maximumChannels, maximumBlockSize, false, false, true);
        wetAmountBuffer.setSize(1, maximumBlockSize, false, false, true);
        compensationDelay.prepare(maximumChannels, maximumLatencySamples, maximumBlockSize);
        referenceDelay.prepare(maximumChannels, maximumLatencySamples, maximumBlockSize);
        deltaDelay.prepare(maximumChannels, maximumLatencySamples, maximumBlockSize);
        delayedDeltaBuffer.setSize(maximumChannels, maximumBlockSize, false, false, true);
        driveSmoothed.reset(sampleRate, 0.020);
        mixSmoothed.reset(sampleRate, 0.020);
        enableSmoothed.reset(sampleRate, 0.020);
        prepared = true;
    }

    void snapToTargets() noexcept
    {
        driveSmoothed.setCurrentAndTargetValue(driveSmoothed.getTargetValue());
        mixSmoothed.setCurrentAndTargetValue(mixSmoothed.getTargetValue());
        enableSmoothed.setCurrentAndTargetValue(enableSmoothed.getTargetValue());
    }

    void reset() noexcept
    {
        for (auto& channelInterpolators : interpolators)
            for (auto& interpolator : channelInterpolators)
                interpolator.reset();

        for (auto& channelDecimators : decimators)
            for (auto& decimator : channelDecimators)
                decimator.reset();

        compensationDelay.reset();
        referenceDelay.reset();
        deltaDelay.reset();
        rate2Buffer.clear();
        rate4Buffer.clear();
        rate8Buffer.clear();
        baseRateBuffer.clear();
        wetAmountBuffer.clear();
        delayedDeltaBuffer.clear();
        modelCrossfadePosition = 1 << 30;
    }

    void setTargetParameters(SaturationModel model,
                             float driveDb,
                             float mixPercent,
                             int factor,
                             bool enabled) noexcept
    {
        // Waveshaper changes are crossfaded rather than hard switched. The
        // models can differ substantially at the same input, so an immediate
        // switch would create a wideband click even when drive is modest.
        if (model != currentModel)
        {
            previousModel = currentModel;
            currentModel = model;
            modelCrossfadePosition = 0;
        }

        oversamplingFactor = factor == 8 ? 8 : factor == 4 ? 4 : 2;
        driveSmoothed.setTargetValue(juce::Decibels::decibelsToGain(driveDb));
        mixSmoothed.setTargetValue(juce::jlimit(0.0f, 1.0f, mixPercent / 100.0f));
        enableSmoothed.setTargetValue(enabled ? 1.0f : 0.0f);
    }

    bool requiresProcessing() const noexcept
    {
        return enableSmoothed.isSmoothing()
               || enableSmoothed.getTargetValue() > 0.0001f
               || enableSmoothed.getCurrentValue() > 0.0001f;
    }

    static constexpr int latencyForFactor(int factor) noexcept
    {
        return factor >= 8 ? latency8xSamples : factor >= 4 ? latency4xSamples : latency2xSamples;
    }

    void processBlock(const juce::AudioBuffer<float>& processedInput,
                      const juce::AudioBuffer<float>& referenceInput,
                      juce::AudioBuffer<float>& processedOutput,
                      juce::AudioBuffer<float>& referenceOutput,
                      int numSamples,
                      const juce::AudioBuffer<float>* deltaInput = nullptr) noexcept
    {
        if (! prepared)
            return;

        const auto factor = oversamplingFactor;
        const auto numChannels = std::min({ processedInput.getNumChannels(),
                                            referenceInput.getNumChannels(),
                                            processedOutput.getNumChannels(),
                                            referenceOutput.getNumChannels(),
                                            maximumChannels });
        const auto numDeltaChannels = deltaInput != nullptr
                                      ? std::min({ deltaInput->getNumChannels(),
                                                   delayedDeltaBuffer.getNumChannels(),
                                                   numChannels })
                                      : 0;

        // Cascaded half band stages are cheaper and numerically simpler than
        // one very long 8x resampling filter. Each stage sees a progressively
        // wider Nyquist margin before the nonlinearity is applied.
        for (int channel = 0; channel < numChannels; ++channel)
        {
            interpolators[static_cast<std::size_t>(channel)][0].processBlock(
                processedInput.getReadPointer(channel), rate2Buffer.getWritePointer(channel), numSamples);

            if (factor >= 4)
                interpolators[static_cast<std::size_t>(channel)][1].processBlock(
                    rate2Buffer.getReadPointer(channel), rate4Buffer.getWritePointer(channel), numSamples * 2);

            if (factor >= 8)
                interpolators[static_cast<std::size_t>(channel)][2].processBlock(
                    rate4Buffer.getReadPointer(channel), rate8Buffer.getWritePointer(channel), numSamples * 4);
        }

        auto& highRateBuffer = factor >= 8 ? rate8Buffer : factor >= 4 ? rate4Buffer : rate2Buffer;
        const auto crossfadeLength = modelCrossfadeLengthForFactor(factor);

        for (int baseSample = 0; baseSample < numSamples; ++baseSample)
        {
            const auto drive = driveSmoothed.getNextValue();
            const auto mix = mixSmoothed.getNextValue();
            const auto enable = enableSmoothed.getNextValue();
            const auto wetAmount = mix * enable;
            wetAmountBuffer.setSample(0, baseSample, wetAmount);

            for (int repeat = 0; repeat < factor; ++repeat)
            {
                const auto highIndex = baseSample * factor + repeat;
                const auto crossfadeAmount = advanceModelCrossfade(crossfadeLength);

                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto* samples = highRateBuffer.getWritePointer(channel);
                    const auto dry = samples[highIndex];
                    const auto current = SaturationWaveshaper::processSample(currentModel, dry, drive);
                    auto wet = current;

                    if (crossfadeAmount < 1.0f)
                    {
                        const auto previous = SaturationWaveshaper::processSample(previousModel, dry, drive);
                        wet = previous + crossfadeAmount * (current - previous);
                    }

                    samples[highIndex] = wet;
                }
            }
        }

        for (int channel = 0; channel < numChannels; ++channel)
        {
            if (factor >= 8)
                decimators[static_cast<std::size_t>(channel)][2].processBlock(
                    rate8Buffer.getReadPointer(channel), rate4Buffer.getWritePointer(channel), numSamples * 8);

            if (factor >= 4)
                decimators[static_cast<std::size_t>(channel)][1].processBlock(
                    rate4Buffer.getReadPointer(channel), rate2Buffer.getWritePointer(channel), numSamples * 4);

            decimators[static_cast<std::size_t>(channel)][0].processBlock(
                rate2Buffer.getReadPointer(channel), baseRateBuffer.getWritePointer(channel), numSamples * 2);
        }

        // Pad the selected factor to the fixed maximum latency. referenceDelay
        // uses the maximum directly, so saturated, reference and externally
        // reconstructed delta paths all emerge in one sample aligned time
        // coordinate regardless of oversampling choice.
        const auto compensationSamples = maximumLatencySamples - latencyForFactor(factor);
        compensationDelay.writeBlock(baseRateBuffer, numSamples);
        compensationDelay.readBlock(compensationSamples, processedOutput, numSamples);
        referenceDelay.writeBlock(referenceInput, numSamples);
        referenceDelay.readBlock(maximumLatencySamples, referenceOutput, numSamples);

        if (deltaInput != nullptr)
        {
            deltaDelay.writeBlock(*deltaInput, numSamples);
            deltaDelay.readBlock(maximumLatencySamples, delayedDeltaBuffer, numSamples);
        }

        for (int channel = 0; channel < numChannels; ++channel)
        {
            auto* processed = processedOutput.getWritePointer(channel);
            const auto* reference = referenceOutput.getReadPointer(channel);

            for (int sample = 0; sample < numSamples; ++sample)
            {
                const auto wetAmount = wetAmountBuffer.getSample(0, sample);
                processed[sample] = reference[sample] + wetAmount * (processed[sample] - reference[sample]);

                if (channel < numDeltaChannels)
                    processed[sample] += delayedDeltaBuffer.getSample(channel, sample);
            }
        }
    }

private:
    static constexpr int modelCrossfadeBaseSamples = 64;

    static constexpr int modelCrossfadeLengthForFactor(int factor) noexcept
    {
        return modelCrossfadeBaseSamples * factor;
    }

    // Crossfade length scales with oversampling factor so it represents a
    // consistent base rate duration even though the nonlinear stage runs at
    // a higher sample rate.
    float advanceModelCrossfade(int crossfadeLength) noexcept
    {
        if (modelCrossfadePosition >= crossfadeLength)
            return 1.0f;

        const auto amount = static_cast<float>(modelCrossfadePosition)
                            / static_cast<float>(crossfadeLength);
        ++modelCrossfadePosition;
        return amount;
    }

    std::array<std::array<HalfBandInterpolator, 3>, maximumChannels> interpolators;
    std::array<std::array<HalfBandDecimator, 3>, maximumChannels> decimators;
    juce::AudioBuffer<float> rate2Buffer;
    juce::AudioBuffer<float> rate4Buffer;
    juce::AudioBuffer<float> rate8Buffer;
    juce::AudioBuffer<float> baseRateBuffer;
    juce::AudioBuffer<float> wetAmountBuffer;
    IntegerBlockDelayLine compensationDelay;
    IntegerBlockDelayLine referenceDelay;
    IntegerBlockDelayLine deltaDelay;
    juce::AudioBuffer<float> delayedDeltaBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> driveSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> mixSmoothed { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> enableSmoothed { 0.0f };
    SaturationModel currentModel = SaturationModel::clean;
    SaturationModel previousModel = SaturationModel::clean;
    int oversamplingFactor = 2;
    int modelCrossfadePosition = 1 << 30;
    bool prepared = false;
};
}
