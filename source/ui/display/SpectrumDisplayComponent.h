#pragma once

#include "../../dsp/analysis/SpectrumAnalyser.h"
#include "../../dsp/filters/AnalyticFilterResponse.h"
#include "BandVisualState.h"
#include "BandInteractionController.h"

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
                             const BandVisualStateProvider& bandProviderToUse,
                             BandInteractionController* interactionControllerToUse = nullptr);
    ~SpectrumDisplayComponent() override = default;

    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& details) override;
    bool keyPressed(const juce::KeyPress& key) override;

    int hitTestBand(juce::Point<float> position) const;
    juce::Rectangle<float> getPlotBounds() const noexcept;

    static float frequencyToX(float frequencyHz, juce::Rectangle<float> bounds) noexcept;
    static float xToFrequency(float x, juce::Rectangle<float> bounds) noexcept;
    static float decibelsToY(float decibels, juce::Rectangle<float> bounds) noexcept;
    static float yToDecibels(float y, juce::Rectangle<float> bounds) noexcept;
    static double bellMagnitudeDb(double frequencyHz,
                                  double centreFrequencyHz,
                                  double q,
                                  double gainDb,
                                  double sampleRate) noexcept;
    static double shapeMagnitudeDb(TPTShape shape,
                                   double frequencyHz,
                                   double centreFrequencyHz,
                                   double q,
                                   double gainDb,
                                   double slopeDbPerOctave,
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
                       double sampleRate,
                       bool dense) const;
    void drawRegionBand(juce::Graphics& graphics,
                        juce::Rectangle<float> bounds,
                        const BandVisualState& band,
                        int index,
                        bool dense) const;
    int hitTestRegionEdge(juce::Point<float> position, int& edge) const;
    void drawCompositeCurve(juce::Graphics& graphics,
                            juce::Rectangle<float> bounds,
                            std::span<const BandVisualState> bands,
                            double sampleRate) const;
    void drawBandBlob(juce::Graphics& graphics,
                      juce::Rectangle<float> bounds,
                      const BandVisualState& band,
                      int index) const;

    void showBandMenu(int index, juce::Point<float> position);

    SpectrumAnalyser& analyser;
    const BandVisualStateProvider& bandProvider;
    BandInteractionController* interactionController = nullptr;
    int draggedBand = -1;
    int draggedEdge = 0;
    float dragStartLowFrequencyHz = 20.0f;
    float dragStartHighFrequencyHz = 20000.0f;
    juce::Point<float> dragStartPosition;
    float dragStartFrequencyHz = 1000.0f;
    float dragStartGainDb = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayComponent)
};
}
