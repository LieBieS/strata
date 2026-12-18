#include <juce_audio_processors/juce_audio_processors.h>

#include "ui/display/SpectrumDisplayComponent.h"
#include "ui/panels/ControlStripComponent.h"
#include "ui/panels/BandControlPopupComponent.h"
#include "strata-ui-tests.h"

#include <cmath>
#include <cstdio>
#include <memory>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace strata::tests
{
namespace
{
constexpr double sampleRate = 48000.0;

std::unique_ptr<juce::AudioProcessor> makeProcessor()
{
    return std::unique_ptr<juce::AudioProcessor>(createPluginFilter());
}
}

class DisplayTestBandProvider final : public strata::BandVisualStateProvider
{
public:
    explicit DisplayTestBandProvider(bool activeBand, bool regionBand = false)
        : active(activeBand), region(regionBand)
    {
    }

    int getNumVisualBands() const override
    {
        return 1;
    }

    strata::BandVisualState getVisualBandState(int) const override
    {
        strata::BandVisualState state;
        state.active = active;
        state.frequencyHz = 1000.0f;
        state.gainDb = 6.0f;
        state.q = 1.0f;
        state.isRegion = region;
        state.lowFrequencyHz = 100.0f;
        state.highFrequencyHz = 1000.0f;
        state.dynamicsMode = 2;
        state.gainReductionDb = -8.0f;
        return state;
    }

private:
    bool active = false;
    bool region = false;
};

bool testDisplaySmoke()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    strata::SpectrumAnalyser analyser;
    analyser.prepare(sampleRate);
    DisplayTestBandProvider emptyProvider(false);
    DisplayTestBandProvider activeProvider(true);
    strata::SpectrumDisplayComponent emptyDisplay(analyser, emptyProvider);
    strata::SpectrumDisplayComponent activeDisplay(analyser, activeProvider);
    emptyDisplay.setSize(1100, 600);
    activeDisplay.setSize(1100, 600);

    juce::Image emptyImage(juce::Image::ARGB, 1100, 600, true);
    juce::Image activeImage(juce::Image::ARGB, 1100, 600, true);
    {
        juce::Graphics graphics(emptyImage);
        emptyDisplay.paint(graphics);
    }
    {
        juce::Graphics graphics(activeImage);
        activeDisplay.paint(graphics);
    }

    if (activeImage.getPixelAt(550, 300).getAlpha() == 0)
    {
        std::fprintf(stderr, "display-smoke: component did not paint into image\n");
        return false;
    }

    auto differentPixels = 0;

    for (int y = 0; y < activeImage.getHeight(); y += 2)
    {
        for (int x = 0; x < activeImage.getWidth(); x += 2)
            if (activeImage.getPixelAt(x, y) != emptyImage.getPixelAt(x, y))
                ++differentPixels;
    }

    if (differentPixels < 100)
    {
        std::fprintf(stderr, "display-smoke: active band did not visibly change render (%d pixels)\n",
                     differentPixels);
        return false;
    }

    const auto centreDb = strata::SpectrumDisplayComponent::bellMagnitudeDb(1000.0, 1000.0, 1.0, 6.0, sampleRate);

    if (std::abs(centreDb - 6.0) > 0.1)
    {
        std::fprintf(stderr, "display-smoke: centre response %.4f dB, expected 6 dB\n", centreDb);
        return false;
    }

    DisplayTestBandProvider regionProvider(true, true);
    strata::SpectrumDisplayComponent regionDisplay(analyser, regionProvider);
    regionDisplay.setSize(1100, 600);
    juce::Image regionImage(juce::Image::ARGB, 1100, 600, true);
    {
        juce::Graphics graphics(regionImage);
        regionDisplay.paint(graphics);
    }

    auto regionDifferentPixels = 0;

    for (int y = 0; y < regionImage.getHeight(); y += 2)
        for (int x = 0; x < regionImage.getWidth(); x += 2)
            if (regionImage.getPixelAt(x, y) != emptyImage.getPixelAt(x, y))
                ++regionDifferentPixels;

    if (regionDifferentPixels < 100)
    {
        std::fprintf(stderr, "display-smoke: region band did not visibly change render (%d pixels)\n",
                     regionDifferentPixels);
        return false;
    }

    return true;
}



