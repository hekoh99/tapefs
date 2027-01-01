#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>

#include "codec/parameters.hpp"
#include "codec/synchronizer.hpp"
#include "protocol/frame.hpp"
#include "support/pipeline.hpp"
#include "support/wav.hpp"

namespace {
using Frames = std::vector<std::vector<std::uint8_t>>;

Frames decodeChunks(
    std::span<const float> samples,
    unsigned sampleRateHz,
    bool variableChunks
) {
    tapefs::devsupport::FrameDecoder decoder(sampleRateHz);
    const std::array<std::size_t, 4> chunkSizes{
        1,
        37,
        2048,
        511,
    };

    Frames frames;
    std::size_t chunkIndex = 0;

    while (!samples.empty()) {
        const auto requested = variableChunks ? chunkSizes[chunkIndex++ % chunkSizes.size()] : 1024;
        const auto count = std::min(requested, samples.size());
        const auto completed = decoder.feed(samples.first(count));

        frames.insert(
            frames.end(),
            completed.begin(),
            completed.end()
        );

        samples = samples.subspan(count);
    }

    decoder.finish();

    if (!decoder.takeErrors().empty() || decoder.isReceiving()) {
        throw std::runtime_error("Cassette reception failed or remained incomplete");
    }

    return frames;
}

std::vector<float> tapePlayback(
    std::span<const float> original,
    unsigned sampleRateHz,
    double initialSpeed,
    double finalSpeed,
    double wowDepth
) {
    std::vector<float> playback;
    std::mt19937 random(4182);
    std::normal_distribution<double> noise{
        0,
        0.002,
    };

    double position = 0;

    while (position < static_cast<double>(original.size() - 1)) {
        const auto index = static_cast<std::size_t>(position);
        const double fraction = position - static_cast<double>(index);
        const double interpolated =
            original[index] * (1 - fraction) + original[index + 1] * fraction;
        const double timeSeconds = position / sampleRateHz;
        const double hum = 0.004 * std::sin(2 * std::numbers::pi * 120 * timeSeconds);

        playback.push_back(static_cast<float>(0.23 * interpolated + hum + noise(random)));

        // Resampling changes carrier frequency and symbol timing together, as tape speed does.
        const double progress = position / static_cast<double>(original.size());
        const double speed = initialSpeed + (finalSpeed - initialSpeed) * progress
            + wowDepth * std::sin(2 * std::numbers::pi * timeSeconds / 7);

        position += speed;
    }

    return playback;
}

void testSpeedChanges() {
    constexpr unsigned sampleRateHz = 12000;
    const tapefs::codec::SignalParameters parameters{
        .leadingSilenceSeconds = 0.137,
        .trailingSilenceSeconds = 0.2,
    };

    std::vector<std::uint8_t> payload(48);

    for (std::size_t index = 0; index < payload.size(); ++index) {
        payload[index] = static_cast<std::uint8_t>((index * 37 + 11) & 0xff);
    }

    const auto original = tapefs::devsupport::encodePayload(
        payload,
        sampleRateHz,
        parameters
    );

    const Frames expected{
        payload,
    };

    const std::array speedPairs{
        std::array{
            1.006,
            1.006,
            0.0
        },
        std::array{
            0.994,
            0.994,
            0.0
        },
        std::array{
            1.006,
            0.997,
            0.001
        },
    };

    for (const auto& speeds : speedPairs) {
        const auto playback = tapePlayback(
            original,
            sampleRateHz,
            speeds[0],
            speeds[1],
            speeds[2]
        );

        const auto recovered = decodeChunks(
            playback,
            sampleRateHz,
            true
        );

        if (recovered != expected) {
            throw std::runtime_error("Speed-varying cassette payload mismatch");
        }
    }
}

std::vector<float> resampleCapture(
    std::span<const float> original,
    unsigned inputRateHz,
    unsigned outputRateHz
) {
    if (original.size() < 2) {
        return {};
    }

    std::vector<float> resampled;
    const double step = static_cast<double>(inputRateHz) / outputRateHz;
    const auto count =
        static_cast<std::size_t>(std::ceil(static_cast<double>(original.size() - 1) / step));

    resampled.reserve(count);

    for (std::size_t outputIndex = 0; outputIndex < count; ++outputIndex) {
        const double position = static_cast<double>(outputIndex) * step;
        const auto index = static_cast<std::size_t>(position);

        if (index + 1 >= original.size()) {
            break;
        }

        const double fraction = position - static_cast<double>(index);
        const double sample = original[index] * (1 - fraction) + original[index + 1] * fraction;

        resampled.push_back(static_cast<float>(sample));
    }

    return resampled;
}

void testCapture(const std::filesystem::path& path) {
    tapefs::devsupport::WavReader reader(path);
    std::vector<float> samples;
    std::array<float, 4096> buffer{};

    while (const auto count = reader.read(buffer)) {
        samples.insert(
            samples.end(),
            buffer.begin(),
            buffer.begin() + static_cast<std::ptrdiff_t>(count)
        );
    }

    const auto fixed = decodeChunks(
        samples,
        reader.sampleRateHz(),
        false
    );

    const auto variable = decodeChunks(
        samples,
        reader.sampleRateHz(),
        true
    );

    const auto liveSamples = resampleCapture(
        samples,
        reader.sampleRateHz(),
        48000
    );

    const auto live = decodeChunks(
        liveSamples,
        48000,
        true
    );

    // FrameReceiver validates the recorded CRC, without assuming or embedding the user's payload.
    if (fixed.size() != 1 || variable != fixed || live != fixed) {
        throw std::runtime_error(
            "Capture did not yield the same CRC-valid frame across chunk sizes"
        );
    }

    std::cout << "Recovered one CRC-valid captured frame (" << fixed.front().size() << " bytes)\n";
}

void testQualityRequirements() {
    const auto prefix = tapefs::protocol::synchronizationBits();
    tapefs::codec::Synchronizer damagedPrefix(prefix, 48000);

    // Every candidate alignment must still match the complete known prefix.
    for (std::size_t index = 0; index < prefix.size() * 20; ++index) {
        auto bit = prefix[index / 20];

        if (index / 20 == 12) {
            bit ^= 1;
        }

        const tapefs::codec::SignalObservation observation{
            .windowIndex = index,
            .score = bit ? 1.0 : -1.0,
            .isValid = true,
        };

        if (damagedPrefix.feed(observation)) {
            throw std::runtime_error("Damaged synchronization was accepted");
        }
    }

    tapefs::codec::Synchronizer lostSignal(prefix, 48000);
    std::size_t starts = 0;
    std::size_t losses = 0;

    for (std::size_t index = 0; index < (prefix.size() + 2) * 20; ++index) {
        const bool isPrefix = index < prefix.size() * 20;
        const bool isOne = isPrefix && prefix[index / 20] != 0;
        const tapefs::codec::SignalObservation observation{
            .windowIndex = index,
            .score = isOne ? 1.0 : -1.0,
            .isValid = isPrefix,
        };

        const auto event = lostSignal.feed(observation);

        if (!event) {
            continue;
        }

        if (event->kind == tapefs::codec::RecoveryEventKind::SyncDetected) {
            ++starts;
        } else if (event->kind == tapefs::codec::RecoveryEventKind::SignalLost) {
            ++losses;
        } else {
            throw std::runtime_error("Invalid payload observation was accepted as a bit");
        }
    }

    if (starts != 1 || losses != 1) {
        throw std::runtime_error("Quality failure did not terminate reception");
    }
}
}

int main(
    int argumentCount,
    char** arguments
) {
    try {
        if (argumentCount == 2) {
            testCapture(arguments[1]);
        } else if (argumentCount == 1) {
            testSpeedChanges();
            testQualityRequirements();
        } else {
            throw std::invalid_argument("Expected an optional capture path");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
