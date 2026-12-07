#include "rr3/render/TextureFormats.hpp"

#include "rr3/render/TextureReader.hpp"

namespace rr3::render {

namespace {

// Tabla DAT_00618694 del binario: formato de datos GL de cada mtTextureFormat (0 a partir del 0xe: los comprimidos no lo usan).
constexpr gl::Enum kDataFormats[0x36] = {0x80e1, 0x1908, 0x1907, 0x190a, 0x1909, 0x1906, 0x1908, 0x1908, 0x1907, 0x1908, 0x1907,
                                         0x1908, 0x1907, 0x84f9};
// Tabla DAT_0061876c del binario: tipo de datos GL de cada mtTextureFormat (UNSIGNED_BYTE, los empaquetados de 16 bits, FLOAT,
// HALF_FLOAT y UNSIGNED_INT_24_8).
constexpr gl::Enum kDataTypes[0x36] = {0x1401, 0x1401, 0x1401, 0x1401, 0x1401, 0x1401, 0x8034, 0x8033, 0x8363, 0x1406, 0x1406,
                                       0x140b, 0x140b, 0x84fa};

}  // namespace

// Dice si el dispositivo admite un formato. Los formatos basicos (1..8) siempre; BGRA (0) con cualquiera de sus dos extensiones; float
// y half float, profundidad empaquetada y ETC2 con su extension o con GL ES 3; los comprimidos solo con su extension (ASTC 3D necesita
// ademas ASTC). 0x36 (desconocido) nunca; cualquier valor mayor se acepta (cae en el caso por defecto del original).
bool TextureFormatInfo::isSupported(std::uint32_t format) const {
    const bool gles3 = 2 < caps_.glMajorVersion;
    switch (format) {
        case 0x00: return caps_.f62 || caps_.f83;
        case 0x09: case 0x0a: return caps_.f48 || gles3;
        case 0x0b: case 0x0c: return caps_.f4a || gles3;
        case 0x0d: return (caps_.f39 && caps_.f3f) || gles3;
        case 0x0e: case 0x0f: case 0x10: case 0x11: return caps_.f8e;
        case 0x12: case 0x13: case 0x14: return caps_.f81;
        case 0x15: return caps_.f35;
        case 0x16: case 0x17: case 0x18: return caps_.f51;
        case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: return caps_.fc0 || gles3;
        case 0x36: return false;
        default:
            if (format >= 0x1e && format <= 0x2b) return caps_.f32;
            if (format >= 0x2c && format <= 0x35) return caps_.f32 && caps_.f47;
            return true;  // 1..8 y cualquier valor > 0x36
    }
}

// Los formatos 0xe..0x35 (PVRTC, DXT, ETC, ATC, ETC2/EAC, ASTC) son comprimidos.
bool TextureFormatInfo::isCompressed(std::uint32_t format) const { return format - 0xeu < 0x28u; }

// Formato interno GL de cada mtTextureFormat. El de profundidad (0xd) depende de la version: DEPTH_STENCIL_OES en GL ES 2 y
// DEPTH24_STENCIL8 en GL ES 3. Desconocidos: 0.
gl::Enum TextureFormatInfo::glInternalFormat(std::uint32_t format) const {
    switch (format) {
        case 0x00: case 0x01: case 0x06: case 0x07: return 0x1908;  // RGBA
        case 0x02: case 0x08: return 0x1907;                          // RGB
        case 0x03: return 0x190a;                                     // LUMINANCE_ALPHA
        case 0x04: return 0x1909;                                     // LUMINANCE
        case 0x05: return 0x1906;                                     // ALPHA
        case 0x09: return 0x8814;
        case 0x0a: return 0x8815;
        case 0x0b: return 0x881a;
        case 0x0c: return 0x881b;
        case 0x0d: return caps_.glMajorVersion < 3 ? 0x84f9 : 0x88f0;
        case 0x0e: return 0x8c01;  // PVRTC RGB 2 bpp
        case 0x0f: return 0x8c03;  // PVRTC RGBA 2 bpp
        case 0x10: return 0x8c00;  // PVRTC RGB 4 bpp
        case 0x11: return 0x8c02;  // PVRTC RGBA 4 bpp
        case 0x12: return 0x83f1;  // DXT1
        case 0x13: return 0x83f2;  // DXT3
        case 0x14: return 0x83f3;  // DXT5
        case 0x15: return 0x8d64;  // ETC1
        case 0x16: return 0x8c92;  // ATC RGB
        case 0x17: return 0x8c93;  // ATC explicit alpha
        case 0x18: return 0x87ee;  // ATC interpolated alpha
        case 0x19: return 0x9274;  // ETC2 RGB8
        case 0x1a: return 0x9278;  // ETC2 RGBA8
        case 0x1b: return 0x9276;  // ETC2 RGB8 punch-through
        case 0x1c: return 0x9270;  // EAC R11
        case 0x1d: return 0x9272;  // EAC RG11
        default:
            if (format >= 0x1e && format <= 0x2b) return 0x93b0 + (format - 0x1e);  // ASTC 4x4..12x12
            if (format >= 0x2c && format <= 0x35) return 0x93c0 + (format - 0x2c);  // ASTC 3D 3x3x3..6x6x6 (OES)
            return 0;
    }
}

// Formato de datos GL (tabla del binario); 0 fuera de rango.
gl::Enum TextureFormatInfo::glDataFormat(std::uint32_t format) const { return format < 0x36 ? kDataFormats[format] : 0; }

// Tipo de datos GL (tabla del binario); 0 fuera de rango.
gl::Enum TextureFormatInfo::glDataType(std::uint32_t format) const { return format < 0x36 ? kDataTypes[format] : 0; }

// Bytes de todos los niveles y caras (mtTextureReader::GetTotalByteSize, con su forma de recorrer las caras).
std::uint32_t TextureFormatInfo::totalByteSize(std::uint32_t format, int w, int h, int mipLevels, int faces) const {
    return TextureReader::totalByteSize(format, static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h),
                                        static_cast<std::uint32_t>(mipLevels), static_cast<std::uint32_t>(faces));
}

// Bytes de un nivel (FUN_01399e7c).
std::uint32_t TextureFormatInfo::levelByteSize(std::uint32_t format, int w, int h) const {
    return TextureReader::mipByteSize(format, static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
}

}  // namespace rr3::render
