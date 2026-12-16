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
    bool isRegion = false;
    float lowFrequencyHz = 20.0f;
    float highFrequencyHz = 20000.0f;
    int dynamicsMode = 0;
    float thresholdDb = -24.0f;
    float ratio = 4.0f;
    float kneeDb = 6.0f;
    float attackMs = 10.0f;
    float releaseMs = 100.0f;
    bool autoRelease = false;
    float rangeDb = 60.0f;
    float gainReductionDb = 0.0f;
    float envelopeDb = -100.0f;
    int routing = 0;
    int detector = 0;
    int lookahead = 0;
    int direction = 0;
    int sidechain = 0;
    bool audition = false;
    bool muted = false;
    bool soloed = false;
    bool bypassed = false;
    float outputGainDb = 0.0f;
    bool limiter = false;
    bool saturationEnabled = false;
    int saturationModel = 0;
    float saturationDriveDb = 0.0f;
    float saturationMixPercent = 100.0f;
    int saturationOversamplingFactor = 1;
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
