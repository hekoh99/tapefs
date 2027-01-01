#include "protocol/frame.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace tapefs::protocol {
namespace {
constexpr std::size_t lengthFieldSizeBytes = sizeof(std::uint32_t);
constexpr std::size_t checksumFieldSizeBytes = sizeof(std::uint32_t);
constexpr std::uint32_t crcPolynomial = 0xedb88320U;
constexpr std::uint32_t crcInitialValue = 0xffffffffU;
constexpr std::uint32_t crcFinalXor = 0xffffffffU;

void appendBits(std::vector<std::uint8_t>& destination, std::span<const std::uint8_t> bytes) {
    for (auto byte : bytes) {
        for (int shift = bitsPerByte - 1; shift >= 0; --shift) {
            destination.push_back((byte >> shift) & 1);
        }
    }
}

std::uint32_t updateChecksum(std::uint32_t checksum, std::uint8_t byte) {
    checksum ^= byte;

    for (std::size_t bitIndex = 0; bitIndex < bitsPerByte; ++bitIndex) {
        checksum = (checksum >> 1) ^ ((checksum & 1) ? crcPolynomial : 0);
    }

    return checksum;
}

std::array<std::uint8_t, sizeof(std::uint32_t)> toBigEndian(std::uint32_t value) {
    return {
        static_cast<std::uint8_t>(value >> 24),
        static_cast<std::uint8_t>(value >> 16),
        static_cast<std::uint8_t>(value >> 8),
        static_cast<std::uint8_t>(value),
    };
}
}

FrameError::FrameError(FrameErrorKind kind, const char* message)
    : std::runtime_error(message), kind_(kind) {
}

FrameErrorKind FrameError::kind() const noexcept {
    return kind_;
}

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

    appendBits(bits, bytes);

    return bits;
}

std::uint32_t frameChecksum(std::span<const std::uint8_t> payload) {
    if (payload.size() > maxPayloadSizeBytes) {
        throw std::length_error("Payload exceeds maximum supported length");
    }

    auto checksum = crcInitialValue;
    const auto length = toBigEndian(static_cast<std::uint32_t>(payload.size()));

    for (auto byte : length) {
        checksum = updateChecksum(checksum, byte);
    }

    for (auto byte : payload) {
        checksum = updateChecksum(checksum, byte);
    }

    return checksum ^ crcFinalXor;
}

std::vector<std::uint8_t> buildFrame(std::span<const std::uint8_t> payload) {
    const auto checksum = frameChecksum(payload);
    const auto lengthBytes = toBigEndian(static_cast<std::uint32_t>(payload.size()));
    const auto checksumBytes = toBigEndian(checksum);
    const auto frameBodySizeBytes = payload.size() + lengthFieldSizeBytes + checksumFieldSizeBytes;
    auto frame = synchronizationBits();

    frame.reserve(frame.size() + frameBodySizeBytes * bitsPerByte);

    appendBits(frame, lengthBytes);
    appendBits(frame, payload);
    appendBits(frame, checksumBytes);

    return frame;
}

FrameReceiver::FrameReceiver()
    : checksum_(crcInitialValue) {
}

void FrameReceiver::beginFrame() {
    abortFrame();
    isReceiving_ = true;
}

std::optional<std::vector<std::uint8_t>> FrameReceiver::receiveBit(std::uint8_t bit) {
    if (bit > 1) {
        abortFrame();

        throw std::invalid_argument("A bit must be zero or one");
    }

    if (!isReceiving_) {
        throw std::logic_error("No frame reception is active");
    }

    currentByte_ = static_cast<std::uint8_t>((currentByte_ << 1) | bit);
    ++bitsInByte_;

    if (bitsInByte_ < bitsPerByte) {
        return std::nullopt;
    }

    const auto byte = currentByte_;

    bitsInByte_ = 0;
    currentByte_ = 0;

    return receiveByte(byte);
}

std::optional<std::vector<std::uint8_t>> FrameReceiver::receiveByte(std::uint8_t byte) {
    switch (field_) {
    case Field::Length:
        checksum_ = updateChecksum(checksum_, byte);
        length_ = (length_ << 8) | byte;
        ++fieldBytes_;

        if (fieldBytes_ == lengthFieldSizeBytes) {
            if (length_ > maxPayloadSizeBytes) {
                abortFrame();

                throw FrameError(
                    FrameErrorKind::InvalidLength,
                    "Frame payload length exceeds limit"
                );
            }

            fieldBytes_ = 0;
            field_ = length_ == 0 ? Field::Checksum : Field::Payload;
        }

        break;

    case Field::Payload:
        checksum_ = updateChecksum(checksum_, byte);
        payload_.push_back(byte);

        if (payload_.size() == length_) {
            field_ = Field::Checksum;
        }

        break;

    case Field::Checksum:
        receivedChecksum_ = (receivedChecksum_ << 8) | byte;
        ++fieldBytes_;

        if (fieldBytes_ == checksumFieldSizeBytes) {
            if (receivedChecksum_ != (checksum_ ^ crcFinalXor)) {
                abortFrame();

                throw FrameError(FrameErrorKind::ChecksumMismatch, "Frame CRC32 mismatch");
            }

            auto payload = std::move(payload_);

            abortFrame();

            return payload;
        }

        break;
    }

    return std::nullopt;
}

void FrameReceiver::abortFrame() {
    field_ = Field::Length;
    payload_.clear();
    length_ = 0;
    receivedChecksum_ = 0;
    checksum_ = crcInitialValue;
    fieldBytes_ = 0;
    bitsInByte_ = 0;
    currentByte_ = 0;
    isReceiving_ = false;
}

bool FrameReceiver::isReceiving() const noexcept {
    return isReceiving_;
}
}
