// Pruebas de rr3::render::TextureReader (mtTextureReader / mtPVR / mtDDS) y rr3::render::TextureFormatInfo (consultas de formato de
// mtGLWrapper), 14.0.1. Las cabeceras PVR v3, PVR antiguas y DDS se construyen aqui byte a byte; no se usa ningun archivo del juego.
// Las expectativas salen del pseudo-C (FUN_01399868..FUN_0139a1e0, 0x139a230, 0x138ac48..0x138afd0): TESTED, no VERIFIED.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "rr3/render/TextureFormats.hpp"
#include "rr3/render/TextureReader.hpp"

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

struct Messages : IMessageSink {
    std::vector<std::string> log;  // "E loc | texto" o "W loc | texto"
    void error(const std::string& loc, const std::string& text) override { log.push_back("E " + loc + " | " + text); }
    void warning(const std::string& loc, const std::string& text) override { log.push_back("W " + loc + " | " + text); }
};

using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    if (b.size() < at + 4) b.resize(at + 4);
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
}

// Datos de pixeles: bloque k relleno con el byte (k + 1), para reconocer que bloque devuelve mipData.
void appendBlocks(Bytes& b, const std::vector<std::uint32_t>& sizes) {
    for (std::size_t k = 0; k < sizes.size(); ++k) b.insert(b.end(), sizes[k], static_cast<std::uint8_t>(k + 1));
}

// Cabecera PVR v3 (52 bytes) + metadatos.
Bytes pvr3(std::uint32_t w, std::uint32_t h, std::uint32_t mips, std::uint32_t faces, std::uint32_t fmtLow, std::uint32_t fmtHigh,
           std::uint32_t metaSize = 0, std::uint32_t surfaces = 1) {
    Bytes b(0x34, 0);
    put32(b, 0x00, TextureReader::kPvr3Magic);
    put32(b, 0x08, fmtLow);
    put32(b, 0x0c, fmtHigh);
    put32(b, 0x18, h);
    put32(b, 0x1c, w);
    put32(b, 0x20, 1);  // profundidad
    put32(b, 0x24, surfaces);
    put32(b, 0x28, faces);
    put32(b, 0x2c, mips);
    put32(b, 0x30, metaSize);
    b.insert(b.end(), metaSize, 0xEE);
    return b;
}

std::uint32_t chans(const char* s) {  // "rgba" -> uint32 little-endian
    std::uint32_t v = 0;
    for (int i = 0; i < 4 && s[i]; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])) << (8 * i);
    return v;
}
std::uint32_t bits4(int a, int b, int c, int d) {
    return static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b) << 8 | static_cast<std::uint32_t>(c) << 16 |
           static_cast<std::uint32_t>(d) << 24;
}

// Cabecera PVR antigua (52 bytes).
Bytes pvrLegacy(std::uint32_t w, std::uint32_t h, std::uint32_t mipsMinus1, std::uint32_t flags, std::uint32_t alphaMask = 0,
                std::uint32_t headerSize = 0x34) {
    Bytes b(0x34, 0);
    put32(b, 0x00, headerSize);
    put32(b, 0x04, h);
    put32(b, 0x08, w);
    put32(b, 0x0c, mipsMinus1);
    put32(b, 0x10, flags);
    put32(b, 0x28, alphaMask);
    put32(b, 0x2c, 0x21525650);  // "PVR!"
    put32(b, 0x30, 1);
    if (headerSize > 0x34) b.resize(headerSize, 0);
    return b;
}

// "DDS " + cabecera de 124 bytes.
Bytes dds(std::uint32_t w, std::uint32_t h, std::uint32_t mips, std::uint32_t pfFlags, std::uint32_t fourCC, std::uint32_t r = 0,
          std::uint32_t g = 0, std::uint32_t bl = 0, std::uint32_t a = 0, std::uint32_t caps2 = 0) {
    Bytes b(0x80, 0);
    put32(b, 0x00, TextureReader::kDdsMagic);
    put32(b, 0x04, 124);
    put32(b, 0x0c, h);
    put32(b, 0x10, w);
    put32(b, 0x1c, mips);
    put32(b, 0x4c, 32);
    put32(b, 0x50, pfFlags);
    put32(b, 0x54, fourCC);
    put32(b, 0x5c, r);
    put32(b, 0x60, g);
    put32(b, 0x64, bl);
    put32(b, 0x68, a);
    put32(b, 0x70, caps2);
    return b;
}

constexpr std::uint32_t kRgba8Masks[4] = {0xff000000u, 0xff0000u, 0xff00u, 0xffu};

// ------------------------------------------------------------------------------------------------ tamanos

std::uint32_t ceilDiv(std::uint32_t v, std::uint32_t d) { return (v + d - 1) / d; }

