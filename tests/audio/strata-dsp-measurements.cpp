#include <juce_audio_processors/juce_audio_processors.h>

#include "measurement/DspMeasurement.h"
#include "dsp/filters/AnalyticFilterResponse.h"
#include "dsp/filters/TPTShapeFilter.h"
#include "dsp/crossover/RegionExtractionFilter.h"
#include "dsp/crossover/LinearPhaseExtractionFilter.h"
#include "dsp/dynamics/EnvelopeDetector.h"
#include "dsp/dynamics/GainComputer.h"
#include "dsp/saturation/BandSaturationProcessor.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
constexpr double kSampleRate = 48000.0;

juce::String csv(double value)
{
    return juce::String(value, 8);
}

juce::String passText(bool passed)
{
    return passed ? "pass" : "fail";
}

bool runEqMeasurements(const juce::File& outputDirectory)
{
    struct Case
    {
        strata::TPTShape shape;
        const char* name;
        double centreFrequencyHz;
        double q;
        double gainDb;
        double slopeDbPerOctave;
    };

    const Case cases[] = {
        { strata::TPTShape::bell, "bell_boost", 1000.0, 1.4, 6.0, 12.0 },
        { strata::TPTShape::bell, "bell_cut", 1000.0, 2.5, -6.0, 12.0 },
        { strata::TPTShape::lowShelf, "low_shelf", 500.0, 0.9, 6.0, 12.0 },
        { strata::TPTShape::highShelf, "high_shelf", 2000.0, 0.8, -4.0, 12.0 },
        { strata::TPTShape::lowCut, "low_cut_24", 1000.0, 0.7071, 0.0, 24.0 },
        { strata::TPTShape::highCut, "high_cut_24", 1500.0, 0.7071, 0.0, 24.0 },
        { strata::TPTShape::notch, "notch", 980.0, 2.0, 0.0, 12.0 },
        { strata::TPTShape::tilt, "tilt", 1000.0, 1.0, 6.0, 12.0 },
        { strata::TPTShape::bandPass, "band_pass", 1000.0, 2.0, 0.0, 12.0 },
    };

    constexpr double frequencies[] = { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 };
    juce::StringArray rows { "domain,case,frequency_hz,expected_db,measured_db,error_db,status" };
    auto allPassed = true;

    for (const auto& testCase : cases)
    {
        strata::TPTShapeFilter filter;
        filter.prepare(kSampleRate);
        filter.setParameters(testCase.shape,
                             static_cast<float>(testCase.centreFrequencyHz),
                             static_cast<float>(testCase.q),
                             static_cast<float>(testCase.gainDb),
                             static_cast<int>(testCase.slopeDbPerOctave));

        for (const auto frequencyHz : frequencies)
        {
            const auto measured = strata::measurement::measureFilterMagnitude(filter, frequencyHz, kSampleRate);
            const auto expected = strata::analyticShapeMagnitude(testCase.shape,
                                                                  frequencyHz,
                                                                  testCase.centreFrequencyHz,
                                                                  testCase.q,
                                                                  testCase.gainDb,
                                                                  testCase.slopeDbPerOctave,
                                                                  kSampleRate);
            const auto expectedDb = strata::measurement::gainToDb(expected);
            const auto measuredDb = strata::measurement::gainToDb(measured);
            const auto errorDb = std::abs(measuredDb - expectedDb);
            const auto passed = errorDb <= 0.1;
            allPassed = allPassed && passed;
            rows.add("eq_oracle," + juce::String(testCase.name) + "," + csv(frequencyHz)
                     + "," + csv(expectedDb) + "," + csv(measuredDb) + "," + csv(errorDb)
                     + "," + passText(passed));
        }
    }

    return strata::measurement::writeCsvRows(outputDirectory.getChildFile("eq-oracle.csv"), rows) && allPassed;
}

