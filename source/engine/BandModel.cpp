#include "BandModel.h"

namespace strata
{
void BandModel::prepare(double sampleRate, int maximumBlockSize) noexcept
{
    preparedSampleRate = sampleRate;
    preparedMaximumBlockSize = maximumBlockSize;

    for (auto& slot : slots)
    {
        slot.preparedSampleRate = sampleRate;
        slot.preparedMaximumBlockSize = maximumBlockSize;
    }
}

int BandModel::addBand(const BandSpec& spec) noexcept
{
    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        auto& slot = slots[index];

        if (! canReuseSlot(slot))
            continue;

        slot.spec = spec;
        slot.preparedSampleRate = preparedSampleRate;
        slot.preparedMaximumBlockSize = preparedMaximumBlockSize;
        slot.reserved = true;
        slot.published.store(true, std::memory_order_release);
        return static_cast<int>(index);
    }

    return -1;
}

bool BandModel::removeBand(int index) noexcept
{
    if (index < 0 || static_cast<std::size_t>(index) >= slots.size())
        return false;

    auto& slot = slots[static_cast<std::size_t>(index)];

    if (! slot.reserved)
        return false;

    auto expected = true;

    if (! slot.published.compare_exchange_strong(expected, false, std::memory_order_release))
        return false;

    const auto completed = completedCallbacks.load(std::memory_order_acquire);
    const auto inProgress = callbackInProgress.load(std::memory_order_acquire);
    slot.reuseAfterCompletedCallback.store(completed + (inProgress ? 1 : 0),
                                           std::memory_order_release);
    return true;
}

bool BandModel::isBandActive(int index) const noexcept
{
    if (index < 0 || static_cast<std::size_t>(index) >= slots.size())
        return false;

    const auto& slot = slots[static_cast<std::size_t>(index)];
    return slot.published.load(std::memory_order_acquire) && slot.spec.active;
}

std::uint32_t BandModel::activeBandMask() const noexcept
{
    return publishedActiveMask.load(std::memory_order_relaxed);
}

void BandModel::publishActiveBandMask() noexcept
{
    std::uint32_t mask = 0;

    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        const auto& slot = slots[index];

        if (slot.published.load(std::memory_order_acquire) && slot.spec.active)
            mask |= static_cast<std::uint32_t>(1) << index;
    }

    publishedActiveMask.store(mask, std::memory_order_relaxed);
}

void BandModel::beginAudioCallback() noexcept
{
    callbackInProgress.store(true, std::memory_order_release);
}

void BandModel::endAudioCallback() noexcept
{
    completedCallbacks.fetch_add(1, std::memory_order_release);
    callbackInProgress.store(false, std::memory_order_release);
}

bool BandModel::canReuseSlot(const BandSlot& slot) const noexcept
{
    if (! slot.reserved)
        return true;

    if (slot.published.load(std::memory_order_acquire))
        return false;

    if (callbackInProgress.load(std::memory_order_acquire))
        return false;

    const auto completed = completedCallbacks.load(std::memory_order_acquire);
    const auto required = slot.reuseAfterCompletedCallback.load(std::memory_order_acquire);
    return completed >= required;
}
}
