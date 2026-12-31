#include "codec/synchronizer.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>

namespace tapefs::codec {
namespace {
std::size_t checkedAdd(std::size_t left, std::size_t right) {
    if (right > std::numeric_limits<std::size_t>::max() - left) {
        throw std::length_error("Synchronization index exceeds supported range");
    }

    return left + right;
}
}

Synchronizer::Synchronizer(
    std::span<const std::uint8_t> synchronizationBits,
    unsigned sampleRateHz,
    const SignalParameters& parameters
)
    : synchronizationBits_(synchronizationBits.begin(), synchronizationBits.end()) {
    validateSynchronizationParameters(parameters, sampleRateHz);

    if (synchronizationBits.empty()) {
        throw std::invalid_argument("Synchronization sequence must not be empty");
    }

    const auto hopSizeSamples = sampleCount(parameters.hopDurationSeconds, sampleRateHz);
    const auto samplesPerBit = sampleCount(parameters.bitDurationSeconds, sampleRateHz);

    windowsPerBit_ = static_cast<double>(samplesPerBit) / static_cast<double>(hopSizeSamples);

    for (std::size_t bitIndex = 0; bitIndex < synchronizationBits.size(); ++bitIndex) {
        if (synchronizationBits[bitIndex] > 1) {
            throw std::invalid_argument("A bit must be zero or one");
        }

        prefixOffsets_.push_back(bitWindowOffset(bitIndex));
    }
}

void Synchronizer::clearAlignment() {
    isAligned_ = false;
    frameStartWindow_ = 0;
    nextBitWindow_ = 0;
    refinementEndWindow_ = 0;
    bitsRecovered_ = 0;
    prefixQuality_ = 0;
}

void Synchronizer::finishFrame() {
    observations_.clear();
    clearAlignment();
}

void Synchronizer::reset() {
    finishFrame();

    previousWindow_.reset();
}

std::size_t Synchronizer::bitWindowOffset(std::size_t bitIndex) const {
    const double offset = std::nearbyint(static_cast<double>(bitIndex) * windowsPerBit_);

    if (offset >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        throw std::length_error("Synchronization sequence is too large");
    }

    return static_cast<std::size_t>(offset);
}

std::optional<double> Synchronizer::matchPrefix() const {
    if (observations_.size() < prefixOffsets_.back() + 1) {
        return std::nullopt;
    }

    double quality = 0;

    for (std::size_t bitIndex = 0; bitIndex < synchronizationBits_.size(); ++bitIndex) {
        const auto& observation = observations_[prefixOffsets_[bitIndex]];
        const bool isExpectedOne = synchronizationBits_[bitIndex] == 1;

        if (!observation.isValid || (observation.score > 0) != isExpectedOne) {
            return std::nullopt;
        }

        quality += observation.score * (isExpectedOne ? 1 : -1);
    }

    return quality;
}

void Synchronizer::alignFrame(
    std::size_t windowIndex,
    double quality
) {
    if (windowIndex < prefixOffsets_.back()) {
        throw std::length_error("Synchronization window index is below the prefix offset");
    }

    const auto frameStartWindow = windowIndex - prefixOffsets_.back();
    const auto nextBitWindow = checkedAdd(
        frameStartWindow,
        bitWindowOffset(synchronizationBits_.size())
    );

    prefixQuality_ = quality;
    frameStartWindow_ = frameStartWindow;
    nextBitWindow_ = nextBitWindow;
}

std::optional<RecoveryEvent> Synchronizer::feed(const SignalObservation& observation) {
    const bool discontinuity = previousWindow_
        && (*previousWindow_ == std::numeric_limits<std::size_t>::max()
            || observation.windowIndex != *previousWindow_ + 1);
    const bool wasAligned = isAligned_;

    if (discontinuity) {
        observations_.clear();
        clearAlignment();
    }

    previousWindow_ = observation.windowIndex;
    observations_.push_back(observation);

    if (discontinuity && wasAligned) {
        return RecoveryEvent{.kind = RecoveryEventKind::SignalLost};
    }

    if (observations_.size() > prefixOffsets_.back() + 1) {
        observations_.pop_front();
    }

    if (!isAligned_) {
        const auto quality = matchPrefix();

        if (!quality) {
            return std::nullopt;
        }

        alignFrame(observation.windowIndex, *quality);

        isAligned_ = true;
        bitsRecovered_ = 0;
        refinementEndWindow_ = nextBitWindow_;

        return RecoveryEvent{.kind = RecoveryEventKind::SyncDetected};
    }

    // Prefer the strongest nearby prefix alignment before the first payload bit.

    if (observation.windowIndex < refinementEndWindow_) {
        const auto quality = matchPrefix();

        if (quality && *quality > prefixQuality_) {
            alignFrame(observation.windowIndex, *quality);
        }
    }

    if (observation.windowIndex != nextBitWindow_) {
        return std::nullopt;
    }

    if (!observation.isValid) {
        clearAlignment();

        return RecoveryEvent{.kind = RecoveryEventKind::SignalLost};
    }

    const auto bitsRecovered = checkedAdd(bitsRecovered_, 1);
    const auto bitIndex = checkedAdd(synchronizationBits_.size(), bitsRecovered);
    const auto nextBitWindow = checkedAdd(frameStartWindow_, bitWindowOffset(bitIndex));

    bitsRecovered_ = bitsRecovered;
    nextBitWindow_ = nextBitWindow;

    return RecoveryEvent{
        .kind = RecoveryEventKind::Bit,
        .bit = static_cast<std::uint8_t>(observation.score > 0),
    };
}
}
