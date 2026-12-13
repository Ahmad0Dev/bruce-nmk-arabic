#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Compatibility check for the serialized mquickjs 32-bit, version-1 format
// used by this firmware. Read only: never relocate or execute a downloaded file.
// Transport authenticity remains enforced by the App Store HTTPS connection;
// this is a format/compatibility check, not a general JavaScript sandbox.
template <typename Reader> bool appStoreBytecodeCompatible(size_t size, Reader read) {
    constexpr size_t headerSize = 16, functionSize = 40;
    if (size < headerSize + functionSize || size > 1024 * 1024 || (size & 3)) return false;
    auto readLE32 = [](const uint8_t *p) -> uint32_t {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    };
    uint8_t header[headerSize];
    if (!read(0, header, sizeof(header))) return false;
    // mqjs -o writes a deterministic, zero-based heap. 0x8001 is the
    // incompatible 64-bit format; accepting only 1 also rejects future versions.
    if (readLE32(header) != 0x0001acfb || readLE32(header + 4) != 0) return false;
    const size_t heapSize = size - headerSize;
    auto object = [&](uint32_t value, uint32_t tag, size_t minimum, size_t &offset, uint32_t &head) {
        if ((value & 3) != 1) return false;
        offset = value & ~uint32_t(3);
        if (offset > heapSize || minimum > heapSize - offset) return false;
        uint8_t bytes[4];
        if (!read(headerSize + offset, bytes, sizeof(bytes))) return false;
        head = readLE32(bytes);
        return ((head >> 1) & 7) == tag;
    };
    size_t atomOffset, functionOffset, codeOffset;
    uint32_t atomHead, functionHead, codeHead;
    if (!object(readLE32(header + 8), 5, 4, atomOffset, atomHead) ||
        (atomHead >> 4) > (heapSize - atomOffset - 4) / 4) return false;
    if (!object(readLE32(header + 12), 4, functionSize, functionOffset, functionHead)) return false;
    uint8_t codeValue[4];
    if (!read(headerSize + functionOffset + 8, codeValue, sizeof(codeValue)) ||
        !object(readLE32(codeValue), 6, 4, codeOffset, codeHead)) return false;
    const uint32_t codeSize = codeHead >> 4;
    return codeSize > 0 && codeSize <= heapSize - codeOffset - 4;
}

inline bool appStoreBytecodeCompatible(const uint8_t *data, size_t size) {
    return data && appStoreBytecodeCompatible(size, [=](size_t offset, uint8_t *out, size_t count) {
        if (offset > size || count > size - offset) return false;
        memcpy(out, data + offset, count);
        return true;
    });
}
