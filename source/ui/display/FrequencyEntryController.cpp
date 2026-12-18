#include "FrequencyEntryController.h"

namespace strata
{
void FrequencyEntryController::begin(int bandIndexToUse, int partToUse) noexcept
{
    bandIndex = bandIndexToUse;
    part = partToUse;
}

void FrequencyEntryController::reset() noexcept
{
    bandIndex = -1;
    part = 0;
}

float FrequencyEntryController::initialFrequencyHz(const BandVisualState& band) const noexcept
{
    return ! band.isRegion || part == 1
               ? (band.isRegion ? band.lowFrequencyHz : band.frequencyHz)
               : band.highFrequencyHz;
}

bool FrequencyEntryController::apply(const BandVisualState& band,
                                     const juce::String& text,
                                     BandInteractionController& interaction) const
{
    if (bandIndex < 0)
        return false;

    const auto entered = parseFrequencyHz(text);

    if (entered < 20.0 || entered > 20000.0)
        return false;

    if (! band.isRegion)
    {
        interaction.setBandFrequency(bandIndex, static_cast<float>(entered));
        return true;
    }

    if (part == 2)
        interaction.setBandRegionFrequencies(bandIndex, band.lowFrequencyHz, static_cast<float>(entered));
    else
        interaction.setBandRegionFrequencies(bandIndex, static_cast<float>(entered), band.highFrequencyHz);

    return true;
}

double FrequencyEntryController::parseFrequencyHz(const juce::String& text) noexcept
{
    const auto trimmed = text.trim().toLowerCase();
    const auto multiplier = trimmed.endsWith("k") || trimmed.endsWith("khz") ? 1000.0 : 1.0;
    return trimmed.retainCharacters("0123456789.").getDoubleValue() * multiplier;
}

juce::String FrequencyEntryController::formatFrequencyHz(float frequencyHz)
{
    if (frequencyHz >= 1000.0f)
        return juce::String(frequencyHz / 1000.0f, 2) + " kHz";

    return juce::String(frequencyHz, 1) + " Hz";
}
}
