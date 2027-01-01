# TapeFS

TapeFS converts bytes into FSK audio for storage on analog cassette tapes and
recovers them from playback. It provides a C++20 codec, streaming decoder,
PortAudio device I/O, libsndfile-based WAV support, development tools, and automated tests.
Filesystem operations are future work.

The earlier Python experiments use a legacy fixed-length frame format; their
recordings are not compatible with the current length-and-CRC format.

## Build and test

Dependencies: a C++20 compiler, CMake 3.20+, PortAudio v19, and libsndfile development libraries.
CTest ships with CMake. Python and NumPy are only needed for the original experiments.

```sh
# macOS
brew install cmake portaudio libsndfile pkgconf

# Debian/Ubuntu
sudo apt-get install build-essential cmake pkg-config portaudio19-dev libsndfile1-dev

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

CMake finds PortAudio and libsndfile through package metadata or a header/library
lookup. Set `CMAKE_PREFIX_PATH` for a custom installation. Protocol and Codec
build and test independently, without PortAudio or libsndfile:

```sh
cmake -S . -B build-core -DtapefsBuildAudio=OFF -DtapefsBuildDevTools=OFF \
    -DtapefsBuildWavTests=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --parallel
ctest --test-dir build-core --output-on-failure
```

## VS Code

Open the `tapefs` directory as the workspace folder and install Microsoft's
C/C++ and CMake Tools extensions. The workspace settings connect IntelliSense
to CMake and `build/compile_commands.json`, so it uses the same C++20 flags and
PortAudio include paths as the build. CMake configures automatically on opening.

The compiler and platform are detected locally, and CMake supplies dependency
include paths. Install the dependencies listed above on each machine and select
a local compiler kit if CMake Tools prompts you. Build directories contain
machine-specific paths, so configure a fresh build directory on each machine.
Standard library headers come from the compiler; do not add paths to individual
C++ standard library headers manually.

If existing errors remain after opening this folder, run **CMake: Configure**,
then **C/C++: Reset IntelliSense Database** from the Command Palette. If needed,
run **Developer: Reload Window**. The `std::numbers` API requires C++20, which
is set for both CMake and IntelliSense.

## Development tools

```sh
# Play through the default audio output.
./build/encoder-test "hello world"

# Export instead of playing; no audio device is opened.
./build/encoder-test "hello world" --wav test.wav
./build/decoder-test --wav test.wav

# Listen on the default input until Ctrl-C, displaying every recovered frame.
./build/decoder-test -s

