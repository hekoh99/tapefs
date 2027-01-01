#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <vector>

#include "codec/demodulator.hpp"
#include "codec/parameters.hpp"
#include "codec/synchronizer.hpp"

namespace {
void testBandFraction() {
    tapefs::codec::SignalParameters parameters;

    for (double invalid : {0.0, 1.0}) {
        parameters.minimumBandFraction = invalid;

        try {
            const tapefs::codec::Demodulator demodulator(48000, parameters);
        } catch (const std::invalid_argument&) {
            continue;
        }

        throw std::runtime_error("Band fraction endpoint was accepted");
    }

    parameters.minimumBandFraction = std::nextafter(0.0, 1.0);
    const tapefs::codec::Demodulator lowerBoundary(48000, parameters);

    parameters.minimumBandFraction = std::nextafter(1.0, 0.0);
    const tapefs::codec::Demodulator upperBoundary(48000, parameters);
}

void testWindowOverflow() {
    const std::vector<std::uint8_t> prefix{1};
    const auto maximum = std::numeric_limits<std::size_t>::max();
    tapefs::codec::Synchronizer synchronizer(prefix, 48000);

    try {
        synchronizer.feed({
            .windowIndex = maximum - 19,
            .score = 1,
            .isValid = true,
        });
    } catch (const std::length_error&) {
        synchronizer.reset();

        const auto start = synchronizer.feed({
            .windowIndex = maximum - 20,
            .score = 1,
            .isValid = true,
        });

        if (!start || start->kind != tapefs::codec::RecoveryEventKind::SyncDetected) {
            throw std::runtime_error("Valid boundary alignment was rejected");
        }

        for (std::size_t offset = 1; offset <= 20; ++offset) {
            try {
                synchronizer.feed({
                    .windowIndex = maximum - 20 + offset,
                    .score = 1,
                    .isValid = true,
                });
            } catch (const std::length_error&) {
                if (offset == 20) {
                    return;
                }

                throw;
            }
        }

        throw std::runtime_error("Recovered bit window overflow was accepted");
    }

    throw std::runtime_error("Alignment window overflow was accepted");
}

void testPastAlignment(bool sameWindow) {
    // A nominally matching prefix may contain too few late transitions to
    // constrain the fitted clock at the first payload symbol.
    std::vector<std::uint8_t> prefix(40, 1);

    prefix[1] = 0;

    tapefs::codec::Synchronizer synchronizer(prefix, 48000);

    for (std::size_t index = 0; index <= 780; ++index) {
        const bool isZero = sameWindow ? index >= 10 && index <= 28 : index >= 8 && index <= 26;
        const tapefs::codec::SignalObservation observation{
            .windowIndex = index,
            .score = isZero ? -1.0 : 1.0,
            .isValid = !sameWindow || index != 29,
        };

        // The fits predict first payload windows 758 and 780 respectively,
        // although synchronization cannot be detected until window 780.
        if (synchronizer.feed(observation)) {
            throw std::runtime_error("Alignment scheduled its first bit at or before detection");
        }
    }
}
}

int main() {
    testBandFraction();
    testWindowOverflow();
    testPastAlignment(false);
    testPastAlignment(true);
}
