#pragma once

#include "../display/BandInteractionController.h"
#include "../display/BandVisualState.h"

#include <array>
#include <cstdint>

namespace strata
{
class MultiBandAdjustmentController final
{
public:
    enum class Kind
    {
        none,
        frequency,
        gain,
        q
    };

    MultiBandAdjustmentController(const BandVisualStateProvider& bandProvider,
                                  BandInteractionController& interactionController);

    void begin(Kind kind);
    void apply(Kind kind, double value, bool mouseDriven);
    void end();

private:
    void captureGesture(Kind kind, double controlStartValue);

    const BandVisualStateProvider& bandProvider;
    BandInteractionController& interactionController;
    Kind gestureKind = Kind::none;
    double gestureStartControlValue = 0.0;
    std::array<BandVisualState, 32> gestureStartStates {};
    std::uint32_t gestureBandMask = 0;
};
}
