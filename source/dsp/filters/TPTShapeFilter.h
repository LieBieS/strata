#pragma once

#include "TPTFilter.h"

#include <array>

namespace strata
{
enum class TPTShape
{
    bell,
    lowShelf,
    highShelf,
    lowCut,
    highCut,
    notch,
    tilt,
    bandPass
};

// Simultaneous low, band and high outputs from one state variable core.
// Deriving related shapes from the same integrator states is not just an
// optimisation: it keeps mixed shelf, notch and band-pass combinations phase
// coherent because every component observes the same nonlinear feedback
// topology and state trajectory.
class TPTStateVariableFilter
{
public:
    struct Outputs
    {
        double low = 0.0;
        double band = 0.0;
        double high = 0.0;
    };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::max(1000.0, newSampleRate);
        updateCoefficients();
        reset();
    }

    void setParameters(double newFrequencyHz, double newQ) noexcept
    {
        frequencyHz = std::clamp(newFrequencyHz, 1.0, sampleRate * 0.49);
        q = std::clamp(newQ, 0.05, 128.0);
        updateCoefficients();
    }

    void reset() noexcept
    {
        integrator1 = 0.0;
        integrator2 = 0.0;
    }

    Outputs processSample(double input) noexcept
    {
        const auto inputMinusLowState = input - integrator2;
        const auto band = a1 * integrator1 + a2 * inputMinusLowState;
        const auto low = integrator2 + a2 * integrator1 + a3 * inputMinusLowState;

        integrator1 = 2.0 * band - integrator1;
        integrator2 = 2.0 * low - integrator2;

        return { low, band, input - (1.0 / q) * band - low };
    }

private:
    void updateCoefficients() noexcept
    {
        static constexpr auto pi = 3.14159265358979323846264338327950288;

        const auto cappedFrequency = std::min(frequencyHz, sampleRate * 0.49);
        const auto g = std::tan(pi * cappedFrequency / sampleRate);
        const auto damping = 1.0 / q;

        a1 = 1.0 / (1.0 + g * (g + damping));
        a2 = g * a1;
        a3 = g * a2;
    }

    double sampleRate = 48000.0;
    double frequencyHz = 1000.0;
    double q = 1.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;
    double integrator1 = 0.0;
    double integrator2 = 0.0;
};

// First order TPT section used where the desired slope is odd or where a
// gentle tilt split is needed. It exposes low and high outputs from the same
// state so complementary reconstruction remains exact.
class TPTOnePoleFilter
{
public:
    struct Outputs
    {
        double low = 0.0;
        double high = 0.0;
    };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = std::max(1000.0, newSampleRate);
        updateCoefficient();
        reset();
    }

    void setFrequency(double newFrequencyHz) noexcept
    {
        frequencyHz = std::clamp(newFrequencyHz, 1.0, sampleRate * 0.49);
        updateCoefficient();
    }

    void reset() noexcept
    {
        state = 0.0;
    }

    Outputs processSample(double input) noexcept
    {
        const auto step = (input - state) * coefficient;
        const auto low = step + state;
        state = low + step;
        return { low, input - low };
    }

private:
    void updateCoefficient() noexcept
    {
        static constexpr auto pi = 3.14159265358979323846264338327950288;
        const auto cappedFrequency = std::min(frequencyHz, sampleRate * 0.49);
        const auto g = std::tan(pi * cappedFrequency / sampleRate);
        coefficient = g / (1.0 + g);
    }

    double sampleRate = 48000.0;
    double frequencyHz = 1000.0;
    double coefficient = 0.0;
    double state = 0.0;
};

// Unified runtime representation of every point EQ shape. Keeping one class
// avoids duplicating parameter clamping and state management across shape
// specific processors, while the switch makes the selected topology explicit
// at the sample boundary.
class TPTShapeFilter
{
public:
    void prepare(double newSampleRate) noexcept
    {
        bell.prepare(newSampleRate);
        stateVariable.prepare(newSampleRate);
        tiltOnePole.prepare(newSampleRate);
        cutOnePole.prepare(newSampleRate);

        for (auto& section : cutSections)
            section.prepare(newSampleRate);

        sampleRate = newSampleRate;
        updateParameters();
    }

    void setParameters(TPTShape newShape,
                       float newFrequencyHz,
                       float newQ,
                       float newGainDb,
                       int newSlopeDbPerOctave) noexcept
    {
        shape = newShape;
        frequencyHz = std::clamp(static_cast<double>(newFrequencyHz), 1.0, sampleRate * 0.49);
        q = std::clamp(static_cast<double>(newQ), 0.05, 128.0);
        gainDb = std::clamp(static_cast<double>(newGainDb), -60.0, 60.0);
        slopeDbPerOctave = std::clamp(newSlopeDbPerOctave, 6, 48);
        updateParameters();
    }

    void reset() noexcept
    {
        bell.reset();
        stateVariable.reset();
        tiltOnePole.reset();
        cutOnePole.reset();

        for (auto& section : cutSections)
            section.reset();
    }

