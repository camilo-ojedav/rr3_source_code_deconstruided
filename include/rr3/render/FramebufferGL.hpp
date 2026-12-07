// rr3::render::Framebuffer / FramebufferGL - reconstruccion de mtFramebuffer (src/mt3D/mtFramebuffer.cpp) y de mtFramebufferGL
// (src/mt3D/OpenGL/mtFramebufferGL.cpp). Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x12b64e8..0x12b78f8 (mtFramebuffer: constructor, adjuntos, CreateAttachments, Attach, capacidades y
// los metodos virtuales por defecto), 0x12d73d4..0x12d7f60 (mtFramebufferGL), 0x1576ae8 (constructor de mtFramebufferGL; una tabla de
// nombres antigua lo llama por error mtRenderbufferGL::mtRenderbufferGL) y 0x1576a94 (mtFactory::newFramebuffer). El orden de los
// metodos virtuales se leyo de las vtables del binario (mtFramebuffer en 0x1fbed10, mtFramebufferGL en 0x1fbf788 y su subobjeto
// VolatileObject en 0x1fbf800; relocaciones RELATIVE del ELF). Direcciones con base de carga 0x100000. Nombres tomados de una version anterior (7.6.0).
// Estado: RECONSTRUCTED + TESTED con un GL y un host falsos; nada VERIFIED contra el binario en ejecucion.
//
// Jerarquia (igual que el original): Framebuffer = mtFramebuffer, la base con los nueve adjuntos; la crea la fabrica (0x1576a94) cuando no hay
// contexto GL. FramebufferGL = mtFramebufferGL, hereda de Framebuffer y de VolatileObjectGL (subobjeto en +0x150) y se registra en el
// gestor de objetos volatiles con el handler nulo. Al destruirse: borra su FBO, se da de baja del gestor y despues la base libera los
// adjuntos y avisa al renderizador (el orden de los destructores de C++ reproduce el del original).
//
// Que NO esta reconstruido: el gestor global (PTR_DAT_02070428, un VolatileManagerGL creado al primer uso) aqui se inyecta en
// FramebufferServices; la creacion de texturas (FUN_012cfbb8, en mtTextureManager) y de renderbuffers (mtFactory::newRenderbuffer + Init)
// se piden al host; mtAttachment::Attach (0x12b7310 / 0x12b7504), mtAttachment::Free (0x12b7590) y los thunks no virtuales quedan dentro
// de los metodos que los usan; el aviso "NullVolatileObject" que imprime el handler nulo (FUN_0162ac9c) no se reproduce.
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x00 vtable   +0x08 read buffer (0 ninguno, 1 BACK, 2..5 COLOR_ATTACHMENT0..3)   +0x0c..+0x23 seis draw buffers (mismos codigos)
//   +0x24 numero de draw buffers   +0x28/+0x2c ancho/alto   +0x30..+0x14f nueve adjuntos de 0x20 bytes (ver Attachment)   (fin de mtFramebuffer, 0x150)
//   +0x150 VolatileObject (+0x168 su palabra de estado: bit 31 puesto, o sea < 0 = recursos GL vivos)   +0x16c nombre GL
//   +0x170 el nombre es nuestro (no adoptado)   (fin de mtFramebufferGL, 0x178: lo reserva newFramebuffer en 0x1576a94; la base sola reserva 0x150)
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "rr3/render/Backend.hpp"
#include "rr3/render/VolatileManager.hpp"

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
    // API anterior conservada; el overload por puntero permite representar una consulta que no escribe.
    virtual void getIntegerv(gl::Enum pname, int* out) { *out = getIntegerv(pname); }
    virtual int getIntegerv(gl::Enum pname) = 0;                                                                // wrapper_glGetIntegerv (un valor)
};

// Metodos de mtRender (*PTR_DAT_0206df50), de la fabrica (*PTR_DAT_0206df38) y del gestor de texturas (*PTR_DAT_0206e310) que usa el
// framebuffer. Los nombres de los slots son inferidos.
class IFramebufferHost {
public:
    virtual ~IFramebufferHost() = default;
    virtual void bindFramebuffer(const void* framebuffer) = 0;                     // mtRender vtable +0x78: deja este FBO como actual (inferido)
    virtual void setCurrentFramebuffer(const void* framebuffer) = 0;               // mtRender vtable +0x88: lo usa Adopt antes de leer el estado GL (inferido)
    virtual void deleteFramebuffers(int n, const std::uint32_t* ids) = 0;          // mtRender vtable +0x90
    // Adaptacion del guard original: los hosts existentes conservan el comportamiento anterior.
    virtual bool hasRenderer() const { return true; }
    virtual void framebufferDestroyed(const void* framebuffer) = 0;                // mtRender vtable +0x98, desde ~mtFramebuffer
    virtual void releaseTexture(IFramebufferTexture* texture) = 0;                 // mtTextureManager::release
    virtual void printError(const std::string& text) = 0;                          // printf_error(char const*, ...)
    // mtFactory::newRenderbuffer (0x1576c24) seguido de Init (vtable +0x00 del renderbuffer). El framebuffer pasa a ser su dueno.
    // `createRenderbuffer` (RenderbufferGL.hpp) es la implementacion real.
    virtual IRenderbuffer* newRenderbuffer(int type, int width, int height, std::uint32_t texFormat, int samples) = 0;
    // FUN_012cfbb8 (mtTextureManager): devuelve nulo si la textura no se pudo crear (vtable +0x88 falla: libera el objeto y devuelve 0).
    // El original no comprueba ese nulo al adjuntar; aqui se omite el adjunto (divergencia defensiva).
    virtual IFramebufferTexture* createTexture(int width, int height, std::uint32_t format) = 0;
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
    VolatileManager& volatileManager;  // el gestor unico del motor (PTR_DAT_02070428); solo lo usa FramebufferGL
};

