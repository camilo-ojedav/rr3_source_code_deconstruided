// Pruebas unitarias de rr3::render::TextureGL (reconstruccion de mtTextureGL, 14.0.1).
//
// Las secuencias esperadas de llamadas GL salen de leer el pseudo-C de Ghidra de mtTextureGL (0x1581ef4..0x1588d0c);
// los argumentos numericos son los literales que aparecen alli (0x2800 = MAG_FILTER, 0x2601 = LINEAR...). Son pruebas de que la
// reconstruccion hace lo que dice el pseudo-C, NO de que coincida con el binario en ejecucion (estado TESTED, no VERIFIED).
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "rr3/render/TextureFormats.hpp"
#include "rr3/render/TextureGL.hpp"

using namespace rr3::render;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

using Calls = std::vector<std::string>;

void expectCalls(const char* what, const Calls& got, const Calls& want, int line) {
    if (got == want) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s (linea %d): secuencia distinta\n  obtenida:\n", what, line);
    for (const auto& c : got) std::fprintf(stderr, "    %s\n", c.c_str());
    std::fprintf(stderr, "  esperada:\n");
    for (const auto& c : want) std::fprintf(stderr, "    %s\n", c.c_str());
}
#define EXPECT_CALLS(got, ...) expectCalls(#got, got, Calls{__VA_ARGS__}, __LINE__)

struct Log {
    Calls calls;
    void clear() { calls.clear(); }
};

struct FakeGl : IGlApi {
    Log& log;
    std::uint32_t nextName = 100;
    gl::Enum errorToReturn = gl::kNoError;
    float maxAnisotropy = 16.0f;
    std::vector<std::uint16_t> lastTexImage16;  // copia de los datos de la ultima texImage2D 64x64 RGBA4444
    std::vector<const void*> uploads;            // punteros de datos de cada texImage2D / compressedTexImage2D
    std::vector<int> firstBytes;                 // primer byte de los datos de cada texImage2D (-1 sin datos)
    explicit FakeGl(Log& l) : log(l) {}
    void genTextures(int n, std::uint32_t* names) override {
        log.calls.push_back(fmt("gl.genTextures(%d)", n));
        for (int i = 0; i < n; ++i) names[i] = nextName++;
    }
    void texParameteri(gl::Enum t, gl::Enum p, int v) override {
        log.calls.push_back(fmt("gl.texParameteri(0x%x,0x%x,0x%x)", t, p, static_cast<unsigned>(v)));
    }
    void texParameterf(gl::Enum t, gl::Enum p, float v) override {
        log.calls.push_back(fmt("gl.texParameterf(0x%x,0x%x,%g)", t, p, static_cast<double>(v)));
    }
    void getFloatv(gl::Enum p, float* out) override {
        log.calls.push_back(fmt("gl.getFloatv(0x%x)", p));
        *out = maxAnisotropy;
    }
    void pixelStorei(gl::Enum p, int v) override { log.calls.push_back(fmt("gl.pixelStorei(0x%x,%d)", p, v)); }
    void enable(gl::Enum c) override { log.calls.push_back(fmt("gl.enable(0x%x)", c)); }
    gl::Enum getError() override {
        log.calls.push_back("gl.getError()");
        return errorToReturn;
    }
    void generateMipmap(gl::Enum t) override { log.calls.push_back(fmt("gl.generateMipmap(0x%x)", t)); }
    void bindTexture(gl::Enum t, std::uint32_t n) override { log.calls.push_back(fmt("gl.bindTexture(0x%x,%u)", t, n)); }
    void texImage2D(gl::Enum t, int level, gl::Enum ifmt, int w, int h, int border, gl::Enum f, gl::Enum type,
                    const void* data) override {
        log.calls.push_back(fmt("gl.texImage2D(0x%x,%d,0x%x,%d,%d,%d,0x%x,0x%x,%s)", t, level, ifmt, w, h, border, f, type,
                                data ? "data" : "null"));
        uploads.push_back(data);
        firstBytes.push_back(data ? static_cast<const std::uint8_t*>(data)[0] : -1);
        if (type == gl::kUnsignedShort4444 && w == 64 && h == 64 && data) {
            const auto* p = static_cast<const std::uint16_t*>(data);
            lastTexImage16.assign(p, p + 64 * 64);
        }
    }
    void texSubImage2D(gl::Enum t, int level, int x, int y, int w, int h, gl::Enum f, gl::Enum type,
                       const void* data) override {
        log.calls.push_back(fmt("gl.texSubImage2D(0x%x,%d,%d,%d,%d,%d,0x%x,0x%x,%s)", t, level, x, y, w, h, f, type,
                                data ? "data" : "null"));
    }
    void compressedTexImage2D(gl::Enum t, int level, gl::Enum ifmt, int w, int h, int border, std::uint32_t size,
                              const void* data) override {
        log.calls.push_back(fmt("gl.compressedTexImage2D(0x%x,%d,0x%x,%d,%d,%d,%u,%s)", t, level, ifmt, w, h, border, size,
                                data ? "data" : "null"));
        uploads.push_back(data);
    }
    void compressedTexSubImage2D(gl::Enum t, int level, int x, int y, int w, int h, gl::Enum f, std::uint32_t size,
                                 const void* data) override {
        log.calls.push_back(fmt("gl.compressedTexSubImage2D(0x%x,%d,%d,%d,%d,%d,0x%x,%u,%s)", t, level, x, y, w, h, f, size,
                                data ? "data" : "null"));
    }
};

struct FakeRender : IRenderBackend {
    Log& log;
    bool trilinear = false;
    explicit FakeRender(Log& l) : log(l) {}
    void bindTexture(TextureTarget t, std::uint32_t n) override {
        log.calls.push_back(fmt("R.bind(%u,%u)", static_cast<unsigned>(t), n));
    }
    void assignTexture(TextureTarget t, std::uint32_t n) override {
        log.calls.push_back(fmt("R.assign(%u,%u)", static_cast<unsigned>(t), n));
    }
    void deleteTextures(int n, const std::uint32_t* names) override {
        log.calls.push_back(fmt("R.delete(%d,%u)", n, names[0]));
    }
    bool shouldUseTrilinearFiltering() const override { return trilinear; }
    void selectTextureUnit(int u) override { log.calls.push_back(fmt("R.unit(%d)", u)); }
    void checkErrors(const char* w) override { log.calls.push_back(fmt("R.checkErrors(%s)", w)); }
};

constexpr std::uint32_t kFmtRgba = 1;
constexpr std::uint32_t kFmtCompressed = 50;
constexpr std::uint32_t kFmtUnsupported = 999;