bool testInteractionModel()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "interaction: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());
    auto* analyserProvider = dynamic_cast<strata::SpectrumAnalyserProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr || analyserProvider == nullptr)
    {
        std::fprintf(stderr, "interaction: processor does not expose UI interfaces\n");
        return false;
    }

    const auto created = controller->createPointBand(2000.0f, -3.0f);

    if (created < 0)
    {
        std::fprintf(stderr, "interaction: failed to create point band\n");
        return false;
    }

    auto state = provider->getVisualBandState(created);

    if (! state.active
        || std::abs(state.frequencyHz - 2000.0f) > 0.5f
        || std::abs(state.gainDb + 3.0f) > 0.01f)
    {
        std::fprintf(stderr,
                     "interaction: created state active=%d frequency=%.3f gain=%.3f\n",
                     state.active, state.frequencyHz, state.gainDb);
        return false;
    }

    controller->setBandFrequency(created, 1500.0f);
    controller->setBandGain(created, 4.0f);
    controller->setBandQ(created, 2.5f);
    controller->setBandShape(created, strata::TPTShape::highShelf);
    controller->setBandSlope(created, 24);
    controller->setBandDynamicRange(created, -6.0f);
    state = provider->getVisualBandState(created);

    if (std::abs(state.frequencyHz - 1500.0f) > 0.5f
        || std::abs(state.gainDb - 4.0f) > 0.01f
        || std::abs(state.q - 2.5f) > 0.01f
        || state.shape != strata::TPTShape::highShelf
        || state.slopeDbPerOctave != 24
        || std::abs(state.dynamicRangeDb + 6.0f) > 0.01f)
    {
        std::fprintf(stderr,
                     "interaction: edited state f=%.3f g=%.3f q=%.3f shape=%d slope=%d range=%.3f\n",
                     state.frequencyHz, state.gainDb, state.q, static_cast<int>(state.shape),
                     state.slopeDbPerOctave, state.dynamicRangeDb);
        return false;
    }

    analyserProvider->getSpectrumAnalyser().prepare(sampleRate);
    strata::SpectrumDisplayComponent display(analyserProvider->getSpectrumAnalyser(), *provider, controller);
    display.setSize(1100, 600);
    const auto plotBounds = display.getPlotBounds();
    const auto bandCentre = juce::Point<float>(
        strata::SpectrumDisplayComponent::frequencyToX(1500.0f, plotBounds),
        strata::SpectrumDisplayComponent::decibelsToY(4.0f, plotBounds));

    if (display.hitTestBand(bandCentre) != created)
    {
        std::fprintf(stderr, "interaction: blob hit test missed created band\n");
        return false;
    }

    if (display.hitTestBand(plotBounds.getBottomRight() - juce::Point<float>(2.0f, 2.0f)) != -1)
    {
        std::fprintf(stderr, "interaction: empty display hit a band\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);

    if (region < 0)
    {
        std::fprintf(stderr, "interaction: failed to create region band\n");
        return false;
    }

    auto regionState = provider->getVisualBandState(region);

    if (! regionState.active || ! regionState.isRegion
        || std::abs(regionState.lowFrequencyHz - 100.0f) > 1.0f
        || std::abs(regionState.highFrequencyHz - 1000.0f) > 1.0f)
    {
        std::fprintf(stderr, "interaction: region state incorrect\n");
        return false;
    }

    controller->setBandRegionFrequencies(region, 200.0f, 1600.0f);
    regionState = provider->getVisualBandState(region);

    if (std::abs(regionState.lowFrequencyHz - 200.0f) > 1.0f
        || std::abs(regionState.highFrequencyHz - 1600.0f) > 1.0f)
    {
        std::fprintf(stderr, "interaction: region edge edit did not reach processor\n");
        return false;
    }

    controller->deleteBand(created);
    state = provider->getVisualBandState(created);

    if (state.active)
    {
        std::fprintf(stderr, "interaction: deleted band remained active\n");
        return false;
    }

    return true;
}



bool testControlStrip()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "control-strip: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr)
    {
        std::fprintf(stderr, "control-strip: processor does not expose UI interfaces\n");
        return false;
    }

    strata::ControlStripComponent strip(*provider, *controller);
    strip.setSize(900, strata::ControlStripComponent::preferredHeight);
    strip.setVisible(true);
    strip.refresh();

    controller->selectBand(0);
    strip.gainControl().setValue(4.0, juce::sendNotificationSync);

    if (std::abs(provider->getVisualBandState(0).gainDb - 4.0f) > 0.02f)
    {
        std::fprintf(stderr, "control-strip: gain edit did not reach processor (%.4f)\n",
                     provider->getVisualBandState(0).gainDb);
        return false;
    }

    controller->setBandGain(0, -2.0f);
    strip.refresh();

    if (std::abs(strip.gainControl().getValue() + 2.0) > 0.02)
    {
        std::fprintf(stderr, "control-strip: processor edit did not reach strip (%.4f)\n",
                     strip.gainControl().getValue());
        return false;
    }

    const auto second = controller->createPointBand(2000.0f, -3.0f);

    if (second < 0)
    {
        std::fprintf(stderr, "control-strip: failed to create second band\n");
        return false;
    }

    controller->setBandGain(0, 0.0f);
    controller->selectBand(second);
    controller->toggleBandSelection(0);

    if (! controller->isBandSelected(0) || ! controller->isBandSelected(second))
    {
        std::fprintf(stderr, "control-strip: multi-selection state incorrect\n");
        return false;
    }

    strip.refresh();
    strip.gainControl().setValue(2.0, juce::sendNotificationSync);

    const auto firstGain = provider->getVisualBandState(0).gainDb;
    const auto secondGain = provider->getVisualBandState(second).gainDb;

    if (std::abs(firstGain - 2.0f) > 0.03f || std::abs(secondGain + 1.0f) > 0.03f)
    {
        std::fprintf(stderr,
                     "control-strip: relative multi-edit produced %.3f and %.3f, expected 2 and -1\n",
                     firstGain, secondGain);
        return false;
    }

    strip.shapeControl().setSelectedItemIndex(static_cast<int>(strata::TPTShape::highShelf),
                                               juce::sendNotificationSync);

    if (provider->getVisualBandState(0).shape != strata::TPTShape::highShelf
        || provider->getVisualBandState(second).shape != strata::TPTShape::highShelf)
    {
        std::fprintf(stderr, "control-strip: shape edit did not apply to selection\n");
        return false;
    }

    if (strip.thresholdControl().isVisible() || strip.rangeControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: point band exposed region-only dynamics controls\n");
        return false;
    }

    const auto region = controller->createRegionBand(100.0f, 1000.0f);
    controller->selectBand(region);
    strip.refresh();

    if (provider->getVisualBandState(region).dynamicsMode != 2
        || ! strip.thresholdControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: region dynamics controls not visible or not synchronised\n");
        return false;
    }

    strip.selectDynamicsMode(0);

    if (provider->getVisualBandState(region).dynamicsMode != 0)
    {
        std::fprintf(stderr, "control-strip: off mode pill did not reach processor\n");
        return false;
    }

    strip.refresh();

    if (strip.thresholdControl().isVisible())
    {
        std::fprintf(stderr, "control-strip: dynamics controls did not collapse when mode is off\n");
        return false;
    }

    strip.selectDynamicsMode(2);
    strip.refresh();

    if (! strip.thresholdControl().isVisible()
        || provider->getVisualBandState(region).dynamicsMode != 2)
    {
        std::fprintf(stderr, "control-strip: full mode selection did not expand dynamics controls\n");
        return false;
    }

    strip.thresholdControl().setValue(-18.0, juce::sendNotificationSync);
    const auto regionState = provider->getVisualBandState(region);

    if (regionState.dynamicsMode != 2 || std::abs(regionState.thresholdDb + 18.0f) > 0.05f)
    {
        std::fprintf(stderr, "control-strip: dynamics edit did not reach processor\n");
        return false;
    }

    if (strip.frequencyControl().valueFromTextFunction == nullptr
        || std::abs(strip.frequencyControl().valueFromTextFunction("1.25k") - 1250.0) > 0.01)
    {
        std::fprintf(stderr, "control-strip: frequency text parser does not accept exact kHz entry\n");
        return false;
    }

    strip.frequencyControl().setValue(200.0, juce::sendNotificationSync);
    strip.qControl().setValue(1600.0, juce::sendNotificationSync);
    const auto edgeState = provider->getVisualBandState(region);

    if (std::abs(edgeState.lowFrequencyHz - 200.0f) > 2.0f
        || std::abs(edgeState.highFrequencyHz - 1600.0f) > 10.0f)
    {
        std::fprintf(stderr, "control-strip: numeric edge edit produced %.1f..%.1f Hz\n",
                     edgeState.lowFrequencyHz, edgeState.highFrequencyHz);
        return false;
    }

    controller->setBandDynamicsControl(region, "Threshold", -30.0f);
    strip.refresh();

    if (std::abs(strip.thresholdControl().getValue() + 30.0) > 0.05)
    {
        std::fprintf(stderr, "control-strip: processor dynamics edit did not reach strip\n");
        return false;
    }

    juce::Image image(juce::Image::ARGB, 900, strata::ControlStripComponent::preferredHeight, true);
    {
        juce::Graphics graphics(image);
        strip.paint(graphics);
    }

    if (image.getPixelAt(450, 60).getAlpha() == 0)
    {
        std::fprintf(stderr, "control-strip: component did not paint\n");
        return false;
    }

    return true;
}

