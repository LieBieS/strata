#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "dsp/analysis/SpectrumAnalyser.h"
#include "ui/display/BandInteractionController.h"
#include "ui/display/SpectrumDisplayComponent.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int blockSize = 512;
constexpr int channels = 2;

juce::AudioProcessorParameter* findParameter(juce::AudioProcessor& processor, const juce::String& id)
{
    for (auto* parameter : processor.getParameters())
        if (auto* hostedParameter = dynamic_cast<juce::HostedAudioProcessorParameter*>(parameter))
            if (hostedParameter->getParameterID() == id)
                return parameter;

    return nullptr;
}

bool setParameter(juce::AudioProcessor& processor, const juce::String& id, float value)
{
    auto* parameter = findParameter(processor, id);
    auto* rangedParameter = dynamic_cast<juce::RangedAudioParameter*>(parameter);

    if (rangedParameter == nullptr)
        return false;

    parameter->setValueNotifyingHost(rangedParameter->convertTo0to1(value));
    return true;
}

bool setChoice(juce::AudioProcessor& processor, const juce::String& id, int index)
{
    return setParameter(processor, id, static_cast<float>(index));
}

void configureDemonstrationState(juce::AudioProcessor& processor)
{
    struct RegionSpec
    {
        int index;
        float low;
        float high;
        float gain;
        float threshold;
        int routing;
    };

    const RegionSpec regions[] {
        { 0, 20.0f, 130.0f, 1.2f, -13.0f, 0 },
        { 1, 130.0f, 1800.0f, 0.8f, -19.0f, 1 },
        { 4, 5500.0f, 20000.0f, 1.0f, -25.0f, 0 }
    };

    for (int index = 0; index < 32; ++index)
        setParameter(processor, "band" + juce::String(index) + "Active", 0.0f);

    for (const auto& region : regions)
    {
        const auto prefix = "band" + juce::String(region.index);
        setParameter(processor, prefix + "Active", 1.0f);
        setChoice(processor, prefix + "Type", 1);
        setParameter(processor, prefix + "LowFrequency", region.low);
        setParameter(processor, prefix + "HighFrequency", region.high);
        setParameter(processor, prefix + "Gain", region.gain);
        setChoice(processor, prefix + "DynamicsMode", 2);
        setParameter(processor, prefix + "Threshold", region.threshold);
        setParameter(processor, prefix + "Ratio", 2.0f);
        setParameter(processor, prefix + "Attack", 15.0f);
        setParameter(processor, prefix + "Release", 160.0f);
        setParameter(processor, prefix + "Knee", 9.0f);
        setParameter(processor, prefix + "AutoRelease", 1.0f);
        setChoice(processor, prefix + "Routing", region.routing);

        if (region.index == 1)
        {
            setParameter(processor, prefix + "SaturationEnabled", 1.0f);
            setChoice(processor, prefix + "SaturationModel", 1);
            setParameter(processor, prefix + "SaturationDrive", 5.28f);
            setParameter(processor, prefix + "SaturationMix", 100.0f);
        }
    }

    const struct
    {
        int index;
        float frequency;
        float gain;
        float q;
        float dynamicRange;
        int dynamicsMode;
        float threshold;
    } points[] {
        { 2, 3400.0f, -2.6f, 3.0f, 0.0f, 0, -24.0f },
        { 3, 7200.0f, -1.5f, 1.8f, -4.0f, 1, -30.0f }
    };

    for (const auto& point : points)
    {
        const auto prefix = "band" + juce::String(point.index);
        setParameter(processor, prefix + "Active", 1.0f);
        setChoice(processor, prefix + "Type", 0);
        setParameter(processor, prefix + "Frequency", point.frequency);
        setParameter(processor, prefix + "Gain", point.gain);
        setParameter(processor, prefix + "Q", point.q);
        setParameter(processor, prefix + "DynamicRange", point.dynamicRange);
        setChoice(processor, prefix + "DynamicsMode", point.dynamicsMode);
        setParameter(processor, prefix + "Threshold", point.threshold);
    }

    setParameter(processor, "inputGain", 0.0f);
    setParameter(processor, "outputGain", -0.5f);
    setParameter(processor, "dryWet", 100.0f);
    setParameter(processor, "msEncode", 1.0f);
}

