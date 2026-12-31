#include "codec/synchronizer.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace tapefs::codec {
Synchronizer::Synchronizer(
    std::span<const std::uint8_t> synchronizationBits,
    unsigned sampleRateHz,
    const SignalParameters& parameters
)
    : synchronizationBits_(synchronizationBits.begin(), synchronizationBits.end()),
      windowsPerBit_(0) {
    validateParameters(parameters, sampleRateHz);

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

void Synchronizer::finishFrame() {
    observations_.clear();
    isAligned_ = false;
    bitsRecovered_ = 0;
}

void Synchronizer::reset() {
    finishFrame();

    frameStartWindow_ = 0;
    nextBitWindow_ = 0;
    refinementEndWindow_ = 0;
    prefixQuality_ = 0;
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
    prefixQuality_ = quality;

    frameStartWindow_ = windowIndex - prefixOffsets_.back();
    nextBitWindow_ = frameStartWindow_ + bitWindowOffset(synchronizationBits_.size());
}

std::optional<RecoveryEvent> Synchronizer::feed(const SignalObservation& observation) {
    observations_.push_back(observation);

    if (observations_.size() > prefixOffsets_.back() + 1) {
        observations_.pop_front();
    }

    if (!isAligned_) {
        const auto quality = matchPrefix();

        if (!quality) {
            return std::nullopt;
        }

        isAligned_ = true;
        bitsRecovered_ = 0;

        alignFrame(observation.windowIndex, *quality);
        refinementEndWindow_ = nextBitWindow_;

        return RecoveryEvent{.kind = RecoveryEventKind::FrameStart};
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
        isAligned_ = false;

        return RecoveryEvent{.kind = RecoveryEventKind::SignalLost};
    }

    ++bitsRecovered_;
    nextBitWindow_ =
        frameStartWindow_ + bitWindowOffset(synchronizationBits_.size() + bitsRecovered_);

    return RecoveryEvent{
        .kind = RecoveryEventKind::Bit,
        .bit = static_cast<std::uint8_t>(observation.score > 0),
    };
}
}
