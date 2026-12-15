#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace strata
{
enum class BandType
{
    point,
    region
};

enum class BandShape
{
    bell,
    lowShelf,
    highShelf,
    lowCut,
    highCut,
    notch,
    tilt,
    bandPass,
    plateau
};

struct BandSpec
{
    BandType type = BandType::point;
    BandShape shape = BandShape::bell;
    float staticGainDb = 0.0f;
    float frequencyHz = 1000.0f;
    float lowFrequencyHz = 20.0f;
    float highFrequencyHz = 20000.0f;
    bool active = true;
};

class BandController
{
public:
    virtual ~BandController() = default;

    virtual int addBand(const BandSpec& spec) = 0;
    virtual bool removeBand(int index) = 0;
    virtual bool isBandActive(int index) const = 0;
    virtual std::uint32_t activeBandMask() const = 0;
};

class BandModel final
{
public:
    static constexpr std::size_t maxBands = 32;

    class AudioCallbackScope
    {
    public:
        explicit AudioCallbackScope(BandModel& modelToUse) noexcept
            : model(modelToUse)
        {
            model.beginAudioCallback();
        }

        ~AudioCallbackScope()
        {
            model.endAudioCallback();
        }

        AudioCallbackScope(const AudioCallbackScope&) = delete;
        AudioCallbackScope& operator=(const AudioCallbackScope&) = delete;

    private:
        BandModel& model;
    };

    void prepare(double sampleRate, int maximumBlockSize) noexcept;
    int addBand(const BandSpec& spec) noexcept;
    bool removeBand(int index) noexcept;
    bool isBandActive(int index) const noexcept;
    std::uint32_t activeBandMask() const noexcept;
    void publishActiveBandMask() noexcept;

private:
    struct BandSlot
    {
        BandSpec spec;
        std::atomic<bool> published { false };
        std::atomic<std::uint64_t> reuseAfterCompletedCallback { 0 };
        bool reserved = false;
        double preparedSampleRate = 0.0;
        int preparedMaximumBlockSize = 0;
    };

    void beginAudioCallback() noexcept;
    void endAudioCallback() noexcept;
    bool canReuseSlot(const BandSlot& slot) const noexcept;

    std::array<BandSlot, maxBands> slots;
    std::atomic<bool> callbackInProgress { false };
    std::atomic<std::uint64_t> completedCallbacks { 0 };
    std::atomic<std::uint32_t> publishedActiveMask { 0 };
    double preparedSampleRate = 0.0;
    int preparedMaximumBlockSize = 0;
};
}
