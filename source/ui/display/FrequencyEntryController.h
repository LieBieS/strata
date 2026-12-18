#pragma once

#include "BandInteractionController.h"
#include "BandVisualState.h"

#include <juce_core/juce_core.h>

namespace strata
{
class FrequencyEntryController final
{
public:
    void begin(int bandIndex, int part) noexcept;
    void reset() noexcept;

    int getBandIndex() const noexcept { return bandIndex; }
    float initialFrequencyHz(const BandVisualState& band) const noexcept;
    bool apply(const BandVisualState& band,
               const juce::String& text,
               BandInteractionController& interaction) const;

    static double parseFrequencyHz(const juce::String& text) noexcept;
    static juce::String formatFrequencyHz(float frequencyHz);

private:
    int bandIndex = -1;
    int part = 0;
};
}
