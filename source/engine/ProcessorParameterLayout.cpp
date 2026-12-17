#include "ProcessorParameterLayout.h"
#include "BandModel.h"

namespace strata
{
namespace
{
class NormalizedBooleanParameter final : public juce::AudioParameterFloat
{
public:
    NormalizedBooleanParameter(const juce::ParameterID& id,
                               const juce::String& parameterName,
                               bool defaultValue)
        : juce::AudioParameterFloat(id, parameterName, juce::NormalisableRange<float>(0.0f, 1.0f),
                                    defaultValue ? 1.0f : 0.0f)
    {
    }

    int getNumSteps() const override { return 2; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return true; }

    juce::String getText(float normalisedValue, int maximumLength) const override
    {
        const auto text = juce::String(normalisedValue >= 0.5f ? "On" : "Off");
        return maximumLength > 0 ? text.substring(0, maximumLength) : text;
    }

    float getValueForText(const juce::String& text) const override
    {
        return text.trim().equalsIgnoreCase("on") || text.trim().equalsIgnoreCase("true")
               || text.trim().getIntValue() != 0
               ? 1.0f : 0.0f;
    }
};
}

juce::AudioProcessorValueTreeState::ParameterLayout createProcessorParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    const auto gainRange = juce::NormalisableRange<float>(-24.0f, 24.0f);
    const auto gainAttributes = juce::AudioParameterFloatAttributes().withLabel("dB");

    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("inputGain", 1), "Input Gain", gainRange, 0.0f, gainAttributes));
    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("outputGain", 1), "Output Gain", gainRange, 0.0f, gainAttributes));
    layout.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("dryWet", 1), "Dry/Wet",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("mode", 1), "Processing Mode",
        juce::StringArray { "Minimum Phase", "Linear Phase", "Dynamic Phase" }, 0));
    layout.push_back(std::make_unique<NormalizedBooleanParameter>(
        juce::ParameterID("msEncode", 1), "M/S Encode", false));
    layout.push_back(std::make_unique<NormalizedBooleanParameter>(
        juce::ParameterID("analyserPost", 1), "Analyser Post", true));
    layout.push_back(std::make_unique<NormalizedBooleanParameter>(
        juce::ParameterID("bypass", 1), "Bypass", false));
    layout.push_back(std::make_unique<NormalizedBooleanParameter>(
        juce::ParameterID("gainMatchBypass", 1), "Gain Match Bypass", true));
    layout.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("linearPhaseResolution", 1), "Linear Phase Resolution",
        juce::StringArray { "1025 taps", "2049 taps", "4097 taps" }, 1));

    auto bandFrequencyRange = juce::NormalisableRange<float>(20.0f, 20000.0f);
    bandFrequencyRange.setSkewForCentre(1000.0f);

    auto bandQRange = juce::NormalisableRange<float>(0.1f, 18.0f);
    bandQRange.setSkewForCentre(1.0f);

    for (int index = 0; index < static_cast<int>(strata::BandModel::maxBands); ++index)
    {
        const auto prefix = "band" + juce::String(index);
        const auto name = "Band " + juce::String(index + 1);

        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Active", 1), name + " Active", index == 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Frequency", 1), name + " Frequency", bandFrequencyRange, 1000.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Gain", 1), name + " Gain", gainRange, 0.0f, gainAttributes));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Q", 1), name + " Q", bandQRange, 1.0f));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Shape", 1), name + " Shape",
            juce::StringArray { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Slope", 1), name + " Slope",
            juce::StringArray { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "42 dB/oct", "48 dB/oct" }, 1));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "DynamicRange", 1), name + " Dynamic Range",
            juce::NormalisableRange<float>(-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Type", 1), name + " Type",
            juce::StringArray { "Point", "Region" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "LowFrequency", 1), name + " Low Frequency", bandFrequencyRange, 20.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "HighFrequency", 1), name + " High Frequency", bandFrequencyRange, 20000.0f,
            juce::AudioParameterFloatAttributes().withLabel("Hz")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "DynamicsMode", 1), name + " Dynamics Mode",
            juce::StringArray { "Off", "DynEQ", "Full" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Threshold", 1), name + " Threshold",
            juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -24.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        auto ratioRange = juce::NormalisableRange<float>(0.25f, 20.0f);
        ratioRange.setSkewForCentre(4.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Ratio", 1), name + " Ratio", ratioRange, 4.0f));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Knee", 1), name + " Knee",
            juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 6.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        auto attackRange = juce::NormalisableRange<float>(0.1f, 100.0f);
        attackRange.setSkewForCentre(10.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Attack", 1), name + " Attack", attackRange, 10.0f,
            juce::AudioParameterFloatAttributes().withLabel("ms")));
        auto releaseRange = juce::NormalisableRange<float>(10.0f, 2000.0f);
        releaseRange.setSkewForCentre(100.0f);
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Release", 1), name + " Release", releaseRange, 100.0f,
            juce::AudioParameterFloatAttributes().withLabel("ms")));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "AutoRelease", 1), name + " Auto Release", false));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "Range", 1), name + " Range",
            juce::NormalisableRange<float>(0.0f, 60.0f, 0.1f), 60.0f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Detector", 1), name + " Detector",
            juce::StringArray { "Peak", "RMS" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Lookahead", 1), name + " Lookahead",
            juce::StringArray { "0 ms", "1 ms", "5 ms", "10 ms", "20 ms" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Routing", 1), name + " Routing",
            juce::StringArray { "Stereo", "Mid", "Side", "Left", "Right" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Direction", 1), name + " Direction",
            juce::StringArray { "Downward", "Upward" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "Sidechain", 1), name + " Sidechain",
            juce::StringArray { "Internal", "External" }, 0));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Audition", 1), name + " Audition", false));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Mute", 1), name + " Mute", false));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Solo", 1), name + " Solo", false));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Bypass", 1), name + " Bypass", false));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "OutputGain", 1), name + " Output Gain", gainRange, 0.0f, gainAttributes));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "Limiter", 1), name + " Limiter", false));
        layout.push_back(std::make_unique<NormalizedBooleanParameter>(
            juce::ParameterID(prefix + "SaturationEnabled", 1), name + " Saturation Enabled", false));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "SaturationModel", 1), name + " Saturation Model",
            juce::StringArray { "Clean", "Tube", "Tape" }, 0));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "SaturationDrive", 1), name + " Saturation Drive",
            juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, gainAttributes));
        layout.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID(prefix + "SaturationMix", 1), name + " Saturation Mix",
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
            juce::AudioParameterFloatAttributes().withLabel("%")));
        layout.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID(prefix + "SaturationOversampling", 1), name + " Saturation Oversampling",
            juce::StringArray { "2x", "4x", "8x" }, 0));
    }

    return { layout.begin(), layout.end() };
}

}
