// Pruebas unitarias de rr3::core. Sin dependencias externas: un mini-runner.
// Los vectores de Reader se calcularon a mano a partir de los formatos observados en el juego;
// los de hash se calcularon con una implementacion independiente en Python a partir del
// pseudocodigo de HashCString32 (0x00e34ea0), no con el binario original.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "rr3/core/Hash.hpp"
#include "rr3/core/Reader.hpp"

using rr3::core::Reader;
using rr3::core::hashCString32;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

template <std::size_t N>
std::array<std::byte, N> bytes(const unsigned (&v)[N]) {
    std::array<std::byte, N> out{};
    for (std::size_t i = 0; i < N; ++i) out[i] = static_cast<std::byte>(v[i]);
    return out;
}

void readerLittleEndianU32() {
    const unsigned raw[] = {0x78, 0x56, 0x34, 0x12};
    auto buf = bytes(raw);
    Reader r(buf);
    CHECK(r.readU32() == 0x12345678u);
    CHECK(r.remaining() == 0);
}

void readerLengthPrefixedString() {
    const unsigned raw[] = {0x03, 0x00, 0x00, 0x00, 0x52, 0x52, 0x33};
    auto buf = bytes(raw);
    Reader r(buf);
    CHECK(r.readString() == "RR3");
    CHECK(!r.hasRemaining());
}

void readerTruncatedString() {
    const unsigned raw[] = {0x05, 0x00, 0x00, 0x00, 0x41};
    auto buf = bytes(raw);
    Reader r(buf);
    bool threw = false;
    try {
        (void)r.readString();
    } catch (const std::out_of_range&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(r.position() == 0);  // cursor restaurado
}

void readerStringOverLimit() {
    const unsigned raw[] = {0x01, 0x08, 0x00, 0x00, 0x41};  // 0x801 > 0x800
    auto buf = bytes(raw);
    Reader r(buf);
    bool threw = false;
    try {
        (void)r.readString();
    } catch (const std::out_of_range&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(r.position() == 0);
}

void readerBytesDoesNotAdvanceOnFailure() {
    const unsigned raw[] = {0x01, 0x02};
    auto buf = bytes(raw);
    Reader r(buf);
    bool threw = false;
    try {
        (void)r.readBytes(3);
    } catch (const std::out_of_range&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(r.position() == 0);
    CHECK(r.readU8() == 1);
    CHECK(r.readBool());
}

void hashVectors() {
    static_assert(hashCString32("") == 0u);
    CHECK(hashCString32("") == 0x0u);
    CHECK(hashCString32("A") == 0xefe981c0u);
    CHECK(hashCString32("RR3") == 0x20de4f5cu);
    CHECK(hashCString32("Tracks/data/") == 0x86386b2au);
    CHECK(hashCString32("\xc3\xa9") == 0x70ddf722u);  // bytes >= 0x80: extension de signo
}

}  // namespace

int main() {
    readerLittleEndianU32();
    readerLengthPrefixedString();
    readerTruncatedString();
    readerStringOverLimit();
    readerBytesDoesNotAdvanceOnFailure();
    hashVectors();
    if (failures == 0) std::puts("rr3_core tests: OK");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