struct FakeFormats : IFormatInfo {
    bool isSupported(std::uint32_t f) const override { return f != kFmtUnsupported; }
    bool isCompressed(std::uint32_t f) const override { return f == kFmtCompressed; }
    gl::Enum glInternalFormat(std::uint32_t) const override { return gl::kRgba; }
    gl::Enum glDataFormat(std::uint32_t) const override { return gl::kRgba; }
    gl::Enum glDataType(std::uint32_t) const override { return gl::kUnsignedByte; }
    std::uint32_t totalByteSize(std::uint32_t, int w, int h, int levels, int faces) const override {
        std::uint32_t total = 0;
        for (int i = 0; i < levels; ++i) {
            total += static_cast<std::uint32_t>(w) * static_cast<std::uint32_t>(h) * 4u * static_cast<std::uint32_t>(faces);
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
        return total;
    }
    std::uint32_t levelByteSize(std::uint32_t, int w, int h) const override {
        return static_cast<std::uint32_t>(w) * static_cast<std::uint32_t>(h) * 4u;
    }
};

struct FakeTga : ITgaDecoder {
    int w = 4, h = 4, channels = 4;
    bool ok = true;
    bool decode(const std::uint8_t*, std::uint32_t, std::uint8_t** pixels, int* ow, int* oh, int* oc) override {
        if (!ok) return false;
        *pixels = new std::uint8_t[static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * static_cast<std::size_t>(channels)]();
        *ow = w;
        *oh = h;
        *oc = channels;
        return true;
    }
};

struct FakeMessages : IMessageSink {
    std::vector<std::string> errors;
    void error(const std::string& loc, const std::string& text) override { errors.push_back(loc + " | " + text); }
};

struct FakeTextureLog : ITextureLog {
    Log& log;
    explicit FakeTextureLog(Log& l) : log(l) {}
    void printWarning(const std::string& t) override { log.calls.push_back("printWarning(" + t + ")"); }
};

// Descompresor PVRTC falso: apunta los argumentos y rellena la salida con 0x5a.
struct FakePvrtc : IPvrtcDecoder {
    Log& log;
    std::vector<const std::uint8_t*> inputs;
    std::vector<std::uint8_t*> outputs;
    bool writeOnlyFirst = false;  // para ver que el buffer se reutiliza sin limpiarlo
    explicit FakePvrtc(Log& l) : log(l) {}
    void decompress(const std::uint8_t* data, bool twoBit, int w, int h, bool tiles, std::uint8_t* out) override {
        log.calls.push_back(fmt("pvrtc(%d,%d,%d,%d)", twoBit ? 1 : 0, w, h, tiles ? 1 : 0));
        inputs.push_back(data);
        outputs.push_back(out);
        if (writeOnlyFirst && outputs.size() > 1) return;
        for (int i = 0; i < w * h * 4; ++i) out[i] = 0x5a;
    }
};

struct Fixture {
    Log log;
    FakeGl gl{log};
    FakeRender render{log};
    RenderCaps caps;
    FakeFormats formats;
    TextureFormatInfo realFormats{caps};  // las consultas reales de mtGLWrapper
    bool useRealFormats = false;
    FakeTga tga;
    FakeMessages messages;
    TextureGlobals globals;
    VolatileManager manager;
    FakeTextureLog texLog{log};
    FakePvrtc pvrtc{log};
    TextureServices services() {
        const IFormatInfo& f = useRealFormats ? static_cast<const IFormatInfo&>(realFormats) : static_cast<const IFormatInfo&>(formats);
        return TextureServices{gl, render, caps, f, &tga, messages, globals, manager, &texLog, &pvrtc};
    }
};

// ------------------------------------------------------------------------------------------------ utilidades puras

void fileKindDetection() {
    CHECK(detectTextureFileKind("car.pvr") == TextureFileKind::Pvr);
    CHECK(detectTextureFileKind("car.PVR") == TextureFileKind::Pvr);
    CHECK(detectTextureFileKind("a/b.pvr.z") == TextureFileKind::Pvr);          // subcadena, no solo sufijo
    CHECK(detectTextureFileKind("tex.dds") == TextureFileKind::Dds);
    CHECK(detectTextureFileKind("tex.DDS") == TextureFileKind::Dds);
    CHECK(detectTextureFileKind("tex.dxt.dds.z") == TextureFileKind::Dds);
    CHECK(detectTextureFileKind("icon.tga") == TextureFileKind::Tga);
    CHECK(detectTextureFileKind("icon.TGA") == TextureFileKind::Tga);
    CHECK(detectTextureFileKind("icon.png") == TextureFileKind::Other);
    CHECK(detectTextureFileKind("abc") == TextureFileKind::Other);              // menos de 4 caracteres
    CHECK(detectTextureFileKind("x.dds.pvr") == TextureFileKind::Pvr);          // .pvr se busca antes que .dds
}

void powerOfTwoHelpers() {
    CHECK(isPowerOfTwo(1) && isPowerOfTwo(2) && isPowerOfTwo(64) && isPowerOfTwo(4096));
    CHECK(!isPowerOfTwo(3) && !isPowerOfTwo(100) && !isPowerOfTwo(65));
    CHECK(isPowerOfTwo(0));  // (0 & (0-1)) == 0: el original lo cuenta como potencia de dos
    CHECK(roundUpToPowerOfTwo(100) == 128);
    CHECK(roundUpToPowerOfTwo(64) == 64);
    CHECK(roundUpToPowerOfTwo(65) == 128);
    CHECK(roundUpToPowerOfTwo(1) == 1);
    CHECK(roundUpToPowerOfTwo(50) == 64);
}

void mipLevelIndex() {
    CHECK(maxMipLevelIndex(64, 64) == 6);
    CHECK(maxMipLevelIndex(100, 50) == 6);
    CHECK(maxMipLevelIndex(8, 8) == 3);
    CHECK(maxMipLevelIndex(4, 4) == 2);
    CHECK(maxMipLevelIndex(5, 5) == 2);
    CHECK(maxMipLevelIndex(3, 3) == 1);
    CHECK(maxMipLevelIndex(2, 1) == 1);
    CHECK(maxMipLevelIndex(1, 1) == 0);
    CHECK(maxMipLevelIndex(0, 0) == 0);
}

void mipSkipSelection() {
    TextureGlobals g;
    g.defaultMipSkip = 2;
    CHECK(selectMipSkip(-1, g, false) == 2);
    CHECK(selectMipSkip(0, g, false) == 0);  // 0 del recurso gana al global: la condicion es >= 0
    CHECK(selectMipSkip(3, g, false) == 3);
    CHECK(selectMipSkip(3, g, true) == 1);   // el bit 0x80 fuerza 1
}

// ------------------------------------------------------------------------------------------------ muestreo

void nearestFilter() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 0);
    f.log.clear();
    t.setNearestFilter();
    EXPECT_CALLS(f.log.calls,
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2800,0x2600)", "gl.texParameteri(0xde1,0x2801,0x2600)",
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)");
    CHECK(!t.linearFilter());
    CHECK(t.repeat());
}

void linearFilterWithoutMips() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 0);  // maxMipLevel = 0 -> MIN = LINEAR aunque se pidan mipmaps
    f.log.clear();
    t.setLinearFilter(true);
    EXPECT_CALLS(f.log.calls,
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2601)",
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)");
    CHECK(t.linearFilter());
}

void linearFilterMipmapsBilinearAndTrilinear() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 6);
    f.log.clear();
    t.setLinearFilter(true);  // sin trilineal: LINEAR_MIPMAP_NEAREST (0x2701)
    CHECK(f.log.calls.size() >= 3 && f.log.calls[2] == "gl.texParameteri(0xde1,0x2801,0x2701)");
    f.log.clear();
    f.render.trilinear = true;
    t.setLinearFilter(true);  // trilineal: LINEAR_MIPMAP_LINEAR (0x2703)
    CHECK(f.log.calls.size() >= 3 && f.log.calls[2] == "gl.texParameteri(0xde1,0x2801,0x2703)");
    f.log.clear();
    t.setLinearFilter(false);  // sin mipmaps pedidos: LINEAR
    CHECK(f.log.calls.size() >= 3 && f.log.calls[2] == "gl.texParameteri(0xde1,0x2801,0x2601)");
}