void mipByteSizes() {
    // sin comprimir: ancho*alto*bytes por pixel
    const struct { std::uint32_t fmt, bpp; } plain[] = {{0, 4}, {1, 4}, {0xd, 4}, {2, 3}, {3, 2}, {6, 2}, {7, 2}, {8, 2}, {4, 1}, {5, 1},
                                                       {9, 16}, {0xa, 12}, {0xb, 8}, {0xc, 6}};
    for (const auto& p : plain) CHECK(TextureReader::mipByteSize(p.fmt, 5, 3) == 15 * p.bpp);
    // PVRTC: minimo 16x8 (2 bpp) y 8x8 (4 bpp); redondeo hacia arriba en bytes
    CHECK(TextureReader::mipByteSize(0xe, 4, 4) == 32);   // 16x8 a 2 bpp
    CHECK(TextureReader::mipByteSize(0xf, 32, 32) == 256);
    CHECK(TextureReader::mipByteSize(0x10, 4, 4) == 32);  // 8x8 a 4 bpp
    CHECK(TextureReader::mipByteSize(0x11, 16, 8) == 64);
    CHECK(TextureReader::mipByteSize(0xe, 17, 9) == (17u * 9u * 2u + 7u) / 8u);  // por encima del minimo y con redondeo
    // bloques 4x4: 8 bytes (DXT1, ETC1) y 16 (DXT3, DXT5, ASTC 4x4)
    for (std::uint32_t w = 1; w < 20; ++w) {
        for (std::uint32_t h = 1; h < 20; h += 3) {
            CHECK(TextureReader::mipByteSize(0x12, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 8);
            CHECK(TextureReader::mipByteSize(0x15, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 8);
            CHECK(TextureReader::mipByteSize(0x13, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 16);
            CHECK(TextureReader::mipByteSize(0x14, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 16);
            CHECK(TextureReader::mipByteSize(0x1e, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 16);
            CHECK(TextureReader::mipByteSize(0x16, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 8);   // ATC RGB
            CHECK(TextureReader::mipByteSize(0x17, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 16);  // ATC con alfa
            CHECK(TextureReader::mipByteSize(0x18, w, h) == ceilDiv(w, 4) * ceilDiv(h, 4) * 16);
        }
    }
    // ETC2/EAC: dividen por 4 truncando (observado), asi que por debajo de 4 pixeles dan 0
    CHECK(TextureReader::mipByteSize(0x19, 8, 8) == 32 && TextureReader::mipByteSize(0x1b, 8, 4) == 16);
    CHECK(TextureReader::mipByteSize(0x1c, 7, 7) == 8);  // 1x1 bloques, no 2x2
    CHECK(TextureReader::mipByteSize(0x1a, 8, 8) == 64 && TextureReader::mipByteSize(0x1d, 12, 4) == 48);
    CHECK(TextureReader::mipByteSize(0x19, 2, 2) == 0 && TextureReader::mipByteSize(0x1a, 3, 16) == 0);
    // ASTC 2D: bloques de 16 bytes, redondeo hacia arriba en cada eje
    const struct { std::uint32_t fmt, bw, bh; } astc[] = {{0x1f, 5, 4},  {0x20, 5, 5},  {0x21, 6, 5},  {0x22, 6, 6},
                                                          {0x23, 8, 5},  {0x24, 8, 6},  {0x25, 8, 8},  {0x26, 10, 5},
                                                          {0x27, 10, 6}, {0x28, 10, 8}, {0x29, 10, 10}, {0x2a, 12, 10},
                                                          {0x2b, 12, 12}};
    for (const auto& a : astc) {
        for (std::uint32_t w = 1; w < 40; w += 2) {
            for (std::uint32_t h = 1; h < 40; h += 3) {
                if (TextureReader::mipByteSize(a.fmt, w, h) != ceilDiv(w, a.bw) * ceilDiv(h, a.bh) * 16) {
                    std::fprintf(stderr, "  ASTC 0x%x %ux%u\n", a.fmt, w, h);
                    CHECK(false);
                }
            }
        }
    }
    // ASTC 3D y desconocidos: 0
    CHECK(TextureReader::mipByteSize(0x2c, 16, 16) == 0 && TextureReader::mipByteSize(0x35, 16, 16) == 0);
    CHECK(TextureReader::mipByteSize(0x36, 16, 16) == 0 && TextureReader::mipByteSize(0x99, 16, 16) == 0);
}

void totalAndMinimumSizes() {
    CHECK(TextureReader::totalByteSize(1, 8, 8, 3, 1) == 256 + 64 + 16);
    // observado: la segunda cara sigue desde 1x1 (no vuelve a 8x8)
    CHECK(TextureReader::totalByteSize(1, 8, 8, 3, 2) == 256 + 64 + 16 + 4 + 4 + 4);
    CHECK(TextureReader::totalByteSize(1, 8, 8, 0, 1) == 0 && TextureReader::totalByteSize(1, 8, 8, 3, 0) == 0);
    CHECK(TextureReader::totalByteSize(1, 4, 1, 3, 1) == 16 + 8 + 4);  // 4x1 -> 2x1 -> 1x1
    CHECK(TextureReader::totalByteSize(0x12, 8, 8, 4, 1) == 32 + 8 + 8 + 8);  // 8x8, 4x4, 2x2, 1x1 en DXT1
    std::uint32_t w = 4, h = 4;
    TextureReader::pvrtcMinimumSize(0xe, &w, &h);
    CHECK(w == 16 && h == 8);
    w = 16, h = 8;
    TextureReader::pvrtcMinimumSize(0xf, &w, &h);
    CHECK(w == 16 && h == 8);
    w = 17, h = 9;
    TextureReader::pvrtcMinimumSize(0xe, &w, &h);
    CHECK(w == 17 && h == 9);
    w = 4, h = 20;
    TextureReader::pvrtcMinimumSize(0x11, &w, &h);
    CHECK(w == 8 && h == 20);
    w = 9, h = 2;
    TextureReader::pvrtcMinimumSize(0x10, &w, &h);
    CHECK(w == 9 && h == 8);
    w = 4, h = 4;
    TextureReader::pvrtcMinimumSize(0x12, &w, &h);  // no PVRTC: sin cambios
    CHECK(w == 4 && h == 4);
    w = 4, h = 4;
    TextureReader::pvrtcMinimumSize(0xd, &w, &h);
    CHECK(w == 4 && h == 4);
}

// ------------------------------------------------------------------------------------------------ formatos de pixel

std::uint32_t pvrFmt(Messages& m, std::uint32_t low, std::uint32_t high, std::uint32_t w = 8, std::uint32_t h = 8) {
    const Bytes b = pvr3(w, h, 1, 1, low, high);
    return TextureReader::pvrFormat(m, b.data());
}

void pvr3Formats() {
    Messages m;
    // predefinidos (tabla del binario)
    const struct { std::uint32_t id, fmt; } table[] = {{0, 0xe},   {1, 0xf},   {2, 0x10},  {3, 0x11},  {6, 0x15},  {7, 0x12},
                                                       {9, 0x13},  {11, 0x14}, {22, 0x19}, {23, 0x1a}, {24, 0x1b}, {25, 0x1c},
                                                       {26, 0x1d}, {27, 0x1e}, {40, 0x2b}, {41, 0x2c}, {50, 0x35}};
    for (const auto& t : table) CHECK(pvrFmt(m, t.id, 0) == t.fmt);
    CHECK(m.log.empty());
    for (std::uint32_t id : {4u, 5u, 8u, 10u, 12u, 21u, 51u, 52u, 1000u}) {
        m.log.clear();
        CHECK(pvrFmt(m, id, 0) == TextureReader::kUnknownFormat);
        CHECK(m.log.size() == 1 && m.log[0] == "E mtPVR.cpp:100 | Unsupported format in PVR texture!");
    }
    // PVRTC (0..3) no cuadrado: aviso y sigue
    m.log.clear();
    CHECK(pvrFmt(m, 3, 0, 16, 8) == 0x11);
    CHECK(m.log.size() == 1 && m.log[0] == "W mtPVR.cpp:54 | PVRTC compressed texture does not have square dimensions!");
    m.log.clear();
    CHECK(pvrFmt(m, 6, 0, 16, 8) == 0x15);  // ETC1 no cuadrado: sin aviso
    CHECK(pvrFmt(m, 4, 0, 16, 8) == TextureReader::kUnknownFormat);  // 4 no es PVRTC: tampoco avisa (solo el error)
    CHECK(m.log.size() == 1);
    // canales y bits
    m.log.clear();
    CHECK(pvrFmt(m, chans("rgba"), bits4(8, 8, 8, 8)) == 1);
    CHECK(pvrFmt(m, chans("rgba"), bits4(4, 4, 4, 4)) == 7);
    CHECK(pvrFmt(m, chans("rgba"), bits4(5, 5, 5, 1)) == 6);
    CHECK(pvrFmt(m, chans("rgb"), bits4(8, 8, 8, 0)) == 2);
    CHECK(pvrFmt(m, chans("rgb"), bits4(5, 6, 5, 0)) == 8);
    CHECK(pvrFmt(m, chans("la"), bits4(8, 8, 0, 0)) == 3);
    CHECK(pvrFmt(m, chans("l"), bits4(8, 0, 0, 0)) == 4);
    CHECK(pvrFmt(m, chans("l"), bits4(8, 9, 9, 9)) == 4);  // solo se mira el primer byte de bits
    CHECK(m.log.empty());
    const struct { std::uint32_t c, b; } bad[] = {{chans("rgba"), bits4(5, 6, 5, 0)}, {chans("rgb"), bits4(4, 4, 4, 0)},
                                                  {chans("la"), bits4(8, 16, 0, 0)},  {chans("l"), bits4(16, 0, 0, 0)},
                                                  {chans("a"), bits4(8, 0, 0, 0)},    {chans("bgra"), bits4(8, 8, 8, 8)},
                                                  {chans("rg"), bits4(8, 8, 0, 0)},   {chans("argb"), bits4(8, 8, 8, 8)},
                                                  {chans("rgb"), bits4(5, 6, 6, 0)},  {chans("rgba"), bits4(5, 5, 5, 5)},
                                                  {chans("rgba"), bits4(4, 4, 4, 8)}};
    for (const auto& x : bad) {
        m.log.clear();
        CHECK(pvrFmt(m, x.c, x.b) == TextureReader::kUnknownFormat);
        CHECK(m.log.size() == 1 && m.log[0].rfind("E mtPVR.cpp:154 | Invalid RGBA pixel format in PVR texture ", 0) == 0);
    }
    // texto: los argumentos van canal0..canal3, bits0..bits3 contra pares %c:%d (observado)
    m.log.clear();
    pvrFmt(m, chans("rgba"), bits4('A', 'B', 'C', 'D'));
    CHECK(m.log.size() == 1 && m.log[0] == "E mtPVR.cpp:154 | Invalid RGBA pixel format in PVR texture r:103 b:97 A:66 C:68!");
}

std::uint32_t legacyFmt(Messages& m, std::uint32_t flags, std::uint32_t alpha = 0, std::uint32_t w = 8, std::uint32_t h = 8) {
    const Bytes b = pvrLegacy(w, h, 0, flags, alpha);
    return TextureReader::pvrLegacyFormat(m, b.data());
}

void pvrLegacyFormats() {
    Messages m;
    const struct { std::uint32_t flags, fmt; } table[] = {{0x10, 7},  {0x11, 6},  {0x12, 1},     {0x13, 8},    {0x15, 2},
                                                          {0x16, 4},  {0x17, 3},  {0x20, 0x12},  {0x22, 0x13}, {0x24, 0x14},
                                                          {0x18, 0xe}, {0x19, 0x10}, {0x1012, 1}, {0x8113, 8}};
    for (const auto& t : table) CHECK(legacyFmt(m, t.flags) == t.fmt);
    CHECK(legacyFmt(m, 0x18, 0xff) == 0xf);   // con mascara de alfa
    CHECK(legacyFmt(m, 0x19, 1) == 0x11);
    CHECK(legacyFmt(m, 0x12, 0xff) == 1);     // la mascara solo importa en PVRTC
    CHECK(m.log.empty());
    for (std::uint32_t f : {0x14u, 0x1au, 0x21u, 0x00u, 0xffu}) {
        m.log.clear();
        CHECK(legacyFmt(m, f) == TextureReader::kUnknownFormat);
        CHECK(m.log.size() == 1 && m.log[0] == "E mtPVR.cpp:37 | Unsupported format in PVR texture!");
    }
    // PVRTC no cuadrado: aviso (solo 0x18/0x19)
    m.log.clear();
    CHECK(legacyFmt(m, 0x18, 0, 16, 8) == 0xe);
    CHECK(legacyFmt(m, 0x19, 0, 8, 16) == 0x10);
    CHECK(m.log.size() == 2 && m.log[0] == "W mtPVR.cpp:13 | PVRTC compressed texture does not have square dimensions!");
    m.log.clear();
    CHECK(legacyFmt(m, 0x12, 0, 16, 8) == 1);
    CHECK(legacyFmt(m, 0x1a, 0, 16, 8) == TextureReader::kUnknownFormat);  // 0x1a & 0xfe = 0x1a: sin aviso
    CHECK(m.log.size() == 1);
}

std::uint32_t ddsFmt(Messages& m, std::uint32_t flags, std::uint32_t fourCC, std::uint32_t r = 0, std::uint32_t g = 0, std::uint32_t b = 0,
                     std::uint32_t a = 0) {
    const Bytes d = dds(8, 8, 1, flags, fourCC, r, g, b, a);
    return TextureReader::ddsFormat(m, d.data() + 4);
}

void ddsFormats() {
    Messages m;
    const struct { const char* cc; std::uint32_t fmt; } fourcc[] = {{"ATC ", 0x16}, {"ETC ", 0x15}, {"DXT1", 0x12}, {"DXT3", 0x13},
                                                                    {"DXT5", 0x14}, {"ATCI", 0x18}, {"ATCA", 0x17}};
    for (const auto& f : fourcc) CHECK(ddsFmt(m, 0x4, chans(f.cc)) == f.fmt);
    CHECK(ddsFmt(m, 0x4 | 0x40 | 0x1, chans("DXT5")) == 0x14);  // FourCC manda sobre RGB
    CHECK(m.log.empty());
    for (const char* cc : {"DXT2", "DXT4", "ETC2", "ATC\0"}) {
        m.log.clear();
        CHECK(ddsFmt(m, 0x4, chans(cc)) == TextureReader::kUnknownFormat);
        CHECK(m.log.size() == 1 && m.log[0] == "E mtDDS.cpp:19 | Unsupported format in DDS texture!");
    }
    // RGB con alfa
    CHECK(ddsFmt(m, 0x41, 0, kRgba8Masks[0], kRgba8Masks[1], kRgba8Masks[2], kRgba8Masks[3]) == 1);
    CHECK(ddsFmt(m, 0x41, 0, 0xf000, 0xf00, 0xf0, 0xf) == 7);
    CHECK(ddsFmt(m, 0x41, 0, 0xf800, 0x7c0, 0x3e, 1) == 6);
    CHECK(ddsFmt(m, 0x41, 0, 0xff00, 0, 0, 0xff) == 3);
    // RGB sin alfa (la mascara de alfa no se mira en los dos primeros)
    CHECK(ddsFmt(m, 0x40, 0, 0xff0000, 0xff00, 0xff, 0x12345) == 2);
    CHECK(ddsFmt(m, 0x40, 0, 0xf800, 0x7e0, 0x1f, 0x12345) == 8);
    CHECK(ddsFmt(m, 0x40, 0, 0xff, 0, 0, 0) == 4);
    m.log.clear();
    CHECK(ddsFmt(m, 0x40, 0, 0xff, 0, 0, 0xff) == TextureReader::kUnknownFormat);  // luminancia con alfa sin bandera de alfa
    CHECK(m.log.size() == 1 && m.log[0] == "E mtDDS.cpp:71 | Invalid RGB pixel format in DDS texture r:0xff g:0x0 b:0x0!");
    m.log.clear();
    CHECK(ddsFmt(m, 0x40, 0, 0xff0000, 0xff00, 0xfe) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x40, 0, 0xf800, 0x7c0, 0x1f) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x40, 0, 0xff, 0x1, 0, 0) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x40, 0, 0xff, 0, 0x1, 0) == TextureReader::kUnknownFormat);
    CHECK(m.log.size() == 4);
    m.log.clear();
    CHECK(ddsFmt(m, 0x41, 0, 0xff0000, 0xff00, 0xff, 0xff000000) == TextureReader::kUnknownFormat);
    CHECK(m.log.size() == 1 &&
          m.log[0] == "E mtDDS.cpp:51 | Invalid RGBA pixel format in DDS texture r:0xff0000 g:0xff00 b:0xff a:0xff000000!");
    m.log.clear();
    CHECK(ddsFmt(m, 0x41, 0, 0xff000000, 0xff0000, 0xff00, 0xfe) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x41, 0, 0xf000, 0xf00, 0xf0, 0xe) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x41, 0, 0xf800, 0x7c0, 0x3e, 2) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x41, 0, 0xff00, 1, 0, 0xff) == TextureReader::kUnknownFormat);
    CHECK(ddsFmt(m, 0x41, 0, 0xff00, 0, 1, 0xff) == TextureReader::kUnknownFormat);
    CHECK(m.log.size() == 5);
    m.log.clear();
    CHECK(ddsFmt(m, 0x1, 0, 0xff0000, 0xff00, 0xff) == TextureReader::kUnknownFormat);  // ni FourCC ni RGB
    CHECK(m.log.size() == 1 && m.log[0] == "E mtDDS.cpp:78 | DDS texture does not have a FourCC or an RGB format!");
}

// ------------------------------------------------------------------------------------------------ cabeceras

void parsePvr3() {
    Messages m;
    {
        Bytes b = pvr3(16, 8, 3, 1, chans("rgba"), bits4(8, 8, 8, 8), 12);
        TextureReader r;
        CHECK(r.kind() == 3 && r.format() == TextureReader::kUnknownFormat);  // valores previos de LoadFromData
        CHECK(r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(r.kind() == 1 && r.width() == 16 && r.height() == 8 && r.mipCount() == 3 && r.faces() == 1 && r.format() == 1);
        CHECK(r.dataOffset() == 0x34 + 12 && r.endOffset() == b.size());
        CHECK(r.pvrHeader() == b.data() && r.legacyHeader() == nullptr && r.ddsHeader() == nullptr);
        CHECK(m.log.empty());
    }
    {   // caras: 0, 1 y 6 valen; el resto no
        for (std::uint32_t faces : {0u, 1u, 6u}) {
            Bytes b = pvr3(4, 4, 1, faces, 7, 0);
            TextureReader r;
            CHECK(r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())) && r.faces() == faces);
        }
        CHECK(m.log.empty());
        for (std::uint32_t faces : {2u, 3u, 5u, 7u, 64u}) {
            m.log.clear();
            Bytes b = pvr3(4, 4, 1, faces, 7, 0);
            TextureReader r;
            CHECK(!r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
            CHECK(m.log.size() == 1 && m.log[0] == "E mtTextureReader.cpp:87 | Only PVR texture with exactly six (6) cubemap faces "
                                                   "supported! No support for missing faces.");
        }
    }
    {   // superficies distintas de 1
        m.log.clear();
        Bytes b = pvr3(4, 4, 1, 1, 7, 0, 0, 2);
        TextureReader r;
        CHECK(!r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(m.log.size() == 1 && m.log[0] == "E mtTextureReader.cpp:93 | Only PVR texture with exactly one (1) surface supported! No "
                                               "support for texture arrays.");
    }
    {   // tamanos insuficientes y marca invertida
        m.log.clear();
        Bytes b = pvr3(4, 4, 1, 1, 7, 0);
        TextureReader r;
        CHECK(!r.parse(m, 1, b.data(), 3));
        CHECK(!r.parse(m, 1, b.data(), 0x33));
        CHECK(r.parse(m, 1, b.data(), 0x34));
        put32(b, 0, TextureReader::kPvr3MagicSwapped);
        CHECK(!r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(m.log.size() == 3 && m.log[0] == "E mtTextureReader.cpp:52 | Not enough data for the PVR version ID!" &&
              m.log[1] == "E mtTextureReader.cpp:74 | Not enough data for the header in PVR texture!" &&
              m.log[2] == "E mtTextureReader.cpp:60 | PVR header endianess does not match!");
    }
    {   // formato invalido: false con solo el mensaje del formato
        m.log.clear();
        Bytes b = pvr3(4, 4, 1, 1, 5, 0);
        TextureReader r;
        CHECK(!r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(m.log.size() == 1 && m.log[0].rfind("E mtPVR.cpp:100", 0) == 0);
    }
    {   // metadatos que no caben: parse lo acepta, pero no hay datos de ningun nivel
        m.log.clear();
        Bytes b = pvr3(4, 4, 1, 1, chans("rgba"), bits4(8, 8, 8, 8));
        put32(b, 0x30, 1000);
        TextureReader r;
        CHECK(r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())) && r.dataOffset() == 0x34 + 1000);
        const std::uint8_t* p = b.data();
        std::uint32_t bytes = 0, w = 0, h = 0;
        CHECK(!r.mipData(0, 0, &p, &bytes, &w, &h));
        CHECK(p == nullptr);
    }
    {   // datos nulos o vacios: false sin tocar el estado
        TextureReader r;
        const std::uint8_t one = 0;
        CHECK(!r.parse(m, 1, nullptr, 100) && !r.parse(m, 2, &one, 0));
        CHECK(r.kind() == 3 && r.format() == TextureReader::kUnknownFormat);
    }
}

void parseLegacyPvr() {
    Messages m;
    {   // con tipo 1 y sin marca v3: se lee como PVR antiguo y el tipo pasa a 0
        Bytes b = pvrLegacy(32, 16, 4, 0x1013, 0, 0x40);
        TextureReader r;
        CHECK(r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(r.kind() == 0 && r.pvrHeader() == nullptr && r.legacyHeader() == b.data());
        CHECK(r.width() == 32 && r.height() == 16 && r.mipCount() == 5 && r.faces() == 6 && r.format() == 8);
        CHECK(r.dataOffset() == 0x40);  // tamano de cabecera declarado
        CHECK(m.log.empty());
    }
    {   // tipo 0 directamente; sin bandera de cubo, 1 cara
        Bytes b = pvrLegacy(8, 8, 0, 0x12);
        TextureReader r;
        CHECK(r.parse(m, 0, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(r.kind() == 0 && r.faces() == 1 && r.mipCount() == 1 && r.format() == 1);
    }
    {   // tamano minimo 0x34
        Bytes b = pvrLegacy(8, 8, 0, 0x12);
        TextureReader r;
        CHECK(r.parse(m, 0, b.data(), 0x34));
        CHECK(!r.parse(m, 0, b.data(), 0x33));
        CHECK(!r.parse(m, 1, b.data(), 0x33));
        CHECK(m.log.size() == 2 && m.log[0] == "E mtTextureReader.cpp:114 | Not enough data for the header in PVR Legacy texture!");
    }
    {   // formato invalido
        m.log.clear();
        Bytes b = pvrLegacy(8, 8, 0, 0x14);
        TextureReader r;
        CHECK(!r.parse(m, 0, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(m.log.size() == 1);
    }
}

void parseDds() {
    Messages m;
    {
        Bytes b = dds(64, 32, 7, 0x4, chans("DXT1"));
        TextureReader r;
        CHECK(r.parse(m, 2, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(r.kind() == 2 && r.width() == 64 && r.height() == 32 && r.mipCount() == 7 && r.faces() == 1 && r.format() == 0x12);
        CHECK(r.dataOffset() == 0x80 && r.ddsHeader() == b.data() + 4 && r.pvrHeader() == nullptr && r.legacyHeader() == nullptr);
    }
    {   // 0 niveles = 1; cubo completo = 6 caras
        Bytes b = dds(8, 8, 0, 0x4, chans("DXT5"), 0, 0, 0, 0, 0x200 | 0xfc00);
        TextureReader r;
        CHECK(r.parse(m, 2, b.data(), static_cast<std::uint32_t>(b.size())) && r.mipCount() == 1 && r.faces() == 6);
        Bytes c = dds(8, 8, 1, 0x4, chans("DXT5"), 0, 0, 0, 0, 0xfc00);  // caras sin la bandera de cubo: 1
        CHECK(r.parse(m, 2, c.data(), static_cast<std::uint32_t>(c.size())) && r.faces() == 1);
        CHECK(m.log.empty());
    }
    {   // cubo incompleto
        for (std::uint32_t missing : {0x400u, 0x800u, 0x1000u, 0x2000u, 0x4000u, 0x8000u}) {
            m.log.clear();
            Bytes b = dds(8, 8, 1, 0x4, chans("DXT5"), 0, 0, 0, 0, (0x200 | 0xfc00) & ~missing);
            TextureReader r;
            CHECK(!r.parse(m, 2, b.data(), static_cast<std::uint32_t>(b.size())));
            CHECK(m.log.size() == 1 && m.log[0] == "E mtTextureReader.cpp:179 | Only DDS texture with exactly six (6) cubemap faces "
                                                   "supported! No support for missing faces.");
        }
    }
    {   // errores de cabecera
        m.log.clear();
        Bytes b = dds(8, 8, 1, 0x4, chans("DXT1"));
        TextureReader r;
        CHECK(!r.parse(m, 2, b.data(), 3));
        CHECK(!r.parse(m, 2, b.data(), 0x7f));
        CHECK(r.parse(m, 2, b.data(), 0x80));
        b[0] = 'X';
        CHECK(!r.parse(m, 2, b.data(), static_cast<std::uint32_t>(b.size())));
        CHECK(m.log.size() == 3 && m.log[0] == "E mtTextureReader.cpp:141 | Not enough data for magic word in DDS texture!" &&
              m.log[1] == "E mtTextureReader.cpp:156 | Not enough data for the header in DDS texture!" &&
              m.log[2] == "E mtTextureReader.cpp:150 | DDS data doesn't start with required magic word!");
        m.log.clear();
        Bytes c = dds(8, 8, 1, 0x4, chans("DXT2"));
        CHECK(!r.parse(m, 2, c.data(), static_cast<std::uint32_t>(c.size())) && m.log.size() == 1);
    }
    {   // otros tipos: se dan por buenos sin leer nada
        Bytes b = dds(8, 8, 1, 0x4, chans("DXT1"));
        for (int kind : {3, 7, -1}) {
            TextureReader r;
            CHECK(r.parse(m, kind, b.data(), static_cast<std::uint32_t>(b.size())));
            CHECK(r.kind() == kind && r.width() == 0 && r.faces() == 0 && r.mipCount() == 0 && r.format() == TextureReader::kUnknownFormat);
        }
    }
}

// ------------------------------------------------------------------------------------------------ datos de cada nivel

struct Mip {
    bool ok;
    std::ptrdiff_t offset;
    std::uint32_t bytes, w, h;
};

Mip mip(const TextureReader& r, const Bytes& b, std::uint32_t face, std::uint32_t level) {
    const std::uint8_t* p = nullptr;
    std::uint32_t bytes = 0, w = 0, h = 0;
    const bool ok = r.mipData(face, level, &p, &bytes, &w, &h);
    return Mip{ok, p ? p - b.data() : -1, bytes, w, h};
}

void mipDataPvr3Order() {
    Messages m;
    // cubo RGBA8 4x4 con 2 niveles: en PVR v3 los datos van por niveles (6 caras de 64 bytes y luego 6 de 16)
    Bytes b = pvr3(4, 4, 2, 6, chans("rgba"), bits4(8, 8, 8, 8), 8);
    appendBlocks(b, {64, 64, 64, 64, 64, 64, 16, 16, 16, 16, 16, 16});
    TextureReader r;
    CHECK(r.parse(m, 1, b.data(), static_cast<std::uint32_t>(b.size())));
    const std::ptrdiff_t base = 0x34 + 8;
    for (std::uint32_t f = 0; f < 6; ++f) {
        const Mip a = mip(r, b, f, 0);
        CHECK(a.ok && a.offset == base + 64 * f && a.bytes == 64 && a.w == 4 && a.h == 4);
        CHECK(b[static_cast<std::size_t>(a.offset)] == f + 1);
        const Mip c = mip(r, b, f, 1);
        CHECK(c.ok && c.offset == base + 6 * 64 + 16 * f && c.bytes == 16 && c.w == 2 && c.h == 2);
        CHECK(b[static_cast<std::size_t>(c.offset)] == 7 + f);
    }
    CHECK(!mip(r, b, 6, 0).ok && !mip(r, b, 0, 2).ok);
    // datos cortados: falta la ultima cara del nivel 1
    Bytes cut(b.begin(), b.end() - 1);
    TextureReader rc;
    CHECK(rc.parse(m, 1, cut.data(), static_cast<std::uint32_t>(cut.size())));
    CHECK(mip(rc, cut, 4, 1).ok && !mip(rc, cut, 5, 1).ok && mip(rc, cut, 5, 0).ok);
    // cortado dentro del nivel 0: el nivel 1 ya no se alcanza
    Bytes cut0(b.begin(), b.begin() + base + 64 * 6 - 1);
    CHECK(rc.parse(m, 1, cut0.data(), static_cast<std::uint32_t>(cut0.size())));
    CHECK(mip(rc, cut0, 4, 0).ok && !mip(rc, cut0, 5, 0).ok && !mip(rc, cut0, 0, 1).ok);
    // con 0 caras (valido en la cabecera v3) no hay ningun bloque aunque haya datos
    Bytes z = pvr3(4, 4, 1, 0, chans("rgba"), bits4(8, 8, 8, 8));
    appendBlocks(z, {64});
    TextureReader rz;
    CHECK(rz.parse(m, 1, z.data(), static_cast<std::uint32_t>(z.size())) && rz.faces() == 0);
    CHECK(!mip(rz, z, 0, 0).ok);
    // un nivel de 0 bytes justo al final (ETC2 de 2x2: el original trunca a 0 bloques) es valido y apunta al final de los datos
    Bytes e = pvr3(4, 4, 2, 1, 22, 0);
    appendBlocks(e, {8});
    TextureReader re;
    CHECK(re.parse(m, 1, e.data(), static_cast<std::uint32_t>(e.size())) && re.format() == 0x19);
    const Mip e1 = mip(re, e, 0, 1);
    CHECK(e1.ok && e1.bytes == 0 && e1.offset == static_cast<std::ptrdiff_t>(e.size()) && e1.w == 2 && e1.h == 2);
    // 2D con niveles que se reducen hasta 1: 4x1 -> 2x1 -> 1x1
    Bytes s = pvr3(4, 1, 3, 1, chans("rgba"), bits4(8, 8, 8, 8));
    appendBlocks(s, {16, 8, 4});
    TextureReader rs;
    CHECK(rs.parse(m, 1, s.data(), static_cast<std::uint32_t>(s.size())));
    const Mip l2 = mip(rs, s, 0, 2);
    CHECK(l2.ok && l2.offset == 0x34 + 24 && l2.bytes == 4 && l2.w == 1 && l2.h == 1);
    const Mip l1 = mip(rs, s, 0, 1);
    CHECK(l1.ok && l1.offset == 0x34 + 16 && l1.w == 2 && l1.h == 1);
    CHECK(m.log.empty());
}

void mipDataFaceOrder() {
    Messages m;
    // DDS cubo RGBA8 4x4 con 2 niveles: van por caras (64 + 16 bytes por cara)
    Bytes b = dds(4, 4, 2, 0x41, 0, kRgba8Masks[0], kRgba8Masks[1], kRgba8Masks[2], kRgba8Masks[3], 0x200 | 0xfc00);
    appendBlocks(b, {64, 16, 64, 16, 64, 16, 64, 16, 64, 16, 64, 16});
    TextureReader r;
    CHECK(r.parse(m, 2, b.data(), static_cast<std::uint32_t>(b.size())));
    for (std::uint32_t f = 0; f < 6; ++f) {
        const Mip a = mip(r, b, f, 0);
        CHECK(a.ok && a.offset == 0x80 + 80 * f && a.bytes == 64 && a.w == 4 && a.h == 4);
        CHECK(b[static_cast<std::size_t>(a.offset)] == 2 * f + 1);
        const Mip c = mip(r, b, f, 1);
        CHECK(c.ok && c.offset == 0x80 + 80 * f + 64 && c.bytes == 16 && c.w == 2 && c.h == 2);
        CHECK(b[static_cast<std::size_t>(c.offset)] == 2 * f + 2);
    }
    CHECK(!mip(r, b, 6, 0).ok && !mip(r, b, 0, 2).ok);
    Bytes cut(b.begin(), b.end() - 1);
    TextureReader rc;
    CHECK(rc.parse(m, 2, cut.data(), static_cast<std::uint32_t>(cut.size())));
    CHECK(mip(rc, cut, 5, 0).ok && !mip(rc, cut, 5, 1).ok && mip(rc, cut, 4, 1).ok);
    Bytes cut2(b.begin(), b.begin() + 0x80 + 80 * 2 + 10);  // la cara 2 no cabe: las siguientes tampoco
    CHECK(rc.parse(m, 2, cut2.data(), static_cast<std::uint32_t>(cut2.size())));
    CHECK(mip(rc, cut2, 1, 1).ok && !mip(rc, cut2, 2, 0).ok && !mip(rc, cut2, 3, 0).ok);
    // PVR antiguo 2D: mismo orden; con cabecera de 0x40 bytes
    Bytes l = pvrLegacy(8, 2, 2, 0x12, 0, 0x40);
    appendBlocks(l, {64, 16, 8});
    TextureReader rl;
    CHECK(rl.parse(m, 0, l.data(), static_cast<std::uint32_t>(l.size())));
    const Mip l2 = mip(rl, l, 0, 2);
    CHECK(l2.ok && l2.offset == 0x40 + 80 && l2.bytes == 8 && l2.w == 2 && l2.h == 1);
    CHECK(m.log.empty());
}

// ------------------------------------------------------------------------------------------------ consultas de mtGLWrapper

void formatSupport() {
    RenderCaps caps;
    caps.glMajorVersion = 2;
    TextureFormatInfo f(caps);
    for (std::uint32_t fmt = 1; fmt <= 8; ++fmt) CHECK(f.isSupported(fmt));
    CHECK(f.isSupported(0x37) && f.isSupported(0xffffffffu));  // por encima del desconocido: caso por defecto
    CHECK(!f.isSupported(0x36));
    // sin ninguna bandera y GL ES 2: nada mas
    for (std::uint32_t fmt = 9; fmt <= 0x35; ++fmt) {
        if (f.isSupported(fmt)) {
            std::fprintf(stderr, "  formato 0x%x\n", fmt);
            CHECK(false);
        }
    }
    CHECK(!f.isSupported(0));
    caps.f62 = true;
    CHECK(f.isSupported(0));
    caps.f62 = false;
    caps.f83 = true;
    CHECK(f.isSupported(0));
    caps.f48 = true;
    CHECK(f.isSupported(9) && f.isSupported(0xa) && !f.isSupported(0xb));
    caps.f4a = true;
    CHECK(f.isSupported(0xb) && f.isSupported(0xc));
    caps.f39 = true;
    CHECK(!f.isSupported(0xd));
    caps.f3f = true;
    CHECK(f.isSupported(0xd));
    caps.f39 = false;
    CHECK(!f.isSupported(0xd));  // f3f solo cuenta con f39
    caps.f8e = true;
    CHECK(f.isSupported(0xe) && f.isSupported(0x11) && !f.isSupported(0x12));
    caps.f81 = true;
    CHECK(f.isSupported(0x12) && f.isSupported(0x14) && !f.isSupported(0x15));
    caps.f35 = true;
    CHECK(f.isSupported(0x15) && !f.isSupported(0x16));
    caps.f51 = true;
    CHECK(f.isSupported(0x16) && f.isSupported(0x18) && !f.isSupported(0x19));
    caps.fc0 = true;
    CHECK(f.isSupported(0x19) && f.isSupported(0x1d) && !f.isSupported(0x1e));
    caps.f47 = true;
    CHECK(!f.isSupported(0x2c));  // ASTC 3D necesita tambien f32
    caps.f32 = true;
    CHECK(f.isSupported(0x1e) && f.isSupported(0x2b) && f.isSupported(0x2c) && f.isSupported(0x35) && !f.isSupported(0x36));
    caps.f47 = false;
    CHECK(f.isSupported(0x2b) && !f.isSupported(0x2c) && !f.isSupported(0x35));
    // GL ES 3 habilita float, half float, profundidad y ETC2 sin extension
    RenderCaps es3;
    es3.glMajorVersion = 3;
    TextureFormatInfo g(es3);
    CHECK(g.isSupported(9) && g.isSupported(0xa) && g.isSupported(0xb) && g.isSupported(0xc) && g.isSupported(0xd));
    CHECK(g.isSupported(0x19) && g.isSupported(0x1d));
    CHECK(!g.isSupported(0) && !g.isSupported(0xe) && !g.isSupported(0x12) && !g.isSupported(0x15) && !g.isSupported(0x16) &&
          !g.isSupported(0x1e));
}

void formatGlConstants() {
    RenderCaps caps;
    TextureFormatInfo f(caps);
    CHECK(!f.isCompressed(0xd) && f.isCompressed(0xe) && f.isCompressed(0x35) && !f.isCompressed(0x36) && !f.isCompressed(0));
    const struct { std::uint32_t fmt; gl::Enum internal, data, type; } table[] = {
        {0, 0x1908, 0x80e1, 0x1401},   {1, 0x1908, 0x1908, 0x1401},   {2, 0x1907, 0x1907, 0x1401},   {3, 0x190a, 0x190a, 0x1401},
        {4, 0x1909, 0x1909, 0x1401},   {5, 0x1906, 0x1906, 0x1401},   {6, 0x1908, 0x1908, 0x8034},   {7, 0x1908, 0x1908, 0x8033},
        {8, 0x1907, 0x1907, 0x8363},   {9, 0x8814, 0x1908, 0x1406},   {0xa, 0x8815, 0x1907, 0x1406}, {0xb, 0x881a, 0x1908, 0x140b},
        {0xc, 0x881b, 0x1907, 0x140b}, {0xe, 0x8c01, 0, 0},           {0xf, 0x8c03, 0, 0},           {0x10, 0x8c00, 0, 0},
        {0x11, 0x8c02, 0, 0},          {0x12, 0x83f1, 0, 0},          {0x13, 0x83f2, 0, 0},          {0x14, 0x83f3, 0, 0},
        {0x15, 0x8d64, 0, 0},          {0x16, 0x8c92, 0, 0},          {0x17, 0x8c93, 0, 0},          {0x18, 0x87ee, 0, 0},
        {0x19, 0x9274, 0, 0},          {0x1a, 0x9278, 0, 0},          {0x1b, 0x9276, 0, 0},          {0x1c, 0x9270, 0, 0},
        {0x1d, 0x9272, 0, 0},          {0x1e, 0x93b0, 0, 0},          {0x25, 0x93b7, 0, 0},          {0x2b, 0x93bd, 0, 0},
        {0x2c, 0x93c0, 0, 0},          {0x30, 0x93c4, 0, 0},          {0x35, 0x93c9, 0, 0},          {0x36, 0, 0, 0},
        {0x37, 0, 0, 0},               {0x1000, 0, 0, 0}};
    for (const auto& t : table) {
        if (f.glInternalFormat(t.fmt) != t.internal || f.glDataFormat(t.fmt) != t.data || f.glDataType(t.fmt) != t.type) {
            std::fprintf(stderr, "  formato 0x%x\n", t.fmt);
            CHECK(false);
        }
    }
    // profundidad: la constante depende de la version de GL; tablas: DEPTH_STENCIL / UNSIGNED_INT_24_8
    caps.glMajorVersion = 2;
    CHECK(f.glInternalFormat(0xd) == 0x84f9);
    caps.glMajorVersion = 3;
    CHECK(f.glInternalFormat(0xd) == 0x88f0);
    CHECK(f.glDataFormat(0xd) == 0x84f9 && f.glDataType(0xd) == 0x84fa);
    // tamanos delegados en el lector
    CHECK(f.levelByteSize(0x12, 8, 8) == 32 && f.totalByteSize(1, 8, 8, 3, 2) == TextureReader::totalByteSize(1, 8, 8, 3, 2));
}

}  // namespace

int main() {
    mipByteSizes();
    totalAndMinimumSizes();
    pvr3Formats();
    pvrLegacyFormats();
    ddsFormats();
    parsePvr3();
    parseLegacyPvr();
    parseDds();
    mipDataPvr3Order();
    mipDataFaceOrder();
    formatSupport();
    formatGlConstants();
    if (failures == 0) {
        std::puts("rr3_texture_reader_tests: OK");
        return 0;
    }
    std::fprintf(stderr, "rr3_texture_reader_tests: %d fallo(s)\n", failures);
    return 1;
}
