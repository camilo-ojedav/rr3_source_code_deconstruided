// rr3::render::FramebufferGL - reconstruccion de mtFramebufferGL (src/mt3D/OpenGL/mtFramebufferGL.cpp) junto con la parte de su clase base
// mtFramebuffer (src/mt3D/mtFramebuffer.cpp) que usa: adjuntos, comprobaciones de tamano/tipo y capacidades. Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de las funciones 0x12d73d4..0x12d7f50 (mtFramebufferGL) y 0x12b64e8..0x12b76ec (mtFramebuffer); direcciones con
// base de carga 0x100000. Nombres tomados de una version anterior (7.6.0). Estado: RECONSTRUCTED + TESTED con un GL falso; nada VERIFIED contra el binario en ejecucion.
//
// Que NO esta reconstruido: CreateAttachments (0x12b6954, crea los adjuntos con formatos), las tres variantes de Attach() que solo
// reenvian por vtable, el constructor de mtFramebufferGL y el registro en VolatileManager (aqui solo existe `setVolatileIndex`).
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x00 vtable   +0x08 read buffer (0 ninguno, 1 BACK, 2..5 COLOR_ATTACHMENT0..3)   +0x0c..+0x23 seis draw buffers (mismos codigos)
//   +0x24 numero de draw buffers   +0x28/+0x2c ancho/alto   +0x30..+0x14f nueve adjuntos de 0x20 bytes (ver Attachment)
//   +0x150 VolatileObject (+0x168 indice, < 0 = no registrado)   +0x16c nombre GL   +0x170 el nombre es nuestro (no adoptado)
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "rr3/render/Backend.hpp"

namespace rr3::render {

// Renderbuffer (mtRenderbuffer). Metodos virtuales usados: +0x18 (nombre GL), +0x28 (destructor con delete).
class IRenderbuffer {
public:
    virtual ~IRenderbuffer() = default;
    virtual int storageType() const = 0;         // +0x08: 0 color, 1 profundidad, 2 stencil, 3 profundidad+stencil (inferido de las mascaras de AttachInternal)
    virtual int width() const = 0;               // +0x10
    virtual int height() const = 0;              // +0x14
    virtual std::uint32_t glId() const = 0;      // vtable +0x18
    virtual void destroy() = 0;                  // vtable +0x28
};

// Lo que mtFramebuffer necesita de una textura (campos +0x2c/+0x30/+0x50/+0x54 y vtable +0x30). TextureGL la implementa.
class IFramebufferTexture {
public:
    virtual ~IFramebufferTexture() = default;
    virtual int storageWidth() const = 0;       // +0x2c
    virtual int storageHeight() const = 0;      // +0x30
    virtual std::uint32_t format() const = 0;   // +0x50 (0xd = formato de profundidad, inferido)
    virtual bool isCube() const = 0;            // +0x54
    virtual std::uint32_t glName() const = 0;   // vtable +0x30
};

// Llamadas a OpenGL de mtFramebufferGL (envoltorios glGenFramebuffers 0x138..., glFramebuffer*, glCheckFramebufferStatus, glGetIntegerv).
class IFramebufferGlApi {
public:
    virtual ~IFramebufferGlApi() = default;
    virtual void genFramebuffers(int n, std::uint32_t* ids) = 0;                                                // wrapper_glGenFramebuffers
    virtual void framebufferRenderbuffer(gl::Enum target, gl::Enum attachment, gl::Enum rbTarget, std::uint32_t rb) = 0;
    virtual void framebufferTexture2D(gl::Enum target, gl::Enum attachment, gl::Enum texTarget, std::uint32_t tex, int level) = 0;
    virtual void framebufferTexture2DMultisample(gl::Enum target, gl::Enum attachment, gl::Enum texTarget, std::uint32_t tex, int level,
                                                 int samples) = 0;                                              // wrapper_glFramebufferTexture2DMultisampleMT
    virtual gl::Enum checkFramebufferStatus(gl::Enum target) = 0;                                               // wrapper_glCheckFramebufferStatus
    virtual int getIntegerv(gl::Enum pname) = 0;                                                                // wrapper_glGetIntegerv (un valor)
};

// Metodos de mtRender (*PTR_DAT_0206df50) y de otros gestores que usa el framebuffer. Los nombres de los slots son inferidos.
class IFramebufferHost {
public:
    virtual ~IFramebufferHost() = default;
    virtual void bindFramebuffer(const void* framebuffer) = 0;                     // mtRender vtable +0x78: deja este FBO como actual (inferido)
    virtual void setCurrentFramebuffer(const void* framebuffer) = 0;               // mtRender vtable +0x88: lo usa Adopt antes de leer el estado GL (inferido)
    virtual void deleteFramebuffers(int n, const std::uint32_t* ids) = 0;          // mtRender vtable +0x90
    virtual void framebufferDestroyed(const void* framebuffer) = 0;                // mtRender vtable +0x98, desde ~mtFramebuffer
    virtual void releaseTexture(IFramebufferTexture* texture) = 0;                 // mtTextureManager::release
    virtual void printError(const std::string& text) = 0;                          // printf_error(char const*, ...)
};

// Capacidades del renderizador (*PTR_DAT_0206f970, offsets entre parentesis) y contexto (**PTR_DAT_0206df38).
struct FramebufferCaps {
    int contextKind = 1;            // **PTR_DAT_0206df38: 0 = sin contexto, todas las preguntas de soporte devuelven false
    int glMajorVersion = 3;         // +0x0c
    bool f3f = false, f4a = false, f69 = false, fbe = false, fbf = false;          // IsPackedDepthStencil / IsFloat
    bool f73 = false, f8a = false, f5f = false, fb4 = false, fb5 = false, f56 = false, f55 = false;  // IsMultisample(Texture)
    bool f37 = false;  // +0x37: mtRenderbufferGL::Init elige DEPTH_COMPONENT24 (true) o 16 (false) (inferido: "depth24 soportado")
    bool f95 = false;  // +0x95: con f37 false, elige DEPTH_COMPONENT16_NONLINEAR_NV (true) o DEPTH_COMPONENT16 (inferido)
};

struct FramebufferServices {
    IFramebufferGlApi& gl;
    IFramebufferHost& host;
    IMessageSink& messages;
    const FramebufferCaps& caps;
};

class FramebufferGL {
public:
    static constexpr int kAttachmentCount = 9;  // 0..3 color, 4 profundidad, 5 stencil, 6 color, 7 profundidad, 8 stencil (por las mascaras 0x4f/0x90/0x120)
    static constexpr int kDrawBufferSlots = 6;