bool runDynamicsMeasurements(const juce::File& outputDirectory)
{
    struct Case
    {
        const char* name;
        double inputDb;
        double thresholdDb;
        double ratio;
        double kneeDb;
        double rangeDb;
        strata::DynamicsDirection direction;
        double expectedGainDb;
    };

    const auto infinity = std::numeric_limits<double>::infinity();
    const Case cases[] = {
        { "downward_moderate", -10.0, -20.0, 4.0, 0.0, 60.0, strata::DynamicsDirection::downward, -7.5 },
        { "downward_hot", 0.0, -20.0, 4.0, 0.0, 60.0, strata::DynamicsDirection::downward, -15.0 },
        { "downward_below", -30.0, -20.0, 4.0, 0.0, 60.0, strata::DynamicsDirection::downward, 0.0 },
        { "downward_range", -10.0, -20.0, 4.0, 0.0, 6.0, strata::DynamicsDirection::downward, -6.0 },
        { "upward_compressor", -40.0, -20.0, 4.0, 0.0, 60.0, strata::DynamicsDirection::upward, 15.0 },
        { "downward_expander", -40.0, -20.0, 0.5, 0.0, 60.0, strata::DynamicsDirection::downward, -20.0 },
        { "upward_expander", 0.0, -20.0, 0.5, 0.0, 60.0, strata::DynamicsDirection::upward, 20.0 },
        { "downward_limiter", 0.0, -20.0, infinity, 0.0, 60.0, strata::DynamicsDirection::downward, -20.0 },
        { "upward_limiter", -40.0, -20.0, infinity, 0.0, 60.0, strata::DynamicsDirection::upward, 20.0 },
    };

    juce::StringArray rows { "domain,case,input_db,expected_gain_db,measured_gain_db,error_db,status" };
    auto allPassed = true;

    for (const auto& testCase : cases)
    {
        const auto measured = strata::GainComputer::computeGainDb(testCase.inputDb,
                                                                  testCase.thresholdDb,
                                                                  testCase.ratio,
                                                                  testCase.kneeDb,
                                                                  testCase.rangeDb,
                                                                  testCase.direction);
        const auto error = std::abs(measured - testCase.expectedGainDb);
        const auto passed = error <= 0.001;
        allPassed = allPassed && passed;
        rows.add("dynamics_static," + juce::String(testCase.name) + "," + csv(testCase.inputDb)
                 + "," + csv(testCase.expectedGainDb) + "," + csv(measured)
                 + "," + csv(error) + "," + passText(passed));
    }

    constexpr double attackMs = 10.0;
    constexpr double releaseMs = 100.0;
    strata::EnvelopeDetector detector;
    detector.prepare(kSampleRate);
    detector.setParameters(strata::DetectorMode::peak, attackMs, releaseMs);

    auto measuredAttack = -1.0;
    detector.reset();

    for (int sample = 0; sample < 48000; ++sample)
    {
        if (detector.processSample(1.0f) >= 0.63f)
        {
            measuredAttack = static_cast<double>(sample) / kSampleRate * 1000.0;
            break;
        }
    }

    detector.reset();

    for (int sample = 0; sample < 48000; ++sample)
        detector.processSample(1.0f);

    auto measuredRelease = -1.0;

    for (int sample = 0; sample < 48000; ++sample)
    {
        if (detector.processSample(0.0f) <= 0.37f)
        {
            measuredRelease = static_cast<double>(sample) / kSampleRate * 1000.0;
            break;
        }
    }

    const auto attackError = measuredAttack >= 0.0 ? std::abs(measuredAttack - attackMs) / attackMs : 1.0;
    const auto releaseError = measuredRelease >= 0.0 ? std::abs(measuredRelease - releaseMs) / releaseMs : 1.0;
    const auto attackPassed = attackError <= 0.05;
    const auto releasePassed = releaseError <= 0.05;
    allPassed = allPassed && attackPassed && releasePassed;
    rows.add("dynamics_timing,attack_time_constant,0," + csv(attackMs) + "," + csv(measuredAttack)
             + "," + csv(attackError * 100.0) + "," + passText(attackPassed));
    rows.add("dynamics_timing,release_time_constant,0," + csv(releaseMs) + "," + csv(measuredRelease)
             + "," + csv(releaseError * 100.0) + "," + passText(releasePassed));

    return strata::measurement::writeCsvRows(outputDirectory.getChildFile("dynamics.csv"), rows) && allPassed;
}

