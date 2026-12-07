// rr3::render::TextureFormatInfo - reconstruccion de las consultas de formato de mtGLWrapper (IsFormatSupported, GetGLInternalFormat,
// GetGLDataFormat, GetGLDataType y la prueba de "comprimido") junto con los tamanos de mtTextureReader. Real Racing 3 14.0.1 ARM64.
//
// Es la implementacion real de IFormatInfo que usa TextureGL: traduce el formato interno del motor (mtTextureFormat, 0..0x35; 0x36 =
// desconocido) a las constantes de OpenGL y dice si el dispositivo lo admite segun las capacidades del renderizador.
//
// Fuente: pseudo-C de Ghidra de 0x138ac48 (IsFormatSupported), FUN_0138adc8 (comprimido), 0x138add8 (GetGLInternalFormat), 0x138afb0 y
// 0x138afd0 (GetGLDataFormat / GetGLDataType, tablas DAT_00618694 y DAT_0061876c de 54 entradas copiadas del binario). Direcciones con
// base de carga 0x100000. Estado: RECONSTRUCTED + TESTED; nada VERIFIED contra el binario en ejecucion.
//
// Formatos (inferidos de los tamanos por pixel y de las constantes GL): 0 BGRA8, 1 RGBA8, 2 RGB8, 3 LA8, 4 L8, 5 A8, 6 RGBA5551,
// 7 RGBA4444, 8 RGB565, 9 RGBA32F, 0xa RGB32F, 0xb RGBA16F, 0xc RGB16F, 0xd profundidad+stencil, 0xe..0x11 PVRTC, 0x12..0x14 DXT1/3/5,
// 0x15 ETC1, 0x16..0x18 ATC, 0x19..0x1d ETC2/EAC, 0x1e..0x2b ASTC 2D (4x4..12x12),
// 0x2c..0x35 ASTC 3D (3x3x3..6x6x6; el binario les da las constantes OES 0x93c0..0x93c9).
#pragma once

#include <cstdint>

#include "rr3/render/Backend.hpp"

namespace rr3::render {

class TextureFormatInfo : public IFormatInfo {
public:
    explicit TextureFormatInfo(const RenderCaps& caps) : caps_(caps) {}

    bool isSupported(std::uint32_t format) const override;            // 0x138ac48
    bool isCompressed(std::uint32_t format) const override;           // FUN_0138adc8: 0xe..0x35
    gl::Enum glInternalFormat(std::uint32_t format) const override;   // 0x138add8
    gl::Enum glDataFormat(std::uint32_t format) const override;       // 0x138afb0
    gl::Enum glDataType(std::uint32_t format) const override;         // 0x138afd0
    std::uint32_t totalByteSize(std::uint32_t format, int w, int h, int mipLevels, int faces) const override;  // GetTotalByteSize
    std::uint32_t levelByteSize(std::uint32_t format, int w, int h) const override;                            // FUN_01399e7c

private:
    const RenderCaps& caps_;
};

}  // namespace rr3::render
