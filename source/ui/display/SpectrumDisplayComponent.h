#pragma once

#include "../../dsp/analysis/SpectrumAnalyser.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>

namespace strata
{
class SpectrumDisplayComponent final : public juce::Component
{
public:
    explicit SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse);
    ~SpectrumDisplayComponent() override = default;

    void paint(juce::Graphics& graphics) override;

    static float frequencyToX(float frequencyHz, juce::Rectangle<float> bounds) noexcept;
    static float decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept;
    static constexpr float minimumFrequencyHz = 10.0f;
    static constexpr float maximumFrequencyHz = 40000.0f;
    static constexpr float displayRangeDb = 12.0f;

private:
    void drawGrid(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;
    void drawSpectrum(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;

    SpectrumAnalyser& analyser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayComponent)
};
}
