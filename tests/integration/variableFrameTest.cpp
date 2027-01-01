#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "codec/modulator.hpp"
#include "codec/parameters.hpp"
#include "protocol/frame.hpp"
#include "support/pipeline.hpp"

namespace {
constexpr unsigned sampleRateHz = 8000;
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

tapefs::codec::SignalParameters parameters() {
    tapefs::codec::SignalParameters result;

    result.leadingSilenceSeconds = 0.137;
    result.trailingSilenceSeconds = 0.2;

    return result;
}

std::vector<float> modulate(const Bytes& bits) {
    const auto settings = parameters();

    return tapefs::codec::modulate(
        bits,
        sampleRateHz,
        settings
    );
}

std::vector<Bytes> feed(
    tapefs::devsupport::FrameDecoder& decoder,
    const std::vector<float>& samples,
    bool variable
) {
    std::vector<Bytes> result;
    std::size_t cursor = 0;

    while (cursor < samples.size()) {
        const auto chunkSize = variable ? 1 + (cursor * 31 + 17) % 2053 : 997;
        const auto count = std::min(chunkSize, samples.size() - cursor);
        const auto frames = decoder.feed(std::span(samples).subspan(cursor, count));

        result.insert(
            result.end(),
            frames.begin(),
            frames.end()
        );

        cursor += count;
    }

    return result;
}

void roundTrip(const Bytes& payload, bool variable) {
    const auto settings = parameters();
    tapefs::devsupport::FrameDecoder decoder(sampleRateHz, settings);
    const auto samples = modulate(tapefs::protocol::buildFrame(payload));
    const auto frames = feed(
        decoder,
        samples,
        variable
    );

    require(frames.size() == 1 && frames.front() == payload, "Round trip mismatch");
    require(decoder.takeErrors().empty(), "Unexpected decoding error");
}

void testSizes() {
    for (std::size_t size : {1U, 11U, 100U, 1024U}) {
        Bytes payload(size);

        for (std::size_t index = 0; index < size; ++index) {
            payload[index] = static_cast<std::uint8_t>((index * 37) & 0xff);
        }

        roundTrip(payload, size % 2 == 0);
    }

    const std::string_view text = "TapeFS: \xe4\xbd\xa0\xe5\xa5\xbd \xf0\x9f\x93\xbc";
    const Bytes utf8(text.begin(), text.end());

    roundTrip(utf8, true);
}

void testConsecutiveFrames() {
    const Bytes first{0x00};
    const Bytes second{0x41, 0x00, 0xff, 0x42};
    auto samples = modulate(tapefs::protocol::buildFrame(first));
    const auto next = modulate(tapefs::protocol::buildFrame(second));

    samples.insert(
        samples.end(),
        next.begin(),
        next.end()
    );

    const auto settings = parameters();
    tapefs::devsupport::FrameDecoder decoder(sampleRateHz, settings);
    const auto frames = feed(
        decoder,
        samples,
        true
    );
    const std::vector<Bytes> expected{first, second};

    require(frames == expected, "Consecutive variable-length frames mismatch");
    require(decoder.takeErrors().empty(), "Unexpected consecutive-frame error");
}

void testErrors() {
    const Bytes payload{0x00, 0xff, 0x31};
    const auto original = tapefs::protocol::buildFrame(payload);
    const auto settings = parameters();

    for (std::size_t bit : {40U, 40U + 32U, 40U + 32U + 24U}) {
        auto corrupted = original;
        corrupted[bit] ^= 1;
        const auto samples = modulate(corrupted);
        tapefs::devsupport::FrameDecoder decoder(sampleRateHz, settings);
        const auto frames = feed(
            decoder,
            samples,
            true
        );
        const auto errors = decoder.takeErrors();
        const auto expected = bit == 40 ? tapefs::devsupport::DecodeError::InvalidLength
                                         : tapefs::devsupport::DecodeError::ChecksumMismatch;

        require(frames.empty(), "Corrupt frame was accepted");
        const auto found = std::find(
            errors.begin(),
            errors.end(),
            expected
        );

        require(found != errors.end(), "Missing error");
    }

    auto invalidLength = original;
    invalidLength[40] ^= 1;
    auto invalidSamples = modulate(invalidLength);
    const auto nextSamples = modulate(original);

    invalidSamples.insert(
        invalidSamples.end(),
        nextSamples.begin(),
        nextSamples.end()
    );

    tapefs::devsupport::FrameDecoder lengthDecoder(sampleRateHz, settings);
    const auto lengthFrames = feed(
        lengthDecoder,
        invalidSamples,
        true
    );

    const auto lengthErrors = lengthDecoder.takeErrors();

    require(
        lengthFrames.size() == 1 && lengthFrames.front() == payload,
        "Recovery after length error"
    );
    require(
        std::find(
            lengthErrors.begin(),
            lengthErrors.end(),
            tapefs::devsupport::DecodeError::InvalidLength
        ) != lengthErrors.end(),
        "Missing length error before recovery"
    );
    require(!lengthDecoder.isReceiving(), "Receiver remained active after recovery");

    auto extendedLength = original;
    extendedLength[40 + 29] ^= 1;
    const auto extendedSamples = modulate(extendedLength);
    tapefs::devsupport::FrameDecoder extendedDecoder(sampleRateHz, settings);
    feed(
        extendedDecoder,
        extendedSamples,
        true
    );
    extendedDecoder.finish();
    const auto extendedErrors = extendedDecoder.takeErrors();

    require(
        std::find(
            extendedErrors.begin(),
            extendedErrors.end(),
            tapefs::devsupport::DecodeError::ReceptionTimeout
        ) != extendedErrors.end(),
        "Corrupted larger length did not time out"
    );

    auto corrupted = original;
    corrupted[40 + 32] ^= 1;
    auto recoveredSamples = modulate(corrupted);
    const auto goodSamples = modulate(original);

    recoveredSamples.insert(
        recoveredSamples.end(),
        goodSamples.begin(),
        goodSamples.end()
    );

    tapefs::devsupport::FrameDecoder recoveringDecoder(sampleRateHz, settings);
    const auto recovered = feed(
        recoveringDecoder,
        recoveredSamples,
        true
    );
    const auto recoveryErrors = recoveringDecoder.takeErrors();

    require(recovered.size() == 1 && recovered.front() == payload, "Recovery after CRC failure");
    require(!recoveringDecoder.isReceiving(), "Receiver remained active after CRC recovery");
    require(
        std::find(
            recoveryErrors.begin(),
            recoveryErrors.end(),
            tapefs::devsupport::DecodeError::ChecksumMismatch
        ) != recoveryErrors.end(),
        "Missing CRC error before recovery"
    );

    auto samples = modulate(original);
    samples.resize(samples.size() / 2);
    tapefs::devsupport::FrameDecoder decoder(sampleRateHz, settings);
    const auto frames = feed(
        decoder,
        samples,
        true
    );
    decoder.finish();
    const auto errors = decoder.takeErrors();

    require(frames.empty(), "Incomplete frame was accepted");
    require(
        std::find(
            errors.begin(),
            errors.end(),
            tapefs::devsupport::DecodeError::ReceptionTimeout
        )
            != errors.end(),
        "Missing timeout"
    );

    samples = modulate(original);
    samples.resize(samples.size() / 2);
    samples.insert(
        samples.end(),
        sampleRateHz,
        0
    );

    decoder.reset();
    feed(
        decoder,
        samples,
        false
    );
    const auto lossErrors = decoder.takeErrors();

    require(
        std::find(
            lossErrors.begin(),
            lossErrors.end(),
            tapefs::devsupport::DecodeError::ReceptionTimeout
        ) != lossErrors.end(),
        "Missing signal-loss timeout"
    );
}
}

int main() {
    testSizes();
    testConsecutiveFrames();
    testErrors();
}