    float processSample(float input) noexcept
    {
        switch (shape)
        {
            case TPTShape::bell:
                return bell.processSample(input);

            // Shelf responses are weighted sums of simultaneous SVF outputs.
            // The band term is scaled by sqrt(gain) divided by Q so the shelf
            // corner shape and resonance track the user's Q control without
            // changing the low or high asymptotic gain.
            case TPTShape::lowShelf:
            {
                const auto outputs = stateVariable.processSample(input);
                return static_cast<float>(outputs.high
                                          + shelfBandScale * outputs.band
                                          + shelfGain * outputs.low);
            }

            case TPTShape::highShelf:
            {
                const auto outputs = stateVariable.processSample(input);
                return static_cast<float>(shelfGain * outputs.high
                                          + shelfBandScale * outputs.band
                                          + outputs.low);
            }

            case TPTShape::lowCut:
            case TPTShape::highCut:
                return static_cast<float>(processCut(input));

            case TPTShape::notch:
            {
                const auto outputs = stateVariable.processSample(input);
                return static_cast<float>(outputs.high + outputs.low);
            }

            case TPTShape::tilt:
            {
                const auto outputs = tiltOnePole.processSample(input);
                return static_cast<float>(tiltGain * outputs.low + inverseTiltGain * outputs.high);
            }

            case TPTShape::bandPass:
            {
                const auto outputs = stateVariable.processSample(input);
                return static_cast<float>(outputs.band / q);
            }
        }

        return input;
    }

private:
    static constexpr std::size_t maximumCutSections = 4;

    // Higher order cuts are cascades of a first order section for odd orders
    // plus Butterworth second order sections. Butterworth section Q values are
    // used because the product then has the expected maximally flat passband;
    // repeating one naive Q would overemphasise or round the corner.
    static double butterworthQ(int order, std::size_t sectionIndex) noexcept
    {
        static constexpr double order2[] = { 0.7071067811865476 };
        static constexpr double order3[] = { 1.0 };
        static constexpr double order4[] = { 1.3065629648763766, 0.541196100146197 };
        static constexpr double order5[] = { 1.618033988749895, 0.6180339887498948 };
        static constexpr double order6[] = { 1.9318516525781366, 0.7071067811865476, 0.5176380902050415 };
        static constexpr double order7[] = { 2.246979603717467, 0.8019377358048383, 0.5549581324563718 };
        static constexpr double order8[] = { 2.562915447741509, 0.8999762231364156, 0.6013448869353023, 0.5097955791041592 };

        const double* table = nullptr;
        std::size_t count = 0;

        switch (order)
        {
            case 2: table = order2; count = std::size(order2); break;
            case 3: table = order3; count = std::size(order3); break;
            case 4: table = order4; count = std::size(order4); break;
            case 5: table = order5; count = std::size(order5); break;
            case 6: table = order6; count = std::size(order6); break;
            case 7: table = order7; count = std::size(order7); break;
            case 8: table = order8; count = std::size(order8); break;
            default: return 0.7071067811865476;
        }

        return table[std::min(sectionIndex, count - 1)];
    }

    void updateParameters() noexcept
    {
        shelfGain = std::pow(10.0, gainDb / 20.0);
        shelfBandScale = std::sqrt(shelfGain) / q;
        tiltGain = std::pow(10.0, gainDb / 40.0);
        inverseTiltGain = 1.0 / tiltGain;
        bell.setParameters(static_cast<float>(frequencyHz), static_cast<float>(q), static_cast<float>(gainDb));
        stateVariable.setParameters(frequencyHz, q);
        tiltOnePole.setFrequency(frequencyHz);
        cutOnePole.setFrequency(frequencyHz);

        const auto order = cutOrder();

        for (std::size_t section = 0; section < cutSections.size(); ++section)
            cutSections[section].setParameters(frequencyHz, butterworthQ(order, section));
    }

    // Slopes are quantised to whole first order units. This is a deliberate
    // topology constraint: continuously variable filter order has no simple
    // stable state preserving implementation in this cascade.
    int cutOrder() const noexcept
    {
        return std::clamp(static_cast<int>(std::lround(static_cast<double>(slopeDbPerOctave) / 6.0)), 1, 8);
    }

    double processCut(double input) noexcept
    {
        auto value = input;
        const auto order = cutOrder();
        const auto useFirstOrder = (order % 2) != 0;
        const auto secondOrderSectionCount = static_cast<std::size_t>(order / 2);

        if (useFirstOrder)
        {
            const auto outputs = cutOnePole.processSample(value);
            value = shape == TPTShape::lowCut ? outputs.high : outputs.low;
        }

        for (std::size_t section = 0; section < secondOrderSectionCount; ++section)
        {
            const auto outputs = cutSections[section].processSample(value);
            value = shape == TPTShape::lowCut ? outputs.high : outputs.low;
        }

        return value;
    }

    TPTShape shape = TPTShape::bell;
    double sampleRate = 48000.0;
    double frequencyHz = 1000.0;
    double q = 1.0;
    double gainDb = 0.0;
    int slopeDbPerOctave = 12;
    double shelfGain = 1.0;
    double shelfBandScale = 1.0;
    double tiltGain = 1.0;
    double inverseTiltGain = 1.0;

    TPTBellFilter bell;
    TPTStateVariableFilter stateVariable;
    TPTOnePoleFilter tiltOnePole;
    TPTOnePoleFilter cutOnePole;
    std::array<TPTStateVariableFilter, maximumCutSections> cutSections;
};
}
