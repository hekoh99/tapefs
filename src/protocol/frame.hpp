#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace tapefs::protocol {
inline constexpr std::size_t bitsPerByte = 8;
inline constexpr std::size_t maxPayloadSizeBytes = 1024 * 1024;
inline constexpr std::string_view framePrefix = "1010101010101010101010101101001110010001";

enum class FrameErrorKind {
    InvalidLength,
    ChecksumMismatch,
};

class FrameError : public std::runtime_error {
public:
    FrameError(FrameErrorKind kind, const char* message);

    FrameErrorKind kind() const noexcept;

private:
    FrameErrorKind kind_;
};

std::vector<std::uint8_t> synchronizationBits();
std::vector<std::uint8_t> bytesToBits(std::span<const std::uint8_t> bytes);
std::uint32_t frameChecksum(std::span<const std::uint8_t> payload);
std::vector<std::uint8_t> buildFrame(std::span<const std::uint8_t> payload);

// Receives frame bits following the synchronization sequence,
// assembles bytes in MSB-first order, and validates the frame checksum.
class FrameReceiver {
public:
    FrameReceiver();

    void beginFrame();
    std::optional<std::vector<std::uint8_t>> receiveBit(std::uint8_t bit);
    void abortFrame();
    bool isReceiving() const noexcept;

private:
    enum class Field {
        Length,
        Payload,
        Checksum,
    };

    std::optional<std::vector<std::uint8_t>> receiveByte(std::uint8_t byte);

    Field field_ = Field::Length;
    std::vector<std::uint8_t> payload_;
    std::uint32_t length_ = 0;
    std::uint32_t receivedChecksum_ = 0;
    std::uint32_t checksum_;
    std::size_t fieldBytes_ = 0;
    unsigned bitsInByte_ = 0;
    std::uint8_t currentByte_ = 0;
    bool isReceiving_ = false;
};
}
