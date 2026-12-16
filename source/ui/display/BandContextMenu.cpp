#include "BandContextMenu.h"
#include "../StrataLookAndFeel.h"

#include <memory>

namespace strata
{
namespace
{
namespace menuIds
{
constexpr int shapeBase = 1;
constexpr int dynamicsModeBase = 20;
constexpr int detectorBase = 40;
constexpr int lookaheadBase = 42;
constexpr int directionBase = 47;
constexpr int sidechainBase = 49;
constexpr int autoRelease = 51;
constexpr int rangeSlider = 52;
constexpr int saturationModelBase = 60;
constexpr int saturationMixSlider = 63;
constexpr int oversamplingBase = 70;
constexpr int audition = 80;
constexpr int mute = 81;
constexpr int solo = 82;
constexpr int bypass = 83;
constexpr int limiter = 84;
constexpr int routingBase = 30;
constexpr int convert = 100;
constexpr int remove = 200;
}

class MenuSliderComponent final : public juce::PopupMenu::CustomComponent
{
public:
    MenuSliderComponent(BandInteractionController* interactionControllerToUse,
                        int bandIndexToUse,
                        const char* controlToUse,
                        double minimum,
                        double maximum,
                        double currentValue,
                        const juce::String& suffix)
        : juce::PopupMenu::CustomComponent(false),
          interactionController(interactionControllerToUse),
          bandIndex(bandIndexToUse),
          control(controlToUse)
    {
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange(minimum, maximum, 0.01);
        slider.setDoubleClickReturnValue(true, maximum >= 50.0 ? 100.0 : 0.0);
        slider.setValue(currentValue, juce::dontSendNotification);
        slider.setWantsKeyboardFocus(false);
        slider.setLookAndFeel(&sharedStrataLookAndFeel());
        slider.textFromValueFunction = [suffix](double value)
        {
            if (suffix == "%")
                return juce::String(static_cast<int>(std::lround(value))) + "%";

            if (std::abs(value - std::round(value)) < 0.05)
                return juce::String(static_cast<int>(std::lround(value))) + " dB";

            return juce::String(value, 1) + " dB";
        };
        slider.onValueChange = [this]
        {
            if (interactionController != nullptr)
                interactionController->setBandDynamicsControl(bandIndex, control,
                                                               static_cast<float>(slider.getValue()));
        };
        addAndMakeVisible(slider);
    }

    void getIdealSize(int& idealWidth, int& idealHeight) override
    {
        idealWidth = 132;
        idealHeight = 22;
    }

    void resized() override
    {
        slider.setBounds(getLocalBounds().reduced(8, 1));
    }

private:
    BandInteractionController* interactionController;
    int bandIndex;
    const char* control;
    juce::Slider slider;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MenuSliderComponent)
};
}

