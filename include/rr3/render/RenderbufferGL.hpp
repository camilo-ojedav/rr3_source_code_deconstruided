// rr3::render::Renderbuffer / RenderbufferGL - reconstruccion de mtRenderbuffer (la base, sin GL) y de mtRenderbufferGL
// (src/mt3D/OpenGL/mtFramebufferGL.cpp, lineas 29..0xf2). Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x12d6c38..0x12d7358 (CheckBufferFormatSupported, GetBufferFormatFromTexFormat, Init, Adopt, Free, FreeID,
// destructores), FUN_012d7f50 (nombre GL), el constructor FUN_01576c94, mtFactory::newRenderbuffer (0x1576c24) y los metodos por defecto
// de la base (FUN_012b6574, 0x12b78cc..0x12b78dc). El orden de los metodos virtuales se leyo de las vtables del binario (mtRenderbuffer en
// 0x1fbed88, mtRenderbufferGL en 0x1fbf720 y su subobjeto VolatileObject en 0x1fbf760; relocaciones RELATIVE del ELF). Direcciones con base de carga 0x100000.
// Estado: RECONSTRUCTED + TESTED con un GL falso; nada VERIFIED contra el binario en ejecucion. Los nombres vienen de una version anterior (7.6.0).
//
// Jerarquia (igual que el original): Renderbuffer = mtRenderbuffer, la base de 0x20 bytes que crea la fabrica sin contexto GL (solo guarda
// los parametros). RenderbufferGL = mtRenderbufferGL, hereda de Renderbuffer y de VolatileObjectGL (subobjeto en +0x20) y se registra en
// el gestor de objetos volatiles con el handler nulo; nadie lo recrea solo (el callback del handler nulo es un `ret`).
//
// Que NO esta reconstruido: el gestor global (PTR_DAT_02070428) se inyecta en RenderbufferServices.
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x00 vtable   +0x08 tipo de almacenamiento (0 color, 1 profundidad, 2 stencil, 3 profundidad+stencil)   +0x0c formato de textura (i)
//   +0x10/+0x14 ancho/alto   +0x18 muestras MSAA   (fin de mtRenderbuffer, 0x20; valores iniciales leidos del binario en 0x48a550: tipo 0, formato 0x36, ancho 0, alto 0; muestras 0 las pone el constructor)
//   +0x20 VolatileObject (+0x38 su palabra de estado: bit 31 puesto, o sea < 0 = recursos GL vivos)   +0x3c nombre GL   +0x40 el nombre es nuestro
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
    const FramebufferCaps& caps;       // mismo objeto de capacidades (*PTR_DAT_0206f970) que usa FramebufferGL; contextKind decide la fabrica
    VolatileManager& volatileManager;  // el gestor unico del motor (PTR_DAT_02070428); solo lo usa RenderbufferGL
};

// mtRenderbuffer: la base. Sin contexto GL es el renderbuffer que se usa tal cual; solo recuerda los parametros de Init.
class Renderbuffer : public IRenderbuffer {
public:
    // Tipos de almacenamiento (campo +0x08).
    static constexpr int kColor = 0, kDepth = 1, kStencil = 2, kDepthStencil = 3;
    // Valor inicial del formato (leido del binario) (+0x0c) y el que CreateAttachments da a profundidad/stencil; Init lo rechaza para color (inferido: "ninguno").
    static constexpr std::uint32_t kNoFormat = 0x36;

    Renderbuffer() = default;            // tipo 0, formato 0x36, tamano 0x0, sin muestras
    ~Renderbuffer() override = default;  // FUN_012b78dc: vacio
    Renderbuffer(const Renderbuffer&) = delete;
    Renderbuffer& operator=(const Renderbuffer&) = delete;

    // --- IRenderbuffer
    int storageType() const override { return type_; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    std::uint32_t glId() const override { return 0; }  // vtable +0x18: FUN_012b78d4 (la base no tiene nombre GL)
    void destroy() override { delete this; }           // vtable +0x28 (destructor con delete)

    // --- estado (solo lectura)
    std::uint32_t format() const { return format_; }  // +0x0c
    int samples() const { return samples_; }          // +0x18

    // --- metodos virtuales propios, en el orden de la vtable
    virtual void init(int type, int width, int height, std::uint32_t texFormat, int samples);  // +0x00: FUN_012b6574, solo guarda
    virtual void adopt(std::uint32_t glName);                                                  // +0x08: FUN_012b78cc, no hace nada
    virtual void free();                                                                       // +0x10: FUN_012b78d0, no hace nada

protected:
    int type_ = kColor;
    std::uint32_t format_ = kNoFormat;
    int width_ = 0, height_ = 0;
    int samples_ = 0;
};

// mtRenderbufferGL: el renderbuffer con un objeto de OpenGL. Tambien es un objeto volatil (contexto perdido = su nombre GL ya no existe).
class RenderbufferGL : public Renderbuffer, public VolatileObjectGL {
public:
    explicit RenderbufferGL(const RenderbufferServices& services);  // FUN_01576c94: sin nombre GL; se registra con el handler nulo
    ~RenderbufferGL() override;                                      // 0x12d71f4 / 0x12d72dc
    RenderbufferGL(const RenderbufferGL&) = delete;
    RenderbufferGL& operator=(const RenderbufferGL&) = delete;

    std::uint32_t glId() const override { return glName_; }  // FUN_012d7f50 (+0x3c)
    bool ownsName() const { return ownsName_; }               // +0x40

    // 0x12d6c38: false (tras un mensaje) si tipo y formato no se pueden crear. Solo mira el tipo 0 (color).
    static bool checkBufferFormatSupported(const FramebufferCaps& caps, IMessageSink& messages, int type, std::uint32_t texFormat);
    // 0x12d6ca4: formato interno GL de un formato de textura (tabla DAT_00615a24, leida del binario); 0 con mensaje si no esta soportado.
    static gl::Enum bufferFormatFromTexFormat(IMessageSink& messages, std::uint32_t texFormat);

    // 0x12d6cf8: crea el renderbuffer propio (tipo, tamano, formato de textura, muestras MSAA) y reserva su almacenamiento.
    void init(int type, int width, int height, std::uint32_t texFormat, int samples) override;
    void adopt(std::uint32_t glName) override;  // 0x12d7070: adopta un renderbuffer externo y lee su tamano
    void free() override;                       // 0x12d714c
    void freeId();                              // 0x12d71a0 (identica a free; no esta en la vtable)

private:
    void error(const char* file, int line, const char* text);
    void freeGlName();  // cuerpo comun de free/freeId/destructor

    RenderbufferServices s_;
    std::uint32_t glName_ = 0;
    bool ownsName_ = false;
};

// mtFactory::newRenderbuffer (0x1576c24): sin contexto (caps.contextKind == 0) un Renderbuffer base (0x20 bytes); con contexto un
// RenderbufferGL (0x48 bytes). El llamador es el dueno (destroy()).
Renderbuffer* newRenderbuffer(const RenderbufferServices& services);

// Lo que hace mtFramebuffer::CreateAttachments con cada renderbuffer: lo pide a la fabrica y llama a Init (vtable +0x00). Sirve para
// implementar IFramebufferHost::newRenderbuffer.
Renderbuffer* createRenderbuffer(const RenderbufferServices& services, int type, int width, int height, std::uint32_t texFormat, int samples);

}  // namespace rr3::render