# Any supported payload length uses the same decoder command.
./build/encoder-test "TapeFS" --wav short.wav
./build/decoder-test --wav short.wav
```

The encoder displays the bytes, payload length, CRC32, and audio duration. The
decoder reads the length from each frame, validates its CRC32, and prints the
recovered bytes and valid UTF-8 text with control characters escaped. Lengths
count bytes, not characters; empty frames are supported. For binary payloads, use `protocol::buildFrame()` followed by
`codec::modulate()`; shell arguments cannot contain embedded NULs.

Exit codes are 0 for success, 1 for I/O or decoding failure, and 2 for invalid
arguments. Offline mode fails if no frame completes or a reception remains
unfinished at EOF. Live mode reports device errors, including dropped samples.
Select the intended default input/output in system sound settings; live I/O uses
48 kHz mono audio. On macOS, grant the terminal microphone permission if needed.

## Signal format and API

| Property | Value |
| --- | --- |
| Encoder PCM | 48,000 Hz mono float; WAV export is signed PCM16 |
| Leading/trailing silence | 10 seconds / 1 second |
| Symbol duration | 100 ms, 4,800 samples at 48 kHz |
| Binary 0 / 1 | 1,200 Hz / 2,400 Hz sine, amplitude 0.5 |
| Preamble | `10` repeated 12 times |
| Sync | `1101001110010001` |
| Length | 4-byte unsigned big-endian payload length, at most 1 MiB |
| Payload | Bytes in order, most significant bit first |
| CRC32 | CRC-32/ISO-HDLC over length and payload, 4-byte big-endian |

The wire format is `[Preamble][Sync Word][Length][Payload][CRC32]`. Each
symbol restarts its sine phase. An N-byte recording lasts `21.4 + 0.8*N`
seconds including silence. Encoding currently stores the full audio in memory.
The previous fixed-length format has no length or CRC and is incompatible.

CRC-32/ISO-HDLC uses reflected polynomial `0xEDB88320`, initial value
`0xFFFFFFFF`, and final XOR `0xFFFFFFFF`. The checksum covers the serialized
four length bytes followed by the payload; it detects accidental corruption,
not intentional tampering.

The implementation follows [Architecture Design](docs/Architecture_Design.md),
which is the architecture document available in this checkout.

| Target / namespace | Responsibility | Dependencies |
| --- | --- | --- |
| `tapefs_protocol` / `tapefs::protocol` | Frame prefix, bytes-to-bits, payload assembly and completion | C++ standard library |
| `tapefs_codec` / `tapefs::codec` | FSK modulation, demodulation, alignment and bit recovery | C++ standard library |
| `tapefs_audio` / `tapefs::audio` | Device settings and real-time streams | PortAudio |
| `tapefs_dev_support` / `tapefs::devsupport` | WAV I/O, display helpers and development pipeline coordination | Protocol, Codec, libsndfile |

Protocol, Codec and Audio I/O do not depend on each other. Development tools
coordinate them; libsndfile is linked only through development support. Core
unit tests link only their respective implementation module.

The bit boundary uses `std::span<const std::uint8_t>` and
`std::vector<std::uint8_t>`, with each element equal to 0 or 1:

1. `protocol::buildFrame(payload)` produces prefix, length, payload and checksum bits, most significant bit first.
2. `codec::modulate(bits, sampleRateHz, parameters)` produces PCM and includes the configured silence.
3. `codec::Demodulator::feed(samples)` retains PCM across chunks and returns
   `SignalObservation` values: hop index, signed tone score and validity.
4. `codec::Synchronizer::feed(observation)` accepts the Protocol-supplied prefix
   and returns synchronization-detected, recovered-bit or signal-loss events.
   Observations must be in contiguous hop order; a discontinuity resets alignment. It ranks nearby prefix alignments before recovering bits.
5. `protocol::FrameReceiver` begins reception on synchronization detection, assembles recovered
   bits, validates the length and CRC, and returns a payload once the frame is complete.
   The caller then invokes `Synchronizer::finishFrame()` to resume prefix detection.

`devsupport::FrameDecoder` is a thin development adapter for these steps. Its
`feed()` returns validated frames once; `takeErrors()` returns invalid-length,
checksum-mismatch, and reception-timeout events. Loss of an active signal is
reported as a timeout; call `finish()` at end-of-input to report a partial frame.
Timeout detection advances with input samples; a caller that stops supplying audio
must call `finish()` to report an unfinished frame. `reset()` resets all three components. Callers can count the returned frames.
No combined decoder class exists in the Codec module.

Protocol owns frame structure and the synchronization sequence. Codec owns
`SignalParameters`: tone frequencies/amplitude, bit/window/hop durations, silence,
frequency-band tolerance and detection thresholds. Audio I/O owns
`DeviceSettings`: sample rate, buffer size and device index (`-1` selects the
system default). Callers pass the selected sample rate to Codec explicitly.
Audio input callback spans are valid only during the callback; components own
any samples or bits retained across calls.

Signal analysis preserves Python's Hann windows, frequency bands, thresholds,
and rounding at both 44.1 and 48 kHz. After the complete prefix matches, the
synchronizer fits symbol period and phase from its known tone transitions.
A bounded timing loop then tracks later transitions between confirmed valid
tones, including runs of repeated bits, to keep decisions near symbol centers
as cassette speed changes. Mixed transition windows are not accepted as bits;
the existing tone-quality gates and full-prefix check still apply. Timing
corrections are limited to 5% of the configured nominal period. Initial prefix
acquisition still uses nominal timing; large speed offsets and actual dropouts
can prevent recovery. Error correction remains future work.

WAV parsing, format validation and serialization use
[libsndfile](https://libsndfile.github.io/libsndfile/api.html) in `tools/support`.
Input is restricted to mono PCM16 WAV; reads stream normalized float samples at
the file's native rate. Output preserves Python's PCM16 scale and truncation.
The library may recover available samples from a truncated WAV; the reception
pipeline reports missing or incomplete frames instead of fabricating data.

## Tests and recordings

`tests/protocol` and `tests/codec` test modules independently.
`tests/integration` tests the complete development pipeline and WAV support.

Tests cover payload lengths of 1, 11, 100 and 1,024 bytes, empty payloads,
UTF-8 and binary data, CRC and length corruption, incomplete frames, signal
loss, fixed and variable chunks, leading silence, consecutive frames and WAV
round-trips. Tests open no audio devices. Legacy Python experiment recordings
are not registered as new-format regression tests.

`cassette-speed` covers constant speed errors in both directions, changing
speed, wow, hum, noise, damaged synchronization and invalid payload symbols.
When `captured.wav` exists at configure time, `captured-recording` also checks
that the same CRC-valid payload is recovered with fixed and variable chunks.
It also resamples the capture to 48 kHz to exercise the live input sample rate.
Set `-DtapefsCapturedWav=/path/to/captured.wav` to use another recording. The
recording is not modified or embedded in the test executable.

## Coding style

Follow [the coding style guide](docs/CODING_STYLE.md): PascalCase types, camelCase
functions, variables and filenames, trailing underscores on class members,
explicit namespace qualifications, control flow, and four-space indentation.
Keep multi-argument object initializers on separate lines; trailing commas preserve their layout.

The root `.clang-format` and `.clang-tidy` files enforce formatting, naming,
and selected correctness checks for production and test code. Formatting uses
clang-format 23+ for wrapping calls with three or more arguments. Homebrew's
`llvm` package supplies both tools in `$(brew --prefix llvm)/bin`.
CMake exports the compilation database automatically.

```sh
find src tools tests -type f \( -name '*.cpp' -o -name '*.hpp' \) -exec clang-format --dry-run --Werror {} +
find src tools tests -name '*.cpp' -exec clang-tidy -p build {} +
```

Use `clang-format -i` with the same file patterns to apply formatting. Review
mandatory blank lines by hand: separate control-flow blocks, declarations from
executable statements, logical stages, and returns or throws. Multiline
declarations and calls also need a following blank line. The formatter preserves
these gaps but cannot infer all required logical boundaries. Keep exactly one
blank line at each boundary, with none immediately inside braces or between
branches. Review names, decomposition, and comments against the guide as well.

## Physical cassette round-trip

1. Connect computer output to the cassette recorder's AUX/line input. Select the
   output device, disable sound enhancements, and set a moderate volume to avoid clipping.
2. Start recording, then run `./build/encoder-test "hello world"`. Record through
   the 10-second lead-in, complete signal, and trailing silence.
3. Rewind. Connect cassette playback to a suitable computer line input or audio
   interface, select it in system settings, and grant microphone permission if needed.
4. Run `./build/decoder-test -s` before starting playback. Expect 11 bytes,
   `68 65 6c 6c 6f 20 77 6f 72 6c 64`, and text `hello world`. Stop with Ctrl-C.
5. For diagnosis, capture playback as mono PCM16 WAV at 44.1 or 48 kHz and run
   `./build/decoder-test --wav playback.wav`.

Keep the full preamble, length, payload and checksum in the capture. Adjust levels for unclear symbols;
cassette speed drift, noise, clipping, and dropouts can prevent recovery.
