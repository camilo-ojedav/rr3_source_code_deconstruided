#include "rr3/render/TextureReader.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

namespace rr3::render {

namespace {

// Ubicaciones "<archivo>:<linea>" de los mensajes del original (ruta recortada, como en TextureGL).
constexpr const char* kReader = "mtTextureReader.cpp:";
constexpr const char* kPvr = "mtPVR.cpp:";
constexpr const char* kDds = "mtDDS.cpp:";

// Tabla DAT_0061892c del binario: formato predefinido PVR v3 (0..50) -> mtTextureFormat. Solo valen las entradas cuyo bit esta puesto
// en kPvrPredefinedMask (0x7ffffffc00acf); las demas (4, 5, 8, 10, 12..21) contienen 0xe pero se rechazan antes de leerlas.
constexpr std::uint64_t kPvrPredefinedMask = 0x7ffffffc00acfull;
constexpr std::uint32_t kPvrPredefinedFormats[51] = {
    0x0e, 0x0f, 0x10, 0x11, 0x0e, 0x0e, 0x15, 0x12, 0x0e, 0x13, 0x0e, 0x14, 0x0e, 0x0e, 0x0e, 0x0e, 0x0e,
    0x0e, 0x0e, 0x0e, 0x0e, 0x0e, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24,
    0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35};

// Lee un uint32 little-endian (el original lee la palabra nativa de un ARM64 little-endian).
std::uint32_t le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

// Formatea un texto al estilo printf (los mensajes del original llevan argumentos %d, %c y %x).
std::string formatText(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

std::string at(const char* file, int line) { return std::string(file) + std::to_string(line); }

// Muestra un error y devuelve false: el patron "ShowMessageWithCancelId(2, ...); return 0;" de parse.
bool fail(IMessageSink& messages, int line, const char* text) {
    messages.error(at(kReader, line), text);
    return false;
}

// Conversion double -> int como la instruccion fcvtzs de ARM64 (trunca y satura; NaN da 0). Inferido: el cast (int) del pseudo-C.
std::int32_t toInt32Saturating(double v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483647.0) return std::numeric_limits<std::int32_t>::max();
    if (v <= -2147483648.0) return std::numeric_limits<std::int32_t>::min();
    return static_cast<std::int32_t>(v);
}

std::uint32_t halveClamped(std::uint32_t v) {  // v >> 1; si queda < 2, 1
    v >>= 1;
    return v < 2 ? 1u : v;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------- tamanos

// Bytes que ocupa un nivel de mipmap. Para los formatos sin comprimir es ancho*alto*bits/8 calculado en 32 bits (de ahi las mascaras);
// para los comprimidos, el numero de bloques por el tamano de bloque (DXT/ETC 4x4, ATC, ETC2/EAC, ASTC de 4x4 a 12x12). Los PVRTC
// aplican antes el tamano minimo (16x8 en 2 bpp, 8x8 en 4 bpp). Formatos desconocidos: 0.
std::uint32_t TextureReader::mipByteSize(std::uint32_t format, std::uint32_t w, std::uint32_t h) {
    pvrtcMinimumSize(format, &w, &h);
    switch (format) {
        case 0x00: case 0x01: case 0x0d: return (h * w * 4u) & 0x1ffffffcu;   // 32 bpp
        case 0x02: return (h * w * 3u) & 0x1fffffffu;                         // 24 bpp
        case 0x03: case 0x06: case 0x07: case 0x08: return (h * w * 2u) & 0x1ffffffeu;  // 16 bpp
        case 0x04: case 0x05: return (h * w) & 0x1fffffffu;                   // 8 bpp
        case 0x09: return (h * w * 0x10u) & 0x1ffffff0u;                      // RGBA 32F
        case 0x0a: return (h * w * 0xcu) & 0x1ffffffcu;                       // RGB 32F
        case 0x0b: return (h * w * 8u) & 0x1ffffff8u;                         // RGBA 16F
        case 0x0c: return (h * w * 6u) & 0x1ffffffeu;                         // RGB 16F
        case 0x0e: case 0x0f: return (h * w * 2u + 7u) >> 3;                  // PVRTC 2 bpp
        case 0x10: case 0x11: return (h * w * 4u + 7u) >> 3;                  // PVRTC 4 bpp
        case 0x12: case 0x15: return ((w * 2u + 6u) & 0xfffffff8u) * ((h + 3u) >> 2);         // bloques 4x4 de 8 bytes
        case 0x13: case 0x14: case 0x1e: return ((w * 4u + 0xcu) & 0xfffffff0u) * ((h + 3u) >> 2);  // bloques 4x4 de 16 bytes
        case 0x16: return (((h + 3u) & 0xfffffffcu) * ((w + 3u) & 0xfffffffcu)) >> 1;
        case 0x17: case 0x18: return ((h + 3u) & 0xfffffffcu) * ((w + 3u) & 0xfffffffcu);
        // Observado: estos dividen por 4 truncando (no redondean hacia arriba) y calculan en coma flotante.
        case 0x19: case 0x1b: case 0x1c:
            return static_cast<std::uint32_t>(toInt32Saturating(static_cast<double>(w >> 2) * static_cast<double>(h >> 2) * 8.0));
        case 0x1a: case 0x1d:
            return static_cast<std::uint32_t>(toInt32Saturating(static_cast<double>(w >> 2) * static_cast<double>(h >> 2) * 16.0));
        // ASTC: bloques de 16 bytes; las divisiones por 5, 6, 10 y 12 del original son multiplicaciones por constantes magicas.
        case 0x1f: return ((w + 4u) / 5u) * ((h + 3u) >> 2) * 0x10u;           // 5x4
        case 0x20: return ((w + 4u) / 5u) * ((h + 4u) / 5u) * 0x10u;           // 5x5
        case 0x21: return ((w + 5u) / 6u) * ((h + 4u) / 5u) * 0x10u;           // 6x5
        case 0x22: return ((w + 5u) / 6u) * ((h + 5u) / 6u) * 0x10u;           // 6x6
        case 0x23: return ((w * 2u + 0xeu) & 0xfffffff0u) * ((h + 4u) / 5u);   // 8x5
        case 0x24: return ((w * 2u + 0xeu) & 0xfffffff0u) * ((h + 5u) / 6u);   // 8x6
        case 0x25: return ((w * 2u + 0xeu) & 0xfffffff0u) * ((h + 7u) >> 3);  // 8x8
        case 0x26: return ((w + 9u) / 10u) * ((h + 4u) / 5u) * 0x10u;          // 10x5
        case 0x27: return ((w + 9u) / 10u) * ((h + 5u) / 6u) * 0x10u;          // 10x6
        case 0x28: return ((w + 9u) / 10u) * ((h + 7u) >> 3) * 0x10u;          // 10x8
        case 0x29: return ((w + 9u) / 10u) * ((h + 9u) / 10u) * 0x10u;         // 10x10
        case 0x2a: return ((w + 0xbu) / 12u) * ((h + 9u) / 10u) * 0x10u;       // 12x10
        case 0x2b: return ((w + 0xbu) / 12u) * ((h + 0xbu) / 12u) * 0x10u;     // 12x12
        default: return 0;  // incluye 0x2c..0x35 (ASTC 3D): el original tambien devuelve 0
    }
}

// Suma los bytes de `mips` niveles para cada cara. El ancho y el alto se reducen a la mitad tras cada nivel y no se restablecen entre
// caras (comportamiento del original). Con 0 caras o 0 niveles, 0.
std::uint32_t TextureReader::totalByteSize(std::uint32_t format, std::uint32_t w, std::uint32_t h, std::uint32_t mips,
                                           std::uint32_t faces) {
    std::uint32_t total = 0;
    if (faces == 0 || mips == 0) return 0;
    for (std::uint32_t f = 0; f != faces; ++f) {
        for (std::uint32_t m = mips; m != 0; --m) {
            total += mipByteSize(format, w, h);
            w = halveClamped(w);
            h = halveClamped(h);
        }
    }
    return total;
}

// Los PVRTC no pueden ser mas pequenos que dos bloques por lado: 16x8 en 2 bpp (0xe/0xf) y 8x8 en 4 bpp (0x10/0x11).
void TextureReader::pvrtcMinimumSize(std::uint32_t format, std::uint32_t* w, std::uint32_t* h) {
    if (format - 0x10u < 2u) {
        if (*w < 9) *w = 8;
    } else if (format - 0xeu < 2u) {
        if (*w < 0x11) *w = 0x10;
    } else {
        return;
    }
    if (*h < 9) *h = 8;
}

// ---------------------------------------------------------------------------------------------------- formatos de pixel

// Formato de una cabecera PVR v3. Si los 32 bits altos del formato de pixel son 0, los bajos son un formato predefinido (PVRTC, ETC,
// DXT, ASTC...) que se traduce con la tabla del binario; un PVRTC (0..3) que no sea cuadrado solo da un aviso. Si no, los 4 bytes bajos
// son los nombres de los canales ("rgba", "rgb", "la", "l") y los altos los bits de cada canal.
std::uint32_t TextureReader::pvrFormat(IMessageSink& messages, const std::uint8_t* header) {
    const std::uint8_t* chans = header + 8;  // +0x08: nombres de canal o indice de formato predefinido
    const std::uint8_t* bits = header + 0xc;  // +0x0c: bits por canal
    if (le32(bits) == 0) {
        const std::uint32_t id = le32(chans);
        if (id < 4 && le32(header + 0x1c) != le32(header + 0x18)) {
            messages.warning(at(kPvr, 54), "PVRTC compressed texture does not have square dimensions!");
        }
        if (id < 0x33 && ((kPvrPredefinedMask >> id) & 1u) != 0) return kPvrPredefinedFormats[id];
        messages.error(at(kPvr, 100), "Unsupported format in PVR texture!");
        return kUnknownFormat;
    }
    const auto chansAre = [&](const char* s, std::size_t n) { return std::memcmp(chans, s, n) == 0; };
    const auto bitsAre = [&](const char* s, std::size_t n) { return std::memcmp(bits, s, n) == 0; };
    // Con el cuarto canal vacio se mira cuantos canales hay (strlen); con cuatro canales se va directo a "rgba".
    const std::size_t channels = chans[3] != 0 ? 4 : std::strlen(reinterpret_cast<const char*>(chans));
    switch (channels) {
        case 1:
            if (chans[0] == 'l' && bits[0] == 8) return 4;  // L8
            break;
        case 2:
            if (chansAre("la", 2) && bitsAre("\x08\x08", 2)) return 3;  // LA88
            break;
        case 3:
            if (chansAre("rgb", 3)) {
                if (bitsAre("\x08\x08\x08", 3)) return 2;  // RGB888
                if (bitsAre("\x05\x06\x05", 3)) return 8;  // RGB565
            }
            break;
        case 4:
            if (chansAre("rgba", 4)) {
                if (bitsAre("\x08\x08\x08\x08", 4)) return 1;  // RGBA8888
                if (bitsAre("\x04\x04\x04\x04", 4)) return 7;  // RGBA4444
                if (bitsAre("\x05\x05\x05\x01", 4)) return 6;  // RGBA5551
            }
            break;
        default: break;
    }
    // Observado: los argumentos van en el orden canal0..canal3, bits0..bits3, no intercalados como sugiere el texto.
    messages.error(at(kPvr, 154), formatText("Invalid RGBA pixel format in PVR texture %c:%d %c:%d %c:%d %c:%d!", chans[0], chans[1],
                                             chans[2], chans[3], bits[0], bits[1], bits[2], bits[3]));
    return kUnknownFormat;
}

// Formato de una cabecera PVR antigua: el byte bajo de las banderas (+0x10) es el tipo de pixel. Los PVRTC 2/4 bpp (0x18/0x19) eligen
// la variante con alfa si la mascara de alfa (+0x28) no es 0; si no son cuadrados solo dan un aviso.
std::uint32_t TextureReader::pvrLegacyFormat(IMessageSink& messages, const std::uint8_t* header) {
    const std::uint32_t flags = le32(header + 0x10);
    if ((flags & 0xfeu) == 0x18 && le32(header + 8) != le32(header + 4)) {
        messages.warning(at(kPvr, 13), "PVRTC compressed texture does not have square dimensions!");
    }
    const bool hasAlpha = le32(header + 0x28) != 0;
    switch (flags & 0xffu) {
        case 0x10: return 7;     // ARGB4444
        case 0x11: return 6;     // ARGB1555
        case 0x12: return 1;     // ARGB8888
        case 0x13: return 8;     // RGB565
        case 0x15: return 2;     // RGB888
        case 0x16: return 4;     // I8
        case 0x17: return 3;     // AI88
        case 0x18: return hasAlpha ? 0xf : 0xe;    // PVRTC 2 bpp
        case 0x19: return hasAlpha ? 0x11 : 0x10;  // PVRTC 4 bpp
        case 0x20: return 0x12;  // DXT1
        case 0x22: return 0x13;  // DXT3
        case 0x24: return 0x14;  // DXT5
        default:
            messages.error(at(kPvr, 37), "Unsupported format in PVR texture!");
            return kUnknownFormat;
    }
}

// Formato de una cabecera DDS (puntero justo detras de "DDS "). Con FourCC (bandera 0x4) solo se aceptan DXT1/3/5, ETC y ATC; con RGB
// (bandera 0x40) se comparan las mascaras de canal, distinguiendo si hay alfa (bandera 0x1).
std::uint32_t TextureReader::ddsFormat(IMessageSink& messages, const std::uint8_t* header) {
    const std::uint32_t flags = le32(header + 0x4c);
    if ((flags & 0x4u) != 0) {
        switch (le32(header + 0x50)) {
            case 0x20435441: return 0x16;  // "ATC "
            case 0x20435445: return 0x15;  // "ETC "
            case 0x31545844: return 0x12;  // "DXT1"
            case 0x33545844: return 0x13;  // "DXT3"
            case 0x35545844: return 0x14;  // "DXT5"
            case 0x49435441: return 0x18;  // "ATCI"
            case 0x41435441: return 0x17;  // "ATCA"
            default:
                messages.error(at(kDds, 19), "Unsupported format in DDS texture!");
                return kUnknownFormat;
        }
    }
    if ((flags & 0x40u) == 0) {
        messages.error(at(kDds, 78), "DDS texture does not have a FourCC or an RGB format!");
        return kUnknownFormat;
    }
    const std::uint32_t r = le32(header + 0x58), g = le32(header + 0x5c), b = le32(header + 0x60), a = le32(header + 0x64);
    if ((flags & 0x1u) != 0) {
        if (r == 0xff000000u && g == 0xff0000u && b == 0xff00u && a == 0xffu) return 1;
        if (r == 0xf000u && g == 0xf00u && b == 0xf0u && a == 0xfu) return 7;
        if (r == 0xf800u && g == 0x7c0u && b == 0x3eu && a == 1u) return 6;
        if (a == 0xffu && r == 0xff00u && b == 0 && g == 0) return 3;
        // Inferido: el pseudo-C no muestra los argumentos; se suponen las cuatro mascaras en el orden del texto.
        messages.error(at(kDds, 51), formatText("Invalid RGBA pixel format in DDS texture r:0x%x g:0x%x b:0x%x a:0x%x!", r, g, b, a));
        return kUnknownFormat;
    }
    if (r == 0xff0000u && g == 0xff00u && b == 0xffu) return 2;
    if (r == 0xf800u && g == 0x7e0u && b == 0x1fu) return 8;
    if (r == 0xffu && b == 0 && g == 0 && a == 0) return 4;
    messages.error(at(kDds, 71), formatText("Invalid RGB pixel format in DDS texture r:0x%x g:0x%x b:0x%x!", r, g, b));  // inferido, igual
    return kUnknownFormat;
}

// ---------------------------------------------------------------------------------------------------- lectura de cabeceras

// Cabecera PVR antigua (52 bytes): tamano de cabecera, alto, ancho, niveles-1, banderas (0x1000 = cubo), ... Los pixeles empiezan
// tras el tamano de cabecera que declara el propio archivo.
bool TextureReader::parseLegacy(IMessageSink& messages) {
    if (end_ < cursor_ + 0x34) return fail(messages, 114, "Not enough data for the header in PVR Legacy texture!");
    const std::uint8_t* h = data_ + cursor_;
    legacyHeader_ = h;
    cursor_ += le32(h);
    width_ = le32(h + 8);
    height_ = le32(h + 4);
    mipCount_ = le32(h + 0xc) + 1;
    faces_ = (le32(h + 0x10) & 0x1000u) != 0 ? 6 : 1;
    format_ = pvrLegacyFormat(messages, h);
    return format_ != kUnknownFormat;
}

// Prepara el lector y lee la cabecera. PVR (1): "PVR\3" = cabecera v3 de 52 bytes mas metadatos (1 superficie; 1 o 6 caras, o 0); la
// marca con los bytes invertidos es un error; cualquier otra cosa se trata como PVR antiguo. PVR antiguo (0): cabecera de 52 bytes.
// DDS (2): "DDS " + cabecera de 124 bytes; un cubo debe traer las seis caras. Otros tipos: se dan por buenos sin leer nada.
bool TextureReader::parse(IMessageSink& messages, int kind, const std::uint8_t* data, std::uint32_t size) {
    if (data == nullptr || size == 0) return false;
    kind_ = kind;
    legacyHeader_ = pvrHeader_ = ddsHeader_ = nullptr;
    width_ = height_ = faces_ = mipCount_ = 0;
    data_ = data;
    cursor_ = 0;
    end_ = size;
    format_ = kUnknownFormat;

    if (kind == static_cast<int>(TextureDataFormat::Pvr)) {
        if (size < 4) return fail(messages, 52, "Not enough data for the PVR version ID!");
        pvrHeader_ = data;
        const std::uint32_t version = le32(data);
        if (version == kPvr3Magic) {
            if (size < 0x34) return fail(messages, 74, "Not enough data for the header in PVR texture!");
            cursor_ = 0x34;
            width_ = le32(data + 0x1c);
            height_ = le32(data + 0x18);
            mipCount_ = le32(data + 0x2c);
            faces_ = le32(data + 0x28);
            if (faces_ > 6 || ((1u << faces_) & 0x43u) == 0) {
                return fail(messages, 87,
                            "Only PVR texture with exactly six (6) cubemap faces supported! No support for missing faces.");
            }
            if (le32(data + 0x24) != 1) {
                return fail(messages, 93, "Only PVR texture with exactly one (1) surface supported! No support for texture arrays.");
            }
            format_ = pvrFormat(messages, data);
            if (format_ == kUnknownFormat) return false;
            cursor_ += le32(data + 0x30);  // salta los metadatos (sin comprobar que quepan)
            return true;
        }
        if (version == kPvr3MagicSwapped) return fail(messages, 60, "PVR header endianess does not match!");
        kind_ = static_cast<int>(TextureDataFormat::PvrLegacy);  // no es v3: se reintenta como PVR antiguo
        pvrHeader_ = nullptr;
        return parseLegacy(messages);
    }
    if (kind == static_cast<int>(TextureDataFormat::Dds)) {
        if (size < 4) return fail(messages, 141, "Not enough data for magic word in DDS texture!");
        const std::uint32_t magic = le32(data);
        cursor_ = 4;
        if (magic != kDdsMagic) return fail(messages, 150, "DDS data doesn't start with required magic word!");
        if (size < 0x80) return fail(messages, 156, "Not enough data for the header in DDS texture!");
        ddsHeader_ = data + 4;
        cursor_ = 0x80;
        width_ = le32(data + 0x10);
        height_ = le32(data + 0xc);
        mipCount_ = le32(data + 0x1c);
        if (mipCount_ == 0) mipCount_ = 1;
        const std::uint32_t caps2 = le32(data + 0x70);
        if ((caps2 & 0x200u) == 0) {
            faces_ = 1;
        } else {
            if ((~caps2 & 0xfc00u) != 0) {
                return fail(messages, 179,
                            "Only DDS texture with exactly six (6) cubemap faces supported! No support for missing faces.");
            }
            faces_ = 6;
        }
        format_ = ddsFormat(messages, ddsHeader_);
        return format_ != kUnknownFormat;
    }
    if (kind != static_cast<int>(TextureDataFormat::PvrLegacy)) return true;
    return parseLegacy(messages);
}

// ---------------------------------------------------------------------------------------------------- datos de un nivel

// Recorre los datos desde el cursor sumando el tamano de cada nivel hasta llegar a la cara y el nivel pedidos. Las salidas reciben el
// puntero, los bytes, el ancho y el alto del ultimo bloque mirado; devuelve true solo si el bloque pedido cabe entero en los datos.
// Si el desplazamiento se sale de los datos se devuelve un puntero nulo (el original dejaria un puntero fuera de rango).
bool TextureReader::mipData(std::uint32_t face, std::uint32_t level, const std::uint8_t** out, std::uint32_t* bytes,
                            std::uint32_t* w, std::uint32_t* h) const {
    if (face >= faces_ || level >= mipCount_) return false;
    std::uint64_t pos = cursor_;
    const auto publish = [&](std::uint64_t p) { *out = p <= end_ ? data_ + p : nullptr; };
    publish(pos);
    if (kind_ == static_cast<int>(TextureDataFormat::Pvr)) {
        // PVR v3: nivel 0 de todas las caras, luego nivel 1 de todas, etc.
        *w = width_;
        *h = height_;
        for (std::uint32_t mip = 0;;) {
            *bytes = mipByteSize(format_, *w, *h);
            std::uint64_t next = pos + *bytes;
            if (mip == level) {
                if (next > end_ || face == 0) return next <= end_;
                for (std::uint32_t f = 1;; ++f) {
                    pos = next;
                    publish(pos);
                    if (f >= faces_) break;  // no ocurre: face < faces_
                    *bytes = mipByteSize(format_, *w, *h);
                    next = pos + *bytes;
                    if (next > end_ || face == f) return next <= end_;
                }
            } else {
                if (next > end_) return false;
                for (std::uint32_t f = 0;;) {
                    pos = next;
                    publish(pos);
                    if (++f >= faces_) break;
                    *bytes = mipByteSize(format_, *w, *h);
                    next = pos + *bytes;
                    if (next > end_) return false;
                }
            }
            ++mip;
            *w = halveClamped(*w);
            *h = halveClamped(*h);
            if (mip >= mipCount_) return false;
        }
    }
    // PVR antiguo y DDS: todos los niveles de la cara 0, luego los de la cara 1, etc.
    for (std::uint32_t fc = 0;;) {
        *w = width_;
        *h = height_;
        for (std::uint32_t lv = 0; lv < mipCount_; ++lv) {
            *bytes = mipByteSize(format_, *w, *h);
            const std::uint64_t next = pos + *bytes;
            if (fc == face) {
                if (next > end_ || level == lv) return next <= end_;
            } else if (next > end_) {
                return false;
            }
            pos = next;
            publish(pos);
            *w = halveClamped(*w);
            *h = halveClamped(*h);
        }
        if (++fc >= faces_) return false;
    }
}

}  // namespace rr3::render