void renderAudioIntoAnalyser(juce::AudioProcessor& processor, const juce::File& inputFile = {})
{
    processor.prepareToPlay(kSampleRate, blockSize);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::AudioBuffer<float> source;
    juce::MidiBuffer midi;
    auto useRecordedInput = false;
    auto sourceStart = 0;

    if (inputFile.existsAsFile())
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(inputFile));

        if (reader != nullptr && reader->lengthInSamples > 0 && std::abs(reader->sampleRate - kSampleRate) < 0.5)
        {
            source.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
            reader->read(&source, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);

            const auto peak = source.getMagnitude(0, source.getNumSamples());
            if (peak > 0.00001f)
            {
                source.applyGain(juce::jmin(8.0f, 0.68f / peak));
                useRecordedInput = true;

                const auto sourceBlocks = source.getNumSamples() / blockSize;
                constexpr int renderBlocks = 260;
                if (sourceBlocks >= renderBlocks)
                {
                    std::vector<double> blockEnergy(static_cast<std::size_t>(sourceBlocks), 0.0);
                    for (int sourceBlock = 0; sourceBlock < sourceBlocks; ++sourceBlock)
                    {
                        auto energy = 0.0;
                        for (int sample = 0; sample < blockSize; ++sample)
                        {
                            const auto value = source.getSample(0, sourceBlock * blockSize + sample);
                            energy += static_cast<double>(value * value);
                        }
                        blockEnergy[static_cast<std::size_t>(sourceBlock)] = energy;
                    }

                    auto bestEnergy = -1.0;
                    auto bestBlock = 0;
                    for (int startBlock = 0; startBlock <= sourceBlocks - renderBlocks; ++startBlock)
                    {
                        auto energy = 0.0;
                        for (int offset = 0; offset < renderBlocks; ++offset)
                            energy += blockEnergy[static_cast<std::size_t>(startBlock + offset)];

                        if (energy > bestEnergy)
                        {
                            bestEnergy = energy;
                            bestBlock = startBlock;
                        }
                    }

                    sourceStart = bestBlock * blockSize;
                }

                std::printf("strata-render: using recorded input %s from %.2fs\n",
                            inputFile.getFullPathName().toRawUTF8(), sourceStart / kSampleRate);
            }
        }
        else if (reader != nullptr)
        {
            std::fprintf(stderr, "strata-render: ignoring %s because its sample rate is %.1f\n",
                         inputFile.getFullPathName().toRawUTF8(), reader->sampleRate);
        }
    }

    for (int block = 0; block < 260; ++block)
    {
        for (int sample = 0; sample < blockSize; ++sample)
        {
            const auto time = static_cast<double>(block * blockSize + sample) / kSampleRate;
            constexpr auto twoPi = 2.0 * juce::MathConstants<double>::pi;
            const auto low = std::sin(twoPi * 55.0 * time) * 0.55;
            const auto lowHarmonic = std::sin(twoPi * 165.0 * time) * 0.16;
            const auto mid = std::sin(twoPi * 440.0 * time) * 0.32;
            const auto midHarmonic = std::sin(twoPi * 880.0 * time) * 0.10;
            const auto high = std::sin(twoPi * 7200.0 * time) * 0.11;
            const auto highHarmonic = std::sin(twoPi * 14400.0 * time) * 0.03;
            const auto noise = (std::sin(static_cast<double>(sample * 37 + block * 113) * 12.9898) * 43758.5453);
            const auto noiseFraction = noise - std::floor(noise);
            const auto syntheticValue = static_cast<float>((low + lowHarmonic + mid + midHarmonic + high + highHarmonic) * 0.45
                                                           + (noiseFraction - 0.5) * 0.025);

            if (useRecordedInput)
            {
                const auto sourceSample = (sourceStart + block * blockSize + sample) % source.getNumSamples();
                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample(channel, sample,
                                     source.getSample(juce::jmin(channel, source.getNumChannels() - 1), sourceSample));
            }
            else
            {
                for (int channel = 0; channel < channels; ++channel)
                    buffer.setSample(channel, sample, syntheticValue);
            }
        }

        processor.processBlock(buffer, midi);

        if (auto* provider = dynamic_cast<strata::SpectrumAnalyserProvider*>(&processor))
            if (block % 3 == 2)
            {
                provider->getPreSpectrumAnalyser().processFifo();
                provider->getPostSpectrumAnalyser().processFifo();
            }
    }

    if (auto* provider = dynamic_cast<strata::SpectrumAnalyserProvider*>(&processor))
    {
        provider->getPreSpectrumAnalyser().processFifo();
        provider->getPostSpectrumAnalyser().processFifo();
    }
}
}

int main(int argc, char* argv[])
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = std::unique_ptr<juce::AudioProcessor>(createPluginFilter());

    if (processor == nullptr)
    {
        std::fprintf(stderr, "strata-render: failed to create processor\n");
        return 1;
    }

    configureDemonstrationState(*processor);

    if (auto* interaction = dynamic_cast<strata::BandInteractionController*>(processor.get()))
        interaction->selectBand(1);

    auto outputPath = juce::String();
    auto inputPath = juce::String();
    auto showShortcuts = false;

    for (int index = 1; index < argc; ++index)
    {
        const auto argument = juce::String(argv[index]);

        if (argument == "--shortcuts")
        {
            showShortcuts = true;
        }
        else if (outputPath.isEmpty())
        {
            outputPath = argument;
        }
        else if (inputPath.isEmpty())
        {
            inputPath = argument;
        }
    }

    renderAudioIntoAnalyser(*processor, inputPath.isNotEmpty() ? juce::File(inputPath) : juce::File());

    auto* editor = processor->createEditorAndMakeActive();

    if (editor == nullptr)
    {
        std::fprintf(stderr, "strata-render: failed to create editor\n");
        return 1;
    }

    editor->setSize(1180, 730);

    if (showShortcuts)
    {
        for (auto* child : editor->getChildren())
        {
            if (auto* display = dynamic_cast<strata::SpectrumDisplayComponent*>(child))
            {
                display->keyPressed(juce::KeyPress('?', juce::ModifierKeys(), '?'));
                break;
            }
        }
    }

    auto image = editor->createComponentSnapshot(editor->getLocalBounds(), false, 1.0f);

    if (outputPath.isEmpty())
        outputPath = juce::File::getCurrentWorkingDirectory()
                         .getChildFile("build/ui/strata-editor-1180x730.png")
                         .getFullPathName();
    juce::File outputFile(outputPath);
    outputFile.getParentDirectory().createDirectory();
    juce::FileOutputStream outputStream(outputFile);

    if (! outputStream.openedOk())
    {
        std::fprintf(stderr, "strata-render: cannot open %s\n", outputPath.toRawUTF8());
        return 1;
    }

    outputStream.setPosition(0);
    outputStream.truncate();

    if (! juce::PNGImageFormat().writeImageToStream(image, outputStream))
    {
        std::fprintf(stderr, "strata-render: PNG write failed\n");
        return 1;
    }

    std::printf("%s\n", outputPath.toRawUTF8());
    return 0;
}
