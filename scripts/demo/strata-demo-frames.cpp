#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "dsp/analysis/SpectrumAnalyser.h"
#include "ui/display/BandInteractionController.h"
#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/display/SpectrumDisplayGeometry.h"
#include "ui/panels/BandControlPopupComponent.h"
#include "ui/chrome/HeaderBarComponent.h"
#include "ui/chrome/BottomBarComponent.h"

#include <array>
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

    setParameter(processor, "analyserPost", 1.0f);
    setParameter(processor, "inputGain", 0.0f);
    setParameter(processor, "outputGain", -0.5f);
    setParameter(processor, "dryWet", 100.0f);
    setParameter(processor, "msEncode", 1.0f);
}


struct DemoAudioSource
{
    bool load(const juce::File& inputFile)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(inputFile));

        if (reader == nullptr || reader->lengthInSamples <= 0)
            return false;

        samples.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
        reader->read(&samples, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
        const auto peak = samples.getMagnitude(0, samples.getNumSamples());

        if (peak <= 0.00001f)
            return false;

        samples.applyGain(juce::jmin(8.0f, 0.70f / peak));
        return true;
    }

    void renderBlock(juce::AudioBuffer<float>& output, int numSamples)
    {
        if (samples.getNumSamples() == 0)
            return;

        for (int sample = 0; sample < numSamples; ++sample)
        {
            const auto sourceSample = position % samples.getNumSamples();

            for (int channel = 0; channel < output.getNumChannels(); ++channel)
            {
                const auto sourceChannel = juce::jmin(channel, samples.getNumChannels() - 1);
                output.setSample(channel, sample, samples.getSample(sourceChannel, sourceSample));
            }

            position = (position + 1) % samples.getNumSamples();
        }
    }

    juce::AudioBuffer<float> samples;
    int position = 0;
};

float clamp01(float value)
{
    return juce::jlimit(0.0f, 1.0f, value);
}

float smooth(float value)
{
    const auto x = clamp01(value);
    return x * x * (3.0f - 2.0f * x);
}

float pingPong(float phase)
{
    return std::sin(juce::MathConstants<float>::pi * clamp01(phase));
}

juce::String captionForTime(float time)
{
    if (time < 3.5f)
        return "Strata dynamic EQ and saturation";
    if (time < 8.5f)
        return "Adaptive regions and pre/post analysis";
    if (time < 13.5f)
        return "Moving a precision band";
    if (time < 18.5f)
        return "Reshaping the low-frequency region";
    if (time < 24.5f)
        return "Driving tube saturation in the mid band";
    if (time < 29.5f)
        return "Mid/side routing, blend and output control";
    return "Back to the finished mix state";
}