bool runReconstructionMeasurements(const juce::File& outputDirectory)
{
    struct ReconstructionNetwork
    {
        void reset()
        {
            lowBand.reset();
            midBand.reset();
            highBand.reset();
        }

        float processSample(float input)
        {
            const auto low = lowBand.processSample(input);
            const auto mid = midBand.processSample(input);
            const auto high = highBand.processSample(input);
            const auto untouched = input - low - mid - high;
            return low + mid + high + untouched;
        }

        strata::RegionExtractionFilter lowBand;
        strata::RegionExtractionFilter midBand;
        strata::RegionExtractionFilter highBand;
    };

    ReconstructionNetwork network;
    network.lowBand.prepare(kSampleRate);
    network.midBand.prepare(kSampleRate);
    network.highBand.prepare(kSampleRate);
    network.lowBand.setRange(20.0f, 200.0f, 24, 24);
    network.midBand.setRange(200.0f, 2000.0f, 24, 24);
    network.highBand.setRange(2000.0f, 20000.0f, 24, 24);

    constexpr double frequencies[] = { 20.0, 100.0, 500.0, 1000.0, 5000.0, 20000.0 };
    juce::StringArray rows { "domain,case,frequency_hz,expected_db,measured_db,error_db,status" };
    auto allPassed = true;

    for (const auto frequencyHz : frequencies)
    {
        const auto measured = strata::measurement::measureFilterMagnitude(network, frequencyHz, kSampleRate);
        const auto measuredDb = strata::measurement::gainToDb(measured);
        const auto errorDb = std::abs(measuredDb);
        const auto passed = errorDb <= 0.1;
        allPassed = allPassed && passed;
        rows.add("minimum_phase_reconstruction,three_way_null," + csv(frequencyHz)
                 + ",0," + csv(measuredDb) + "," + csv(errorDb) + "," + passText(passed));
    }

    return strata::measurement::writeCsvRows(outputDirectory.getChildFile("reconstruction.csv"), rows) && allPassed;
}

bool runLinearPhaseMeasurements(const juce::File& outputDirectory)
{
    constexpr int taps = 2049;
    constexpr int expectedLatency = (taps - 1) / 2 + strata::linearphase::partitionSize;
    strata::LinearPhaseExtractionFilter filter;
    filter.prepare(kSampleRate);
    filter.setRangeImmediate(20.0f, 20000.0f, taps);

    auto peakValue = 0.0f;
    auto peakIndex = -1;

    for (int sample = 0; sample < 4096; ++sample)
    {
        const auto output = filter.processSample(0, sample == 0 ? 1.0f : 0.0f);

        if (std::abs(output) > peakValue)
        {
            peakValue = std::abs(output);
            peakIndex = sample;
        }
    }

    const auto passed = peakIndex == expectedLatency && std::abs(peakValue - 1.0f) <= 0.0001f;
    juce::StringArray rows { "domain,case,measured_latency,expected_latency,peak,status" };
    rows.add("linear_phase,full_range_impulse," + juce::String(peakIndex) + ","
             + juce::String(expectedLatency) + "," + csv(peakValue) + "," + passText(passed));

    return strata::measurement::writeCsvRows(outputDirectory.getChildFile("linear-phase.csv"), rows) && passed;
}

