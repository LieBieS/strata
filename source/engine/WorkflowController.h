#pragma once

#include "PresetManager.h"

namespace strata
{
class WorkflowController
{
public:
    virtual ~WorkflowController() = default;

    virtual void setInputGainDb(float value) = 0;
    virtual void setOutputGainDb(float value) = 0;
    virtual void setDryWetPercent(float value) = 0;
    virtual void setProcessingMode(int modeIndex) = 0;
    virtual void setLinearPhaseResolution(int resolutionIndex) = 0;
    virtual void setMidSideEncode(bool enabled) = 0;
    virtual void setAnalyserPost(bool enabled) = 0;
    virtual void setBypassed(bool enabled) = 0;
    virtual void setGainMatchBypass(bool enabled) = 0;
    virtual void beginGlobalGesture() = 0;
    virtual void endGlobalGesture() = 0;

    virtual float getInputGainDb() const = 0;
    virtual float getOutputGainDb() const = 0;
    virtual float getDryWetPercent() const = 0;
    virtual int getProcessingMode() const = 0;
    virtual int getLinearPhaseResolution() const = 0;
    virtual bool isMidSideEncodeEnabled() const = 0;
    virtual bool isAnalyserPostEnabled() const = 0;
    virtual bool isBypassed() const = 0;
    virtual bool isGainMatchBypassEnabled() const = 0;
    virtual double getCpuLoadPercentage() const = 0;
    virtual int getLatencySampleCount() const = 0;
    virtual double getSampleRateForReadouts() const = 0;
    virtual int getOversamplingFactor() const = 0;
    virtual juce::String getProcessingModeStatus() const = 0;

    virtual bool undo() = 0;
    virtual bool redo() = 0;
    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual juce::String getUndoDescription() const = 0;
    virtual juce::String getRedoDescription() const = 0;

    virtual void toggleAB() = 0;
    virtual int getActiveCompareSlot() const = 0;

    virtual void scanPresets() = 0;
    virtual const std::vector<PresetInfo>& getPresetList() const = 0;
    virtual juce::Result loadPreset(const juce::File& file) = 0;
    virtual juce::Result saveUserPreset(const juce::String& name) = 0;
    virtual juce::String getCurrentPresetName() const = 0;
};
}
