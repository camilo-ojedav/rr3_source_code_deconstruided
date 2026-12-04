// Pruebas de ZlibInflater con datos sinteticos: ida y vuelta por decodeShaderFile con la clave real.
#include <zlib.h>

#include <cstdio>

#include "rr3/render/ShaderKey.hpp"
#include "rr3/render/ZlibInflater.hpp"

using namespace rr3::render;

namespace {
int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

struct Log : IShaderLog {
    int n = 0;
    void error(const std::string&) override { ++n; }
    void warning(const std::string&) override { ++n; }
};

std::vector<std::uint8_t> pack(const std::string& text) {
    std::vector<std::uint8_t> z(compressBound(static_cast<uLong>(text.size())) + 4);
    uLongf len = static_cast<uLongf>(z.size() - 4);
    compress(z.data() + 4, &len, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()));
    z.resize(len + 4);
    for (int i = 0; i < 4; ++i) z[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(text.size() >> (8 * i));
    for (std::size_t i = 0; i < z.size(); ++i) z[i] ^= static_cast<std::uint8_t>(kShaderScrambleKey[i % kShaderScrambleKey.size()]);
    return z;
}
}  // namespace

int main() {
    ZlibInflater inf;
    Log log;
    std::string text;
    for (int i = 0; i < 200; ++i) text += "//%feature FOG\nvoid main() {}\n";  // mas largo que la clave, comprimible
    const auto file = pack(text);
    const auto ok = decodeShaderFile(file, kShaderScrambleKey, inf, log);
    CHECK(ok && *ok == text && log.n == 0);

    auto bad = file;
    for (std::size_t i = 10; i < bad.size(); ++i) bad[i] ^= 0x5a;  // datos corruptos: Z_DATA_ERROR (o buffer), nunca un texto
    CHECK(!decodeShaderFile(bad, kShaderScrambleKey, inf, log));

    std::string out;
    struct Store : IShaderFileStore {
        std::vector<std::uint8_t> f;
        std::optional<std::vector<std::uint8_t>> readFile(const std::string&) override { return f; }
    } store;
    store.f = file;
    CHECK(loadFileSource(store, inf, log, kShaderScrambleKey, "x", out) && out == text);

    if (failures == 0) std::printf("rr3_zlib_tests: OK\n");
    return failures == 0 ? 0 : 1;
}