void linearFilterAnisotropy() {
    Fixture f;
    f.globals.anisotropyEnabled = true;
    f.caps.anisotropicFiltering = true;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 6);
    f.log.clear();
    t.setLinearFilter(true);
    // 0x84ff (MAX_TEXTURE_MAX_ANISOTROPY) se lee y se aplica con 0x84fe (TEXTURE_MAX_ANISOTROPY)
    EXPECT_CALLS(f.log.calls,
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2701)",
                 "gl.getFloatv(0x84ff)", "gl.texParameterf(0xde1,0x84fe,16)",
                 "R.bind(0,7)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)");
    f.log.clear();
    f.caps.anisotropicFiltering = false;  // sin soporte: no se consulta
    t.setLinearFilter(true);
    for (const auto& c : f.log.calls) CHECK(c.find("getFloatv") == std::string::npos);
}

void repeatNeedsPowerOfTwo() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(100, 50, 100, 50, 7, 0);  // almacenamiento no potencia de dos
    f.log.clear();
    t.setRepeat();
    EXPECT_CALLS(f.log.calls, "R.bind(0,7)", "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)");
    CHECK(t.repeat());  // la bandera queda a 1 aunque se aplique CLAMP
    f.log.clear();
    t.setClamp();
    EXPECT_CALLS(f.log.calls, "R.bind(0,7)", "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)");
    CHECK(!t.repeat());
}

void noContextSkipsGl() {
    Fixture f;
    f.globals.contextKind = 0;
    TextureGL t(f.services());
    t.setLinearFilter(true);
    t.setNearestFilter();
    t.setRepeat();
    t.setClamp();
    CHECK(f.log.calls.empty());
    CHECK(!t.linearFilter() && !t.repeat());  // las banderas si cambian (Clamp deja repeat=false)
    CHECK(!t.createFromData(8, 8, kFmtRgba, kFmtRgba, nullptr, 0));
    CHECK(t.loadFromDataTga(nullptr, 0));  // sin contexto devuelve verdadero sin hacer nada
}

void maxLevelNeedsGles3() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 0);
    f.log.clear();
    t.setTextureMipmapMaxLevel(3);  // maxMipLevel == 0: no hace nada
    CHECK(f.log.calls.empty());
    t.adopt(64, 64, 64, 64, 7, 6);
    f.log.clear();
    f.caps.glMajorVersion = 2;
    t.setTextureMipmapMaxLevel(3);  // ES 2: se enlaza pero no existe GL_TEXTURE_MAX_LEVEL
    EXPECT_CALLS(f.log.calls, "R.bind(0,7)");
    f.log.clear();
    f.caps.glMajorVersion = 3;
    t.setTextureMipmapMaxLevel(3);
    EXPECT_CALLS(f.log.calls, "R.bind(0,7)", "gl.texParameteri(0xde1,0x813d,0x3)");
}

void setAsCurrent() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(8, 8, 8, 8, 9, 0);
    f.log.clear();
    CHECK(t.setAsCurrent());
    EXPECT_CALLS(f.log.calls, "R.assign(0,9)");
}

// ------------------------------------------------------------------------------------------------ creacion

void createEmpty2dAutoMips() {
    Fixture f;
    TextureGL t(f.services());
    CHECK(t.createEmpty(64, 64, kFmtRgba, false, -1));
    CHECK(t.maxMipLevel() == 6);
    CHECK(t.faces() == 1 && !t.isCube() && t.glTarget() == gl::kTexture2D);
    int images = 0;
    int level = 0;
    int size = 64;
    for (const auto& c : f.log.calls) {
        if (c.rfind("gl.texImage2D", 0) == 0) {
            CHECK(c == fmt("gl.texImage2D(0xde1,%d,0x1908,%d,%d,0,0x1908,0x1401,null)", level, size, size));
            ++images;
            ++level;
            size = size > 1 ? size / 2 : 1;
        }
    }
    CHECK(images == 7);  // niveles 0..6 (el indice maximo es inclusivo)
    CHECK(f.log.calls[0] == "gl.genTextures(32)");  // primera reserva de la reserva de nombres
    CHECK(t.glName() == 100);
    // 64*64*4*(1+1/4+...) con la regla de recorte del fake: suma de los 7 niveles
    CHECK(t.dataBytes() == 64 * 64 * 4 + 32 * 32 * 4 + 16 * 16 * 4 + 8 * 8 * 4 + 4 * 4 * 4 + 2 * 2 * 4 + 1 * 1 * 4);
    CHECK(f.globals.totalDataBytes == t.dataBytes());
}

void createEmptyFilterAndClampOrder() {
    Fixture f;
    TextureGL t(f.services());
    CHECK(t.createEmpty(16, 16, kFmtRgba, false, 0));
    // despues de reservar el nombre: enlazar, filtro lineal con mipmaps (que acaba en setRepeat) y luego CLAMP
    Calls expectedPrefix = {"gl.genTextures(32)", "R.bind(0,100)",
                            "R.bind(0,100)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2601)",
                            "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)",
                            "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)"};
    CHECK(f.log.calls.size() > expectedPrefix.size());
    for (std::size_t i = 0; i < expectedPrefix.size() && i < f.log.calls.size(); ++i) CHECK(f.log.calls[i] == expectedPrefix[i]);
    CHECK(!t.repeat());  // CLAMP gana al final
    CHECK(t.maxMipLevel() == 0);
}

void createEmptyCube() {
    Fixture f;
    TextureGL t(f.services());
    CHECK(t.createEmpty(16, 16, kFmtRgba, true, 1));
    CHECK(t.isCube() && t.faces() == 6 && t.glTarget() == gl::kTextureCubeMap && t.target() == TextureTarget::CubeMap);
    std::vector<unsigned> targets;
    for (const auto& c : f.log.calls) {
        if (c.rfind("gl.texImage2D(", 0) == 0) {
            unsigned tg = 0;
            int lv = 0;
            std::sscanf(c.c_str(), "gl.texImage2D(0x%x,%d", &tg, &lv);
            targets.push_back(tg);
        }
    }
    CHECK(targets.size() == 12);  // 2 niveles (0 y 1, el indice maximo es 1) x 6 caras
    for (std::size_t i = 0; i < targets.size(); ++i) CHECK(targets[i] == 0x8515u + i % 6);
    CHECK(t.dataBytes() == (16 * 16 * 4 + 8 * 8 * 4) * 6);
}

void createEmptyRejects() {
    {
        Fixture f;
        TextureGL t(f.services());
        CHECK(!t.createEmpty(8, 8, kFmtUnsupported, false, 0));
        CHECK(f.log.calls.empty());
    }
    {
        Fixture f;
        f.caps.glMajorVersion = 2;  // sin ES 3: los mipmaps exigen potencia de dos
        TextureGL t(f.services());
        CHECK(!t.createEmpty(100, 50, kFmtRgba, false, -1));
        CHECK(f.messages.errors.size() == 1);
        CHECK(f.messages.errors[0] == "mtTextureGL.cpp:309 | Mipmapped texture must have power-of-two dimensions!");
        CHECK(f.log.calls.empty());
        CHECK(t.createEmpty(100, 50, kFmtRgba, false, 0));  // sin mipmaps si vale
    }
    {
        Fixture f;
        f.caps.glMajorVersion = 3;  // con ES 3 no hay restriccion
        TextureGL t(f.services());
        CHECK(t.createEmpty(100, 50, kFmtRgba, false, -1));
        CHECK(f.messages.errors.empty());
        CHECK(t.maxMipLevel() == 6);
    }
}

