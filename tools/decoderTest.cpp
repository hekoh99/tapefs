#include <array>
#include <charconv>
#include <csignal>
#include <cstddef>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>

#include "audio/input.hpp"
#include "audio/settings.hpp"
#include "support/display.hpp"
#include "support/pipeline.hpp"
#include "support/wav.hpp"

namespace {
constexpr std::string_view usage =
    "Usage: decoder-test (-s | --wav FILE) [--bytes N]\n"
    "Expected payload size defaults to 11; live mode listens until Ctrl-C.\n";

volatile std::sig_atomic_t isStopped = 0;

void handleStop(int) {
    isStopped = 1;
}

struct Options {
    bool isLive = false;
    std::string_view wavPath;
    std::size_t payloadSizeBytes = 11;
};

std::optional<Options> parseOptions(std::span<char*> arguments) {
    Options options;

    bool hasPayloadSize = false;

    for (std::size_t argumentIndex = 1; argumentIndex < arguments.size(); ++argumentIndex) {
        const std::string_view argument = arguments[argumentIndex];
        const bool hasMode = options.isLive || !options.wavPath.empty();
        const bool hasNextArgument = argumentIndex + 1 < arguments.size();

        if (argument == "-s" && !hasMode) {
            options.isLive = true;
        } else if (argument == "--wav" && !hasMode && hasNextArgument) {
            options.wavPath = arguments[++argumentIndex];
        } else if (argument == "--bytes" && !hasPayloadSize && hasNextArgument) {
            const std::string_view byteCount = arguments[++argumentIndex];
            const auto result = std::from_chars(
                byteCount.data(),
                byteCount.data() + byteCount.size(),
                options.payloadSizeBytes
            );

            if (result.ec != std::errc() || result.ptr != byteCount.data() + byteCount.size()) {
                return std::nullopt;
            }

            hasPayloadSize = true;
        } else {
            return std::nullopt;
        }
    }

    if (!options.isLive && options.wavPath.empty()) {
        return std::nullopt;
    }

    return options;
}

std::size_t decodeSamples(
    tapefs::devsupport::FrameDecoder& decoder,
    std::span<const float> samples
) {
    const auto frames = decoder.feed(samples);

    for (const auto& frame : frames) {
        std::cout << "Recovered " << frame.size() << " bytes\n";
        tapefs::devsupport::printBytes(frame);
        std::cout.flush();
    }

    return frames.size();
}

void decodeLive(std::size_t payloadSizeBytes) {
    const tapefs::audio::DeviceSettings settings;

    tapefs::devsupport::FrameDecoder decoder{
        payloadSizeBytes,
        settings.sampleRateHz,
    };

    std::signal(SIGINT, handleStop);

    std::cout << "Listening at 48000 Hz for " << payloadSizeBytes
              << " byte frames; Ctrl-C to stop.\n";

    tapefs::audio::record(
        [&](std::span<const float> samples) {
            if (isStopped) {
                return false;
            }

            decodeSamples(decoder, samples);

            return !isStopped;
        },
        settings
    );
}

bool decodeWav(const Options& options) {
    tapefs::devsupport::WavReader reader(options.wavPath);

    tapefs::devsupport::FrameDecoder decoder{
        options.payloadSizeBytes,
        reader.sampleRateHz(),
    };

    std::array<float, 1024> samples{};
    std::size_t framesDecoded = 0;

    while (const auto sampleCount = reader.read(samples)) {
        const auto chunk = std::span(samples).first(sampleCount);

        framesDecoded += decodeSamples(decoder, chunk);
    }

    if (decoder.isReceiving()) {
        std::cerr << "Incomplete frame at end of WAV\n";

        return false;
    }

    if (framesDecoded == 0) {
        std::cerr << "No complete frame found\n";

        return false;
    }

    return true;
}
}

int main(
    int argumentCount,
    char** arguments
) {
    if (argumentCount == 2 && std::string_view(arguments[1]) == "--help") {
        std::cout << usage;

        return 0;
    }

    const std::span argumentList{
        arguments,
        static_cast<std::size_t>(argumentCount),
    };

    const auto options = parseOptions(argumentList);

    if (!options) {
        std::cerr << usage;

        return 2;
    }

    try {
        if (options->isLive) {
            decodeLive(options->payloadSizeBytes);
        } else if (!decodeWav(*options)) {
            return 1;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
