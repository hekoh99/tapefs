#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "protocol/frame.hpp"
#include "support/pipeline.hpp"
#include "support/wav.hpp"

namespace {
constexpr unsigned sampleRateHz = 48000;
constexpr std::size_t leadingSilenceSamples = 480000;
constexpr std::size_t samplesPerBit = 4800;

using Bytes = std::vector<std::uint8_t>;
using Frames = std::vector<Bytes>;

constexpr std::string_view helloText = "hello world";
const Bytes helloPayload{
    helloText.begin(),
    helloText.end(),
};

void require(
    bool condition,
    const std::string& message
) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <class Function>
void requireThrows(
    Function operation,
    const std::string& message
) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }

    throw std::runtime_error(message);
}

std::vector<float> encodeWithoutLeadIn(const Bytes& payload) {
    auto samples = tapefs::devsupport::encodePayload(payload, sampleRateHz);

    samples.erase(samples.begin(), samples.begin() + leadingSilenceSamples);

    return samples;
}

// A zero chunk size selects deterministic, variable-size chunks.
Frames decodeChunks(
    tapefs::devsupport::FrameDecoder& decoder,
    std::span<const float> samples,
    std::size_t chunkSizeSamples
) {
    Frames frames;

    std::mt19937 random(1234);

    while (!samples.empty()) {
        const auto requestedSamples =
            chunkSizeSamples == 0 ? 1 + random() % 8191 : chunkSizeSamples;

        const auto sampleCount = std::min(samples.size(), requestedSamples);
        const auto chunk = samples.first(sampleCount);
        const auto completedFrames = decoder.feed(chunk);

        frames.insert(
            frames.end(),
            completedFrames.begin(),
            completedFrames.end()
        );

        samples = samples.subspan(sampleCount);
    }

    return frames;
}

void requireRoundTrip(
    const Bytes& payload,
    std::size_t chunkSizeSamples
) {
    tapefs::devsupport::FrameDecoder decoder{
        sampleRateHz,
    };

    const auto samples = encodeWithoutLeadIn(payload);
    const auto frames = decodeChunks(
        decoder,
        samples,
        chunkSizeSamples
    );

    const Frames expectedFrames{
        payload,
    };

    require(frames == expectedFrames, "Round-trip/chunk mismatch");
    require(!decoder.isReceiving(), "Completion state mismatch");
    require(decoder.feed({}).empty(), "Empty input repeated a frame");
}

void checkRecording(
    const std::filesystem::path& path,
    bool shouldReject
) {
    tapefs::devsupport::WavReader reader(path);

    tapefs::devsupport::FrameDecoder decoder{
        reader.sampleRateHz(),
    };

    std::array<float, 997> samples{};
    Frames frames;

    while (const auto sampleCount = reader.read(samples)) {
        const auto chunk = std::span(samples).first(sampleCount);
        const auto completedFrames = decoder.feed(chunk);

        frames.insert(
            frames.end(),
            completedFrames.begin(),
            completedFrames.end()
        );
    }

    const Frames expectedFrames{
        helloPayload,
    };

    const bool hasExpectedFrames = shouldReject ? frames.empty() : frames == expectedFrames;

    require(hasExpectedFrames, "Recording regression: " + path.string());
}

void testEncoding() {
    const auto samples = tapefs::devsupport::encodePayload(helloPayload, sampleRateHz);

    require(samples.size() == 1449600, "Frame duration mismatch");

    const auto isSilent = [](float sample) {
        return sample == 0;
    };

    const bool hasLeadingSilence = std::all_of(
        samples.begin(),
        samples.begin() + 480000,
        isSilent
    );

    const bool hasTrailingSilence = std::all_of(
        samples.end() - 48000,
        samples.end(),
        isSilent
    );

    require(hasLeadingSilence, "Lead silence mismatch");
    require(hasTrailingSilence, "Tail silence mismatch");

    // Keep the expected wire format independent of the encoder's constants.
    std::string expectedBits = "1010101010101010101010101101001110010001";

    const Bytes lengthBytes{0, 0, 0, 11};
    const Bytes checksumBytes{0xc0, 0x8c, 0x07, 0x80};
    Bytes expectedFrameBytes = lengthBytes;
    expectedFrameBytes.insert(expectedFrameBytes.end(), helloPayload.begin(), helloPayload.end());
    expectedFrameBytes.insert(expectedFrameBytes.end(), checksumBytes.begin(), checksumBytes.end());

    for (auto byte : expectedFrameBytes) {
        for (int shift = 7; shift >= 0; --shift) {
            expectedBits += static_cast<char>('0' + ((byte >> shift) & 1));
        }
    }

    const std::array sampleOffsets{
        0U,
        1U,
        13U,
        123U,
        4799U,
    };

    for (std::size_t bitIndex = 0; bitIndex < expectedBits.size(); ++bitIndex) {
        const double frequencyHz = expectedBits[bitIndex] == '1' ? 2400 : 1200;

        for (auto sampleOffset : sampleOffsets) {
            const double phase = 2 * std::numbers::pi * frequencyHz * sampleOffset / 48000;
            const double expectedSample = 0.5 * std::sin(phase);
            const auto sampleIndex = 480000 + bitIndex * 4800 + sampleOffset;

            require(std::abs(samples[sampleIndex] - expectedSample) < 1e-7, "Tone/bit mismatch");
        }
    }
}