void showBandContextMenu(const BandVisualStateProvider& bandProvider,
                         BandInteractionController* interactionController,
                         int bandIndex,
                         juce::Point<int> screenPosition)
{
    if (interactionController == nullptr)
        return;

    static constexpr std::array<const char*, 8> shapeNames {
        "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt", "Band Pass"
    };
    static constexpr std::array<const char*, 3> modeNames { "Off", "DynEQ", "Full Dynamics" };
    static constexpr std::array<const char*, 5> routingNames { "Stereo", "Mid", "Side", "Left", "Right" };
    static constexpr std::array<const char*, 3> saturationNames { "Clean", "Tube", "Tape" };

    const auto band = bandProvider.getVisualBandState(bandIndex);
    const auto dynamicsActive = band.isRegion && band.dynamicsMode != 0;

    juce::PopupMenu shapeMenu;

    for (std::size_t shapeIndex = 0; shapeIndex < shapeNames.size(); ++shapeIndex)
        shapeMenu.addItem(menuIds::shapeBase + static_cast<int>(shapeIndex),
                          shapeNames[shapeIndex],
                          ! band.isRegion,
                          static_cast<int>(band.shape) == static_cast<int>(shapeIndex));

    juce::PopupMenu modeMenu;

    for (int mode = 0; mode < static_cast<int>(modeNames.size()); ++mode)
        modeMenu.addItem(menuIds::dynamicsModeBase + mode, modeNames[static_cast<std::size_t>(mode)],
                         band.isRegion, band.dynamicsMode == mode);

    juce::PopupMenu routingMenu;

    for (int routing = 0; routing < static_cast<int>(routingNames.size()); ++routing)
        routingMenu.addItem(menuIds::routingBase + routing, routingNames[static_cast<std::size_t>(routing)],
                            band.isRegion, band.routing == routing);

    juce::PopupMenu detectorMenu;
    detectorMenu.addItem(menuIds::detectorBase, "Peak", band.isRegion, band.detector == 0);
    detectorMenu.addItem(menuIds::detectorBase + 1, "RMS", band.isRegion, band.detector == 1);

    juce::PopupMenu lookaheadMenu;
    static constexpr std::array<const char*, 5> lookaheadNames { "0 ms", "1 ms", "5 ms", "10 ms", "20 ms" };

    for (int index = 0; index < static_cast<int>(lookaheadNames.size()); ++index)
        lookaheadMenu.addItem(menuIds::lookaheadBase + index, lookaheadNames[static_cast<std::size_t>(index)],
                              band.isRegion, band.lookahead == index);

    juce::PopupMenu directionMenu;
    directionMenu.addItem(menuIds::directionBase, "Downward", band.isRegion, band.direction == 0);
    directionMenu.addItem(menuIds::directionBase + 1, "Upward", band.isRegion, band.direction == 1);

    juce::PopupMenu sidechainMenu;
    sidechainMenu.addItem(menuIds::sidechainBase, "Internal", band.isRegion, band.sidechain == 0);
    sidechainMenu.addItem(menuIds::sidechainBase + 1, "External", band.isRegion, band.sidechain == 1);

    juce::PopupMenu dynamicsMenu;

    if (dynamicsActive)
    {
        dynamicsMenu.addSubMenu("Detector", detectorMenu);
        dynamicsMenu.addSubMenu("Lookahead", lookaheadMenu);
        dynamicsMenu.addSubMenu("Direction", directionMenu);
        dynamicsMenu.addSubMenu("Sidechain", sidechainMenu);
        dynamicsMenu.addItem(menuIds::autoRelease, "Auto Release", true, band.autoRelease);

        const auto dynEq = band.dynamicsMode == 1;
        dynamicsMenu.addCustomItem(menuIds::rangeSlider,
                                   std::make_unique<MenuSliderComponent>(
                                       interactionController, bandIndex,
                                       dynEq ? "DynamicRange" : "Range",
                                       dynEq ? -18.0 : 0.0, dynEq ? 18.0 : 60.0,
                                       dynEq ? band.dynamicRangeDb : band.rangeDb, " dB"),
                                   nullptr, "Range");
    }

    juce::PopupMenu saturationMenu;

    for (int model = 0; model < static_cast<int>(saturationNames.size()); ++model)
        saturationMenu.addItem(menuIds::saturationModelBase + model, saturationNames[static_cast<std::size_t>(model)],
                               true, band.saturationEnabled && band.saturationModel == model);

    saturationMenu.addCustomItem(menuIds::saturationMixSlider,
                                 std::make_unique<MenuSliderComponent>(
                                     interactionController, bandIndex, "SaturationMix",
                                     0.0, 100.0, band.saturationMixPercent, "%"),
                                 nullptr, "Mix");

    juce::PopupMenu oversamplingMenu;
    static constexpr std::array<const char*, 3> oversamplingNames { "2x", "4x", "8x" };
    const auto oversamplingIndex = juce::jlimit(0, 2,
        band.saturationOversamplingFactor >= 8 ? 2 : band.saturationOversamplingFactor >= 4 ? 1 : 0);

    for (int index = 0; index < static_cast<int>(oversamplingNames.size()); ++index)
        oversamplingMenu.addItem(menuIds::oversamplingBase + index,
                                 oversamplingNames[static_cast<std::size_t>(index)],
                                 true, oversamplingIndex == index);

    saturationMenu.addSubMenu("Oversampling", oversamplingMenu);

    juce::PopupMenu menu;
    menu.addSubMenu("Shape", shapeMenu, ! band.isRegion);
    menu.addSubMenu("Dynamics Mode", modeMenu, band.isRegion);
    menu.addSubMenu("Routing", routingMenu, band.isRegion);
    menu.addSubMenu("Dynamics", dynamicsMenu, dynamicsActive);
    menu.addSubMenu("Saturation", saturationMenu);
    menu.addSeparator();

    if (interactionController->supportsBandPlaybackStateControl())
    {
        menu.addItem(menuIds::audition, "Audition", true, band.audition);
        menu.addItem(menuIds::mute, "Mute", true, band.muted);
        menu.addItem(menuIds::solo, "Solo", true, band.soloed);
        menu.addItem(menuIds::bypass, "Bypass", true, band.bypassed);
        menu.addSeparator();
    }

    menu.addItem(menuIds::limiter, "Limiter", true, band.limiter);
    menu.addSeparator();
    menu.addItem(menuIds::convert, band.isRegion ? "Convert to Point EQ" : "Convert to Region");
    menu.addSeparator();
    menu.addItem(menuIds::remove, "Delete Band");

    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetScreenArea(juce::Rectangle<int>(screenPosition.x,
                                                                       screenPosition.y, 1, 1)),
                       [interactionController, provider = &bandProvider, bandIndex](int result)
                       {
                           applyBandContextMenuResult(*provider, interactionController, bandIndex, result);
                       });
}