void namePool() {
    Fixture f;
    TextureGL a(f.services());
    // 33 reservas -> dos llamadas a genTextures(32)
    std::vector<std::uint32_t> names;
    for (int i = 0; i < 33; ++i) {
        TextureGL t(f.services());
        CHECK(t.createEmpty(2, 2, kFmtRgba, false, 0));
        names.push_back(t.glName());
        f.manager.invalidateAllObjects();  // contexto perdido: no se borra al destruir
    }
    int gens = 0;
    for (const auto& c : f.log.calls) gens += c == "gl.genTextures(32)";
    CHECK(gens == 2);
    CHECK(names[0] == 100 && names[31] == 131 && names[32] == 132);
    (void)a;
}

void createFromDataPlain() {
    Fixture f;
    TextureGL t(f.services());
    unsigned char px[8 * 4 * 4] = {};
    CHECK(t.createFromData(8, 4, kFmtRgba, kFmtRgba, px, sizeof(px)));
    EXPECT_CALLS(f.log.calls,
                 "gl.genTextures(32)", "R.unit(0)", "gl.enable(0xde1)", "R.bind(0,100)",
                 "gl.texParameteri(0xde1,0x2801,0x2601)", "gl.texParameteri(0xde1,0x2800,0x2601)",
                 "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)",
                 "gl.pixelStorei(0xcf5,1)", "gl.texImage2D(0xde1,0,0x1908,8,4,0,0x1908,0x1401,data)");
    CHECK(t.width() == 8 && t.height() == 4 && t.storageWidth() == 8 && t.maxMipLevel() == 0);
    CHECK(t.dataBytes() == 8 * 4 * 4);
}

void createFromDataEnableOnlyForSomeContexts() {
    for (int kind : {2, 4}) {
        Fixture f;
        f.globals.contextKind = kind;
        TextureGL t(f.services());
        unsigned char px[4 * 4 * 4] = {};
        CHECK(t.createFromData(4, 4, kFmtRgba, kFmtRgba, px, sizeof(px)));
        for (const auto& c : f.log.calls) CHECK(c.find("gl.enable") == std::string::npos);
    }
}

void createFromDataNpotScaling() {
    Fixture f;
    f.caps.npotSupported = false;
    f.caps.glMajorVersion = 1;
    TextureGL t(f.services());
    unsigned char px[100 * 50 * 4] = {};
    CHECK(t.createFromData(100, 50, kFmtRgba, kFmtRgba, px, sizeof(px)));
    CHECK(t.storageWidth() == 128 && t.storageHeight() == 64);
    CHECK(t.width() == 100 && t.height() == 50);
    // se reserva 128x64 vacia y se sube 100x50 con texSubImage2D
    bool sawAlloc = false, sawSub = false;
    for (const auto& c : f.log.calls) {
        sawAlloc |= c == "gl.texImage2D(0xde1,0,0x1908,128,64,0,0x1908,0x1401,null)";
        sawSub |= c == "gl.texSubImage2D(0xde1,0,0,0,100,50,0x1908,0x1401,data)";
    }
    CHECK(sawAlloc && sawSub);
    CHECK(t.dataBytes() == 128 * 64 * 4);
}

void createFromDataRejects() {
    {
        Fixture f;
        TextureGL t(f.services());
        unsigned char px[16] = {};
        CHECK(!t.createFromData(8, 8, kFmtRgba, kFmtRgba, px, sizeof(px)));  // faltan datos
        CHECK(f.messages.errors.size() == 1);
        CHECK(f.messages.errors[0] ==
              "mtTextureGL.cpp:858 | mtTextureGL::createFromData: user data not large enough for given format and texture size!");
        CHECK(f.log.calls.empty());
    }
    {
        Fixture f;
        f.caps.npotSupported = false;
        f.caps.glMajorVersion = 1;
        TextureGL t(f.services());
        unsigned char px[100 * 50 * 4] = {};
        CHECK(!t.createFromData(100, 50, kFmtCompressed, kFmtRgba, px, sizeof(px)));
        CHECK(f.messages.errors.size() == 1);
        CHECK(f.messages.errors[0] == "mtTextureGL.cpp:912 | Can't scale compressed data to power-of-two!");
    }
    {
        Fixture f;
        TextureGL t(f.services());
        CHECK(!t.createFromData(8, 8, kFmtUnsupported, kFmtRgba, nullptr, 0));
        CHECK(!t.createFromData(8, 8, kFmtRgba, kFmtUnsupported, nullptr, 0));
    }
}

void createFromDataCompressed() {
    Fixture f;
    TextureGL t(f.services());
    unsigned char px[64 * 4] = {};
    CHECK(t.createFromData(8, 8, kFmtCompressed, kFmtRgba, px, sizeof(px)));
    bool sawCompressed = false;
    for (const auto& c : f.log.calls) sawCompressed |= c == "gl.compressedTexImage2D(0xde1,0,0x1908,8,8,0,256,data)";
    CHECK(sawCompressed);
}

void updateFromData() {
    Fixture f;
    TextureGL t(f.services());
    CHECK(t.createEmpty(16, 16, kFmtRgba, false, -1));  // maxMipLevel = 4
    f.log.clear();
    unsigned char px[8 * 8 * 4] = {};
    CHECK(t.updateFromData(kFmtRgba, px, sizeof(px), 1));  // nivel 1 = 8x8
    EXPECT_CALLS(f.log.calls, "R.unit(0)", "R.bind(0,100)", "gl.pixelStorei(0xcf5,1)",
                 "gl.texSubImage2D(0xde1,1,0,0,8,8,0x1908,0x1401,data)", "R.checkErrors(mtTextureGL::updateFromData)");
    f.log.clear();
    CHECK(!t.updateFromData(kFmtRgba, px, sizeof(px), 5));  // por encima del ultimo nivel: falla sin mensaje
    CHECK(f.log.calls.empty() && f.messages.errors.empty());
    CHECK(!t.updateFromData(kFmtRgba, px, 100, 1));         // datos insuficientes: mensaje
    CHECK(f.messages.errors.size() == 1);
    CHECK(f.messages.errors[0] ==
          "mtTextureGL.cpp:983 | mtTextureGL::updateFromData: user data not large enough for given format and mip level!");
    CHECK(!t.updateFromData(kFmtUnsupported, px, sizeof(px), 0));
    // nivel cuyo ancho se agota: 16 >> 4 = 1
    f.log.clear();
    unsigned char one[4] = {};
    CHECK(t.updateFromData(kFmtRgba, one, sizeof(one), 4));
    CHECK(f.log.calls.size() > 3 && f.log.calls[3] == "gl.texSubImage2D(0xde1,4,0,0,1,1,0x1908,0x1401,data)");
}

void updateFromDataRefusesCubeAndNoName() {
    Fixture f;
    TextureGL cube(f.services());
    CHECK(cube.createEmpty(8, 8, kFmtRgba, true, 0));
    unsigned char px[8 * 8 * 4] = {};
    CHECK(!cube.updateFromData(kFmtRgba, px, sizeof(px), 0));
    TextureGL empty(f.services());
    CHECK(!empty.updateFromData(kFmtRgba, px, sizeof(px), 0));  // glName == 0
}