// Handler "nulo" compartido por todo el motor (objeto estatico en 0x2080da8, al que apunta PTR_DAT_0206e348; vtable 0x1fe7620). Con el se
// registran los framebuffers y renderbuffers. Su callback (slot +0x10, 0x162acb0) es un `ret` y su otro slot (+0x18, 0x162ac9c) solo
// imprime "NullVolatileObject": al perder el contexto no recrea nada. Sus destructores son 0x162aca8/0x162acac.
class NullVolatileHandler : public VolatileHandler {
public:
    void handleVolatile() override {}        // FUN_0162acb0: vacio (un `ret`, comprobado en el binario)
    static NullVolatileHandler& instance();  // estatico local con guarda (PTR_DAT_0206e340); destructor FUN_0162aca8 por atexit
};

// mtFramebuffer: la base. Sin contexto GL es el framebuffer que se usa tal cual (sus metodos solo llevan la cuenta de los adjuntos).
class Framebuffer {
public:
    static constexpr int kAttachmentCount = 9;  // 0..3 color, 4 profundidad, 5 stencil, 6 color, 7 profundidad, 8 stencil (por las mascaras 0x4f/0x90/0x120)
    static constexpr int kDrawBufferSlots = 6;

    // Banderas de CreateAttachments (nombres inferidos del uso).
    static constexpr std::uint32_t kColorRenderbuffer = 0x01;  // color en un renderbuffer (o textura multimuestra si el hardware puede)
    static constexpr std::uint32_t kColorTexture = 0x02;       // color en una textura
    static constexpr std::uint32_t kDepthRenderbuffer = 0x04;  // profundidad en un renderbuffer
    static constexpr std::uint32_t kDepthTexture = 0x08;       // profundidad en una textura (solo GL >= 3; si no, renderbuffer)
    static constexpr std::uint32_t kStencil = 0x10;            // stencil (renderbuffer propio o empaquetado con la profundidad)
    static constexpr std::uint32_t kColorAlpha = 0x20;         // color con alfa
    static constexpr std::uint32_t kColorFloat = 0x40;         // color de coma flotante de 16 bits, si hay soporte
    static constexpr std::uint32_t kColorBgra = 0x80;          // con alfa: formato 0 (BGRA) en vez de 1 (RGBA8)

    // Un adjunto (0x20 bytes): renderbuffer o textura, nunca los dos.
    struct Attachment {
        IRenderbuffer* renderbuffer = nullptr;   // +0x00
        IFramebufferTexture* texture = nullptr;  // +0x08
        int mipLevel = 0;                        // +0x10
        int samples = 0;                         // +0x14 (4o argumento extra de AttachInternal(textura))
        bool owned = false;                      // +0x18: el framebuffer libera el adjunto
    };

    explicit Framebuffer(const FramebufferServices& services);  // 0x12b64e8: todo a cero
    virtual ~Framebuffer();                                     // 0x12b68a8 / 0x12b6900
    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    // --- estado (solo lectura)
    int width() const { return width_; }                      // +0x28
    int height() const { return height_; }                    // +0x2c
    int readBuffer() const { return readBuffer_; }            // +0x08
    int drawBufferCount() const { return drawBufferCount_; }  // +0x24
    int drawBuffer(int i) const { return drawBuffers_[static_cast<std::size_t>(i)]; }
    const Attachment& attachment(int i) const { return attachments_[static_cast<std::size_t>(i)]; }

    // --- metodos virtuales, en el orden de la vtable (desplazamiento desde el puntero de vtable; +0x48/+0x50 son los destructores)
    virtual void init(int width, int height);       // +0x00: FUN_012b6584, solo guarda el tamano
    virtual void adopt(std::uint32_t glName);        // +0x08: FUN_012b78e4, no hace nada
    virtual void free();                             // +0x10: 0x12b658c, salta a FreeAttachments
    virtual void detachRenderbuffer(int index);      // +0x18: 0x12b75f8
    virtual void detachTexture(int index);           // +0x20: 0x12b7630
    virtual void detach(int index);                  // +0x28: 0x12b7668
    virtual bool isRenderable();                     // +0x30: FUN_012b78e8, siempre true
    virtual std::uint32_t glName() const;            // +0x38: FUN_012b78f0, siempre 0
    virtual bool ownsName() const;                   // +0x40: FUN_012b78f8, siempre false
    // Devuelven false (tras un mensaje) si algo no cuadra. `owned` = el framebuffer liberara el adjunto.
    virtual bool attachInternal(bool owned, int index, IRenderbuffer* rb);                                          // +0x58: 0x12b71ac
    virtual bool attachInternal(bool owned, int index, IFramebufferTexture* tex, int cubeFace, int level, int samples);  // +0x60: 0x12b738c

