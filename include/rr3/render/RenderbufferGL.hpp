// rr3::render::RenderbufferGL - reconstruccion de mtRenderbufferGL (src/mt3D/OpenGL/mtFramebufferGL.cpp, lineas 29..0xf2) junto con los campos
// de la base mtRenderbuffer que usa. Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x12d6c38..0x12d7358 (CheckBufferFormatSupported, GetBufferFormatFromTexFormat, Init, Adopt, Free, FreeID,
// destructores) y del constructor FUN_01576c94 (llamado desde mtFactory::newRenderbuffer 0x1576c24). Direcciones con base de carga 0x100000.
// Estado: RECONSTRUCTED + TESTED con un GL falso; nada VERIFIED contra el binario en ejecucion. Los nombres vienen de una version anterior (7.6.0).
//
// Que NO esta reconstruido: el registro en VolatileManager (FUN_01629f48, aqui solo existe `setVolatileIndex`) y la variante sin GL de
// mtRenderbuffer (objeto de 0x20 bytes que crea mtFactory cuando el contexto es 0).
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x00 vtable   +0x08 tipo de almacenamiento (0 color, 1 profundidad, 2 stencil, 3 profundidad+stencil)   +0x0c formato de textura (i)
//   +0x10/+0x14 ancho/alto   +0x18 muestras MSAA   +0x20 VolatileObject (+0x38 su indice, < 0 = no registrado)   +0x3c nombre GL   +0x40 el nombre es nuestro
#pragma once

#include <cstdint>

#include "rr3/render/FramebufferGL.hpp"

namespace rr3::render {

// Llamadas a OpenGL de mtRenderbufferGL (envoltorios wrapper_glGenRenderbuffers, wrapper_glBindRenderbuffer, wrapper_glRenderbufferStorage...).
class IRenderbufferGlApi {
public:
    virtual ~IRenderbufferGlApi() = default;
    virtual void genRenderbuffers(int n, std::uint32_t* ids) = 0;
    virtual void deleteRenderbuffers(int n, const std::uint32_t* ids) = 0;
    virtual void bindRenderbuffer(gl::Enum target, std::uint32_t id) = 0;
    virtual void renderbufferStorage(gl::Enum target, gl::Enum internalFormat, int width, int height) = 0;
    virtual void renderbufferStorageMultisample(gl::Enum target, int samples, gl::Enum internalFormat, int width, int height) = 0;  // ...MT
    // wrapper_glGetIntegerv: el original deja un valor inicial en `*out` y GL lo sobrescribe; una implementacion que no escriba lo conserva.
    virtual void getIntegerv(gl::Enum pname, int* out) = 0;
    virtual void getRenderbufferParameteriv(gl::Enum target, gl::Enum pname, int* out) = 0;
};

// mtRender vtable +0x528 (checkErrors(char const*)), que Init llama justo despues de leer GL_MAX_SAMPLES.
class IRenderbufferHost {
public:
    virtual ~IRenderbufferHost() = default;
    virtual void checkErrors(const char* where) = 0;
};

struct RenderbufferServices {
    IRenderbufferGlApi& gl;
    IRenderbufferHost& host;
    IMessageSink& messages;
    const FramebufferCaps& caps;  // mismo objeto de capacidades (*PTR_DAT_0206f970) que usa FramebufferGL
};

class RenderbufferGL : public IRenderbuffer {
public:
    // Tipos de almacenamiento (campo +0x08).
    static constexpr int kColor = 0, kDepth = 1, kStencil = 2, kDepthStencil = 3;

    explicit RenderbufferGL(const RenderbufferServices& services);  // FUN_01576c94: sin nombre GL, no propio
    ~RenderbufferGL() override;                                      // 0x12d71f4 / 0x12d72dc
    RenderbufferGL(const RenderbufferGL&) = delete;
    RenderbufferGL& operator=(const RenderbufferGL&) = delete;

    // --- IRenderbuffer
    int storageType() const override { return type_; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    std::uint32_t glId() const override { return glName_; }
    void destroy() override { delete this; }  // vtable +0x28 (destructor con delete)

    // --- estado (solo lectura)
    std::uint32_t format() const { return format_; }  // +0x0c
    int samples() const { return samples_; }          // +0x18
    bool ownsName() const { return ownsName_; }       // +0x40
    void setVolatileIndex(int index) { volatileIndex_ = index; }  // +0x38 (VolatileManager no esta reconstruido)

    // 0x12d6c38: false (tras un mensaje) si tipo y formato no se pueden crear. Solo mira el tipo 0 (color).
    static bool checkBufferFormatSupported(const FramebufferCaps& caps, IMessageSink& messages, int type, std::uint32_t texFormat);
    // 0x12d6ca4: formato interno GL de un formato de textura (tabla DAT_00615a24); 0 con mensaje si no esta soportado.
    static gl::Enum bufferFormatFromTexFormat(IMessageSink& messages, std::uint32_t texFormat);

    // 0x12d6cf8: crea el renderbuffer propio (tipo, tamano, formato de textura, muestras MSAA) y reserva su almacenamiento.
    void init(int type, int width, int height, std::uint32_t texFormat, int samples);
    void adopt(std::uint32_t glName);  // 0x12d7070: adopta un renderbuffer externo y lee su tamano
    void free();                       // 0x12d714c
    void freeId();                     // 0x12d71a0 (identica a free)

private:
    void error(const char* file, int line, const char* text);
    void freeGlName();  // cuerpo comun de free/freeId/destructor

    RenderbufferServices s_;
    int type_ = 0;
    std::uint32_t format_ = 0;
    int width_ = 0, height_ = 0;
    int samples_ = 0;
    int volatileIndex_ = INT32_MIN;
    std::uint32_t glName_ = 0;
    bool ownsName_ = false;
};

}  // namespace rr3::render
