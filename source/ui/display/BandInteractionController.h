#pragma once

#include "BandVisualState.h"

namespace strata
{
class BandInteractionController
{
public:
    virtual ~BandInteractionController() = default;

    virtual int createPointBand(float frequencyHz, float gainDb) = 0;
    virtual int createRegionBand(float lowFrequencyHz, float highFrequencyHz) = 0;
    virtual void deleteBand(int index) = 0;
    virtual void selectBand(int index) = 0;
    virtual void toggleBandSelection(int index) = 0;
    virtual bool isBandSelected(int index) const = 0;
    virtual int getSelectedBand() const = 0;
    virtual void setBandFrequency(int index, float frequencyHz) = 0;
    virtual void setBandGain(int index, float gainDb) = 0;
    virtual void setBandQ(int index, float q) = 0;
    virtual void setBandShape(int index, TPTShape shape) = 0;
    virtual void setBandSlope(int index, int slopeDbPerOctave) = 0;
    virtual void setBandDynamicRange(int index, float rangeDb) = 0;
    virtual void setBandType(int index, bool isRegion) = 0;
    virtual void setBandRegionFrequencies(int index, float lowFrequencyHz, float highFrequencyHz) = 0;
    virtual void setBandDynamicsControl(int index, const char* control, float value) = 0;
    virtual void beginBandGesture(int index) = 0;
    virtual void endBandGesture(int index) = 0;
    virtual bool supportsBandPlaybackStateControl() const { return false; }
    virtual void setBandSoloed(int, bool) {}
    virtual void setBandMuted(int, bool) {}
    virtual void setBandBypassed(int, bool) {}
};
}
