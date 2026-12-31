#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

#include "protocol/frame.hpp"

namespace {
void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("Protocol test failed");
    }
}

void testFrames() {
    std::vector<std::uint8_t> payload(256);

    for (std::size_t index = 0; index < payload.size(); ++index) {
        payload[index] = static_cast<std::uint8_t>(index);
    }

    const auto bits = tapefs::protocol::bytesToBits(payload);
    const auto prefix = tapefs::protocol::synchronizationBits();
    const auto frame = tapefs::protocol::buildFrame(payload);
    tapefs::protocol::FrameReceiver receiver(payload.size());

    require(prefix.size() == 40);
    require(frame.size() == prefix.size() + bits.size());
    require(!receiver.beginFrame());

    for (std::size_t index = 0; index < bits.size(); ++index) {
        const auto completed = receiver.receiveBit(bits[index]);

        if (index + 1 < bits.size()) {
            require(!completed);
            require(receiver.isReceiving());
        } else {
            require(completed && *completed == payload);
        }
    }

    require(!receiver.isReceiving());
    require(receiver.framesDecoded() == 1);

    receiver.beginFrame();
    receiver.receiveBit(1);
    receiver.abortFrame();

    require(!receiver.isReceiving());
    require(receiver.framesDecoded() == 1);

    receiver.reset();

    require(receiver.framesDecoded() == 0);
}

void testEmptyAndInvalid() {
    tapefs::protocol::FrameReceiver empty(0);
    const auto completed = empty.beginFrame();

    require(completed && completed->empty());
    require(!empty.isReceiving());
    require(empty.framesDecoded() == 1);

    tapefs::protocol::FrameReceiver receiver(1);

    receiver.beginFrame();

    try {
        receiver.receiveBit(2);
        require(false);
    } catch (const std::invalid_argument&) {
        require(!receiver.isReceiving());
    }

    try {
        receiver.receiveBit(0);
        require(false);
    } catch (const std::logic_error&) {
        require(!receiver.isReceiving());
    }
}
}

int main() {
    try {
        testFrames();

        testEmptyAndInvalid();

        std::cout << "Protocol passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