bool testBandControlPopup()
{
    const juce::ScopedJuceInitialiser_GUI scopedJuceInitialiser;
    auto processor = makeProcessor();

    if (processor == nullptr)
    {
        std::fprintf(stderr, "band-popup: failed to create processor\n");
        return false;
    }

    auto* controller = dynamic_cast<strata::BandInteractionController*>(processor.get());
    auto* provider = dynamic_cast<strata::BandVisualStateProvider*>(processor.get());

    if (controller == nullptr || provider == nullptr)
    {
        std::fprintf(stderr, "band-popup: processor does not expose UI interfaces\n");
        return false;
    }

    strata::BandControlPopupComponent popup(*provider, *controller);
    popup.setSize(strata::BandControlPopupComponent::preferredWidth,
                  strata::BandControlPopupComponent::preferredHeight);
    popup.setVisible(true);

    controller->selectBand(0);
    popup.refresh();
    popup.controls().gainControl().setValue(3.5, juce::sendNotificationSync);

    if (std::abs(provider->getVisualBandState(0).gainDb - 3.5f) > 0.03f)
    {
        std::fprintf(stderr, "band-popup: embedded control edit did not reach processor\n");
        return false;
    }

    const auto second = controller->createPointBand(2400.0f, -4.0f);

    if (second < 0)
    {
        std::fprintf(stderr, "band-popup: failed to create retarget band\n");
        return false;
    }

    controller->selectBand(second);
    popup.refresh();

    if (std::abs(popup.controls().frequencyControl().getValue() - 2400.0) > 3.0
        || std::abs(popup.controls().gainControl().getValue() + 4.0) > 0.03)
    {
        std::fprintf(stderr, "band-popup: selection change did not retarget embedded controls\n");
        return false;
    }

    juce::Image image(juce::Image::ARGB, popup.getWidth(), popup.getHeight(), true);
    {
        juce::Graphics graphics(image);
        popup.paint(graphics);
    }

    if (image.getPixelAt(popup.getWidth() / 2, popup.getHeight() / 2).getAlpha() == 0)
    {
        std::fprintf(stderr, "band-popup: component did not paint\n");
        return false;
    }

    if (! popup.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))
        || controller->getSelectedBand() != -1
        || popup.isVisible())
    {
        std::fprintf(stderr, "band-popup: escape did not clear selection and close\n");
        return false;
    }

    return true;
}

}