void testRoundTrips() {
    requireRoundTrip(helloPayload, 1024);

    const Bytes binaryPayload{
        0,
        255,
        128,
        1,
        85,
        170,
        0,
        254,
    };

    requireRoundTrip(binaryPayload, 0);

    // Every window, bit and sync boundary crosses chunks.
    const Bytes boundaryPayload{
        0,
        255,
    };

    requireRoundTrip(boundaryPayload, 1);

    const Bytes emptyPayload;

    requireRoundTrip(emptyPayload, 239);

    Bytes allByteValues(256);

    for (std::size_t byteIndex = 0; byteIndex < allByteValues.size(); ++byteIndex) {
        allByteValues[byteIndex] = static_cast<std::uint8_t>(byteIndex);
    }

    requireRoundTrip(allByteValues, 4096);
}

void testLeadingSilence() {
    const Bytes payload{
        0x37,
    };

    auto samples = encodeWithoutLeadIn(payload);

    // Deliberately unaligned to the analysis hop.
    samples.insert(
        samples.begin(),
        12347,
        0
    );

    tapefs::devsupport::FrameDecoder decoder{
        sampleRateHz,
    };

    const auto frames = decodeChunks(
        decoder,
        samples,
        0
    );

    const Frames expectedFrames{
        payload,
    };

    require(frames == expectedFrames, "Unaligned leading silence");
}

void testIncompleteFrame() {
    const Bytes payload{
        0xa5,
    };

    const auto samples = encodeWithoutLeadIn(payload);
    const std::span frame(samples);
    constexpr auto prefixSizeSamples = 40 * 4800;
    constexpr auto symbolSizeSamples = 4800;
    tapefs::devsupport::FrameDecoder decoder{
        sampleRateHz,
    };

    const auto prefix = frame.first(prefixSizeSamples);
    const auto prefixFrames = decodeChunks(
        decoder,
        prefix,
        317
    );

    require(prefixFrames.empty(), "Prefix emitted payload");
    require(decoder.isReceiving(), "Prefix not detected incrementally");

    const auto firstBit = frame.subspan(prefixSizeSamples, symbolSizeSamples);
    const auto partialFrames = decodeChunks(
        decoder,
        firstBit,
        991
    );

    require(partialFrames.empty(), "Incomplete byte emitted");
    require(decoder.isReceiving(), "Incomplete frame state");

    // Completion requires neither the trailing silence nor an explicit EOF/flush.
    const auto remainingBits = frame.subspan(prefixSizeSamples + symbolSizeSamples, 71 * 4800);
    const auto completedFrames = decodeChunks(
        decoder,
        remainingBits,
        131
    );

    const Frames expectedFrames{
        payload,
    };

    require(completedFrames == expectedFrames, "Completion without tail");
    require(!decoder.isReceiving(), "Complete frame still receiving");

    decoder.reset();

    require(!decoder.isReceiving(), "Reset state");
}

