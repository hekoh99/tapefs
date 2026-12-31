#include "support/wav.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

#include <sndfile.h>

namespace tapefs::devsupport {
namespace {
using SoundFile = std::unique_ptr<SNDFILE, decltype(&sf_close)>;

std::runtime_error fileError(
    const std::filesystem::path& path,
    SNDFILE* file
) {
    return std::runtime_error(path.string() + ": " + sf_strerror(file));
}
}

struct WavReader::Impl {
    SF_INFO info{};
    SoundFile file{
        nullptr,
        sf_close,
    };
};

WavReader::WavReader(const std::filesystem::path& path)
    : implementation_(std::make_unique<Impl>()) {
    auto& implementation = *implementation_;

    implementation.file.reset(sf_open(
        path.string().c_str(),
        SFM_READ,
        &implementation.info
    ));

    if (!implementation.file) {
        throw fileError(path, nullptr);
    }

    const auto& info = implementation.info;
    const auto type = info.format & SF_FORMAT_TYPEMASK;
    const bool isWav = type == SF_FORMAT_WAV || type == SF_FORMAT_WAVEX;
    const bool isPcm16 = (info.format & SF_FORMAT_SUBMASK) == SF_FORMAT_PCM_16;

    if (!isWav || !isPcm16 || info.channels != 1 || info.samplerate <= 0) {
        throw std::runtime_error("Expected mono PCM16 WAV: " + path.string());
    }
}

WavReader::~WavReader() = default;

unsigned WavReader::sampleRateHz() const noexcept {
    return static_cast<unsigned>(implementation_->info.samplerate);
}

std::size_t WavReader::read(std::span<float> output) {
    if (output.empty()) {
        return 0;
    }

    if (output.size() > static_cast<std::size_t>(std::numeric_limits<sf_count_t>::max())) {
        throw std::length_error("WAV read buffer is too large");
    }

    auto* file = implementation_->file.get();
    const auto count = sf_readf_float(
        file,
        output.data(),
        static_cast<sf_count_t>(output.size())
    );

    if (sf_error(file) != SF_ERR_NO_ERROR) {
        throw std::runtime_error(sf_strerror(file));
    }

    return static_cast<std::size_t>(count);
}

void writeWav(
    const std::filesystem::path& path,
    std::span<const float> samples,
    unsigned sampleRateHz
) {
    if (sampleRateHz == 0
        || sampleRateHz > static_cast<unsigned>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("Invalid WAV sample rate");
    }

    SF_INFO info{};

    info.samplerate = static_cast<int>(sampleRateHz);
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;

    if (!sf_format_check(&info)) {
        throw std::invalid_argument("Invalid WAV output format");
    }

    SoundFile file{
        sf_open(
            path.string().c_str(),
            SFM_WRITE,
            &info
        ),
        sf_close,
    };

    if (!file) {
        throw fileError(path, nullptr);
    }

    std::array<short, 4096> pcmSamples{};

    while (!samples.empty()) {
        const auto count = std::min(samples.size(), pcmSamples.size());

        for (std::size_t index = 0; index < count; ++index) {
            const float sample = samples[index];

            if (!std::isfinite(sample)) {
                throw std::invalid_argument("Non-finite PCM sample");
            }

            // Preserve Python's scale and truncation; libsndfile serializes the PCM16 values.
            const auto clamped = std::clamp(
                sample,
                -1.0f,
                1.0f
            );

            pcmSamples[index] = static_cast<short>(clamped * 32767);
        }

        const auto written = sf_writef_short(
            file.get(),
            pcmSamples.data(),
            static_cast<sf_count_t>(count)
        );

        if (written != static_cast<sf_count_t>(count)) {
            throw fileError(path, file.get());
        }

        samples = samples.subspan(count);
    }

    if (sf_close(file.release()) != SF_ERR_NO_ERROR) {
        throw std::runtime_error("Failed closing WAV: " + path.string());
    }
}
}