void applyDemoAutomation(juce::AudioProcessor& processor,
                         strata::BandInteractionController* interaction,
                         float time)
{
    constexpr auto pi = juce::MathConstants<float>::pi;

    if (time < 3.5f)
    {
        if (interaction != nullptr)
            interaction->selectBand(1);
        return;
    }

    if (time < 8.5f)
    {
        const auto phase = smooth((time - 3.5f) / 5.0f);
        const auto amount = std::sin(pi * phase);
        if (interaction != nullptr)
            interaction->selectBand(1);
        setParameter(processor, "band1Threshold", -19.0f - 9.0f * amount);
        setParameter(processor, "band1Ratio", 2.0f + 2.4f * amount);
        setParameter(processor, "band1Gain", 0.8f + 1.2f * amount);
        return;
    }

    if (time < 13.5f)
    {
        const auto phase = clamp01((time - 8.5f) / 5.0f);
        const auto amount = pingPong(phase);
        const auto travel = std::sin(2.0f * pi * phase);
        if (interaction != nullptr)
            interaction->selectBand(2);
        setParameter(processor, "band2Frequency", 3400.0f + 1450.0f * travel);
        setParameter(processor, "band2Gain", -2.6f + 5.2f * amount);
        setParameter(processor, "band2Q", 3.0f - 1.5f * amount);
        return;
    }

    if (time < 18.5f)
    {
        const auto phase = smooth((time - 13.5f) / 5.0f);
        const auto amount = std::sin(pi * phase);
        if (interaction != nullptr)
            interaction->selectBand(0);
        setParameter(processor, "band0HighFrequency", 130.0f + 125.0f * amount);
        setParameter(processor, "band0Gain", 1.2f + 2.0f * amount);
        setParameter(processor, "band0Threshold", -13.0f - 7.0f * amount);
        return;
    }

    if (time < 24.5f)
    {
        const auto phase = smooth((time - 18.5f) / 6.0f);
        const auto amount = std::sin(pi * phase);
        if (interaction != nullptr)
            interaction->selectBand(1);
        setParameter(processor, "band1SaturationEnabled", 1.0f);
        setChoice(processor, "band1SaturationModel", 1);
        setParameter(processor, "band1SaturationDrive", 5.28f + 9.0f * amount);
        setParameter(processor, "band1SaturationMix", 55.0f + 45.0f * amount);
        setChoice(processor, "band1SaturationOversampling", 2);
        return;
    }

    if (time < 29.5f)
    {
        const auto phase = smooth((time - 24.5f) / 5.0f);
        const auto amount = std::sin(pi * phase);
        if (interaction != nullptr)
            interaction->selectBand(1);
        setParameter(processor, "inputGain", 2.5f * amount);
        setParameter(processor, "dryWet", 100.0f - 38.0f * amount);
        setParameter(processor, "outputGain", -0.5f - 1.5f * amount);
        return;
    }

    configureDemonstrationState(processor);

    if (interaction != nullptr)
        interaction->selectBand(1);
}

std::unique_ptr<juce::AudioFormatWriter> createWaveWriter(const juce::File& outputFile)
{
    outputFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = outputFile.createOutputStream();

    if (stream == nullptr)
        return nullptr;

    juce::WavAudioFormat format;
    const auto options = juce::AudioFormatWriterOptions()
                             .withSampleRate(kSampleRate)
                             .withNumChannels(channels)
                             .withBitsPerSample(24);
    return format.createWriterFor(stream, options);
}

void refreshEditorControls(juce::Component& component)
{
    if (auto* popup = dynamic_cast<strata::BandControlPopupComponent*>(&component))
        popup->refresh();
    else if (auto* header = dynamic_cast<strata::HeaderBarComponent*>(&component))
        header->refresh();
    else if (auto* bottom = dynamic_cast<strata::BottomBarComponent*>(&component))
        bottom->refresh();

    for (auto* child : component.getChildren())
        refreshEditorControls(*child);
}

void drawCaption(juce::Image& image, const juce::String& caption, float time, float duration)
{
    juce::Graphics graphics(image);
    const auto margin = 18;
    const auto width = juce::jmin(470, image.getWidth() - margin * 2);
    const auto height = 34;
    const auto y = 76;
    graphics.setColour(juce::Colour(0xcc080b0f));
    graphics.fillRoundedRectangle(static_cast<float>(margin), static_cast<float>(y),
                                  static_cast<float>(width), static_cast<float>(height), 8.0f);
    graphics.setColour(juce::Colour(0xff9fd8ff));
    graphics.setFont(juce::Font(15.0f, juce::Font::bold));
    graphics.drawText(caption, margin + 13, y + 7, width - 26, 20, juce::Justification::left, false);

    const auto progressWidth = static_cast<float>(width) * clamp01(time / duration);
    graphics.setColour(juce::Colour(0xff4f8fba));
    graphics.fillRect(static_cast<float>(margin), static_cast<float>(y + height - 3),
                      progressWidth, 2.0f);
}

bool writeFrame(const juce::Image& image, const juce::File& file)
{
    file.getParentDirectory().createDirectory();
    juce::FileOutputStream stream(file);

    if (! stream.openedOk())
        return false;

    stream.setPosition(0);
    stream.truncate();
    return juce::PNGImageFormat().writeImageToStream(image, stream);
}
}