bool applyBandContextMenuResult(const BandVisualStateProvider& bandProvider,
                                BandInteractionController* interactionController,
                                int bandIndex,
                                int result)
{
    if (interactionController == nullptr || result == 0)
        return false;

    if (result == menuIds::remove)
    {
        interactionController->deleteBand(bandIndex);
        interactionController->selectBand(-1);
        return true;
    }

    if (result == menuIds::convert)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);

        if (band.isRegion)
        {
            interactionController->setBandFrequency(bandIndex, std::sqrt(band.lowFrequencyHz * band.highFrequencyHz));
            interactionController->setBandType(bandIndex, false);
        }
        else
        {
            interactionController->setBandRegionFrequencies(bandIndex, band.frequencyHz / 1.5f,
                                                             band.frequencyHz * 1.5f);
            interactionController->setBandType(bandIndex, true);
        }

        interactionController->selectBand(bandIndex);
        return true;
    }

    if (result >= menuIds::shapeBase && result < menuIds::shapeBase + 8)
    {
        interactionController->setBandShape(bandIndex, static_cast<TPTShape>(result - menuIds::shapeBase));
        return true;
    }

    if (result >= menuIds::dynamicsModeBase && result < menuIds::dynamicsModeBase + 3)
    {
        interactionController->setBandDynamicsControl(bandIndex, "DynamicsMode",
                                                      static_cast<float>(result - menuIds::dynamicsModeBase));
        return true;
    }

    if (result >= menuIds::routingBase && result < menuIds::routingBase + 5)
    {
        interactionController->setBandDynamicsControl(bandIndex, "Routing",
                                                      static_cast<float>(result - menuIds::routingBase));
        return true;
    }

    if (result >= menuIds::detectorBase && result < menuIds::detectorBase + 2)
    {
        interactionController->setBandDynamicsControl(bandIndex, "Detector",
                                                      static_cast<float>(result - menuIds::detectorBase));
        return true;
    }

    if (result >= menuIds::lookaheadBase && result < menuIds::lookaheadBase + 5)
    {
        interactionController->setBandDynamicsControl(bandIndex, "Lookahead",
                                                      static_cast<float>(result - menuIds::lookaheadBase));
        return true;
    }

    if (result >= menuIds::directionBase && result < menuIds::directionBase + 2)
    {
        interactionController->setBandDynamicsControl(bandIndex, "Direction",
                                                      static_cast<float>(result - menuIds::directionBase));
        return true;
    }

    if (result >= menuIds::sidechainBase && result < menuIds::sidechainBase + 2)
    {
        interactionController->setBandDynamicsControl(bandIndex, "Sidechain",
                                                      static_cast<float>(result - menuIds::sidechainBase));
        return true;
    }

    if (result == menuIds::autoRelease)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "AutoRelease",
                                                      band.autoRelease ? 0.0f : 1.0f);
        return true;
    }

    if (result >= menuIds::saturationModelBase && result < menuIds::saturationModelBase + 3)
    {
        const auto model = result - menuIds::saturationModelBase;
        const auto band = bandProvider.getVisualBandState(bandIndex);

        if (band.saturationEnabled && band.saturationModel == model)
        {
            interactionController->setBandDynamicsControl(bandIndex, "SaturationEnabled", 0.0f);
            return true;
        }

        interactionController->setBandDynamicsControl(bandIndex, "SaturationEnabled", 1.0f);
        interactionController->setBandDynamicsControl(bandIndex, "SaturationModel",
                                                      static_cast<float>(model));
        return true;
    }

    if (result >= menuIds::oversamplingBase && result < menuIds::oversamplingBase + 3)
    {
        interactionController->setBandDynamicsControl(bandIndex, "SaturationOversampling",
                                                      static_cast<float>(result - menuIds::oversamplingBase));
        return true;
    }

    if (result == menuIds::audition)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "Audition", band.audition ? 0.0f : 1.0f);
        return true;
    }

    if (result == menuIds::mute)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "Mute", band.muted ? 0.0f : 1.0f);
        return true;
    }

    if (result == menuIds::solo)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "Solo", band.soloed ? 0.0f : 1.0f);
        return true;
    }

    if (result == menuIds::bypass)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "Bypass", band.bypassed ? 0.0f : 1.0f);
        return true;
    }

    if (result == menuIds::limiter)
    {
        const auto band = bandProvider.getVisualBandState(bandIndex);
        interactionController->setBandDynamicsControl(bandIndex, "Limiter", band.limiter ? 0.0f : 1.0f);
        return true;
    }

    return false;
}
}
