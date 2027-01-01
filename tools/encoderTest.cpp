#include <cstdint>
#include <exception>
#include <iostream>
#include <iomanip>
#include <string_view>
#include <vector>

#include "audio/output.hpp"
#include "audio/settings.hpp"
#include "codec/modulator.hpp"
#include "protocol/frame.hpp"
#include "support/display.hpp"
#include "support/wav.hpp"

namespace {
constexpr std::string_view usage = "Usage: encoder-test TEXT [--wav FILE]\n";
}

int main(
    int argumentCount,
    char** arguments
) {
    if (argumentCount == 2 && std::string_view(arguments[1]) == "--help") {
        std::cout << usage << "Without --wav, plays through the default output device.\n";

        return 0;
    }

    const bool shouldExportWav = argumentCount == 4 && std::string_view(arguments[2]) == "--wav";

    if (argumentCount != 2 && !shouldExportWav) {
        std::cerr << usage;

        return 2;
    }

    try {
        const std::string_view text = arguments[1];
        const std::vector<std::uint8_t> payload{
            text.begin(),
            text.end(),
        };

        const tapefs::audio::DeviceSettings settings;

        const auto frameBits = tapefs::protocol::buildFrame(payload);
        const auto samples = tapefs::codec::modulate(frameBits, settings.sampleRateHz);
        const double durationSeconds = static_cast<double>(samples.size()) / settings.sampleRateHz;

        tapefs::devsupport::printBytes(payload);

        const auto checksum = tapefs::protocol::frameChecksum(payload);

        std::cout << "Payload: " << payload.size() << " bytes\n"
                  << "CRC32: " << std::hex << std::setw(8) << std::setfill('0') << checksum
                  << std::dec << std::setfill(' ') << "\n"
                  << "Audio duration: " << durationSeconds << " s\n";

        if (shouldExportWav) {
            tapefs::devsupport::writeWav(
                arguments[3],
                samples,
                settings.sampleRateHz
            );

            std::cout << "Saved " << arguments[3] << '\n';
        } else {
            tapefs::audio::play(samples, settings);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
