# TapeFS — Architecture Design

## 1. Overview

TapeFS is a file system that uses analog cassette tapes as persistent storage. Files are managed in memory and stored on cassette tapes as encrypted snapshots.

## 2. System Structure

TapeFS consists of modules with distinct responsibilities. The Application module coordinates these modules to execute user commands.

```text
CLI
 │
Application
 ├── File System
 ├── Archive
 │    └── Crypto
 ├── Protocol
 ├── Codec
 └── Audio I/O
```

Development tools and automated tests use the same implementation modules as the TapeFS application.

## 3. Module Responsibilities

### 3.1. CLI

Handles user interaction.

- Parse commands and validate command arguments.
- Call application operations.
- Display operation results and errors.
- Provide instructions for physical cassette operations.
- Request user input and confirmation.

### 3.2. Application

Coordinates the operations provided by TapeFS.

- Manage the active file system session.
- Coordinate file system operations.
- Coordinate snapshot creation and restoration.
- Coordinate cassette recording and playback.
- Manage recording verification, backup, and recovery.
- Manage audio device selection and calibration settings.
- Determine the sequence of operations required to execute each command.

### 3.3. File System

Manages files and their metadata in memory.

- Create, read, update, rename, and delete files.
- Maintain file names, contents, and metadata.
- Maintain the current working copy and the last verified snapshot.
- Track changes to the working copy.
- Create snapshots from the current file system.
- Restore the file system from a snapshot.

**Data:** Files, file metadata, snapshots, and modification state.

### 3.4. Archive

Converts file system snapshots into byte arrays suitable for storage and reconstructs snapshots from stored byte arrays.

- Serialize and deserialize snapshots.
- Compress and decompress serialized data.
- Encrypt and decrypt data through the Crypto module.
- Construct and parse archive headers.
- Validate archive structure and format version.

**Input and output:** Snapshots and byte arrays.

### 3.5. Crypto

Provides cryptographic operations.

- Derive encryption keys from passwords.
- Generate salts and nonces.
- Encrypt and decrypt byte arrays.
- Verify the authenticity and integrity of encrypted data.

**Input and output:** Byte arrays, keys, and cryptographic parameters.

### 3.6. Protocol

Defines the structure of data transmitted through audio signals.

- Construct and parse frames.
- Define synchronization sequences.
- Construct and interpret frame headers.
- Determine payload length from frame metadata.
- Convert bytes into bit sequences and reconstruct bytes from bits.
- Generate and validate checksums.
- Apply error correction.
- Determine frame completion.
- Assemble received frames into the original byte array.

**Input and output:** Byte arrays, frames, and bit sequences.

### 3.7. Codec

Converts bit sequences into PCM audio samples and recovers bits from received audio samples.

The Codec module contains three distinct responsibilities.

#### Modulation

- Generate FSK tones using the selected signal parameters.
- Convert bit sequences into PCM samples.
- Calculate the number of samples required to transmit a bit sequence.

#### Demodulation

- Accept PCM samples incrementally.
- Maintain the sample buffer across input chunks.
- Analyze signal frequencies.
- Produce signal observations containing the detected tone and signal quality.

#### Synchronization

- Detect the synchronization sequence provided by the Protocol module.
- Determine bit boundaries and frame alignment.
- Recover bits from signal observations.
- Adjust bit timing according to received signal characteristics.
- Maintain synchronization state across input chunks.

**Input and output:** Bit sequences, PCM samples, signal observations, and signal parameters.

### 3.8. Audio I/O

Handles communication with audio devices through PortAudio.

- Enumerate and select audio devices.
- Open, manage, and close audio streams.
- Send PCM samples to an output device.
- Receive PCM samples from an input device.
- Deliver received samples incrementally to the caller.
- Report audio device and stream errors.

**Input and output:** PCM samples and audio device settings.

### 3.9. Development Support

Provides utilities for development tools and automated tests.

- Read PCM samples from WAV files.
- Export PCM samples to WAV files.
- Load experiment recordings and test data.
- Provide reusable test utilities.

**Input and output:** PCM samples, WAV files, and test data.

## 4. Data Flow

### 4.1. Writing to a Cassette

```text
In-memory File System
        │
        ▼
     Snapshot
        │
        ▼
      Archive
        │
        │ Encrypted bytes
        ▼
      Protocol
        │
        │ Framed bit sequence
        ▼
       Codec
        │
        │ PCM samples
        ▼
    Audio Output
        │
        ▼
  Cassette Recorder
```

The Application module coordinates the operations, checks available recording capacity, and manages recording verification.

### 4.2. Reading from a Cassette