void generateMipmaps() {
    Fixture f;
    TextureGL t(f.services());
    t.adopt(64, 64, 64, 64, 7, 0);
    f.log.clear();
    CHECK(t.generateMipmaps());
    EXPECT_CALLS(f.log.calls, "R.bind(0,7)", "gl.getError()", "gl.generateMipmap(0xde1)", "gl.getError()");
    CHECK(t.maxMipLevel() == 7);  // bit_width(64): distinto de createEmpty, que guarda 6 (observado en el original)
    f.gl.errorToReturn = 0x502;
    t.adopt(64, 64, 64, 64, 7, 3);
    CHECK(!t.generateMipmaps());
    CHECK(t.maxMipLevel() == 3);  // si hay error no se toca
}

void tgaLoad() {
    Fixture f;
    TextureGL t(f.services());
    std::uint8_t data[4] = {1, 2, 3, 4};
    f.tga.w = 4;
    f.tga.h = 4;
    f.tga.channels = 4;
    CHECK(t.loadFromDataTga(data, sizeof(data)));
    CHECK(t.format() == 1 && t.faces() == 1 && t.maxMipLevel() == 0);
    bool sawImage = false;
    for (const auto& c : f.log.calls) sawImage |= c == "gl.texImage2D(0xde1,0,0x1908,4,4,0,0x1908,0x1401,data)";
    CHECK(sawImage);
    CHECK(f.log.calls.back() == "R.bind(0,0)");
    CHECK(f.log.calls[f.log.calls.size() - 2] == "gl.bindTexture(0xde1,0)");
    CHECK(t.repeat());  // 4x4 es potencia de dos: no se llama a setClamp

    Fixture g;
    TextureGL u(g.services());
    g.tga.w = 3;
    g.tga.h = 5;
    g.tga.channels = 3;
    CHECK(u.loadFromDataTga(data, sizeof(data)));
    CHECK(u.format() == 2);
    CHECK(!u.repeat());  // no potencia de dos: setClamp
    bool sawRgb = false;
    for (const auto& c : g.log.calls) sawRgb |= c == "gl.texImage2D(0xde1,0,0x1907,3,5,0,0x1907,0x1401,data)";
    CHECK(sawRgb);
    // el original no guarda el tamano en este camino
    CHECK(u.width() == 100 && u.height() == 100);

    Fixture h;
    TextureGL v(h.services());
    h.tga.ok = false;
    CHECK(!v.loadFromDataTga(data, sizeof(data)));
    CHECK(!v.loadFromDataTga(nullptr, 4));
    CHECK(!v.loadFromDataTga(data, 0));
}

void checkerboard() {
    Fixture f;
    TextureGL a(f.services());
    a.makeCheckerboard();
    CHECK(a.isErrorTexture() && a.width() == 64 && a.storageHeight() == 64);
    CHECK(f.globals.errorTextureName == static_cast<int>(a.glName()));
    CHECK(f.gl.lastTexImage16.size() == 64u * 64u);
    const auto px = [&](int x, int y) { return f.gl.lastTexImage16[static_cast<std::size_t>(y) * 64 + static_cast<std::size_t>(x)]; };
    CHECK(px(0, 0) == 0x000F);   // fila 0-7, primer cuadro: negro opaco
    CHECK(px(8, 0) == 0xF0FF);   // segundo cuadro: magenta opaco
    CHECK(px(7, 7) == 0x000F && px(8, 7) == 0xF0FF);
    CHECK(px(0, 8) == 0xF0FF);   // bloque de filas siguiente: invertido
    CHECK(px(8, 8) == 0x000F);
    CHECK(px(63, 63) == 0x000F);
    int magenta = 0;
    for (auto p : f.gl.lastTexImage16) magenta += p == 0xF0FF;
    CHECK(magenta == 64 * 64 / 2);

    f.log.clear();
    TextureGL b(f.services());  // la segunda reutiliza la textura compartida: sin llamadas a GL
    b.makeCheckerboard();
    CHECK(b.glName() == a.glName() && b.isErrorTexture());
    CHECK(f.log.calls.empty());
}

void loadErrorUsesCheckerboard() {
    Fixture f;
    TextureGL t(f.services());
    CHECK(!t.loadError(false));
    CHECK(!t.isErrorTexture());
    CHECK(t.loadError(true));
    CHECK(t.isErrorTexture());
}

// ------------------------------------------------------------------------------------------------ liberacion

void unloadRules() {
    {   // caso normal: se borra y se descuentan los bytes
        Fixture f;
        TextureGL t(f.services());
        CHECK(t.createEmpty(8, 8, kFmtRgba, false, 0));
        CHECK(f.globals.totalDataBytes == 8 * 8 * 4);
        f.log.clear();
        t.unload();
        EXPECT_CALLS(f.log.calls, "R.delete(1,100)");
        CHECK(t.glName() == 0 && t.dataBytes() == 0 && f.globals.totalDataBytes == 0);
    }
    {   // textura de error compartida: no se borra
        Fixture f;
        TextureGL t(f.services());
        t.makeCheckerboard();
        f.log.clear();
        t.unload();
        CHECK(f.log.calls.empty());
        CHECK(!t.isErrorTexture() && t.glName() == 0);
    }
    {   // la bandera "es textura de error" protege por si sola, aunque el nombre global ya no coincida
        Fixture f;
        TextureGL t(f.services());
        t.makeCheckerboard();
        f.globals.errorTextureName = 12345;
        f.log.clear();
        t.unload();
        CHECK(f.log.calls.empty());
    }
    {   // sin contexto: no se borra
        Fixture f;
        TextureGL t(f.services());
        t.adopt(8, 8, 8, 8, 5, 0);
        f.log.clear();
        f.globals.contextKind = 0;
        t.unload();
        CHECK(f.log.calls.empty());
    }
    {   // contexto perdido (el gestor apago el bit 31 de la palabra volatil): el nombre ya no existe y no se borra
        Fixture f;
        TextureGL t(f.services());
        t.adopt(8, 8, 8, 8, 5, 0);
        f.manager.invalidateAllObjects();
        CHECK(static_cast<std::int32_t>(t.volatileObject().word()) >= 0);
        f.log.clear();
        t.unload();
        CHECK(f.log.calls.empty());
    }
    {   // el destructor aplica la misma regla
        Fixture f;
        {
            TextureGL t(f.services());
            t.adopt(8, 8, 8, 8, 5, 0);
            f.log.clear();
        }
        EXPECT_CALLS(f.log.calls, "R.delete(1,5)");
    }
}

// ------------------------------------------------------------------------------------------------ objeto volatil

struct CountingHandler : VolatileHandler {
    int calls = 0;
    void handleVolatile() override { ++calls; }
};

// El constructor registra la textura en el gestor con su handler; el destructor la da de baja.
void volatileRegistration() {
    Fixture f;
    CountingHandler h;
    {
        TextureGL t(f.services(), &h);
        CHECK(f.manager.objectCount() == 1);
        CHECK(t.volatileObject().handler() == &h && t.volatileObject().isValid() && t.volatileObject().index() == 0);
        TextureGL u(f.services());
        CHECK(f.manager.objectCount() == 2 && u.volatileObject().handler() == nullptr && u.volatileObject().index() == 1);
        f.manager.invalidateAllObjects();  // la version GL siempre se invalida
        CHECK(!t.volatileObject().isValid() && !u.volatileObject().isValid());
        f.manager.handleAllObjects();
        CHECK(h.calls == 1);
    }
    CHECK(f.manager.objectCount() == 0);
    CHECK(f.log.calls.empty());  // construir y destruir sin nombre GL no toca GL
}

