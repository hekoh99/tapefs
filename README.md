# TapeFS

TapeFS converts bytes into FSK audio for storage on analog cassette tapes and
recovers them from playback. It provides a C++20 codec, streaming decoder,
PortAudio device I/O, libsndfile-based WAV support, development tools, and automated tests.
Filesystem operations are future work.

The reference implementations are `../experiments/encode.py` and
`../experiments/decode.py`.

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

# Other payload sizes require an explicit receiver byte count.
./build/encoder-test "TapeFS" --wav short.wav
./build/decoder-test --wav short.wav --bytes 6
./build/decoder-test -s --bytes 6
```

The encoder displays the bytes, payload size, and audio duration. The decoder
prints hexadecimal bytes and valid UTF-8 text with control characters escaped.
`--bytes` defaults to 11 and counts bytes, not characters; zero accepts an empty
frame. For binary payloads, use `protocol::buildFrame()` followed by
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
| Payload | Bytes in order, most significant bit first |

Each symbol restarts its sine phase, matching Python. An N-byte recording lasts
`15 + 0.8*N` seconds including silence: 23.8 seconds for `hello world`. Encoding
stores the full audio in memory.

The original format has **no length field, checksum, end marker, or error
correction**. `protocol::FrameReceiver` takes the expected payload byte count,
defaulting to 11. The caller passes the sample rate explicitly to Codec and
Audio I/O. Sender and receiver must agree on
length; a smaller count can produce an apparently complete, truncated frame.
Undetected payload bit errors require an integrity check at a higher level.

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

1. `protocol::buildFrame(payload)` produces prefix and payload bits, most significant bit first.
2. `codec::modulate(bits, sampleRateHz, parameters)` produces PCM and includes the configured silence.
3. `codec::Demodulator::feed(samples)` retains PCM across chunks and returns
   `SignalObservation` values: hop index, signed tone score and validity.
4. `codec::Synchronizer::feed(observation)` accepts the Protocol-supplied prefix
   and returns synchronization-detected, recovered-bit or signal-loss events.
   Observations must be in contiguous hop order; a discontinuity resets alignment. It ranks nearby prefix alignments before recovering bits.
5. `protocol::FrameReceiver` begins reception on synchronization detection, assembles recovered
   bits, aborts on signal loss, and returns a payload once its configured size is complete.
   The caller then invokes `Synchronizer::finishFrame()` to resume prefix detection.

`devsupport::FrameDecoder` is a thin development adapter for these steps. Its
`feed()` returns completed frames once, `isReceiving()` delegates to Protocol,
and `reset()` resets all three components. Callers can count the returned frames.
No combined decoder class exists in the Codec module.

Protocol owns frame structure and the synchronization sequence. Codec owns
`SignalParameters`: tone frequencies/amplitude, bit/window/hop durations, silence,
frequency-band tolerance and detection thresholds. Audio I/O owns
`DeviceSettings`: sample rate, buffer size and device index (`-1` selects the
system default). Callers pass the selected sample rate to Codec explicitly.
Audio input callback spans are valid only during the callback; components own
any samples or bits retained across calls.

Signal analysis preserves Python's Hann windows, frequency bands, thresholds,
and rounding at both 44.1 and 48 kHz. Timing is fixed at the configured symbol
interval after local alignment refinement; adaptive tape-speed correction,
new frame metadata, checksums and error correction remain future work.

WAV parsing, format validation and serialization use
[libsndfile](https://libsndfile.github.io/libsndfile/api.html) in `tools/support`.
Input is restricted to mono PCM16 WAV; reads stream normalized float samples at
the file's native rate. Output preserves Python's PCM16 scale and truncation.
The library may recover available samples from a truncated WAV; the reception
pipeline reports missing or incomplete frames instead of fabricating data.

## Tests and recordings

`tests/protocol` and `tests/codec` test modules independently.
`tests/integration` tests the complete development pipeline and WAV support.

Tests cover tone parameters and bit order, text and all byte values, fixed and
variable chunks, single-sample chunks, unaligned silence, partial reception,
completion without a trailing silence, repeated frames, invalid-symbol recovery,
empty payloads, WAV round-trips, and malformed WAV rejection. Tests open no audio devices.

When available at configure time, the experiment recordings add three tests:

- `encoded.wav`: recover `hello world` at 48 kHz.
- `try3.wav`: recover `hello world` from cassette playback at 44.1 kHz.
- `try2.wav`: reject the recording, matching Python's failure to find the prefix.

Set `-DtapefsExperimentDir=/path/to/experiments` to use another location.
Missing recordings are skipped.

## Coding style

Follow [the coding style guide](docs/CODING_STYPE.md): PascalCase types, camelCase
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
   `./build/decoder-test --wav playback.wav`. Compare the 11-byte experiment with
   `python3 ../experiments/decode.py playback.wav`.

For other messages, pass the UTF-8 byte count with `--bytes`. Keep the full
preamble and payload in the capture. Adjust levels for unclear symbols;
cassette speed drift, noise, clipping, and dropouts can prevent recovery.
