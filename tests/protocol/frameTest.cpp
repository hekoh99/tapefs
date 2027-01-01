#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "protocol/frame.hpp"

namespace {
void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("Protocol test failed");
    }
}

std::optional<std::vector<std::uint8_t>> receive(
    tapefs::protocol::FrameReceiver& receiver,
    std::span<const std::uint8_t> frame
) {
    receiver.beginFrame();
    std::optional<std::vector<std::uint8_t>> result;

    for (auto bit : frame.subspan(tapefs::protocol::framePrefix.size())) {
        const auto completed = receiver.receiveBit(bit);

        if (completed) {
            require(!result);
            result = completed;
        }
    }

    return result;
}

void expectError(
    std::vector<std::uint8_t> bits,
    tapefs::protocol::FrameErrorKind expected
) {
    tapefs::protocol::FrameReceiver receiver;

    try {
        receive(receiver, bits);
    } catch (const tapefs::protocol::FrameError& error) {
        require(error.kind() == expected && !receiver.isReceiving());

        return;
    }

    throw std::runtime_error("Expected frame error");
}

void testFrames() {
    const std::vector<std::uint8_t> bytes{0x80, 0x01};
    const std::vector<std::uint8_t> expectedBits{
        1, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 1,
    };

    require(tapefs::protocol::bytesToBits(bytes) == expectedBits);

    for (std::size_t size : {0U, 1U, 11U, 100U, 1024U}) {
        std::vector<std::uint8_t> payload(size);

        for (std::size_t index = 0; index < payload.size(); ++index) {
            payload[index] = static_cast<std::uint8_t>(index);
        }

        const auto frame = tapefs::protocol::buildFrame(payload);
        tapefs::protocol::FrameReceiver receiver;
        const auto decoded = receive(receiver, frame);

        require(frame.size() == 40 + (size + 8) * 8);
        require(decoded && *decoded == payload && !receiver.isReceiving());
    }

    const std::string_view text = "123456789";
    const std::vector<std::uint8_t> payload(text.begin(), text.end());

    require(tapefs::protocol::frameChecksum(payload) == 0xde9c40c0U);

    const std::vector<std::uint8_t> oversized(tapefs::protocol::maxPayloadSizeBytes + 1);

    try {
        tapefs::protocol::buildFrame(oversized);
        throw std::runtime_error("Oversized payload accepted");
    } catch (const std::length_error&) {
    }

    const auto frame = tapefs::protocol::buildFrame(payload);
    auto corrupt = frame;
    corrupt[40 + 32] ^= 1;
    expectError(corrupt, tapefs::protocol::FrameErrorKind::ChecksumMismatch);

    corrupt = frame;
    corrupt.back() ^= 1;
    expectError(corrupt, tapefs::protocol::FrameErrorKind::ChecksumMismatch);

    corrupt = frame;
    corrupt[40] ^= 1;
    expectError(corrupt, tapefs::protocol::FrameErrorKind::InvalidLength);

    corrupt = frame;
    corrupt[40 + 31] ^= 1;
    expectError(corrupt, tapefs::protocol::FrameErrorKind::ChecksumMismatch);
}

void testInterrupted() {
    tapefs::protocol::FrameReceiver receiver;
    receiver.beginFrame();
    receiver.receiveBit(1);
    require(receiver.isReceiving());
    receiver.abortFrame();
    require(!receiver.isReceiving());

    receiver.beginFrame();

    try {
        receiver.receiveBit(2);
    } catch (const std::invalid_argument&) {
        require(!receiver.isReceiving());

        return;
    }

    throw std::runtime_error("Invalid bit accepted");
}
}

int main() {
    try {
        testFrames();
        testInterrupted();
        std::cout << "Protocol passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
