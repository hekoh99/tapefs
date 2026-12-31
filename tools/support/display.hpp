#pragma once

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>

namespace tapefs::devsupport {
inline bool isValidUtf8(std::span<const std::uint8_t> bytes) {
    std::size_t byteIndex = 0;

    while (byteIndex < bytes.size()) {
        const auto firstByte = bytes[byteIndex++];

        if (firstByte < 0x80) {
            continue;
        }

        unsigned continuationCount = 0;
        unsigned codePoint = 0;
        unsigned minimumCodePoint = 0;

        if (firstByte >= 0xc2 && firstByte <= 0xdf) {
            continuationCount = 1;
            codePoint = firstByte & 0x1f;
            minimumCodePoint = 0x80;
        } else if (firstByte >= 0xe0 && firstByte <= 0xef) {
            continuationCount = 2;
            codePoint = firstByte & 0x0f;
            minimumCodePoint = 0x800;
        } else if (firstByte >= 0xf0 && firstByte <= 0xf4) {
            continuationCount = 3;
            codePoint = firstByte & 0x07;
            minimumCodePoint = 0x10000;
        } else {
            return false;
        }

        if (bytes.size() - byteIndex < continuationCount) {
            return false;
        }

        for (unsigned remaining = continuationCount; remaining > 0; --remaining) {
            const auto nextByte = bytes[byteIndex++];

            if ((nextByte & 0xc0) != 0x80) {
                return false;
            }

            codePoint = (codePoint << 6) | (nextByte & 0x3f);
        }

        const bool isSurrogate = codePoint >= 0xd800 && codePoint <= 0xdfff;

        if (codePoint < minimumCodePoint || codePoint > 0x10ffff || isSurrogate) {
            return false;
        }
    }

    return true;
}

inline void printHexByte(std::uint8_t byte) {
    std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(byte)
              << std::dec << std::setfill(' ');
}

inline void printBytes(std::span<const std::uint8_t> bytes) {
    std::cout << "Bytes (hex):";

    for (auto byte : bytes) {
        std::cout << ' ';
        printHexByte(byte);
    }

    std::cout << '\n';

    if (!isValidUtf8(bytes)) {
        std::cout << "Text: <invalid UTF-8>\n";

        return;
    }

    std::cout << "Text: \"";

    for (auto byte : bytes) {
        switch (byte) {
        case '\n':
            std::cout << "\\n";
            break;

        case '\r':
            std::cout << "\\r";
            break;

        case '\t':
            std::cout << "\\t";
            break;

        case '"':
        case '\\':
            std::cout << '\\' << static_cast<char>(byte);
            break;

        default:

            if (byte < 32 || byte == 127) {
                std::cout << "\\x";
                printHexByte(byte);
            } else {
                std::cout << static_cast<char>(byte);
            }
        }
    }

    std::cout << "\"\n";
}
}
