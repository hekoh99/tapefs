# **C++ Coding Style Guide**

## **1. General Principles**

- Prioritize readability, clarity, and consistency.
- Avoid unnecessarily compact expressions.
- Use meaningful names and intermediate variables to make execution flow explicit.
- Apply the same coding standards to production and test code.

## **2. Naming Conventions**

Use `PascalCase` for types and `camelCase` for functions, variables, and other identifiers.

| Identifier           | Convention                         | Example                |
| -------------------- | ---------------------------------- | ---------------------- |
| Class / Struct       | PascalCase                         | `StreamingDecoder`     |
| Enum                 | PascalCase                         | `DecoderState`         |
| Enum value           | PascalCase                         | `WaitingForSync`       |
| Function / Method    | camelCase                          | `decodeFrame()`        |
| Variable / Parameter | camelCase                          | `sampleCount`          |
| Class member         | camelCase with trailing underscore | `sampleRate_`          |
| Struct field         | camelCase                          | `sampleRate`           |
| Constant             | camelCase                          | `maxBufferSize`        |
| Namespace            | camelCase                          | `audioCodec`           |
| File / Directory     | camelCase                          | `streamingDecoder.cpp` |

Additional naming rules:

- Names must clearly communicate the purpose of an identifier.
- Avoid ambiguous abbreviations and generic names such as `data`, `tmp`, `val`, and `res`.
- Use verbs for functions that perform actions.
- Use prefixes such as `is`, `has`, `can`, and `should` for boolean values where appropriate.
- Use plural names for collections.
- Include units in numeric variable names when relevant.

```cpp
const int sampleRateHz = 44100;
const size_t payloadSizeBytes = 1024;
const double durationSeconds = 2.5;

bool hasValidHeader;
bool isRecording;

std::vector<AudioFrame> audioFrames;
```

## **3. Formatting and Line Breaks**

### **3.1 Basic Formatting**

- Use 4 spaces for indentation.
- Limit lines to 100 characters.
- Write one statement per line.
- Declare each variable on a separate line.
- Place opening braces on the same line as the declaration or control statement.
- Place spaces around binary operators and after commas.
- Attach pointer and reference symbols to the type.
- Use exactly one blank line to separate logical blocks.

### **3.2 Mandatory Blank Lines**

Insert a blank line:

- Before every `return`, `co_return`, and `throw` statement.
- Before and after every `if`, `if-else`, and `switch` block.
- Before and after every `for`, range-based `for`, `while`, and `do-while` block.
- Before and after every `try-catch` block.
- Before and after every standalone scope block.
- Between variable declarations and subsequent executable statements.
- Between consecutive groups of statements that perform different operations.
- After multiline object declarations and initializations.
- After multiline function calls.
- Between consecutive function definitions.
- Between logically distinct groups of class members.
- Before each access specifier (`public`, `protected`, `private`), except the first one.

These rules apply recursively to nested blocks.

### **3.3 Blank Line Exceptions**

- Do not insert a blank line immediately after an opening brace or immediately before a closing brace.
- Do not insert a blank line between `if`, `else if`, and `else` branches.
- Do not insert a blank line between `try` and `catch` blocks.
- Do not insert a blank line between the closing brace and the `while` condition of a `do-while` loop.
- Keep closely related variable declarations together.
- Never use consecutive blank lines.

### **3.4 Separation of Logical Operations**

Separate distinct stages of execution with blank lines, including:

- Input validation
- Variable initialization
- Data preparation
- Computation and transformation
- State modification
- External calls and I/O operations
- Result construction
- Result validation
- Return statements

Do not place unrelated operations in a continuous sequence of statements. Apply blank lines even when each operation consists of only one statement.

**Bad:**

```cpp
DecodeResult decodeFrame(const AudioBuffer& buffer) {
    const auto samples = buffer.samples();
    const auto header = extractHeader(samples);
    if (!header.isValid()) {
        return DecodeResult::InvalidHeader;
    }
    const auto payload = extractPayload(samples, header);
    const auto checksum = calculateChecksum(payload);
    if (checksum != header.checksum) {
        return DecodeResult::InvalidChecksum;
    }
    updateDecoderState();
    writePayload(payload);
    return DecodeResult::Success;
}
```

**Good:**

```cpp
DecodeResult decodeFrame(const AudioBuffer& buffer) {
    const auto samples = buffer.samples();
    const auto header = extractHeader(samples);

    if (!header.isValid()) {
        return DecodeResult::InvalidHeader;
    }

    const auto payload = extractPayload(samples, header);
    const auto checksum = calculateChecksum(payload);

    if (checksum != header.checksum) {
        return DecodeResult::InvalidChecksum;
    }

    updateDecoderState();

    writePayload(payload);

    return DecodeResult::Success;
}
```

### **3.5 Control Flow Separation**

Consecutive control flow blocks must be separated by a blank line, even when they perform closely related operations.

```cpp
if (buffer.isEmpty()) {
    return false;
}

if (buffer.size() > maxBufferSize) {
    return false;
}

while (hasCompleteFrame()) {
    processFrame();
}

if (hasRemainingSamples()) {
    preserveRemainingSamples();
} else {
    resetBuffer();
}

updateDecoderState();

return true;
```

Apply the same rules inside nested blocks.

