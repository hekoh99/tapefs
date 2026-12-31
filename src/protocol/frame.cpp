#include "protocol/frame.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace tapefs::protocol {
std::vector<std::uint8_t> synchronizationBits() {
    std::vector<std::uint8_t> bits;

    for (char bit : framePrefix) {
        bits.push_back(static_cast<std::uint8_t>(bit - '0'));
    }

    return bits;
}

std::vector<std::uint8_t> bytesToBits(std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> bits;

    if (bytes.size() > bits.max_size() / bitsPerByte) {
        throw std::length_error("Payload is too large");
    }

    bits.reserve(bytes.size() * bitsPerByte);

    for (auto byte : bytes) {
        for (int shift = bitsPerByte - 1; shift >= 0; --shift) {
            bits.push_back((byte >> shift) & 1);
        }
    }

    return bits;
}

std::vector<std::uint8_t> buildFrame(std::span<const std::uint8_t> payload) {
    auto frame = synchronizationBits();

    const auto payloadBits = bytesToBits(payload);

    frame.insert(
        frame.end(),
        payloadBits.begin(),
        payloadBits.end()
    );

    return frame;
}

FrameReceiver::FrameReceiver(std::size_t payloadSizeBytes)
    : payloadSizeBytes_(payloadSizeBytes) {
    if (payloadSizeBytes > std::numeric_limits<std::size_t>::max() / bitsPerByte) {
        throw std::length_error("Payload is too large");
    }
}

std::optional<std::vector<std::uint8_t>> FrameReceiver::beginFrame() {
    abortFrame();

    if (payloadSizeBytes_ == 0) {
        ++framesDecoded_;

        return std::vector<std::uint8_t>{};
    }

    isReceiving_ = true;

    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> FrameReceiver::receiveBit(std::uint8_t bit) {
    if (bit > 1) {
        abortFrame();

        throw std::invalid_argument("A bit must be zero or one");
    }

    if (!isReceiving_) {
        throw std::logic_error("No frame reception is active");
    }

    if (bitsReceived_ % bitsPerByte == 0) {
        payload_.push_back(0);
    }

    payload_.back() = static_cast<std::uint8_t>((payload_.back() << 1) | bit);
    ++bitsReceived_;

    if (bitsReceived_ != payloadSizeBytes_ * bitsPerByte) {
        return std::nullopt;
    }

    isReceiving_ = false;
    ++framesDecoded_;

    return std::move(payload_);
}

void FrameReceiver::abortFrame() {
    payload_.clear();
    bitsReceived_ = 0;
    isReceiving_ = false;
}

void FrameReceiver::reset() {
    abortFrame();
    framesDecoded_ = 0;
}

bool FrameReceiver::isReceiving() const noexcept {
    return isReceiving_;
}

std::size_t FrameReceiver::framesDecoded() const noexcept {
    return framesDecoded_;
}
}
