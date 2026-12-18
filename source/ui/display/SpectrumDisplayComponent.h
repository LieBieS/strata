#pragma once

#include "../../dsp/analysis/SpectrumAnalyser.h"
#include "BandVisualState.h"
#include "BandInteractionController.h"
#include "FrequencyEntryController.h"
#include "RubberBandSelectionController.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace strata
{
class SpectrumDisplayComponent final : public juce::Component,
                                       private juce::TextEditor::Listener
{
public:
    SpectrumDisplayComponent(SpectrumAnalyser& analyserToUse,
                             const BandVisualStateProvider& bandProviderToUse,
                             BandInteractionController* interactionControllerToUse = nullptr);
    SpectrumDisplayComponent(SpectrumAnalyser& preAnalyserToUse,
                             SpectrumAnalyser& postAnalyserToUse,
                             const BandVisualStateProvider& bandProviderToUse,
                             BandInteractionController* interactionControllerToUse = nullptr);
    ~SpectrumDisplayComponent() override = default;

    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseEnter(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& details) override;
    bool keyPressed(const juce::KeyPress& key) override;

    std::function<void()> onShortcutListRequested;

    void setPostEmphasisProvider(std::function<bool()> provider);

    int hitTestBand(juce::Point<float> position) const;
    int hitTestFrequencyReadout(juce::Point<float> position) const;
    juce::Rectangle<float> getFrequencyReadoutBounds(int part) const noexcept;
    void showFrequencyEditor(int part);
    void commitFrequencyEditor();
    void cancelFrequencyEditor();
    bool applyBandMenuAction(int index, int result);
    void beginRubberBandSelection(juce::Point<float> position, bool additive);
    void updateRubberBandSelection(juce::Point<float> position);
    void endRubberBandSelection();
    bool rubberBandSelectionActive() const noexcept { return rubberBandSelection.isActive(); }
    juce::TextEditor& numericEntryControl() noexcept { return numericEntry; }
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

    static constexpr float minimumFrequencyHz = 20.0f;
    static constexpr float maximumFrequencyHz = 40000.0f;
    static constexpr float displayRangeDb = 12.0f;

private:
    int hitTestRegionEdge(juce::Point<float> position, int& edge) const;
    void drawFrequencyReadouts(juce::Graphics& graphics, juce::Rectangle<float> bounds) const;
    void drawLegend(juce::Graphics& graphics) const;
    void drawRubberBand(juce::Graphics& graphics) const;
    void showBandMenu(int index, juce::Point<float> position);
    void applyFrequencyEditor();
    void dismissFrequencyEditor(bool applyText);
    void textEditorReturnKeyPressed(juce::TextEditor& editor) override;
    void textEditorEscapeKeyPressed(juce::TextEditor& editor) override;
    void textEditorFocusLost(juce::TextEditor& editor) override;
    juce::Rectangle<float> blobBounds(const BandVisualState& band) const noexcept;
    std::vector<int> bandsIntersecting(juce::Rectangle<float> rectangle) const;

    SpectrumAnalyser& preAnalyser;
    SpectrumAnalyser& postAnalyser;
    std::function<bool()> postEmphasisProvider;
    const BandVisualStateProvider& bandProvider;
    BandInteractionController* interactionController = nullptr;
    int draggedBand = -1;
    int draggedEdge = 0;
    int hoveredBand = -1;
    float dragStartLowFrequencyHz = 20.0f;
    float dragStartHighFrequencyHz = 20000.0f;
    juce::Point<float> dragStartPosition;
    float dragStartFrequencyHz = 1000.0f;
    float dragStartGainDb = 0.0f;
    RubberBandSelectionController rubberBandSelection;
    juce::TextEditor numericEntry;
    FrequencyEntryController frequencyEntry;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumDisplayComponent)
};
}
