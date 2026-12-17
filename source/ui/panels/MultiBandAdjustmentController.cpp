#include "MultiBandAdjustmentController.h"

namespace strata
{
MultiBandAdjustmentController::MultiBandAdjustmentController(
    const BandVisualStateProvider& bandProviderToUse,
    BandInteractionController& interactionControllerToUse)
    : bandProvider(bandProviderToUse),
      interactionController(interactionControllerToUse)
{
}

void MultiBandAdjustmentController::captureGesture(Kind kind, double controlStartValue)
{
    gestureKind = kind;
    gestureStartControlValue = controlStartValue;
    gestureBandMask = 0;

    for (int index = 0; index < bandProvider.getNumVisualBands()
                          && index < static_cast<int>(gestureStartStates.size()); ++index)
    {
        if (! interactionController.isBandSelected(index))
            continue;

        gestureStartStates[static_cast<std::size_t>(index)] = bandProvider.getVisualBandState(index);
        gestureBandMask |= static_cast<std::uint32_t>(1) << index;
        interactionController.beginBandGesture(index);
    }
}

void MultiBandAdjustmentController::end()
{
    for (int index = 0; index < static_cast<int>(gestureStartStates.size()); ++index)
        if ((gestureBandMask & (static_cast<std::uint32_t>(1) << index)) != 0)
            interactionController.endBandGesture(index);

    gestureKind = Kind::none;
    gestureBandMask = 0;
}

void MultiBandAdjustmentController::begin(Kind kind)
{
    const auto primary = interactionController.getSelectedBand();

    if (kind == Kind::none || primary < 0)
        return;

    const auto band = bandProvider.getVisualBandState(primary);
    auto startValue = 0.0;

    if (kind == Kind::frequency)
        startValue = band.isRegion ? band.lowFrequencyHz : band.frequencyHz;
    else if (kind == Kind::gain)
        startValue = band.gainDb;
    else if (kind == Kind::q)
        startValue = band.isRegion ? band.highFrequencyHz : band.q;

    captureGesture(kind, startValue);
}

void MultiBandAdjustmentController::apply(Kind kind, double value, bool mouseDriven)
{
    if (kind == Kind::none)
        return;

    const auto primary = interactionController.getSelectedBand();

    if (primary < 0)
        return;

    const auto primaryState = bandProvider.getVisualBandState(primary);
    auto startValue = value;

    if (kind == Kind::frequency)
        startValue = primaryState.isRegion ? primaryState.lowFrequencyHz : primaryState.frequencyHz;
    else if (kind == Kind::gain)
        startValue = primaryState.gainDb;
    else if (kind == Kind::q)
        startValue = primaryState.isRegion ? primaryState.highFrequencyHz : primaryState.q;

    if (gestureKind != kind)
        captureGesture(kind, startValue);

    auto selectedCount = 0;

    for (int index = 0; index < bandProvider.getNumVisualBands(); ++index)
        selectedCount += interactionController.isBandSelected(index) ? 1 : 0;

    if (selectedCount == 1)
    {
        if (kind == Kind::frequency)
        {
            if (primaryState.isRegion)
                interactionController.setBandRegionFrequencies(primary, static_cast<float>(value),
                                                               primaryState.highFrequencyHz);
            else
                interactionController.setBandFrequency(primary, static_cast<float>(value));
        }
        else if (kind == Kind::gain)
        {
            interactionController.setBandGain(primary, static_cast<float>(value));
        }
        else if (kind == Kind::q)
        {
            if (primaryState.isRegion)
                interactionController.setBandRegionFrequencies(primary, primaryState.lowFrequencyHz,
                                                               static_cast<float>(value));
            else
                interactionController.setBandQ(primary, static_cast<float>(value));
        }
    }
    else
    {
        for (int index = 0; index < static_cast<int>(gestureStartStates.size()); ++index)
        {
            if ((gestureBandMask & (static_cast<std::uint32_t>(1) << index)) == 0)
                continue;

            const auto& start = gestureStartStates[static_cast<std::size_t>(index)];

            if (kind == Kind::frequency)
            {
                const auto ratio = gestureStartControlValue > 0.0 ? value / gestureStartControlValue : 1.0;

                if (start.isRegion)
                    interactionController.setBandRegionFrequencies(index,
                                                                   static_cast<float>(start.lowFrequencyHz * ratio),
                                                                   start.highFrequencyHz);
                else
                    interactionController.setBandFrequency(index, static_cast<float>(start.frequencyHz * ratio));
            }
            else if (kind == Kind::gain)
            {
                const auto delta = value - gestureStartControlValue;
                interactionController.setBandGain(index, static_cast<float>(start.gainDb + delta));
            }
            else if (kind == Kind::q)
            {
                const auto ratio = gestureStartControlValue > 0.0 ? value / gestureStartControlValue : 1.0;

                if (start.isRegion)
                    interactionController.setBandRegionFrequencies(index,
                                                                   start.lowFrequencyHz,
                                                                   static_cast<float>(start.highFrequencyHz * ratio));
                else
                    interactionController.setBandQ(index, static_cast<float>(start.q * ratio));
            }
        }
    }

    if (! mouseDriven)
        end();
}
}
