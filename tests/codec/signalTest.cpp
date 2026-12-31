#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

#include "codec/demodulator.hpp"
#include "codec/modulator.hpp"
#include "codec/synchronizer.hpp"

namespace {
void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("Codec test failed");
    }
}

void testBitRecovery(
    unsigned sampleRateHz,
    const tapefs::codec::SignalParameters& selectedParameters = {}
) {
    // The codec accepts an arbitrary caller-supplied prefix, with no protocol dependency.
    const std::vector<std::uint8_t> prefix{
        1,
        0,
        1,
        0,
        0,
        1,
    };

    const std::vector<std::uint8_t> payload{
        0,
        1,
        1,
        0,
        1,
        0,
        0,
        1,
    };

    auto bits = prefix;
    auto parameters = selectedParameters;

    bits.insert(
        bits.end(),
        payload.begin(),
        payload.end()
    );

    parameters.leadingSilenceSeconds = 0.137;

    const auto samples = tapefs::codec::modulate(
        bits,
        sampleRateHz,
        parameters
    );

    const auto expectedCount = tapefs::codec::transmissionSampleCount(
        bits.size(),
        sampleRateHz,
        parameters
    );

    tapefs::codec::Demodulator demodulator{
        sampleRateHz,
        parameters,
    };

    tapefs::codec::Synchronizer synchronizer{
        prefix,
        sampleRateHz,
        parameters,
    };

    std::vector<std::uint8_t> recovered;
    std::size_t starts = 0;
    auto remaining = std::span<const float>(samples);

    require(samples.size() == expectedCount);

    while (!remaining.empty()) {
        const auto count = std::min<std::size_t>(317, remaining.size());
        const auto observations = demodulator.feed(remaining.first(count));

        for (const auto& observation : observations) {
            const auto event = synchronizer.feed(observation);

            if (!event) {
                continue;
            }

            if (event->kind == tapefs::codec::RecoveryEventKind::SyncDetected) {
                ++starts;
            } else if (event->kind == tapefs::codec::RecoveryEventKind::Bit) {
                recovered.push_back(event->bit);

                if (recovered.size() == payload.size()) {
                    synchronizer.finishFrame();
                }
            }
        }

        remaining = remaining.subspan(count);
    }

    require(starts == 1);
    require(recovered == payload);

    demodulator.reset();
    synchronizer.reset();

    require(demodulator.feed({}).empty());
}

void testAnalysisAndErrors() {
    const std::vector<std::uint8_t> bit{
        1,
    };

    tapefs::codec::SignalParameters parameters;

    parameters.leadingSilenceSeconds = 0;
    parameters.trailingSilenceSeconds = 0;

    const auto samples = tapefs::codec::modulate(
        bit,
        48000,
        parameters
    );

    tapefs::codec::Demodulator demodulator{
        48000,
        parameters,
    };

    const auto observations = demodulator.feed(samples);

    require(!observations.empty());
    require(observations.front().isValid && observations.front().score > 0.99);

    demodulator.reset();

    const std::vector<float> silence(1920);
    const auto quiet = demodulator.feed(silence);

    require(quiet.size() == 1 && !quiet.front().isValid);

    const std::vector<std::uint8_t> invalidBits{
        2,
    };

    try {
        tapefs::codec::modulate(invalidBits, 48000);
        require(false);
    } catch (const std::invalid_argument&) {
    }

    try {
        tapefs::codec::Demodulator invalid(0);

        require(false);
    } catch (const std::invalid_argument&) {
    }

    try {
        tapefs::codec::transmissionSampleCount(std::numeric_limits<std::size_t>::max(), 48000);
        require(false);
    } catch (const std::length_error&) {
    }
}
}

int main() {
    try {
        testBitRecovery(48000);
        testBitRecovery(44100);
        testBitRecovery(8000);

        const tapefs::codec::SignalParameters customParameters{
            .zeroFrequencyHz = 1100,
            .oneFrequencyHz = 2200,
            .toneAmplitude = 0.35,
            .bitDurationSeconds = 0.08,
            .windowDurationSeconds = 0.03,
            .hopDurationSeconds = 0.004,
        };

        testBitRecovery(48000, customParameters);

        testAnalysisAndErrors();

        std::cout << "Codec passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