```text
   Cassette Player
        │
        ▼
    Audio Input
        │
        │ PCM sample chunks
        ▼
       Codec
        │
        │ Recovered bits
        ▼
      Protocol
        │
        │ Validated bytes
        ▼
      Archive
        │
        │ Decrypted snapshot
        ▼
 In-memory File System
```

Audio samples are processed incrementally. The Codec maintains signal processing and synchronization state, while the Protocol maintains frame reception state.

The Application restores the file system after the complete archive has been received and validated.

### 4.3. Calibration

```text
Application
     │
     ▼
Known Test Data
     │
     ▼
Protocol → Codec → Audio Output
                         │
                    Cassette
                         │
Protocol ← Codec ← Audio Input
     │
     ▼
Recovered Test Data
     │
     ▼
Calibration Result
```

The Application coordinates the transmission and reception of known test data using different signal parameters.

The Codec provides signal measurements, and the Protocol provides recovered data. The Application compares the recovered data with the original data and determines suitable transmission settings.

## 5. Module Dependencies

Arrows represent source code dependencies.

```text
CLI ──────────► Application
                     │
                     ├──► File System
                     │
                     ├──► Archive ──► File System
                     │       │
                     │       └──────► Crypto
                     │
                     ├──► Protocol
                     │
                     ├──► Codec
                     │
                     └──► Audio I/O ──► PortAudio
```

The Application coordinates data transfer between Protocol, Codec, and Audio I/O through their public functions.

Development tools depend on the implementation modules required for their operations.

```text
Development Tools
 ├── Protocol
 ├── Codec
 ├── Audio I/O
 └── Development Support
```

### Dependency Rules

- CLI depends on Application.
- Application depends on the modules required to execute user operations.
- Archive depends on File System snapshot types and Crypto.
- File System, Crypto, Protocol, and Codec operate on their respective data types using the C++ standard library and libraries specific to their responsibilities.
- Audio I/O contains PortAudio integration.
- Development Support is linked to development tools and automated tests.
- Module dependencies follow the direction defined in this section.
- Module implementations expose the functions and types required by their callers through public headers.

## 6. Module Boundaries

Modules exchange data using the following representations.

| Boundary | Data |
|---|---|
| CLI / Application | Command arguments and operation results |
| Application / File System | Files, metadata, snapshots |
| Application / Archive | Snapshots and byte arrays |
| Archive / Crypto | Byte arrays and cryptographic parameters |
| Application / Protocol | Byte arrays, frames, bit sequences |
| Application / Codec | Bit sequences, PCM samples, signal parameters |
| Application / Audio I/O | PCM samples and audio device settings |
| Development Tools / Development Support | PCM samples and WAV file paths |

### 6.1. Binary Data

Binary data is represented as sequences of `std::uint8_t`.

Functions accepting existing binary data use `std::span<const std::uint8_t>` where appropriate. Functions producing owned binary data use `std::vector<std::uint8_t>`.

### 6.2. Audio Samples

PCM audio samples are represented as normalized floating-point values in the range `[-1.0, 1.0]`.

Functions accepting existing samples use `std::span<const float>` where appropriate. Functions producing owned samples use `std::vector<float>`.

Sample rate is provided explicitly when required by an operation.

### 6.3. Data Ownership

- Use owning containers for data retained beyond a function call.
- Use spans for temporary access to existing data.
- Keep mutable state within the module responsible for that state.
- Define the lifetime of data passed through callbacks and non-owning references.

## 7. State Management

Each module maintains the state required for its own operations.

| Module | State |
|---|---|
| Application | Active session, operation progress, selected settings |
| File System | Working copy, verified snapshot, modification state |
| Protocol | Frame reception state, received bits, payload progress |
| Codec | Sample buffer, signal observations, synchronization state |
| Audio I/O | Audio device and stream handles |

State is created, updated, and released by the module that owns it.

Streaming operations retain their processing state between input chunks. Each operation defines its initialization, completion, and reset behavior.

## 8. Configuration

Configuration values belong to the module that interprets them.

| Module | Configuration |
|---|---|
| File System | File system limits |
| Archive | Archive format version and compression settings |
| Crypto | Key derivation and encryption parameters |
| Protocol | Frame format, synchronization sequences, checksums, frame size limits |
| Codec | FSK frequencies, bit duration, sample rate, signal detection parameters |
| Audio I/O | Input device, output device, sample rate, buffer size |

The Application manages the selected configuration and supplies the required values to each module.

Parameters required to decode stored data are included in the recorded format. Device-specific settings are managed within the active application session.

## 9. Data Persistence

Cassette tapes are the primary persistent storage medium.