void testRepeatedFrames() {
    const Bytes firstPayload{
        0x23,
    };

    const Bytes nextPayload{
        0xb1,
    };

    auto samples = encodeWithoutLeadIn(firstPayload);
    const auto nextSamples = encodeWithoutLeadIn(nextPayload);

    samples.insert(
        samples.end(),
        nextSamples.begin(),
        nextSamples.end()
    );

    const Frames expectedFrames{
        firstPayload,
        nextPayload,
    };

    tapefs::devsupport::FrameDecoder decoder{
        sampleRateHz,
    };

    const auto frames = decodeChunks(
        decoder,
        samples,
        0
    );

    require(frames == expectedFrames, "Repeated frames");

    // An unclear payload symbol must abort reception and allow the next frame.
    constexpr auto payloadStartSamples = tapefs::protocol::framePrefix.size() * samplesPerBit;

    std::fill(
        samples.begin() + payloadStartSamples,
        samples.begin() + payloadStartSamples + samplesPerBit,
        0
    );

    decoder.reset();

    const auto recoveredFrames = decodeChunks(
        decoder,
        samples,
        1024
    );

    const Frames expectedRecovery{
        nextPayload,
    };

    require(recoveredFrames == expectedRecovery, "Invalid payload recovery");
}

void testInvalidSignals() {
    std::vector<float> samples(5 * sampleRateHz);

    for (std::size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex) {
        const double phase =
            2 * std::numbers::pi * 400 * static_cast<double>(sampleIndex) / sampleRateHz;

        samples[sampleIndex] = static_cast<float>(0.2 * std::sin(phase));
    }

    tapefs::devsupport::FrameDecoder decoder{
        sampleRateHz,
    };

    const auto toneFrames = decodeChunks(
        decoder,
        samples,
        1024
    );

    require(toneFrames.empty(), "False tone detection");

    const std::vector<float> silence(sampleRateHz);
    const auto silenceFrames = decodeChunks(
        decoder,
        silence,
        4096
    );

    require(silenceFrames.empty(), "False silence detection");

    requireThrows(
        [] {
            const tapefs::devsupport::FrameDecoder decoder{
                7999,
            };
        },
        "Unsupported rate accepted"
    );

    requireThrows(
        [] {
            const tapefs::devsupport::FrameDecoder decoder{
                0,
            };
        },
        "Zero rate accepted"
    );
}

struct TemporaryFile {
    std::filesystem::path path;

    ~TemporaryFile() {
        std::error_code error;

        std::filesystem::remove(path, error);
    }
};

void testWav() {
    std::random_device random;
    const auto filename = "tapefs-test-" + std::to_string(random()) + ".wav";
    const auto path = std::filesystem::temp_directory_path() / filename;

    const TemporaryFile cleanup{
        .path = path,
    };

    const auto encodedSamples = tapefs::devsupport::encodePayload(helloPayload, sampleRateHz);

    tapefs::devsupport::writeWav(
        path,
        encodedSamples,
        sampleRateHz
    );

    checkRecording(path, false);

    tapefs::devsupport::WavReader reader(path);

    require(reader.sampleRateHz() == 48000, "WAV rate mismatch");

    std::array<float, 1003> samples{};
    std::size_t cursor = 0;

    while (const auto sampleCount = reader.read(samples)) {
        for (std::size_t sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex) {
            const auto difference = std::abs(samples[sampleIndex] - encodedSamples[cursor++]);

            require(difference < 0.00005, "WAV PCM mismatch");
        }
    }

    require(cursor == encodedSamples.size(), "WAV sample count mismatch");

    std::filesystem::resize_file(path, 100);

    tapefs::devsupport::WavReader truncatedReader(path);
    tapefs::devsupport::FrameDecoder truncatedDecoder{
        sampleRateHz,
    };

    std::array<float, 100> truncatedSamples{};
    const auto truncatedCount = truncatedReader.read(truncatedSamples);
    const auto truncatedChunk = std::span(truncatedSamples).first(truncatedCount);

    require(truncatedDecoder.feed(truncatedChunk).empty(), "Truncated WAV emitted a frame");

    {
        std::ofstream output{
            path,
            std::ios::binary,
        };

        output << "not a wav";
    }

    requireThrows(
        [&] {
            const tapefs::devsupport::WavReader malformedReader(path);
        },
        "Malformed WAV accepted"
    );
}
}

int main(
    int argumentCount,
    char** arguments
) {
    try {
        if (argumentCount == 3) {
            const std::string_view mode = arguments[1];

            if (mode != "--recording" && mode != "--reject-recording") {
                throw std::runtime_error("Invalid test arguments");
            }

            checkRecording(arguments[2], mode == "--reject-recording");
        } else if (argumentCount == 1) {
            testEncoding();
            testRoundTrips();
            testLeadingSilence();
            testIncompleteFrame();
            testRepeatedFrames();
            testInvalidSignals();
            testWav();
        } else {
            throw std::runtime_error("Invalid test arguments");
        }

        std::cout << "Passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';

        return 1;
    }
}
