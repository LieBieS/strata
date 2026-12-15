#pragma once

#include "../filters/TPTShapeFilter.h"

namespace strata
{
class RegionExtractionFilter
{
public:
    void prepare(double sampleRate) noexcept
    {
        lowEdgeFilter.prepare(sampleRate);
        highEdgeFilter.prepare(sampleRate);
        reset();
    }

    void setRange(float lowFrequencyHz,
                  float highFrequencyHz,
                  int lowSlopeDbPerOctave,
                  int highSlopeDbPerOctave) noexcept
    {
        useLowEdge = lowFrequencyHz > 20.5f;
        useHighEdge = highFrequencyHz < 19999.5f;
        lowEdgeFilter.setParameters(TPTShape::lowCut, lowFrequencyHz, 0.7071f, 0.0f, lowSlopeDbPerOctave);
        highEdgeFilter.setParameters(TPTShape::highCut, highFrequencyHz, 0.7071f, 0.0f, highSlopeDbPerOctave);
    }

    void reset() noexcept
    {
        lowEdgeFilter.reset();
        highEdgeFilter.reset();
    }

    float processSample(float input) noexcept
    {
        auto value = input;

        if (useLowEdge)
            value = lowEdgeFilter.processSample(value);

        if (useHighEdge)
            value = highEdgeFilter.processSample(value);

        return value;
    }

private:
    bool useLowEdge = false;
    bool useHighEdge = false;
    TPTShapeFilter lowEdgeFilter;
    TPTShapeFilter highEdgeFilter;
};
}
