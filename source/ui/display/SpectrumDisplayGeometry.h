#pragma once

#include "BandVisualState.h"
#include "../../dsp/filters/AnalyticFilterResponse.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class SpectrumDisplayGeometry final
{
public:
    static juce::Rectangle<float> plotBounds(juce::Rectangle<float> componentBounds) noexcept;
    static juce::Rectangle<float> bandBlobBounds(const BandVisualState& band,
                                                 juce::Rectangle<float> plot,
                                                 float minimumFrequencyHz,
                                                 float maximumFrequencyHz,
                                                 float displayRangeDb) noexcept;

    static float frequencyToX(float frequencyHz,
                              juce::Rectangle<float> bounds,
                              float minimumFrequencyHz,
                              float maximumFrequencyHz) noexcept;
    static float xToFrequency(float x,
                              juce::Rectangle<float> bounds,
                              float minimumFrequencyHz,
                              float maximumFrequencyHz) noexcept;
    static float decibelsToY(float decibels,
                             juce::Rectangle<float> bounds,
                             float displayRangeDb) noexcept;
    static float yToDecibels(float y,
                             juce::Rectangle<float> bounds,
                             float displayRangeDb) noexcept;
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
};
}
