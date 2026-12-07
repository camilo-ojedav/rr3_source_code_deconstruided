// rr3::render - interfaces con las que mtTextureGL habla con el resto del motor.
//
// El original llama directamente a los envoltorios `wrapper_glXxx(args..., archivo, linea)` y a metodos virtuales de
// mtRender, y lee varios globales. Aqui todo eso se separa en interfaces pequenas para poder reconstruir y PROBAR la
// logica de textura sin un contexto OpenGL. Los argumentos `archivo, linea` de los envoltorios se omiten.
//
// Trazabilidad: las direcciones son las de libRealRacing3.so en Ghidra (base de carga 0x100000). Cada metodo cita el envoltorio/funcion de la 14.0.1 (direccion Ghidra, base 0x100000) de la que sale.
#pragma once

#include <cstdint>
#include <string>

#include "rr3/render/GlTypes.hpp"

namespace rr3::render {

// mtTextureTargets (campo +0xa0 de mtTexture): 0 = 2D, 1 = cubo. Confirmado por CreateEmpty (isCube ? 1 : 0).
enum class TextureTarget : std::uint32_t { Texture2D = 0, CubeMap = 1 };

// Llamadas a OpenGL que usa mtTextureGL (envoltorios wrapper_gl* de las direcciones 0x138b0bc..0x138d28c).
class IGlApi {
public:
    virtual ~IGlApi() = default;
    virtual void genTextures(int n, std::uint32_t* names) = 0;                        // custom_glGenTextures (0x138b0c0)
    virtual void texParameteri(gl::Enum target, gl::Enum pname, int param) = 0;        // wrapper_glTexParameteri (0x138b79c)
    virtual void texParameterf(gl::Enum target, gl::Enum pname, float param) = 0;      // wrapper_glTexParameterf (0x138b77c)
    virtual void getFloatv(gl::Enum pname, float* out) = 0;                            // wrapper_glGetFloatv (0x138b4bc)
    virtual void pixelStorei(gl::Enum pname, int param) = 0;                           // wrapper_glPixelStorei
    virtual void enable(gl::Enum cap) = 0;                                             // wrapper_glEnable
    virtual gl::Enum getError() = 0;                                                   // wrapper_glGetError
    virtual void generateMipmap(gl::Enum target) = 0;                                  // wrapper_glGenerateMipmap
    virtual void bindTexture(gl::Enum target, std::uint32_t name) = 0;                 // wrapper_glBindTexture
    virtual void texImage2D(gl::Enum target, int level, gl::Enum internalFormat, int w, int h, int border,
                            gl::Enum format, gl::Enum type, const void* data) = 0;     // wrapper_glTexImage2D
    virtual void texSubImage2D(gl::Enum target, int level, int x, int y, int w, int h, gl::Enum format,
                               gl::Enum type, const void* data) = 0;                    // wrapper_glTexSubImage2D
    virtual void compressedTexImage2D(gl::Enum target, int level, gl::Enum internalFormat, int w, int h, int border,
                                      std::uint32_t imageSize, const void* data) = 0;   // custom_glCompressedTexImage2D
    virtual void compressedTexSubImage2D(gl::Enum target, int level, int x, int y, int w, int h, gl::Enum format,
                                         std::uint32_t imageSize, const void* data) = 0;  // wrapper_glCompressedTexSubImage2D
};

// Metodos de mtRender (objeto global *PTR_DAT_0206df50) que usa mtTextureGL.
class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;
    virtual void bindTexture(TextureTarget target, std::uint32_t name) = 0;  // mtRender::bindTexture(mtTextureTargets, uint), vtable +0xc8
    virtual void assignTexture(TextureTarget target, std::uint32_t name) = 0;  // mtRender::assignTexture (0x1588d0c lo llama)
    virtual void deleteTextures(int n, const std::uint32_t* names) = 0;        // mtRender::deleteTextures, vtable +0xd8 (inferido)
    virtual bool shouldUseTrilinearFiltering() const = 0;                      // mtRender::shouldUseTrilinearFiltering, vtable +0xf0
    virtual void selectTextureUnit(int unit) = 0;                              // vtable +0x3b8, se llama con 0 antes de enlazar (nombre inferido)
    virtual void checkErrors(const char* where) = 0;                           // mtRender::checkErrors(char const*), vtable +0x528
};

