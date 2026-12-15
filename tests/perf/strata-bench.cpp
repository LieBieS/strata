#include <juce_audio_processors/juce_audio_processors.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main()
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;
    constexpr int channels = 2;
    constexpr double warmUpSeconds = 0.5;
    constexpr double renderSeconds = 10.0;

    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());

    if (processor == nullptr)
    {
        std::fprintf(stderr, "failed to create processor\n");
        return 1;
    }

    processor->prepareToPlay(sampleRate, blockSize);

    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::MidiBuffer midi;
    juce::Random random(0x5eed);

    for (int channel = 0; channel < channels; ++channel)
        for (int sample = 0; sample < blockSize; ++sample)
            buffer.setSample(channel, sample, random.nextFloat() * 2.0f - 1.0f);

    const auto renderBlocks = static_cast<std::int64_t>((sampleRate * renderSeconds) / blockSize);
    const auto warmUpBlocks = static_cast<std::int64_t>((sampleRate * warmUpSeconds) / blockSize);

    for (std::int64_t block = 0; block < warmUpBlocks; ++block)
        processor->processBlock(buffer, midi);

    const auto start = std::chrono::steady_clock::now();

    for (std::int64_t block = 0; block < renderBlocks; ++block)
        processor->processBlock(buffer, midi);

    const auto end = std::chrono::steady_clock::now();
    const auto elapsedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
    const auto totalFrames = renderBlocks * blockSize;
    const auto nsPerSample = static_cast<double>(elapsedNs) / static_cast<double>(totalFrames);

    std::printf("ns_per_sample=%.3f\n", nsPerSample);
    std::printf("sample_rate=%.0f block_size=%d channels=%d seconds=%.1f\n",
                sampleRate, blockSize, channels, renderSeconds);

    processor->releaseResources();
    return 0;
}
