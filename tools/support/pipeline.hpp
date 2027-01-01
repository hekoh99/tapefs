#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "codec/demodulator.hpp"
#include "codec/parameters.hpp"
#include "codec/synchronizer.hpp"
#include "protocol/frame.hpp"

namespace tapefs::devsupport {
std::vector<float> encodePayload(
    std::span<const std::uint8_t> payload,
    unsigned sampleRateHz,
    const tapefs::codec::SignalParameters& parameters = {}
);

enum class DecodeError {
    InvalidLength,
    ChecksumMismatch,
    ReceptionTimeout,
};

// Development-only coordination; processing state stays in the module that owns it.
class FrameDecoder {
public:
    FrameDecoder(
        unsigned sampleRateHz,
        const tapefs::codec::SignalParameters& parameters = {}
    );

    std::vector<std::vector<std::uint8_t>> feed(std::span<const float> samples);

    // Signal end of input; an incomplete frame is reported as a timeout.
    void finish();
    std::vector<DecodeError> takeErrors();
    void reset();

    bool isReceiving() const noexcept;

private:
    tapefs::codec::Demodulator demodulator_;
    tapefs::codec::Synchronizer synchronizer_;
    tapefs::protocol::FrameReceiver receiver_;
    std::vector<DecodeError> errors_;
};
}