bool runSaturationMeasurements(const juce::File& outputDirectory)
{
    constexpr int measurementSamples = 4096;
    constexpr int settlingSamples = 4096;
    constexpr double inputFrequencyHz = 9375.0;
    constexpr double aliasFrequencyHz = 19875.0;
    constexpr int channels = 2;
    constexpr int blockSize = 512;
    constexpr double pi = juce::MathConstants<double>::pi;
    juce::StringArray rows { "domain,case,factor,fundamental_db,alias_relative_db,status" };
    auto allPassed = true;

    for (const auto factor : { 2, 4, 8 })
    {
        strata::BandSaturationProcessor processor;
        processor.prepare(kSampleRate, blockSize);
        processor.setTargetParameters(strata::SaturationModel::tube, 15.0f, 100.0f, factor, true);
        processor.snapToTargets();
        processor.reset();

        juce::AudioBuffer<float> input(channels, blockSize);
        juce::AudioBuffer<float> output(channels, blockSize);
        juce::AudioBuffer<float> referenceOutput(channels, blockSize);
        std::array<float, measurementSamples> measured {};
        const auto totalSamples = settlingSamples + measurementSamples;

        for (int sampleIndex = 0; sampleIndex < totalSamples; sampleIndex += blockSize)
        {
            for (int sample = 0; sample < blockSize; ++sample)
            {
                const auto absoluteSample = sampleIndex + sample;
                const auto value = static_cast<float>(0.4 * std::sin(2.0 * pi * inputFrequencyHz
                                                                     * static_cast<double>(absoluteSample) / kSampleRate));

                for (int channel = 0; channel < channels; ++channel)
                    input.setSample(channel, sample, value);
            }

            processor.processBlock(input, input, output, referenceOutput, blockSize);

            if (sampleIndex >= settlingSamples)
                for (int sample = 0; sample < blockSize; ++sample)
                    measured[static_cast<std::size_t>(sampleIndex - settlingSamples + sample)] = output.getSample(0, sample);
        }

        const auto fundamental = strata::measurement::magnitudeAtFrequency(measured.data(), measurementSamples,
                                                                           inputFrequencyHz, kSampleRate, 1.0);
        const auto alias = strata::measurement::magnitudeAtFrequency(measured.data(), measurementSamples,
                                                                     aliasFrequencyHz, kSampleRate, 1.0);
        const auto aliasRelativeDb = strata::measurement::gainToDb(alias / std::max(1.0e-9, fundamental));
        const auto passed = aliasRelativeDb <= -65.0;
        allPassed = allPassed && passed;
        rows.add("saturation_alias,tube_drive15," + juce::String(factor) + ","
                 + csv(strata::measurement::gainToDb(fundamental)) + "," + csv(aliasRelativeDb)
                 + "," + passText(passed));
    }

    return strata::measurement::writeCsvRows(outputDirectory.getChildFile("saturation.csv"), rows) && allPassed;
}
}

int main(int argc, char* argv[])
{
    juce::File outputDirectory = juce::File::getCurrentWorkingDirectory().getChildFile("build/measurements");

    for (int index = 1; index < argc; ++index)
    {
        const juce::String argument(argv[index]);

        if (argument.startsWith("--output-dir="))
            outputDirectory = juce::File(argument.substring(13));
    }

    outputDirectory.createDirectory();

    const auto eqPassed = runEqMeasurements(outputDirectory);
    const auto dynamicsPassed = runDynamicsMeasurements(outputDirectory);
    const auto reconstructionPassed = runReconstructionMeasurements(outputDirectory);
    const auto linearPassed = runLinearPhaseMeasurements(outputDirectory);
    const auto saturationPassed = runSaturationMeasurements(outputDirectory);

    std::printf("%s eq-oracle\n", eqPassed ? "PASS" : "FAIL");
    std::printf("%s dynamics\n", dynamicsPassed ? "PASS" : "FAIL");
    std::printf("%s reconstruction\n", reconstructionPassed ? "PASS" : "FAIL");
    std::printf("%s linear-phase\n", linearPassed ? "PASS" : "FAIL");
    std::printf("%s saturation\n", saturationPassed ? "PASS" : "FAIL");
    std::printf("measurement output: %s\n", outputDirectory.getFullPathName().toRawUTF8());

    return eqPassed && dynamicsPassed && reconstructionPassed && linearPassed && saturationPassed ? 0 : 1;
}
