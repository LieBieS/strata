#pragma once

#include "../../dsp/analysis/SpectrumAnalyser.h"
#include "BandInteractionController.h"
#include "BandVisualState.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace strata
{
class SpectrumDisplayRenderer final
{
public:
    static void drawGrid(juce::Graphics& graphics,
                         juce::Rectangle<float> bounds,
                         float minimumFrequencyHz,
                         float maximumFrequencyHz,
                         float displayRangeDb);
    static void drawSpectrum(juce::Graphics& graphics,
                             juce::Rectangle<float> bounds,
                             const SpectrumAnalyser& analyser,
                             float minimumFrequencyHz,
                             float maximumFrequencyHz);
    static void drawPrePostSpectrum(juce::Graphics& graphics,
                                    juce::Rectangle<float> bounds,
                                    const SpectrumAnalyser& preAnalyser,
                                    const SpectrumAnalyser& postAnalyser,
                                    float minimumFrequencyHz,
                                    float maximumFrequencyHz,
                                    bool postEmphasised = true);
    static void drawBands(juce::Graphics& graphics,
                          juce::Rectangle<float> bounds,
                          const BandVisualStateProvider& bandProvider,
                          const BandInteractionController* interactionController,
                          int hoveredBand,
                          float minimumFrequencyHz,
                          float maximumFrequencyHz,
                          float displayRangeDb);
};
}