    // Un adjunto (0x20 bytes): renderbuffer o textura, nunca los dos.
    struct Attachment {
        IRenderbuffer* renderbuffer = nullptr;   // +0x00
        IFramebufferTexture* texture = nullptr;  // +0x08
        int mipLevel = 0;                        // +0x10
        int samples = 0;                         // +0x14 (4o argumento extra de AttachInternal(textura))
        bool owned = false;                      // +0x18: el framebuffer libera el adjunto
    };

    explicit FramebufferGL(const FramebufferServices& services);  // mtFramebuffer::mtFramebuffer (0x12b64e8): todo a cero
    ~FramebufferGL();                                             // 0x12d74e4 / 0x12b68a8
    FramebufferGL(const FramebufferGL&) = delete;
    FramebufferGL& operator=(const FramebufferGL&) = delete;

    // --- estado (solo lectura)
    std::uint32_t glName() const { return glName_; }       // +0x16c
    bool ownsName() const { return ownsName_; }            // +0x170
    int width() const { return width_; }                   // +0x28
    int height() const { return height_; }                 // +0x2c
    int readBuffer() const { return readBuffer_; }         // +0x08
    int drawBufferCount() const { return drawBufferCount_; }  // +0x24
    int drawBuffer(int i) const { return drawBuffers_[static_cast<std::size_t>(i)]; }
    const Attachment& attachment(int i) const { return attachments_[static_cast<std::size_t>(i)]; }
    void setVolatileIndex(int index) { volatileIndex_ = index; }  // +0x168 (VolatileManager no esta reconstruido)

    // 0x12d73d4 (mtFramebufferGL::Init) + FUN_012b6584: crea un FBO propio de este tamano.
    void init(int width, int height);
    void free();                                  // 0x12d7428: libera adjuntos y el FBO (si es nuestro y no esta en VolatileManager)
    void freeId();                                // 0x12d7488
    void adopt(std::uint32_t glName);             // 0x12d7704: adopta un FBO externo y lee su read/draw buffer (solo GL > 2)
    static std::uint32_t glAttachment(int index); // 0x12d793c: tabla DAT_00615a58 (COLOR0..3, DEPTH, STENCIL); 0 fuera de 0..5

    // Devuelven false (tras un mensaje) si algo no cuadra. `owned` = el framebuffer liberara el adjunto.
    bool attachInternal(bool owned, int index, IRenderbuffer* rb);                                          // 0x12d795c
    bool attachInternal(bool owned, int index, IFramebufferTexture* tex, int cubeFace, int level, int samples);  // 0x12d7a3c
    void detachRenderbuffer(int index);                                                                    // 0x12d7bcc
    void detachTexture(int index);                                                                         // 0x12d7c80
    void detach(int index);                                                                                // 0x12d7d38
    bool isRenderable();                                                                                   // 0x12d7e58

    // Capacidades (0x12b6f30..0x12b70b8)
    static bool isDepthTextureSupported(const FramebufferCaps& c);
    static bool isPackedDepthStencilSupported(const FramebufferCaps& c);
    static bool isFloatSupported(const FramebufferCaps& c);
    static bool isMultisampleSupported(const FramebufferCaps& c);
    static bool isMultisampleTextureSupported(const FramebufferCaps& c);

private:
    bool baseAttach(bool owned, int index, IRenderbuffer* rb);                                        // mtFramebuffer::AttachInternal (0x12b71ac)
    bool baseAttach(bool owned, int index, IFramebufferTexture* tex, int level, int samples);          // mtFramebuffer::AttachInternal (0x12b738c)
    bool isShared(const Attachment& a) const;      // FUN_012b76ec: ningun otro adjunto usa el mismo renderbuffer/textura
    void releaseAttachment(int index);             // cuerpo repetido en FreeAttachments/Detach/AttachInternal: libera si es propio y no compartido
    void freeAttachments();                        // 0x12b6590
    void freeGlName();                             // cuerpo comun de free/freeId/destructor
    void error(const char* file, int line, const char* text);

    FramebufferServices s_;
    int readBuffer_ = 0;
    std::array<int, kDrawBufferSlots> drawBuffers_{};
    int drawBufferCount_ = 0;
    int width_ = 0, height_ = 0;
    std::array<Attachment, kAttachmentCount> attachments_{};
    int volatileIndex_ = INT32_MIN;
    std::uint32_t glName_ = 0;
    bool ownsName_ = false;
};

}  // namespace rr3::render
