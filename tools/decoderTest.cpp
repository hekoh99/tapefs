#include <array>
#include <csignal>
#include <cstddef>
#include <exception>
#include <iostream>
#include <optional>
#include <span>
#include <string_view>

#include "audio/input.hpp"
#include "audio/settings.hpp"
#include "support/display.hpp"
#include "support/pipeline.hpp"
#include "support/wav.hpp"

namespace {
constexpr std::string_view usage =
    "Usage: decoder-test (-s | --wav FILE)\n"
    "Live mode listens until Ctrl-C.\n";

volatile std::sig_atomic_t isStopped = 0;

void handleStop(int) {
    isStopped = 1;
}

struct Options {
    bool isLive = false;
    std::string_view wavPath;
};

std::optional<Options> parseOptions(std::span<char*> arguments) {
    if (arguments.size() == 2 && std::string_view(arguments[1]) == "-s") {
        return Options{.isLive = true};
    }

    if (arguments.size() == 3 && std::string_view(arguments[1]) == "--wav"
        && !std::string_view(arguments[2]).empty()) {
        return Options{.wavPath = arguments[2]};
    }

    return std::nullopt;
}

bool reportErrors(tapefs::devsupport::FrameDecoder& decoder) {
    const auto errors = decoder.takeErrors();

    for (auto error : errors) {
        switch (error) {
        case tapefs::devsupport::DecodeError::InvalidLength:
            std::cerr << "Invalid frame payload length\n";
            break;
        case tapefs::devsupport::DecodeError::ChecksumMismatch:
            std::cerr << "CRC32 validation failed\n";
            break;
        case tapefs::devsupport::DecodeError::ReceptionTimeout:
            std::cerr << "Reception timeout: incomplete frame\n";
            break;
        }
    }

    return !errors.empty();
}

std::size_t decodeSamples(
    tapefs::devsupport::FrameDecoder& decoder,
    std::span<const float> samples
) {
    const auto frames = decoder.feed(samples);

    for (const auto& frame : frames) {
        std::cout << "Payload length: " << frame.size() << " bytes\n"
                  << "CRC32: valid\n";
        tapefs::devsupport::printBytes(frame);
        std::cout.flush();
    }

    return frames.size();
}

void decodeLive() {
    const tapefs::audio::DeviceSettings settings;
    tapefs::devsupport::FrameDecoder decoder(settings.sampleRateHz);

    std::signal(SIGINT, handleStop);

    std::cout << "Listening at 48000 Hz; Ctrl-C to stop.\n";

    tapefs::audio::record(
        [&](std::span<const float> samples) {
            if (isStopped) {
                return false;
            }

            decodeSamples(decoder, samples);
            reportErrors(decoder);

            return !isStopped;
        },
        settings
    );

    decoder.finish();
    reportErrors(decoder);
}

bool decodeWav(const Options& options) {
    tapefs::devsupport::WavReader reader(options.wavPath);
    tapefs::devsupport::FrameDecoder decoder(reader.sampleRateHz());
    std::array<float, 1024> samples{};
    std::size_t framesDecoded = 0;
    bool hadErrors = false;

    while (const auto sampleCount = reader.read(samples)) {
        const auto chunk = std::span(samples).first(sampleCount);

        framesDecoded += decodeSamples(decoder, chunk);
        hadErrors = reportErrors(decoder) || hadErrors;
    }

    decoder.finish();
    hadErrors = reportErrors(decoder) || hadErrors;

    if (framesDecoded == 0) {
        std::cerr << "No complete frame found\n";

        return false;
    }

    return !hadErrors;
}
}

int main(int argumentCount, char** arguments) {
    if (argumentCount == 2 && std::string_view(arguments[1]) == "--help") {
        std::cout << usage;

        return 0;
    }

    const std::span argumentList{arguments, static_cast<std::size_t>(argumentCount)};
    const auto options = parseOptions(argumentList);

    if (!options) {
        std::cerr << usage;

        return 2;
    }

    try {
        if (options->isLive) {
            decodeLive();
        } else if (!decodeWav(*options)) {
            return 1;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