// Capacidades del renderizador (objeto *PTR_DAT_0206f970).
struct RenderCaps {
    int glMajorVersion = 3;             // +0x0c: GL_TEXTURE_MAX_LEVEL solo si > 2; mipmaps no-POT solo si >= 3 (inferido)
    bool anisotropicFiltering = false;  // +0x82
    bool npotSupported = true;          // +0xbb (== 0 => hay que escalar a potencia de dos si glMajorVersion < 2)
    // Banderas que consulta mtGLWrapper::IsFormatSupported (0x138ac48), nombradas por su offset. El significado sale de los formatos
    // que habilitan (inferido): f32 ASTC, f47 ASTC 3D (junto con f32), f35 ETC1, f51 ATC, f81 DXT, f8e PVRTC, fc0 ETC2/EAC,
    // f48 float 32, f4a float 16, f39 + f3f textura de profundidad empaquetada, f62 / f83 BGRA8888.
    bool f32 = false, f35 = false, f39 = false, f3f = false, f47 = false, f48 = false, f4a = false;
    bool f51 = false, f62 = false, f81 = false, f83 = false, f8e = false, fc0 = false;
};

// Informacion de formatos (mtGLWrapper::* y mtTextureReader::*). Dependen de la tabla de formatos aun sin reconstruir.
class IFormatInfo {
public:
    virtual ~IFormatInfo() = default;
    virtual bool isSupported(std::uint32_t format) const = 0;          // mtGLWrapper::IsFormatSupported
    virtual bool isCompressed(std::uint32_t format) const = 0;         // FUN_0138adc8
    virtual gl::Enum glInternalFormat(std::uint32_t format) const = 0;  // mtGLWrapper::GetGLInternalFormat
    virtual gl::Enum glDataFormat(std::uint32_t format) const = 0;      // mtGLWrapper::GetGLDataFormat
    virtual gl::Enum glDataType(std::uint32_t format) const = 0;        // mtGLWrapper::GetGLDataType
    // mtTextureReader::GetTotalByteSize(format, w, h, mipLevels, faces)
    virtual std::uint32_t totalByteSize(std::uint32_t format, int w, int h, int mipLevels, int faces) const = 0;
    // FUN_01399e7c: bytes minimos de un nivel (formato, w, h)
    virtual std::uint32_t levelByteSize(std::uint32_t format, int w, int h) const = 0;
};

// Decodificador de TGA (fmTGA::LoadTGAFromMemory). Devuelve false si falla; `pixels` pasa a ser propiedad del llamador.
class ITgaDecoder {
public:
    virtual ~ITgaDecoder() = default;
    virtual bool decode(const std::uint8_t* data, std::uint32_t size, std::uint8_t** pixels, int* width, int* height,
                        int* channels) = 0;
};

// ShowMessageWithCancelId(2, "<archivo>:<linea>", texto): mensaje de error del motor.
class IMessageSink {
public:
    virtual ~IMessageSink() = default;
    virtual void error(const std::string& location, const std::string& text) = 0;
    // ShowMessageWithCancelId(1, ...): el lector de texturas lo usa para avisos que no detienen la carga (inferido: 1 = aviso,
    // 2 = error). Por defecto se trata como un error para que las implementaciones existentes no tengan que cambiar.
    virtual void warning(const std::string& location, const std::string& text) { error(location, text); }
};

// Estado global compartido por todas las texturas (varios punteros PTR_DAT_* del original).
struct TextureGlobals {
    int contextKind = 1;               // **PTR_DAT_0206df38: 0 = sin contexto GL (casi todo vuelve pronto); 2 y 4 = no hace falta glEnable(TEXTURE_2D) (inferido)
    int errorTextureName = -1;         // *PTR_DAT_02076c70: nombre GL de la textura de error compartida (-1 = aun no creada)
    int totalDataBytes = 0;            // *PTR_DAT_02076c78: suma de bytes de todas las texturas
    bool anisotropyEnabled = false;    // *PTR_DAT_0207a1e8 (lo escribe FUN_01581f68)
    int defaultMipSkip = 0;            // *PTR_DAT_0206f960 (lo escribe FUN_01581f58)
    // Reserva de nombres GL: custom_glGenTextures(32) y se reparten de uno en uno (DAT_020b5db0 / DAT_02089e7c).
    static constexpr int kPoolSize = 32;
    std::uint32_t namePool[kPoolSize] = {};
    int namePoolNext = kPoolSize;      // valor inicial inferido: >= 32 fuerza la primera reserva
};

}  // namespace rr3::render