// ------------------------------------------------------------------------------------------------ LoadFromData (PVR / DDS)

using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
}
void appendBlocks(Bytes& b, const std::vector<std::uint32_t>& sizes) {
    for (std::size_t k = 0; k < sizes.size(); ++k) b.insert(b.end(), sizes[k], static_cast<std::uint8_t>(k + 1));
}
std::uint32_t cc(const char* s) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) | static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 8 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 16 | static_cast<std::uint32_t>(static_cast<unsigned char>(s[3])) << 24;
}
// "DDS " + cabecera de 124 bytes; masks = RGBA8 con alfa si pfFlags tiene 0x41
Bytes ddsFile(std::uint32_t w, std::uint32_t h, std::uint32_t mips, std::uint32_t pfFlags, std::uint32_t fourCC, std::uint32_t caps2 = 0) {
    Bytes b(0x80, 0);
    put32(b, 0x00, 0x20534444);
    put32(b, 0x04, 124);
    put32(b, 0x0c, h);
    put32(b, 0x10, w);
    put32(b, 0x1c, mips);
    put32(b, 0x50, pfFlags);
    put32(b, 0x54, fourCC);
    put32(b, 0x5c, 0xff000000u);
    put32(b, 0x60, 0xff0000u);
    put32(b, 0x64, 0xff00u);
    put32(b, 0x68, 0xffu);
    put32(b, 0x70, caps2);
    return b;
}
Bytes pvr3File(std::uint32_t w, std::uint32_t h, std::uint32_t mips, std::uint32_t faces, std::uint32_t fmtLow, std::uint32_t fmtHigh) {
    Bytes b(0x34, 0);
    put32(b, 0x00, 0x03525650);
    put32(b, 0x08, fmtLow);
    put32(b, 0x0c, fmtHigh);
    put32(b, 0x18, h);
    put32(b, 0x1c, w);
    put32(b, 0x24, 1);
    put32(b, 0x28, faces);
    put32(b, 0x2c, mips);
    return b;
}
Bytes pvrLegacyFile(std::uint32_t w, std::uint32_t h, std::uint32_t mipsMinus1, std::uint32_t flags) {
    Bytes b(0x34, 0);
    put32(b, 0x00, 0x34);
    put32(b, 0x04, h);
    put32(b, 0x08, w);
    put32(b, 0x0c, mipsMinus1);
    put32(b, 0x10, flags);
    return b;
}
const std::uint32_t kRgbaChans = cc("rgba");
constexpr std::uint32_t kBits8888 = 0x08080808u;
std::uint32_t sz(const Bytes& b) { return static_cast<std::uint32_t>(b.size()); }

void loadFromDataNoContextAndHeaderErrors() {
    {
        Fixture f;
        f.globals.contextKind = 0;
        TextureGL t(f.services());
        CHECK(t.loadFromData(TextureDataFormat::Dds, nullptr, 0, 0));  // sin contexto se da por bueno
        CHECK(f.log.calls.empty() && f.messages.errors.empty());
    }
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        CHECK(!t.loadFromData(TextureDataFormat::Dds, nullptr, 10, 0));
        Bytes b = ddsFile(4, 4, 1, 0x41, 0);
        b[0] = 'X';
        CHECK(!t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.messages.errors.size() == 1 && f.messages.errors[0] == "mtTextureReader.cpp:150 | DDS data doesn't start with required magic word!");
        CHECK(f.log.calls.empty() && t.glName() == 0);
    }
}

// DDS RGBA8 2D con dos niveles y los formatos reales: filtro lineal con mipmaps, MAX_LEVEL = 3 y una subida por nivel.
void loadFromDataDdsPlain() {
    Fixture f;
    f.useRealFormats = true;
    TextureGL t(f.services());
    Bytes b = ddsFile(4, 4, 2, 0x41, 0);
    appendBlocks(b, {64, 16});
    CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
    EXPECT_CALLS(f.log.calls, "gl.pixelStorei(0xcf5,1)", "gl.genTextures(32)", "R.bind(0,100)",
                 "R.bind(0,100)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2701)",
                 "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)",
                 "R.bind(0,100)", "gl.texParameteri(0xde1,0x813d,0x3)",
                 "gl.texImage2D(0xde1,0,0x1908,4,4,0,0x1908,0x1401,data)", "gl.texImage2D(0xde1,1,0x1908,2,2,0,0x1908,0x1401,data)");
    CHECK(f.gl.uploads.size() == 2 && f.gl.uploads[0] == b.data() + 0x80 && f.gl.uploads[1] == b.data() + 0x80 + 64);
    CHECK(t.width() == 4 && t.height() == 4 && t.storageWidth() == 4 && t.storageHeight() == 4);
    CHECK(t.maxMipLevel() == 1 && t.format() == 1 && !t.isCube() && t.faces() == 1 && t.mipSkip() == 0);
    CHECK(t.target() == TextureTarget::Texture2D && t.glTarget() == gl::kTexture2D && !t.isErrorTexture());
    CHECK(t.dataBytes() == 80 && f.globals.totalDataBytes == 80);
    CHECK(f.messages.errors.empty());
}

// Solo los PVR (tipo < 2) que no son potencia de dos en algun lado fuerzan CLAMP; los DDS no.
void loadFromDataPvrNpotClamp() {
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = pvrLegacyFile(6, 4, 0, 0x12);
        appendBlocks(b, {96});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        EXPECT_CALLS(f.log.calls, "gl.pixelStorei(0xcf5,1)", "gl.genTextures(32)", "R.bind(0,100)",
                     "R.bind(0,100)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2601)",
                     "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)",
                     "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x812f)", "gl.texParameteri(0xde1,0x2803,0x812f)",
                     "gl.texImage2D(0xde1,0,0x1908,6,4,0,0x1908,0x1401,data)");
        CHECK(!t.repeat() && f.gl.uploads[0] == b.data() + 0x34 && t.dataBytes() == 96);
    }
    const struct { TextureDataFormat kind; std::uint32_t w, h; bool clamp; } cases[] = {
        {TextureDataFormat::PvrLegacy, 4, 6, true}, {TextureDataFormat::PvrLegacy, 6, 4, true}, {TextureDataFormat::Pvr, 4, 4, false},
        {TextureDataFormat::Dds, 6, 4, false}};
    for (const auto& c : cases) {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = c.kind == TextureDataFormat::Dds ? ddsFile(c.w, c.h, 1, 0x41, 0) : pvrLegacyFile(c.w, c.h, 0, 0x12);
        appendBlocks(b, {c.w * c.h * 4});
        CHECK(t.loadFromData(c.kind, b.data(), sz(b), 0));
        CHECK(t.repeat() == !c.clamp);
    }
}

