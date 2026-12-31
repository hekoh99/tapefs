#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace tapefs::protocol {
inline constexpr std::size_t bitsPerByte = 8;
inline constexpr std::string_view framePrefix = "1010101010101010101010101101001110010001";

std::vector<std::uint8_t> synchronizationBits();
std::vector<std::uint8_t> bytesToBits(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> buildFrame(std::span<const std::uint8_t> payload);

// Legacy frames have no length field; the caller supplies the expected byte count.
class FrameReceiver {
public:
    explicit FrameReceiver(std::size_t payloadSizeBytes);

    std::optional<std::vector<std::uint8_t>> beginFrame();
    std::optional<std::vector<std::uint8_t>> receiveBit(std::uint8_t bit);

    // Discard an incomplete frame and return to the idle state.
    void abortFrame();

    bool isReceiving() const noexcept;

private:
    std::size_t payloadSizeBytes_;
    std::vector<std::uint8_t> payload_;
    std::size_t bitsReceived_ = 0;
    bool isReceiving_ = false;
};
}
