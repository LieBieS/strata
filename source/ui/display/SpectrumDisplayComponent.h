#pragma once

#include "../../dsp/analysis/SpectrumAnalyser.h"
#include "BandVisualState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <span>

namespace strata
{
class SpectrumDisplayComponent final : public juce::Component
{
public:
    SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse,
                             const BandVisualStateProvider& bandProviderToUse);
    ~SpectrumDisplayComponent() override = default;

    void paint(juce::Graphics& graphics) override;

    static float frequencyToX(float frequencyHz, juce::Rectangle<float> bounds) noexcept;
    static float xToFrequency(float x, juce::Rectangle<float> bounds) noexcept;
    static float decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept;
    static double bellMagnitudeDb(double frequencyHz,
                                  double centreFrequencyHz,
                                  double q,
                                  double gainDb,
                                  double sampleRate) noexcept;
    static juce::Colour bandColour(int index) noexcept;

    static constexpr float minimumFrequencyHz = 10.0f;
    static constexpr float maximumFrequencyHz = 40000.0f;
    static constexpr float displayRangeDb = 12.0f;

private:
    void drawGrid(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;
    void drawSpectrum(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;
    using BandStates = std::array<BandVisualState, 32>;

    std::span<const BandVisualState> collectBandStates(BandStates& states) const;
    void drawBands(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;
    void drawBandCurve(juce::Graphics& graphics,
                       juce::Rectangle<float> bounds,
                       const BandVisualState& band,
                       int index,
                       double sampleRate) const;
    void drawCompositeCurve(juce::Graphics& graphics,
                            juce::Rectangle<float> bounds,
                            std::span<const BandVisualState> bands,
                            double sampleRate) const;
    void drawBandBlob(juce::Graphics& graphics,
                      juce::Rectangle<float> bounds,
                      const BandVisualState& band,
                      int index) const;

    SpectrumAnalyser& analyser;
    const BandVisualStateProvider& bandProvider;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayComponent)
};
}