// Cubo PVR v3 con mipmaps: aviso por consola, solo el nivel 0 y una subida por cara (+X..-Z).
void loadFromDataCube() {
    Fixture f;
    f.useRealFormats = true;
    TextureGL t(f.services());
    Bytes b = pvr3File(4, 4, 2, 6, kRgbaChans, kBits8888);
    appendBlocks(b, {64, 64, 64, 64, 64, 64, 16, 16, 16, 16, 16, 16});
    CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
    EXPECT_CALLS(f.log.calls,
                 "printWarning(Cubemap texture contains mip levels. These aren't properly supported on some devices/firmwares.\n)",
                 "gl.pixelStorei(0xcf5,1)", "gl.genTextures(32)", "R.bind(1,100)",
                 "R.bind(1,100)", "gl.texParameteri(0x8513,0x2800,0x2601)", "gl.texParameteri(0x8513,0x2801,0x2601)",
                 "R.bind(1,100)", "gl.texParameteri(0x8513,0x2802,0x2901)", "gl.texParameteri(0x8513,0x2803,0x2901)",
                 "gl.texImage2D(0x8515,0,0x1908,4,4,0,0x1908,0x1401,data)", "gl.texImage2D(0x8516,0,0x1908,4,4,0,0x1908,0x1401,data)",
                 "gl.texImage2D(0x8517,0,0x1908,4,4,0,0x1908,0x1401,data)", "gl.texImage2D(0x8518,0,0x1908,4,4,0,0x1908,0x1401,data)",
                 "gl.texImage2D(0x8519,0,0x1908,4,4,0,0x1908,0x1401,data)", "gl.texImage2D(0x851a,0,0x1908,4,4,0,0x1908,0x1401,data)");
    for (std::size_t i = 0; i < 6 && i < f.gl.uploads.size(); ++i) CHECK(f.gl.uploads[i] == b.data() + 0x34 + 64 * i);
    CHECK(t.isCube() && t.faces() == 6 && t.target() == TextureTarget::CubeMap && t.glTarget() == gl::kTextureCubeMap);
    CHECK(t.maxMipLevel() == 0 && t.dataBytes() == 6 * 64);
    // cubo DDS de un solo nivel: sin aviso
    Fixture g;
    g.useRealFormats = true;
    TextureGL u(g.services());
    Bytes d = ddsFile(4, 4, 1, 0x41, 0, 0x200 | 0xfc00);
    appendBlocks(d, {64, 64, 64, 64, 64, 64});
    CHECK(u.loadFromData(TextureDataFormat::Dds, d.data(), sz(d), 0));
    CHECK(g.log.calls[0] == "gl.pixelStorei(0xcf5,1)" && u.isCube() && g.gl.uploads.size() == 6);
    // sin registro de consola no pasa nada
    Fixture h;
    h.useRealFormats = true;
    TextureServices s = h.services();
    s.log = nullptr;
    TextureGL v(s);
    CHECK(v.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0) && v.maxMipLevel() == 0 && h.gl.uploads.size() == 6);
}

// Omitir niveles: se divide el tamano, se resta del ultimo nivel y se sube desde el nivel omitido.
void loadFromDataMipSkip() {
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 4, 0x41, 0);
        appendBlocks(b, {256, 64, 16, 4});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 2));
        CHECK(t.mipSkip() == 2 && t.maxMipLevel() == 1 && t.width() == 2 && t.height() == 2 && t.storageWidth() == 2 &&
              t.storageHeight() == 2);
        CHECK(f.gl.uploads.size() == 2 && f.gl.uploads[0] == b.data() + 0x80 + 320 && f.gl.uploads[1] == b.data() + 0x80 + 336);
        CHECK(f.log.calls[f.log.calls.size() - 2] == "gl.texImage2D(0xde1,0,0x1908,2,2,0,0x1908,0x1401,data)");
        CHECK(f.log.calls.back() == "gl.texImage2D(0xde1,1,0x1908,1,1,0,0x1908,0x1401,data)");
        CHECK(t.dataBytes() == 20);
    }
    {   // se omiten como mucho los niveles que hay (sin quedarse sin el ultimo)
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 4, 0x41, 0);
        appendBlocks(b, {256, 64, 16, 4});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 10));
        CHECK(t.mipSkip() == 3 && t.maxMipLevel() == 0 && t.width() == 1 && t.height() == 1);
        CHECK(f.gl.uploads.size() == 1 && f.gl.uploads[0] == b.data() + 0x80 + 336);
    }
    {   // lados distintos: el corto no baja de 1
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 2, 4, 0x41, 0);
        appendBlocks(b, {64, 16, 8, 4});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 2));
        CHECK(t.width() == 2 && t.height() == 1 && t.maxMipLevel() == 1);
        CHECK(f.log.calls[f.log.calls.size() - 2] == "gl.texImage2D(0xde1,0,0x1908,2,1,0,0x1908,0x1401,data)");
    }
    for (int skip : {0, -3}) {  // sin omision
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 2, 0x41, 0);
        appendBlocks(b, {256, 64});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), skip));
        CHECK(t.mipSkip() == 0 && t.maxMipLevel() == 1 && t.width() == 8 && f.gl.uploads.size() == 2);
    }
    {   // con un solo nivel no se omite nada
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 1, 0x41, 0);
        appendBlocks(b, {256});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 2));
        CHECK(t.mipSkip() == 0 && t.width() == 8 && f.gl.uploads.size() == 1);
    }
}

// Si faltan datos para un nivel: mensaje con el nivel del archivo y se salta a la cara siguiente; la carga sigue siendo correcta.
void loadFromDataMissingLevels() {
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(4, 4, 2, 0x41, 0);
        appendBlocks(b, {64, 15});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.messages.errors.size() == 1 && f.messages.errors[0] == "mtTextureGL.cpp:627 | Not enough data in texture for mip level 1!");
        CHECK(f.gl.uploads.size() == 1 && t.dataBytes() == 64);
    }
    {   // con omision el mensaje da el nivel del archivo
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 4, 0x41, 0);
        appendBlocks(b, {256, 64, 16, 3});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 1));
        CHECK(f.messages.errors.size() == 1 && f.messages.errors[0] == "mtTextureGL.cpp:627 | Not enough data in texture for mip level 3!");
        CHECK(f.gl.uploads.size() == 2 && t.dataBytes() == 80);
    }
    {   // cubo DDS cortado en la cara 3: las caras 3, 4 y 5 dan su mensaje (el corte solo sale del bucle de niveles)
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(4, 4, 1, 0x41, 0, 0x200 | 0xfc00);
        appendBlocks(b, {64, 64, 64, 10});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.messages.errors.size() == 3 && f.gl.uploads.size() == 3 && t.dataBytes() == 192);
    }
}

// Comprimidos: con soporte se suben tal cual; sin soporte y sin ser PVRTC, mensaje por cara y nada subido.
void loadFromDataCompressed() {
    {
        Fixture f;
        f.useRealFormats = true;
        f.caps.f81 = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 2, 0x4, cc("DXT1"));
        appendBlocks(b, {32, 8});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.log.calls[f.log.calls.size() - 2] == "gl.compressedTexImage2D(0xde1,0,0x83f1,8,8,0,32,data)");
        CHECK(f.log.calls.back() == "gl.compressedTexImage2D(0xde1,1,0x83f1,4,4,0,8,data)");
        CHECK(f.gl.uploads.size() == 2 && f.gl.uploads[0] == b.data() + 0x80 && f.gl.uploads[1] == b.data() + 0x80 + 32);
        CHECK(t.dataBytes() == 40 && t.format() == 0x12);
    }
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(8, 8, 2, 0x4, cc("DXT1"));
        appendBlocks(b, {32, 8});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.messages.errors.size() == 1 &&
              f.messages.errors[0] == "mtTextureGL.cpp:658 | Compressed format 18 not supported! Software decompression not implemented!");
        CHECK(f.gl.uploads.empty() && t.dataBytes() == 0);
    }
    {   // cubo DXT sin soporte: un mensaje por cara
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = ddsFile(4, 4, 1, 0x4, cc("DXT5"), 0x200 | 0xfc00);
        appendBlocks(b, {16, 16, 16, 16, 16, 16});
        CHECK(t.loadFromData(TextureDataFormat::Dds, b.data(), sz(b), 0));
        CHECK(f.messages.errors.size() == 6 && f.gl.uploads.empty());
    }
}

