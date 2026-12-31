#include "support/pipeline.hpp"

#include <optional>
#include <utility>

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
    std::size_t payloadSizeBytes,
    unsigned sampleRateHz,
    const tapefs::codec::SignalParameters& parameters
)
    : demodulator_(sampleRateHz, parameters),
      synchronizer_(
          tapefs::protocol::synchronizationBits(),
          sampleRateHz,
          parameters
      ),
      receiver_(payloadSizeBytes) {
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
        case tapefs::codec::RecoveryEventKind::FrameStart:
            completed = receiver_.beginFrame();
            break;

        case tapefs::codec::RecoveryEventKind::Bit:
            completed = receiver_.receiveBit(event->bit);
            break;

        case tapefs::codec::RecoveryEventKind::SignalLost:
            receiver_.abortFrame();
            break;
        }

        if (completed) {
            frames.push_back(std::move(*completed));

            synchronizer_.finishFrame();
        }
    }

    return frames;
}

void FrameDecoder::reset() {
    demodulator_.reset();
    synchronizer_.reset();
    receiver_.reset();
}

bool FrameDecoder::isReceiving() const noexcept {
    return receiver_.isReceiving();
}

std::size_t FrameDecoder::framesDecoded() const noexcept {
    return receiver_.framesDecoded();
}
}
