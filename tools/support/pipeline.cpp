#include "support/pipeline.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "codec/modulator.hpp"

namespace tapefs::devsupport {
std::vector<float> encodePayload(
    std::span<const std::uint8_t> payload,
    unsigned sampleRateHz,
    const tapefs::codec::SignalParameters& parameters
) {
    const auto bits = tapefs::protocol::buildFrame(payload);

    return tapefs::codec::modulate(
        bits,
        sampleRateHz,
        parameters
    );
}

FrameDecoder::FrameDecoder(
    unsigned sampleRateHz,
    const tapefs::codec::SignalParameters& parameters
)
    : demodulator_(sampleRateHz, parameters),
      synchronizer_(
          tapefs::protocol::synchronizationBits(),
          sampleRateHz,
          parameters
      ) {
}

std::vector<std::vector<std::uint8_t>> FrameDecoder::feed(std::span<const float> samples) {
    std::vector<std::vector<std::uint8_t>> frames;
    const auto observations = demodulator_.feed(samples);

    for (const auto& observation : observations) {
        const auto event = synchronizer_.feed(observation);

        if (!event) {
            continue;
        }

        std::optional<std::vector<std::uint8_t>> completed;

        switch (event->kind) {
        case tapefs::codec::RecoveryEventKind::SyncDetected:
            receiver_.beginFrame();
            break;

        case tapefs::codec::RecoveryEventKind::Bit:
            try {
                completed = receiver_.receiveBit(event->bit);
            } catch (const tapefs::protocol::FrameError& error) {
                errors_.push_back(
                    error.kind() == tapefs::protocol::FrameErrorKind::InvalidLength
                        ? DecodeError::InvalidLength : DecodeError::ChecksumMismatch
                );
                synchronizer_.finishFrame();
            }
            break;

        case tapefs::codec::RecoveryEventKind::SignalLost:
            if (receiver_.isReceiving()) {
                errors_.push_back(DecodeError::ReceptionTimeout);
                receiver_.abortFrame();
            }

            break;
        }

        if (completed) {
            frames.push_back(std::move(*completed));

            synchronizer_.finishFrame();
        }
    }

    return frames;
}

void FrameDecoder::finish() {
    if (receiver_.isReceiving()) {
        errors_.push_back(DecodeError::ReceptionTimeout);
        receiver_.abortFrame();
        synchronizer_.finishFrame();
    }
}

std::vector<DecodeError> FrameDecoder::takeErrors() {
    auto errors = std::move(errors_);
    errors_.clear();

    return errors;
}

void FrameDecoder::reset() {
    demodulator_.reset();
    synchronizer_.reset();
    receiver_.abortFrame();
    errors_.clear();
}

bool FrameDecoder::isReceiving() const noexcept {
    return receiver_.isReceiving();
}

}