// PVRTC sin soporte: descompresion por software a RGBA8 con un unico buffer reservado con el tamano del primer nivel.
void loadFromDataPvrtcFallback() {
    {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = pvr3File(8, 8, 2, 1, 2, 0);  // PVRTC 4 bpp RGB (0x10)
        appendBlocks(b, {32, 32});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        const std::size_t n = f.log.calls.size();
        CHECK(n >= 4 && f.log.calls[n - 4] == "pvrtc(0,8,8,1)" &&
              f.log.calls[n - 3] == "gl.texImage2D(0xde1,0,0x1908,8,8,0,0x1908,0x1401,data)" && f.log.calls[n - 2] == "pvrtc(0,4,4,1)" &&
              f.log.calls[n - 1] == "gl.texImage2D(0xde1,1,0x1908,4,4,0,0x1908,0x1401,data)");
        CHECK(f.pvrtc.outputs.size() == 2 && f.pvrtc.outputs[0] == f.pvrtc.outputs[1] && f.gl.uploads[0] == f.pvrtc.outputs[0]);
        CHECK(f.pvrtc.inputs[0] == b.data() + 0x34 && f.pvrtc.inputs[1] == b.data() + 0x34 + 32);
        CHECK(t.dataBytes() == 8 * 8 * 4 + 4 * 4 * 4 && f.messages.errors.empty());
    }
    {   // el buffer de descompresion se reserva una vez y no se limpia entre niveles
        Fixture f;
        f.useRealFormats = true;
        f.pvrtc.writeOnlyFirst = true;
        TextureGL t(f.services());
        Bytes b = pvr3File(8, 8, 2, 1, 2, 0);
        appendBlocks(b, {32, 32});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        CHECK(f.gl.firstBytes.size() == 2 && f.gl.firstBytes[0] == 0x5a && f.gl.firstBytes[1] == 0x5a);
    }
    // 2 bpp: 0xe (0x8c01) y 0xf (0x8c03); 4 bpp: 0x10 (0x8c00) y 0x11 (0x8c02)
    const struct { std::uint32_t id; int twoBit; } modes[] = {{0, 1}, {1, 1}, {2, 0}, {3, 0}};
    for (const auto& m : modes) {
        Fixture f;
        f.useRealFormats = true;
        TextureGL t(f.services());
        Bytes b = pvr3File(16, 16, 1, 1, m.id, 0);
        appendBlocks(b, {m.twoBit ? 64u : 128u});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        bool seen = false;
        for (const auto& c : f.log.calls) seen = seen || c == fmt("pvrtc(%d,16,16,1)", m.twoBit);
        CHECK(seen);
    }
    {   // con soporte de PVRTC se sube comprimido
        Fixture f;
        f.useRealFormats = true;
        f.caps.f8e = true;
        TextureGL t(f.services());
        Bytes b = pvr3File(8, 8, 1, 1, 0, 0);
        appendBlocks(b, {32});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        CHECK(f.log.calls.back() == "gl.compressedTexImage2D(0xde1,0,0x8c01,8,8,0,32,data)" && f.pvrtc.outputs.empty());
    }
    {   // sin descompresor se sube igualmente (pixeles a cero); el aviso de PVRTC no cuadrado llega como error por defecto
        Fixture f;
        f.useRealFormats = true;
        TextureServices s = f.services();
        s.pvrtc = nullptr;
        TextureGL t(s);
        Bytes b = pvr3File(16, 8, 1, 1, 2, 0);
        appendBlocks(b, {64});
        CHECK(t.loadFromData(TextureDataFormat::Pvr, b.data(), sz(b), 0));
        CHECK(f.log.calls.back() == "gl.texImage2D(0xde1,0,0x1908,16,8,0,0x1908,0x1401,data)");
        CHECK(f.messages.errors.size() == 1 && f.messages.errors[0] == "mtPVR.cpp:54 | PVRTC compressed texture does not have square dimensions!");
    }
}

// Un tipo que el lector no conoce (3) se da por bueno: tamano 0, formato desconocido y ninguna subida.
void loadFromDataUnknownKind() {
    Fixture f;
    f.useRealFormats = true;
    TextureGL t(f.services());
    Bytes b(16, 0);
    CHECK(t.loadFromData(static_cast<TextureDataFormat>(3), b.data(), sz(b), 0));
    EXPECT_CALLS(f.log.calls, "gl.pixelStorei(0xcf5,1)", "gl.genTextures(32)", "R.bind(0,100)",
                 "R.bind(0,100)", "gl.texParameteri(0xde1,0x2800,0x2601)", "gl.texParameteri(0xde1,0x2801,0x2601)",
                 "R.bind(0,100)", "gl.texParameteri(0xde1,0x2802,0x2901)", "gl.texParameteri(0xde1,0x2803,0x2901)");
    CHECK(t.width() == 0 && t.height() == 0 && t.maxMipLevel() == -1 && t.format() == 0x36 && !t.isCube() && t.faces() == 1);
    CHECK(t.dataBytes() == 0 && t.glName() == 100);
    // pedir omitir niveles no cambia nada: no hay ningun nivel (ultimo nivel -1)
    Fixture g;
    g.useRealFormats = true;
    TextureGL u(g.services());
    CHECK(u.loadFromData(static_cast<TextureDataFormat>(3), b.data(), sz(b), 2));
    CHECK(u.width() == 0 && u.height() == 0 && u.maxMipLevel() == -1 && u.mipSkip() == 0 && g.messages.errors.empty());
    CHECK(g.gl.uploads.empty());
}

}  // namespace

int main() {
    fileKindDetection();
    powerOfTwoHelpers();
    mipLevelIndex();
    mipSkipSelection();
    nearestFilter();
    linearFilterWithoutMips();
    linearFilterMipmapsBilinearAndTrilinear();
    linearFilterAnisotropy();
    repeatNeedsPowerOfTwo();
    noContextSkipsGl();
    maxLevelNeedsGles3();
    setAsCurrent();
    createEmpty2dAutoMips();
    createEmptyFilterAndClampOrder();
    createEmptyCube();
    createEmptyRejects();
    namePool();
    createFromDataPlain();
    createFromDataEnableOnlyForSomeContexts();
    createFromDataNpotScaling();
    createFromDataRejects();
    createFromDataCompressed();
    updateFromData();
    updateFromDataRefusesCubeAndNoName();
    generateMipmaps();
    tgaLoad();
    checkerboard();
    loadErrorUsesCheckerboard();
    unloadRules();
    volatileRegistration();
    loadFromDataNoContextAndHeaderErrors();
    loadFromDataDdsPlain();
    loadFromDataPvrNpotClamp();
    loadFromDataCube();
    loadFromDataMipSkip();
    loadFromDataMissingLevels();
    loadFromDataCompressed();
    loadFromDataPvrtcFallback();
    loadFromDataUnknownKind();
    if (failures == 0) {
        std::puts("rr3_render: todas las pruebas pasan");
        return 0;
    }
    std::fprintf(stderr, "rr3_render: %d fallo(s)\n", failures);
    return 1;
}
