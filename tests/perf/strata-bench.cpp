#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string_view>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int blockSize = 512;
constexpr int channels = 2;
constexpr double warmUpSeconds = 0.5;
constexpr double renderSeconds = 10.0;
constexpr int maxBands = 32;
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
    processor.prepareToPlay(kSampleRate, blockSize);

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(0x5eed);

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < blockSize; ++sample)
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);

    const auto renderBlocks = static_cast<std::int64_t>((kSampleRate * renderSeconds) / blockSize);
    const auto warmUpBlocks = static_cast<std::int64_t>((kSampleRate * warmUpSeconds) / blockSize);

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

struct CallbackTiming
{
    double p50Ns = 0.0;
    double p95Ns = 0.0;
    double p99Ns = 0.0;
    double maxNs = 0.0;
    std::int64_t overBudgetBlocks = 0;
    double blockBudgetNs = 0.0;
};

bool runCallbackTiming(int activeBands, CallbackTiming& timing)
{
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());

    if (processor == nullptr || ! configureBands(*processor, activeBands, true))
        return false;

    processor->prepareToPlay(kSampleRate, blockSize);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(0x71a1);
    constexpr int timedBlocks = 5000;
    std::vector<double> callbackTimesNs;
    callbackTimesNs.reserve(timedBlocks);

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < blockSize; ++sample)
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);

    for (int block = 0; block < timedBlocks; ++block)
    {
        const auto start = std::chrono::steady_clock::now();
        processor->processBlock(buffer, midi);
        const auto end = std::chrono::steady_clock::now();
        const auto duration = std::chrono::duration<double, std::nano>(end - start).count();
        callbackTimesNs.push_back(duration);
    }

    processor->releaseResources();
    std::sort(callbackTimesNs.begin(), callbackTimesNs.end());
    const auto percentile = [&callbackTimesNs](double proportion)
    {
        const auto index = static_cast<std::size_t>(
            std::ceil(proportion * static_cast<double>(callbackTimesNs.size())) - 1.0);
        return callbackTimesNs[std::min(index, callbackTimesNs.size() - 1)];
    };

    timing.p50Ns = percentile(0.50);
    timing.p95Ns = percentile(0.95);
    timing.p99Ns = percentile(0.99);
    timing.maxNs = callbackTimesNs.back();
    timing.blockBudgetNs = static_cast<double>(blockSize) / kSampleRate * 1.0e9;
    timing.overBudgetBlocks = static_cast<std::int64_t>(std::count_if(
        callbackTimesNs.begin(), callbackTimesNs.end(),
        [&timing](double duration) { return duration > timing.blockBudgetNs; }));
    return true;
}
}

int main(int argc, char* argv[])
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

    std::printf("scenario=zero_bands ns_per_sample=%.3f\n", zeroBands);
    std::printf("scenario=flat_32_bands ns_per_sample=%.3f\n", flat32);
    std::printf("scenario=active_32_bands ns_per_sample=%.3f\n", active32);
    std::printf("scenario=active_8_region_bands ns_per_sample=%.3f\n", regions8);
    std::printf("scenario=linear_1_region_medium ns_per_sample=%.3f\n", linear1Medium);
    std::printf("scenario=linear_8_regions_medium ns_per_sample=%.3f\n", linear8Medium);
    std::printf("scenario=linear_8_regions_high ns_per_sample=%.3f\n", linear8High);
    std::printf("sample_rate=%.0f block_size=%d channels=%d seconds=%.1f\n",
                kSampleRate, blockSize, channels, renderSeconds);
    std::printf("flat_32_incremental_cost_ns_per_sample=%.3f\n", flatBandCost);

    for (int index = 1; index < argc; ++index)
        if (std::string_view(argv[index]) == "--profile-callbacks")
        {
            CallbackTiming timing;

            if (! runCallbackTiming(maxBands, timing))
            {
                std::fprintf(stderr, "failed to configure callback timing scenario\n");
                return 1;
            }

            std::printf("callback_profile=scenario_active_32_bands block_budget_ns=%.0f "
                        "p50_ns=%.0f p95_ns=%.0f p99_ns=%.0f max_ns=%.0f "
                        "over_budget_blocks=%lld samples=%d\n",
                        timing.blockBudgetNs, timing.p50Ns, timing.p95Ns, timing.p99Ns,
                        timing.maxNs, static_cast<long long>(timing.overBudgetBlocks),
                        5000);
        }

    return 0;
}