- File contents and metadata are maintained in memory during an active session.
- The Archive module produces the encrypted representation of a file system snapshot.
- The Application writes snapshots to cassette tapes through Protocol, Codec, and Audio I/O.
- Local file import reads data into the active file system.
- File extraction writes selected data to a user-specified local path.
- Temporary recovery backups are created with user confirmation and encrypted before being written to disk.
- Temporary recovery backups are removed after successful recording verification.
- Application logs and diagnostics contain operation status and error information, with file contents, passwords, and encryption keys kept within their respective processing modules.

## 10. Error Handling

Each module detects and reports errors related to its own responsibility.

| Module | Error Types |
|---|---|
| File System | Invalid file operations, missing files, invalid metadata |
| Archive | Invalid archive structure, unsupported format version |
| Crypto | Key derivation failure, authentication failure |
| Protocol | Invalid frame, checksum mismatch, incomplete transmission |
| Codec | Invalid signal, synchronization failure |
| Audio I/O | Device failure, stream failure, buffer overflow |
| Development Support | Invalid WAV format, file access failure |

The Application interprets module errors and determines the outcome of an operation, including retry and recovery behavior.

The CLI presents the resulting information to the user.

Resources such as audio streams and file handles are managed through RAII.

## 11. Project Structure

```text
TapeFS/
├── CMakeLists.txt
├── README.md
│
├── app/
│   ├── main.cpp
│   ├── cli/
│   └── application/
│
├── src/
│   ├── filesystem/
│   ├── archive/
│   ├── crypto/
│   ├── protocol/
│   ├── codec/
│   └── audio/
│
├── tools/
│   ├── encoder_test.cpp
│   ├── decoder_test.cpp
│   └── support/
│
├── tests/
│   ├── filesystem/
│   ├── archive/
│   ├── crypto/
│   ├── protocol/
│   ├── codec/
│   ├── integration/
│   └── fixtures/
│
└── docs/
    ├── architecture.md
    ├── protocol.md
    └── coding-style.md
```

| Directory | Purpose |
|---|---|
| `app/` | Application operations, CLI, and application entry point |
| `src/` | Implementation modules |
| `tools/` | Development executables and supporting utilities |
| `tests/` | Automated tests and test data |
| `docs/` | Architecture, protocol, and development documentation |

Directories and source files are organized according to the responsibilities defined in this document.

## 12. Build Structure

TapeFS uses C++20 and CMake.

CMake targets reflect the module dependencies.

| Target | Responsibility |
|---|---|
| `tapefs_filesystem` | In-memory file system |
| `tapefs_archive` | Snapshot serialization and archive format |
| `tapefs_crypto` | Cryptographic operations |
| `tapefs_protocol` | Frame construction and reception |
| `tapefs_codec` | Audio signal encoding and decoding |
| `tapefs_audio` | PortAudio integration |
| `tapefs_application` | Application operations |
| `tapefs_dev_support` | Development utilities |
| `tapefs` | Main application executable |
| `encoder-test` | Encoder development executable |
| `decoder-test` | Decoder development executable |

Each target declares its required source files, include directories, and library dependencies.

Automated tests are registered through CTest.

## 13. Testing Structure

### 13.1. Module Tests

Test individual module operations using controlled inputs.

- File operations and snapshot restoration.
- Snapshot serialization and deserialization.
- Encryption, decryption, and authentication.
- Frame construction, parsing, and validation.
- Signal encoding, frequency detection, and synchronization.
- Incremental decoding across different input chunk boundaries.

### 13.2. Integration Tests

Test data transfer between modules.

- Snapshot-to-archive round-trip.
- Byte-to-frame round-trip.
- Bit-to-audio round-trip.
- Incremental audio decoding.
- Complete snapshot-to-audio-to-snapshot round-trip.

Integration tests use in-memory data and recorded audio fixtures.

### 13.3. Hardware Tests

Test actual audio devices and cassette recordings using development executables.

- Real-time audio output.
- Real-time audio input.
- Physical cassette recording and playback.
- Recovery of transmitted binary data.
- Recording verification.
- Calibration measurements.

## 14. Implementation Organization

- Group functions and types according to their responsibilities.
- Use functions for operations that require no persistent state.
- Use classes for operations that maintain state or manage resources.
- Define public interfaces in header files and implementation details in source files.
- Use `tapefs` as the root namespace.
- Use sub-namespaces for distinct modules.
- Use anonymous namespaces for source-file-local functions, types, and constants.
- Qualify names with their namespaces.
- Keep signal processing, frame processing, file system operations, and audio device management independently testable.
- Use the same implementation modules in the application, development tools, and automated tests.