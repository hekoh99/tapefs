#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <vector>

#include "codec/demodulator.hpp"
#include "codec/parameters.hpp"

namespace tapefs::codec {
enum class RecoveryEventKind {
    SyncDetected,
    Bit,
    SignalLost,
};

struct RecoveryEvent {
    RecoveryEventKind kind;
    std::uint8_t bit = 0;
};

// Signal state only: the caller decides when the protocol frame is complete.
class Synchronizer {
public:
    Synchronizer(
        std::span<const std::uint8_t> synchronizationBits,
        unsigned sampleRateHz,
        const SignalParameters& parameters = {}
    );

    // Observations must arrive in contiguous hop order from the demodulator.
    std::optional<RecoveryEvent> feed(const SignalObservation& observation);

    // The coordinator calls this after Protocol reports a complete frame.
    // Preserve observation continuity across frames in the same stream.
    void finishFrame();
    // Start a new stream and clear observation index tracking.
    void reset();

private:
    void clearAlignment();
    std::size_t bitWindowOffset(std::size_t bitIndex) const;
    std::size_t recoveredBitWindow(std::size_t bitIndex) const;
    std::optional<double> matchPrefix() const;
    void trackClock(const SignalObservation& observation);

    bool alignFrame(
        std::size_t windowIndex,
        double quality
    );

    std::vector<std::uint8_t> synchronizationBits_;
    std::vector<std::size_t> prefixOffsets_;
    double windowsPerBit_ = 0;

    std::deque<SignalObservation> observations_;
    std::optional<std::size_t> previousWindow_;
    bool isAligned_ = false;
    std::size_t frameStartWindow_ = 0;
    std::size_t nextBitWindow_ = 0;
    std::size_t refinementEndWindow_ = 0;
    std::size_t bitsRecovered_ = 0;
    double prefixQuality_ = 0;

    double estimatedWindowsPerBit_ = 0;
    double clockReferenceOffsetWindows_ = 0;
    std::size_t clockReferenceBit_ = 0;
    std::optional<std::size_t> previousTransitionBit_;
    std::optional<SignalObservation> previousValidObservation_;
};
}
