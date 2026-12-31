#include <cstdint>
#include <stdexcept>
#include <vector>

#include "codec/demodulator.hpp"
#include "codec/modulator.hpp"
#include "codec/synchronizer.hpp"

namespace {
void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("Refactor test failed");
    }
}

template <typename Function>
void invalid(Function function) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }

    throw std::runtime_error("Expected invalid_argument");
}

void testValidation() {
    tapefs::codec::SignalParameters parameters;
    parameters.minimumToneRatio = 0;
    require(tapefs::codec::transmissionSampleCount(1, 48000, parameters) > 0);
    invalid([&] { tapefs::codec::Demodulator demodulator(48000, parameters); });

    parameters = {};
    parameters.toneAmplitude = -1;
    tapefs::codec::Demodulator demodulator(48000, parameters);
    const std::vector<std::uint8_t> prefix{1};
    parameters.windowDurationSeconds = -1;
    tapefs::codec::Synchronizer independent(prefix, 48000, parameters);
    invalid([&] { tapefs::codec::transmissionSampleCount(1, 48000, parameters); });

    parameters = {};
    parameters.bandTolerance = 0.4;
    invalid([&] { tapefs::codec::Demodulator overlap(48000, parameters); });
    parameters.bandTolerance = 0.000001;
    parameters.zeroFrequencyHz = 1201;
    invalid([&] { tapefs::codec::Demodulator emptyBand(48000, parameters); });

    parameters = {};
    parameters.hopDurationSeconds = 0.000001;
    invalid([&] { tapefs::codec::Synchronizer sync(prefix, 48000, parameters); });
    parameters = {};
    parameters.windowDurationSeconds = 0.00004;
    parameters.hopDurationSeconds = 0.00002;
    invalid([&] { tapefs::codec::Demodulator shortWindow(48000, parameters); });
    parameters = {};
    parameters.hopDurationSeconds = 0.04002;
    invalid([&] { tapefs::codec::Demodulator longHop(48000, parameters); });
    parameters = {};
    parameters.bitDurationSeconds = 0.040001;
    invalid([&] { tapefs::codec::Demodulator equalSamples(48000, parameters); });
}

void testSeekingContinuity() {
    using tapefs::codec::RecoveryEventKind;
    using tapefs::codec::Synchronizer;
    const std::vector<std::uint8_t> prefix{1, 0};
    Synchronizer sync(prefix, 48000);

    for (std::size_t index = 0; index < 20; ++index) {
        const auto event = sync.feed({.windowIndex = index, .score = 1, .isValid = true});
        require(!event);
    }

    // Discontinuities while seeking must discard the preceding candidate prefix.
    require(!sync.feed({.windowIndex = 21, .score = -1, .isValid = true}));
    sync.reset();

    for (std::size_t index = 0; index < 20; ++index) {
        require(!sync.feed({.windowIndex = index, .score = 1, .isValid = true}));
    }

    require(!sync.feed({.windowIndex = 19, .score = -1, .isValid = true}));
    sync.reset();

    for (std::size_t index = 0; index < 20; ++index) {
        require(!sync.feed({.windowIndex = index, .score = 1, .isValid = true}));
    }

    require(!sync.feed({.windowIndex = 5, .score = -1, .isValid = true}));
    sync.reset();

    for (std::size_t index = 0; index <= 20; ++index) {
        const auto event = sync.feed({
            .windowIndex = index, .score = index == 20 ? -1.0 : 1.0, .isValid = true
        });

        if (index == 20) {
            require(event && event->kind == RecoveryEventKind::SyncDetected);
        } else {
            require(!event);
        }
    }
}

void testContinuity() {
    using tapefs::codec::RecoveryEventKind;
    using tapefs::codec::Synchronizer;
    const std::vector<std::uint8_t> prefix{1};
    Synchronizer sync(prefix, 48000);
    auto feed = [&](std::size_t index) {
        return sync.feed({.windowIndex = index, .score = 1, .isValid = true});
    };

    require(feed(0)->kind == RecoveryEventKind::SyncDetected);
    require(feed(2)->kind == RecoveryEventKind::SignalLost);
    require(feed(3)->kind == RecoveryEventKind::SyncDetected);
    require(feed(3)->kind == RecoveryEventKind::SignalLost);
    require(feed(4)->kind == RecoveryEventKind::SyncDetected);
    require(feed(1)->kind == RecoveryEventKind::SignalLost);
    require(feed(2)->kind == RecoveryEventKind::SyncDetected);
    sync.finishFrame();
    require(feed(4)->kind == RecoveryEventKind::SyncDetected);
    sync.finishFrame();
    require(feed(5)->kind == RecoveryEventKind::SyncDetected);
    require(feed(5)->kind == RecoveryEventKind::SignalLost);
    sync.reset();
    require(feed(0)->kind == RecoveryEventKind::SyncDetected);
}
}

int main() {
    testValidation();
    testContinuity();
    testSeekingContinuity();
}