    // --- Attach publicos (no virtuales): reenvian a attachInternal sin propiedad (el framebuffer no liberara lo que se adjunte asi)
    bool attach(int index, const Attachment& a);                                               // 0x12b7100
    bool attach(int index, IRenderbuffer* rb);                                                  // FUN_012b714c
    bool attach(int index, IFramebufferTexture* tex, int level, int samples);                   // FUN_012b7164 (cara 0)
    bool attach(int index, IFramebufferTexture* tex, int cubeFace, int level, int samples);     // FUN_012b7188

    // 0x12b6954: libera los adjuntos y crea los que piden las banderas (k*), del tamano del framebuffer y con `samples` muestras.
    // Devuelve false por incompatibilidades explicitas; no propaga el retorno de attachInternal.
    // Requiere init para adjuntar correctamente a GL.
    bool createAttachments(std::uint32_t flags, int samples);

    // Capacidades (0x12b6f30..0x12b70b8)
    static bool isDepthTextureSupported(const FramebufferCaps& c);
    static bool isPackedDepthStencilSupported(const FramebufferCaps& c);
    static bool isFloatSupported(const FramebufferCaps& c);
    static bool isMultisampleSupported(const FramebufferCaps& c);
    static bool isMultisampleTextureSupported(const FramebufferCaps& c);

protected:
    void freeAttachments();  // 0x12b6590
    void error(const char* file, int line, const char* text);

    FramebufferServices s_;
    int readBuffer_ = 0;
    std::array<int, kDrawBufferSlots> drawBuffers_{};
    int drawBufferCount_ = 0;
    int width_ = 0, height_ = 0;

private:
    bool isShared(const Attachment& a) const;  // FUN_012b76ec: ningun otro adjunto usa el mismo renderbuffer/textura
    void releaseAttachment(int index);         // cuerpo repetido en FreeAttachments/Detach/AttachInternal: libera si es propio y no compartido
    void attachNewTexture(int index, IFramebufferTexture* tex, int samples);  // CreateAttachments: adjunta una textura recien creada

    std::array<Attachment, kAttachmentCount> attachments_{};
};

// mtFramebufferGL: el framebuffer con un FBO de OpenGL. Tambien es un objeto volatil (contexto perdido = su FBO ya no existe).
class FramebufferGL : public Framebuffer, public VolatileObjectGL {
public:
    explicit FramebufferGL(const FramebufferServices& services);  // 0x1576ae8: sin FBO; se registra en el gestor con el handler nulo
    ~FramebufferGL() override;                                    // 0x12d74e4 / 0x12d75ec
    FramebufferGL(const FramebufferGL&) = delete;
    FramebufferGL& operator=(const FramebufferGL&) = delete;

    void init(int width, int height) override;   // 0x12d73d4 (+ FUN_012b6584): crea un FBO propio de este tamano
    void adopt(std::uint32_t glName) override;   // 0x12d7704: adopta un FBO externo y lee su read/draw buffer (solo GL > 2)
    void free() override;                        // 0x12d7428: libera adjuntos y el FBO (si es nuestro y el contexto no se ha perdido)
    void freeId();                               // 0x12d7488 (no esta en la vtable)
    void detachRenderbuffer(int index) override; // 0x12d7bcc
    void detachTexture(int index) override;      // 0x12d7c80
    void detach(int index) override;             // 0x12d7d38
    bool isRenderable() override;                // 0x12d7e58
    std::uint32_t glName() const override { return glName_; }  // FUN_012d7f58 (+0x16c)
    bool ownsName() const override { return ownsName_; }       // FUN_012d7f60 (+0x170)
    bool attachInternal(bool owned, int index, IRenderbuffer* rb) override;                                          // 0x12d795c
    bool attachInternal(bool owned, int index, IFramebufferTexture* tex, int cubeFace, int level, int samples) override;  // 0x12d7a3c

    static std::uint32_t glAttachment(int index);  // 0x12d793c: tabla DAT_00615a58 (COLOR0..3, DEPTH, STENCIL, leida del binario); 0 fuera de 0..5

private:
    void freeGlName();  // cuerpo comun de free/freeId/destructor

    std::uint32_t glName_ = 0;
    bool ownsName_ = false;
};

// mtFactory::newFramebuffer (0x1576a94): sin contexto (caps.contextKind == 0) un Framebuffer base (0x150 bytes); con contexto un
// FramebufferGL (0x178 bytes). El llamador es el dueno (delete).
Framebuffer* newFramebuffer(const FramebufferServices& services);

}  // namespace rr3::render