int main(int argc, char* argv[])
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    const auto outputDirectory = argc > 1 ? juce::File(juce::String(argv[1]))
                                          : juce::File::getCurrentWorkingDirectory().getChildFile("build/ui/demo-frames");
    const auto inputFile = argc > 2 ? juce::File(juce::String(argv[2]))
                                    : juce::File("assets/demo/multichannel-ambience-8s.wav");
    constexpr int framesPerSecond = 30;
    constexpr float durationSeconds = 33.0f;
    constexpr int defaultFrameCount = static_cast<int>(durationSeconds * framesPerSecond);
    const auto frameCount = argc > 3 ? juce::jmax(1, juce::String(argv[3]).getIntValue()) : defaultFrameCount;
    constexpr int fullBlocksPerFrame = 3;
    constexpr int tailBlockSize = 64;

    auto processor = std::unique_ptr<juce::AudioProcessor>(createPluginFilter());

    if (processor == nullptr)
    {
        std::fprintf(stderr, "strata-demo-frames: failed to create processor\n");
        return 1;
    }

    configureDemonstrationState(*processor);
    auto* interaction = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* analyserProvider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());
    if (interaction != nullptr)
        interaction->selectBand(1);

    processor->prepareToPlay(kSampleRate, blockSize);
    DemoAudioSource source;

    if (! source.load(inputFile))
        std::fprintf(stderr, "strata-demo-frames: using silence because input did not load: %s\n",
                     inputFile.getFullPathName().toRawUTF8());

    auto* editor = processor->createEditorAndMakeActive();

    if (editor == nullptr)
    {
        std::fprintf(stderr, "strata-demo-frames: failed to create editor\n");
        return 1;
    }

    editor->setSize(1180, 730);
    juce::AudioBuffer<float> buffer(channels, blockSize);
    juce::AudioBuffer<float> tailBuffer(channels, tailBlockSize);
    juce::MidiBuffer midi;
    const auto audioOutputFile = outputDirectory.getParentDirectory().getChildFile("strata-demo-processed.wav");
    auto audioWriter = createWaveWriter(audioOutputFile);

    if (audioWriter == nullptr)
        std::fprintf(stderr, "strata-demo-frames: cannot write audio %s\n", audioOutputFile.getFullPathName().toRawUTF8());

    for (int frame = 0; frame < frameCount; ++frame)
    {
        const auto time = static_cast<float>(frame) / static_cast<float>(framesPerSecond);
        applyDemoAutomation(*processor, interaction, time);

        for (int block = 0; block < fullBlocksPerFrame; ++block)
        {
            buffer.clear();
            source.renderBlock(buffer, blockSize);
            processor->processBlock(buffer, midi);
            if (audioWriter != nullptr)
                audioWriter->writeFromAudioSampleBuffer(buffer, 0, blockSize);
        }

        tailBuffer.clear();
        source.renderBlock(tailBuffer, tailBlockSize);
        processor->processBlock(tailBuffer, midi);
        if (audioWriter != nullptr)
            audioWriter->writeFromAudioSampleBuffer(tailBuffer, 0, tailBlockSize);

        if (analyserProvider != nullptr)
        {
            analyserProvider->getPreSpectrumAnalyser().processFifo();
            analyserProvider->getPostSpectrumAnalyser().processFifo();
        }

        refreshEditorControls(*editor);
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), false, 1.0f);
        drawCaption(image, captionForTime(time), time, durationSeconds);

        const auto frameFile = outputDirectory.getChildFile("frame-" + juce::String(frame).paddedLeft('0', 4) + ".png");

        if (! writeFrame(image, frameFile))
        {
            std::fprintf(stderr, "strata-demo-frames: cannot write %s\n", frameFile.getFullPathName().toRawUTF8());
            return 1;
        }

        if (frame % 90 == 0)
        {
            std::printf("frame %d/%d\n", frame, frameCount);
            std::fflush(stdout);
        }
    }

    processor->releaseResources();
    std::printf("%s\n", outputDirectory.getFullPathName().toRawUTF8());
    return 0;
}
