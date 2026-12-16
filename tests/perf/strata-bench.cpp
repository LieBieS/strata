#include <juce_audio_processors/juce_audio_processors.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;
constexpr int channels = 2;
constexpr double warmUpSeconds = 0.5;
constexpr double renderSeconds = 10.0;
constexpr int maxBands = 32;
constexpr double passthroughBaselineNsPerSample = 0.062;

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

bool setFloatParameter(juce::AudioProcessor& processor, const juce::String& id, float value)
{
    auto* parameter = findParameter(processor, id);
    auto* rangedParameter = dynamic_cast<juce::RangedAudioParameter*>(parameter);

    if (rangedParameter == nullptr)
        return false;

    parameter->setValueNotifyingHost(rangedParameter->convertTo0to1(value));
    return true;
}

bool configureBands(juce::AudioProcessor& processor, int activeBands, bool nonFlat)
{
    for (int index = 0; index < maxBands; ++index)
    {
        const auto prefix = "band" + juce::String(index);
        auto* active = findParameter(processor, prefix + "Active");

        if (active == nullptr)
            return false;

        active->setValueNotifyingHost(index < activeBands ? 1.0f : 0.0f);

        const auto frequency = 20.0f * std::pow(1000.0f, static_cast<float>(index) / 31.0f);
        const auto gain = nonFlat && index < activeBands
                              ? (index % 2 == 0 ? 6.0f : -3.0f)
                              : 0.0f;

        if (! setFloatParameter(processor, prefix + "Frequency", frequency)
            || ! setFloatParameter(processor, prefix + "Gain", gain)
            || ! setFloatParameter(processor, prefix + "Q", 1.0f))
            return false;
    }

    return true;
}

double runScenario(juce::AudioProcessor& processor)
{
    processor.prepareToPlay(sampleRate, blockSize);

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(0x5eed);

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < blockSize; ++sample)
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);

    const auto renderBlocks = static_cast<std::int64_t>((sampleRate * renderSeconds) / blockSize);
    const auto warmUpBlocks = static_cast<std::int64_t>((sampleRate * warmUpSeconds) / blockSize);

    for (std::int64_t block = 0; block < warmUpBlocks; ++block)
        processor.processBlock(buffer, midi);

    const auto start = std::chrono::steady_clock::now();

    for (std::int64_t block = 0; block < renderBlocks; ++block)
        processor.processBlock(buffer, midi);

    const auto end = std::chrono::steady_clock::now();
    const auto elapsedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
    const auto totalFrames = renderBlocks * blockSize;
    processor.releaseResources();

    return static_cast<double>(elapsedNs) / static_cast<double>(totalFrames);
}


bool configureRegionBands(juce::AudioProcessor& processor, int activeBands)
{
    for (int index = 0; index < maxBands; ++index)
    {
        const auto prefix = "band" + juce::String(index);
        auto* active = findParameter(processor, prefix + "Active");

        if (active == nullptr)
            return false;

        active->setValueNotifyingHost(index < activeBands ? 1.0f : 0.0f);

        if (index >= activeBands)
            continue;

        const auto low = 20.0f * std::pow(1000.0f, static_cast<float>(index) / 8.0f);
        const auto high = 20.0f * std::pow(1000.0f, static_cast<float>(index + 1) / 8.0f);

        if (! setFloatParameter(processor, prefix + "Type", 1.0f)
            || ! setFloatParameter(processor, prefix + "LowFrequency", low)
            || ! setFloatParameter(processor, prefix + "HighFrequency", high)
            || ! setFloatParameter(processor, prefix + "Slope", 3.0f)
            || ! setFloatParameter(processor, prefix + "DynamicsMode", 2.0f)
            || ! setFloatParameter(processor, prefix + "Threshold", -20.0f)
            || ! setFloatParameter(processor, prefix + "Ratio", 4.0f)
            || ! setFloatParameter(processor, prefix + "Attack", 1.0f)
            || ! setFloatParameter(processor, prefix + "Release", 100.0f))
            return false;
    }

    return true;
}

double runRegionScenario(int activeBands)
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());

    if (processor == nullptr || ! configureRegionBands(*processor, activeBands))
        return -1.0;

    return runScenario(*processor);
}

double runLinearRegionScenario(int activeBands, float resolutionChoice)
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());

    if (processor == nullptr || ! configureRegionBands(*processor, activeBands)
        || ! setFloatParameter(*processor, "mode", 1.0f)
        || ! setFloatParameter(*processor, "linearPhaseResolution", resolutionChoice))
        return -1.0;

    return runScenario(*processor);
}

double runConfiguredScenario(int activeBands, bool nonFlat)
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());

    if (processor == nullptr || ! configureBands(*processor, activeBands, nonFlat))
        return -1.0;

    return runScenario(*processor);
}
}

int main()
{
    const auto zeroBands = runConfiguredScenario(0, false);
    const auto flat32 = runConfiguredScenario(maxBands, false);
    const auto active32 = runConfiguredScenario(maxBands, true);
    const auto regions8 = runRegionScenario(8);
    const auto linear1Medium = runLinearRegionScenario(1, 1.0f);
    const auto linear8Medium = runLinearRegionScenario(8, 1.0f);
    const auto linear8High = runLinearRegionScenario(8, 2.0f);

    if (zeroBands < 0.0 || flat32 < 0.0 || active32 < 0.0 || regions8 < 0.0
        || linear1Medium < 0.0 || linear8Medium < 0.0 || linear8High < 0.0)
    {
        std::fprintf(stderr, "failed to configure benchmark scenario\n");
        return 1;
    }

    const auto flatBandCost = flat32 - zeroBands;
    const auto flatLimit = passthroughBaselineNsPerSample * 2.0;
    const auto flatPasses = flatBandCost < flatLimit;

    std::printf("scenario=zero_bands ns_per_sample=%.3f\n", zeroBands);
    std::printf("scenario=flat_32_bands ns_per_sample=%.3f\n", flat32);
    std::printf("scenario=active_32_bands ns_per_sample=%.3f\n", active32);
    std::printf("scenario=active_8_region_bands ns_per_sample=%.3f\n", regions8);
    std::printf("scenario=linear_1_region_medium ns_per_sample=%.3f\n", linear1Medium);
    std::printf("scenario=linear_8_regions_medium ns_per_sample=%.3f\n", linear8Medium);
    std::printf("scenario=linear_8_regions_high ns_per_sample=%.3f\n", linear8High);
    std::printf("sample_rate=%.0f block_size=%d channels=%d seconds=%.1f\n",
                sampleRate, blockSize, channels, renderSeconds);
    std::printf("flat_32_incremental_cost_ns_per_sample=%.3f\n", flatBandCost);
    std::printf("flat_32_limit_ns_per_sample=%.3f result=%s\n",
                flatLimit, flatPasses ? "PASS" : "FAIL");

    return flatPasses ? 0 : 1;
}
