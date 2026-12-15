#pragma once

#include "../../dsp/filters/TPTShapeFilter.h"

namespace strata
{
struct BandVisualState
{
    bool active = false;
    float frequencyHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.0f;
    TPTShape shape = TPTShape::bell;
    int slopeDbPerOctave = 12;
    float dynamicRangeDb = 0.0f;
};

class BandVisualStateProvider
{
public:
    virtual ~BandVisualStateProvider() = default;

    virtual int getNumVisualBands() const = 0;
    virtual BandVisualState getVisualBandState(int index) const = 0;
    virtual double getVisualSampleRate() const { return 48000.0; }
};
}