```cpp
while (isRecording) {
    const auto samples = readSamples();

    if (samples.empty()) {
        continue;
    }

    appendSamples(samples);

    if (hasCompleteFrame()) {
        const auto frame = extractFrame();

        processFrame(frame);
    }

    updateRecordingState();
}
```

### **3.6 Multiline Expression Separation**

Multiline declarations, initializations, and function calls must be followed by a blank line unless they immediately precede a closing brace.

```cpp
const AudioConfig config{
    .sampleRateHz = 44100,
    .channelCount = 1,
    .bufferSizeSamples = 1024,
};

StreamingDecoder decoder(
    config,
    detectionThreshold
);

const auto decodedFrame = decodeFrame(
    audioBuffer,
    decoderConfig,
    startIndex
);

processFrame(decodedFrame);

return decodedFrame;
```

### **3.7 Formatting Compliance**

- Treat mandatory blank lines as coding requirements, not optional stylistic preferences.
- Do not omit blank lines to reduce the total number of lines.
- Review all modified functions for proper visual separation before completing a task.
- Preserve mandatory blank lines when applying automated formatting.

## **4. Conditional Statements and Loops**

Always use braces, even for single-statement bodies.

Split long or complex conditions across multiple lines, placing logical operators at the beginning of each continuation line.

```cpp
if (hasValidHeader
    && hasValidChecksum
    && payloadSize <= maxPayloadSize) {
    processFrame();
}
```

Extract complex conditions into meaningfully named variables or functions while preserving evaluation order and short-circuit behavior.

Prefer early returns to unnecessary nesting. Avoid nested ternary expressions.

## **5. Object Creation and Initialization**

Initialize structures using one field per line. Prefer designated initializers for aggregate types where applicable.

```cpp
const AudioConfig config{
    .sampleRateHz = 44100,
    .channelCount = 1,
    .bufferSizeSamples = 1024,
    .detectionThreshold = 0.05,
};
```

Avoid constructing complex temporary objects directly inside function calls. Declare them separately with meaningful names before passing them to functions.

```cpp
const DecoderConfig config{
    .sampleRateHz = 44100,
    .frameSize = 1024,
};

startDecoder(config);
```

Apply the same multiline formatting to collection initializers and constructor member initializer lists.

## **6. Function Declarations and Calls**

Format function declarations, definitions, constructor calls, and function calls across multiple lines when they have three or more parameters or arguments, or exceed the line length limit. Break immediately after the opening parenthesis, place each parameter or argument on its own indented line, and place the closing parenthesis on a separate line aligned with the start of the declaration or call. Apply the same rules to nested calls.

```cpp
DecodeResult decodeFrame(
    const AudioBuffer& buffer,
    const DecoderConfig& config,
    size_t startIndex
);
```

Avoid deeply nested function calls. Introduce intermediate variables to make the execution flow explicit.

**Avoid:**

```cpp
writeAudio(modulateBits(serializeFrame(createFrame(payload))));
```

**Prefer:**

```cpp
const auto frame = createFrame(payload);
const auto serializedFrame = serializeFrame(frame);
const auto audioSamples = modulateBits(serializedFrame);

writeAudio(audioSamples);
```

## **7. Class and Struct Organization**

- Order class access sections as `public`, `protected`, and `private`.
- Separate constructors, methods, and member variables into logical groups.
- Declare each member and enum value on a separate line.
- Prefer `enum class` over unscoped enums.
- Initialize members at their declaration when appropriate.

```cpp
class StreamingDecoder {
public:
    explicit StreamingDecoder(const DecoderConfig& config);

    void appendSamples(const AudioBuffer& buffer);
    void reset();

    bool hasCompleteFrame() const;

private:
    void processBuffer();

    DecoderConfig config_;
    AudioBuffer sampleBuffer_;
    DecoderState state_;
};
```

## **8. Variables and Types**

- Use `const` for variables that are not modified after initialization.
- Declare variables close to where they are used.
- Use `auto` when the inferred type is sufficiently clear.
- Use explicit types when numeric range, signedness, or precision matters.
- Replace meaningful magic numbers with named constants.

## **9. Headers and Comments**

- Use `#pragma once` in header files.
- Group includes by standard library, external library, and project headers, with the corresponding header first in source files.
- Include dependencies explicitly.
- Write comments when they clarify non-obvious behavior, constraints, or design decisions.
- Remove unused and commented-out code.

## **10. Namespaces**

- Qualify standard library and cross-module names explicitly; do not use `using namespace` directives.

- Use `tapefs` as the root namespace.
- Use one nested namespace for each module, such as `tapefs::audio`, `tapefs::codec`, and `tapefs::protocol`.
- Keep internal declarations shared by a module's source files in that module's namespace. A named namespace used only to label implementation details does not make declarations private and should not be added.
- Introduce additional named namespaces only when a distinct naming scope is required for a reason other than labeling implementation details.
- Use anonymous namespaces for functions, types, and constants used exclusively within a single source file.
- Keep internal headers and dependencies within their owning module; namespace membership alone does not enforce a module boundary.

## **11. Formatting Enforcement**

- Use `clang-format` to maintain consistent formatting.
- Use `clang-tidy` to enforce applicable naming and code quality rules.
- Store configuration files in the project root.
- Review modified code against this guide before completing a task.
- Preserve readability rules that cannot be enforced automatically by formatting tools.