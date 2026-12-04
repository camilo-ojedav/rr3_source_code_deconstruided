// rr3::render - constantes de OpenGL usadas por el motor mt3D.
//
// Solo los valores que aparecen como literales en el pseudocodigo de mtTextureGL
// (src/mt3D/OpenGL/mtTextureGL.cpp del original). Los nombres son los de Khronos; los valores
// se leyeron de las llamadas a wrapper_glTexParameteri & co. en la 14.0.1.
#pragma once

#include <cstdint>

namespace rr3::render::gl {

using Enum = std::uint32_t;

inline constexpr Enum kTexture2D = 0x0DE1;
inline constexpr Enum kTextureCubeMap = 0x8513;
inline constexpr Enum kTextureCubeMapPositiveX = 0x8515;  // +X,-X,+Y,-Y,+Z,-Z = 0x8515..0x851A
inline constexpr Enum kTextureCubeMapFaces = 6;

inline constexpr Enum kTextureMagFilter = 0x2800;
inline constexpr Enum kTextureMinFilter = 0x2801;
inline constexpr Enum kTextureWrapS = 0x2802;
inline constexpr Enum kTextureWrapT = 0x2803;
inline constexpr Enum kTextureMaxLevel = 0x813D;
inline constexpr Enum kTextureMaxAnisotropy = 0x84FE;     // GL_TEXTURE_MAX_ANISOTROPY_EXT
inline constexpr Enum kMaxTextureMaxAnisotropy = 0x84FF;  // GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT

inline constexpr Enum kNearest = 0x2600;
inline constexpr Enum kLinear = 0x2601;
inline constexpr Enum kLinearMipmapNearest = 0x2701;
inline constexpr Enum kLinearMipmapLinear = 0x2703;
inline constexpr Enum kRepeat = 0x2901;
inline constexpr Enum kClampToEdge = 0x812F;

inline constexpr Enum kUnpackAlignment = 0x0CF5;
inline constexpr Enum kRgb = 0x1907;
inline constexpr Enum kRgba = 0x1908;
inline constexpr Enum kUnsignedByte = 0x1401;
inline constexpr Enum kUnsignedShort4444 = 0x8033;
inline constexpr Enum kNoError = 0;

// Shaders y programas (mtShaderGL.cpp; literales de las llamadas a wrapper_glGetShaderiv & co.)
inline constexpr Enum kFragmentShader = 0x8B30;
inline constexpr Enum kVertexShader = 0x8B31;
inline constexpr Enum kCompileStatus = 0x8B81;
inline constexpr Enum kLinkStatus = 0x8B82;
inline constexpr Enum kInfoLogLength = 0x8B84;
inline constexpr Enum kProgramBinaryRetrievableHint = 0x8257;
inline constexpr Enum kProgramBinaryLength = 0x8741;
inline constexpr Enum kNumProgramBinaryFormats = 0x87FE;

}  // namespace rr3::render::gl
