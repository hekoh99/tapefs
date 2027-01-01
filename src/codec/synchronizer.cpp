#include "codec/synchronizer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>

namespace tapefs::codec {
namespace {
constexpr double maximumClockDriftFraction = 0.05;
constexpr double maximumTransitionGapFraction = 0.5;
constexpr double maximumPhaseErrorFraction = 0.25;
constexpr double phaseTrackingGain = 0.5;
constexpr double periodTrackingGain = 0.1;

struct ClockEstimate {
    double firstCenterOffsetWindows;
    double windowsPerBit;
};

// Only confirmed, opposite valid tones bracket a transition. Mixed windows may
// be invalid for bit decisions, but their valid neighbors locate the boundary.
double transitionFraction(
    double previousScore,
    double currentScore
) {
    return std::abs(previousScore) / (std::abs(previousScore) + std::abs(currentScore));
}

ClockEstimate estimateClock(
    const std::deque<SignalObservation>& observations,
    std::span<const std::uint8_t> prefix,
    std::span<const std::size_t> offsets,
    double nominalPeriod
) {
    double count = 0;
    double sumBit = 0;
    double sumWindow = 0;
    double sumBitSquared = 0;
    double sumBitWindow = 0;

    for (std::size_t bit = 1; bit < prefix.size(); ++bit) {
        if (prefix[bit] == prefix[bit - 1]) {
            continue;
        }

        std::optional<std::size_t> previous;

        for (std::size_t index = offsets[bit - 1]; index <= offsets[bit]; ++index) {
            const auto& observation = observations[index];

            if (!observation.isValid) {
                continue;
            }

            if (previous) {
                const auto& before = observations[*previous];
                const double gap = static_cast<double>(index - *previous);

                if ((before.score > 0) != (observation.score > 0)
                    && gap < nominalPeriod * maximumTransitionGapFraction) {
                    const double boundaryBit = static_cast<double>(bit) - 0.5;
                    const double boundaryWindow = static_cast<double>(*previous)
                        + gap * transitionFraction(before.score, observation.score);

                    ++count;
                    sumBit += boundaryBit;
                    sumWindow += boundaryWindow;
                    sumBitSquared += boundaryBit * boundaryBit;
                    sumBitWindow += boundaryBit * boundaryWindow;

                    break;
                }
            }

            previous = index;
        }
    }

    const ClockEstimate nominal{
        .firstCenterOffsetWindows = 0,
        .windowsPerBit = nominalPeriod,
    };

    if (count < 2) {
        return nominal;
    }

    const double variance = count * sumBitSquared - sumBit * sumBit;

    if (variance <= 0) {
        return nominal;
    }

    const double period = (count * sumBitWindow - sumBit * sumWindow) / variance;
    const double offset = (sumWindow - period * sumBit) / count;

    if (!std::isfinite(period)
        || !std::isfinite(offset)
        || std::abs(period - nominalPeriod) > nominalPeriod * maximumClockDriftFraction
        || std::abs(offset) > nominalPeriod * 0.5) {
        return nominal;
    }

    return {
        .firstCenterOffsetWindows = offset,
        .windowsPerBit = period,
    };
}

std::size_t checkedAdd(
    std::size_t left,
    std::size_t right
) {
    if (right > std::numeric_limits<std::size_t>::max() - left) {
        throw std::length_error("Synchronization index exceeds supported range");
    }

    return left + right;
}

std::size_t clockWindowOffset(
    double referenceOffsetWindows,
    double bitDistance,
    double windowsPerBit
) {
    const double offset = std::nearbyint(referenceOffsetWindows + bitDistance * windowsPerBit);

    if (!std::isfinite(offset)
        || offset < 0
        || offset >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        throw std::length_error("Recovered bit window exceeds supported range");
    }

    return static_cast<std::size_t>(offset);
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
    estimatedWindowsPerBit_ = windowsPerBit_;
    clockReferenceOffsetWindows_ = 0;
    clockReferenceBit_ = 0;
    previousTransitionBit_.reset();
    previousValidObservation_.reset();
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

std::size_t Synchronizer::recoveredBitWindow(std::size_t bitIndex) const {
    const double distance = static_cast<double>(bitIndex) - static_cast<double>(clockReferenceBit_);
    const auto offset = clockWindowOffset(
        clockReferenceOffsetWindows_,
        distance,
        estimatedWindowsPerBit_
    );

    return checkedAdd(frameStartWindow_, offset);
}

bool Synchronizer::alignFrame(
    std::size_t windowIndex,
    double quality
) {
    if (windowIndex < prefixOffsets_.back()) {
        throw std::length_error("Synchronization window index is below the prefix offset");
    }

    const auto clock = estimateClock(
        observations_,
        synchronizationBits_,
        prefixOffsets_,
        windowsPerBit_
    );

    const auto frameStartWindow = windowIndex - prefixOffsets_.back();
    const auto nextOffset = clockWindowOffset(
        clock.firstCenterOffsetWindows,
        static_cast<double>(synchronizationBits_.size()),
        clock.windowsPerBit
    );

    const auto nextBitWindow = checkedAdd(frameStartWindow, nextOffset);

    // Acquisition emits only SyncDetected on this call, so the first bit must
    // be strictly in the future. Reject refinements without changing the clock.
    if (nextBitWindow <= windowIndex) {
        return false;
    }

    prefixQuality_ = quality;
    frameStartWindow_ = frameStartWindow;
    estimatedWindowsPerBit_ = clock.windowsPerBit;
    clockReferenceOffsetWindows_ = clock.firstCenterOffsetWindows;
    clockReferenceBit_ = 0;
    previousTransitionBit_.reset();
    nextBitWindow_ = nextBitWindow;

    return true;
}

void Synchronizer::trackClock(const SignalObservation& observation) {
    if (!observation.isValid) {
        return;
    }

    const auto previous = previousValidObservation_;

    previousValidObservation_ = observation;

    if (!previous
        || observation.windowIndex < refinementEndWindow_
        || previous->windowIndex < frameStartWindow_
        || (previous->score > 0) == (observation.score > 0)) {
        return;
    }

    const double gap = static_cast<double>(observation.windowIndex - previous->windowIndex);

    if (gap >= estimatedWindowsPerBit_ * maximumTransitionGapFraction) {
        return;
    }

    const double boundary = static_cast<double>(previous->windowIndex - frameStartWindow_)
        + gap * transitionFraction(previous->score, observation.score);
    const double bit = std::nearbyint(
        (boundary - clockReferenceOffsetWindows_) / estimatedWindowsPerBit_
        + static_cast<double>(clockReferenceBit_) + 0.5
    );

    if (!std::isfinite(bit)
        || bit < 0
        || bit >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        return;
    }

    const auto boundaryBit = static_cast<std::size_t>(bit);

    if (previousTransitionBit_ && boundaryBit <= *previousTransitionBit_) {
        return;
    }

    const double predictedBoundary = clockReferenceOffsetWindows_
        + (bit - static_cast<double>(clockReferenceBit_) - 0.5) * estimatedWindowsPerBit_;
    const double phaseError = boundary - predictedBoundary;

    if (std::abs(phaseError) > estimatedWindowsPerBit_ * maximumPhaseErrorFraction) {
        return;
    }

    const double elapsedBits =
        previousTransitionBit_ ? static_cast<double>(boundaryBit - *previousTransitionBit_) : 1;
    const double period = std::clamp(
        estimatedWindowsPerBit_ + periodTrackingGain * phaseError / elapsedBits,
        windowsPerBit_ * (1 - maximumClockDriftFraction),
        windowsPerBit_ * (1 + maximumClockDriftFraction)
    );

    // Re-anchor at the current edge so changing the period does not shift all
    // preceding symbols or multiply a small correction by the whole frame length.
    const double referenceOffset = predictedBoundary + phaseTrackingGain * phaseError + period / 2;
    const auto nextBit = checkedAdd(synchronizationBits_.size(), bitsRecovered_);
    const double nextOffset =
        std::nearbyint(referenceOffset + (static_cast<double>(nextBit) - bit) * period);

    // A timing correction must not skip a pending bit decision.
    if (nextOffset < static_cast<double>(observation.windowIndex - frameStartWindow_)) {
        return;
    }

    clockReferenceOffsetWindows_ = referenceOffset;
    clockReferenceBit_ = boundaryBit;
    estimatedWindowsPerBit_ = period;
    previousTransitionBit_ = boundaryBit;
    nextBitWindow_ = recoveredBitWindow(nextBit);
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

        if (!alignFrame(observation.windowIndex, *quality)) {
            return std::nullopt;
        }

        isAligned_ = true;
        bitsRecovered_ = 0;
        refinementEndWindow_ = nextBitWindow_;
        previousValidObservation_ = observation;

        return RecoveryEvent{.kind = RecoveryEventKind::SyncDetected};
    }

    // Prefer the strongest nearby prefix alignment before the first payload bit.
    if (bitsRecovered_ == 0 && observation.windowIndex < refinementEndWindow_) {
        const auto quality = matchPrefix();

        if (quality && *quality > prefixQuality_) {
            alignFrame(observation.windowIndex, *quality);
        }
    }

    trackClock(observation);

    if (observation.windowIndex != nextBitWindow_) {
        return std::nullopt;
    }

    if (!observation.isValid) {
        clearAlignment();

        return RecoveryEvent{.kind = RecoveryEventKind::SignalLost};
    }

    const auto bitsRecovered = checkedAdd(bitsRecovered_, 1);
    const auto bitIndex = checkedAdd(synchronizationBits_.size(), bitsRecovered);
    const auto nextBitWindow = recoveredBitWindow(bitIndex);

    bitsRecovered_ = bitsRecovered;
    nextBitWindow_ = nextBitWindow;

    return RecoveryEvent{
        .kind = RecoveryEventKind::Bit,
        .bit = static_cast<std::uint8_t>(observation.score > 0),
    };
}
}
