#include "rr3/render/FramebufferGL.hpp"

#include <cstdio>

namespace rr3::render {

namespace {

constexpr gl::Enum kFramebuffer = 0x8D40;
constexpr gl::Enum kRenderbuffer = 0x8D41;
constexpr gl::Enum kReadBuffer = 0x0C02;
constexpr gl::Enum kMaxDrawBuffers = 0x8824;
constexpr gl::Enum kDrawBuffer0 = 0x8825;
constexpr gl::Enum kColorAttachment0 = 0x8CE0;
constexpr gl::Enum kBack = 0x0405;
constexpr gl::Enum kComplete = 0x8CD5;
constexpr gl::Enum kIncompleteAttachment = 0x8CD6;
constexpr gl::Enum kIncompleteMissingAttachment = 0x8CD7;
constexpr gl::Enum kUnsupported = 0x8CDD;
constexpr std::uint32_t kDepthFormat = 0xd;  // formato de textura que exigen los adjuntos de profundidad/stencil (inferido)

const char kGlFile[] = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\OpenGL\\mtFramebufferGL.cpp";
const char kBaseFile[] = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\mtFramebuffer.cpp";

// Codigo interno de un read/draw buffer a partir del valor GL: COLOR_ATTACHMENT0..3 -> 2..5, BACK -> 1, el resto 0.
// Traduce un valor GL de read/draw buffer a un codigo interno: COLOR_ATTACHMENT0..3 -> 2..5, BACK -> 1 y cualquier otro (p. ej. NONE) -> 0.
int bufferCode(int glValue) {
    const int first = static_cast<int>(kColorAttachment0);
    if (glValue >= first && glValue <= first + 3) return glValue - first + 2;
    return glValue == static_cast<int>(kBack) ? 1 : 0;
}

// Mascaras de AttachInternal: 0x4f = indices 0,1,2,3,6 (color); 0x90 = 4,7 (profundidad); el resto (5,8) es stencil.
// Los indices de adjunto 0, 1, 2, 3 y 6 son de color.
bool isColorIndex(int index) { return ((1u << index) & 0x4fu) != 0; }
// Los indices 4 y 7 son de profundidad; los que quedan (5 y 8) son de stencil.
bool isDepthIndex(int index) { return ((1u << index) & 0x90u) != 0; }

}  // namespace

// Crea un framebuffer vacio (sin nombre GL ni adjuntos).
FramebufferGL::FramebufferGL(const FramebufferServices& services) : s_(services) {}

// Al destruirse borra el FBO si era propio, libera los adjuntos propios y avisa al renderizador.
FramebufferGL::~FramebufferGL() {
    freeGlName();
    freeAttachments();                   // ~mtFramebuffer
    s_.host.framebufferDestroyed(this);  // el original lo omite si no hay renderizador (*PTR_DAT_0206df50 == 0)
}

// Muestra un error del motor con la ubicacion "<archivo>:<linea>" del original.
void FramebufferGL::error(const char* file, int line, const char* text) {
    s_.messages.error(std::string(file) + ":" + std::to_string(line), text);
}

// Constante GL del punto de adjunto para un indice: COLOR_ATTACHMENT0..3, DEPTH_ATTACHMENT, STENCIL_ATTACHMENT. 0 fuera de 0..5.
std::uint32_t FramebufferGL::glAttachment(int index) {
    static constexpr std::uint32_t kTable[6] = {0x8CE0, 0x8CE1, 0x8CE2, 0x8CE3, 0x8D00, 0x8D20};  // DAT_00615a58 (rodata)
    return index >= 0 && index < 6 ? kTable[index] : 0;
}

// Borra el FBO de GL si es nuestro y no esta registrado en el gestor de objetos volatiles (indice negativo); despues olvida el nombre.
void FramebufferGL::freeGlName() {
    if (glName_ != 0 && ownsName_ && volatileIndex_ < 0) s_.host.deleteFramebuffers(1, &glName_);
    glName_ = 0;
    ownsName_ = false;
}

// Crea un FBO propio de ancho x alto. Deja como buffer de lectura y primer buffer de escritura COLOR_ATTACHMENT0.
void FramebufferGL::init(int width, int height) {
    width_ = width;  // FUN_012b6584 (mtFramebuffer::Init)
    height_ = height;
    s_.gl.genFramebuffers(1, &glName_);
    ownsName_ = true;
    readBuffer_ = 2;  // 0x200000002 en +0x08: read buffer y primer draw buffer = COLOR_ATTACHMENT0
    drawBuffers_ = {2, 0, 0, 0, 0, 0};
    drawBufferCount_ = 1;
}

// Libera los adjuntos propios y el FBO.
void FramebufferGL::free() {
    freeAttachments();
    freeGlName();
}

// Solo suelta el FBO (no toca los adjuntos).
void FramebufferGL::freeId() { freeGlName(); }

// Adopta un FBO creado fuera de este codigo (por ejemplo el de pantalla). No es propio: no se podra adjuntar ni desadjuntar. Con OpenGL
// ES 3 o superior lee de GL cual es su buffer de lectura y hasta 6 buffers de escritura.
void FramebufferGL::adopt(std::uint32_t glName) {
    free();  // vtable +0x10
    glName_ = glName;
    ownsName_ = false;
    width_ = 0;
    height_ = 0;
    if (s_.caps.glMajorVersion <= 2) return;
    s_.host.setCurrentFramebuffer(this);
    readBuffer_ = bufferCode(s_.gl.getIntegerv(kReadBuffer));
    drawBufferCount_ = 0;
    const int maxDraw = s_.gl.getIntegerv(kMaxDrawBuffers);
    int filled = 0;
    for (int i = 0; i < maxDraw && i < kDrawBufferSlots; ++i) {
        const int code = bufferCode(s_.gl.getIntegerv(kDrawBuffer0 + static_cast<gl::Enum>(i)));
        drawBuffers_[static_cast<std::size_t>(i)] = code;
        if (code != 0) drawBufferCount_ = i + 1;
        filled = i + 1;
    }
    for (int i = filled; i < kDrawBufferSlots; ++i) drawBuffers_[static_cast<std::size_t>(i)] = 0;
}

// --- mtFramebuffer ---------------------------------------------------------------------------------------------------------

// Indica si otro de los nueve adjuntos usa la misma textura o el mismo renderbuffer que `a` (en ese caso no se puede liberar todavia).
bool FramebufferGL::isShared(const Attachment& a) const {
    for (const Attachment& other : attachments_) {
        if (&other == &a) continue;
        if (a.texture && other.texture == a.texture) return true;
        if (a.renderbuffer && other.renderbuffer == a.renderbuffer) return true;
    }
    return false;
}

// Libera el objeto de un adjunto si el framebuffer es su dueno y nadie mas lo usa: destruye el renderbuffer o suelta la textura.
void FramebufferGL::releaseAttachment(int index) {
    Attachment& a = attachments_[static_cast<std::size_t>(index)];
    if (a.owned && !isShared(a)) {
        if (a.renderbuffer) a.renderbuffer->destroy();
        if (a.texture) s_.host.releaseTexture(a.texture);
    }
}

// Libera y vacia los nueve adjuntos.
void FramebufferGL::freeAttachments() {
    for (int i = 0; i < kAttachmentCount; ++i) {
        releaseAttachment(i);
        attachments_[static_cast<std::size_t>(i)] = Attachment{};
    }
}

// Parte comun de adjuntar un renderbuffer. Exige que tenga el mismo tamano que el framebuffer, que el indice exista y que su tipo
// (color, profundidad o stencil) corresponda al indice. Si todo cuadra, sustituye el adjunto anterior y devuelve true.
bool FramebufferGL::baseAttach(bool owned, int index, IRenderbuffer* rb) {
    if (rb->width() != width_ || rb->height() != height_) {
        error(kBaseFile, 223, "Renderbuffer size doesn't match framebuffer size! All attachments must have the same size!");
        return false;
    }
    if (index < 0 || index >= kAttachmentCount) {
        error(kBaseFile, 248, "Unsupported framebuffer attachment!");
        return false;
    }
    const int type = rb->storageType();
    const bool ok = isColorIndex(index) ? type == 0 : isDepthIndex(index) ? (type | 2) == 3 : (type & ~1) == 2;
    if (!ok) {
        error(kBaseFile, 255, "Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment.");
        return false;
    }
    releaseAttachment(index);
    Attachment& a = attachments_[static_cast<std::size_t>(index)];
    a.texture = nullptr;
    a.mipLevel = 0;
    a.samples = 0;
    a.renderbuffer = rb;
    a.owned = owned;
    return true;
}

// Parte comun de adjuntar una textura. El tamano del nivel de mipmap (lado >> nivel, minimo 1) debe coincidir con el del framebuffer,
// el indice debe existir y el formato debe ser de profundidad (0xd) solo en los indices de profundidad/stencil. Si cuadra, sustituye
// el adjunto anterior y devuelve true.
bool FramebufferGL::baseAttach(bool owned, int index, IFramebufferTexture* tex, int level, int samples) {
    auto levelSize = [level](int storage) {
        const int v = storage >> (level & 31);
        return v < 2 ? 1 : v;
    };
    if (levelSize(tex->storageWidth()) != width_ || levelSize(tex->storageHeight()) != height_) {
        error(kBaseFile, 268, "Texture size doesn't match framebuffer size! All attachments must have the same size!");
        return false;
    }
    if (index < 0 || index >= kAttachmentCount) {
        error(kBaseFile, 293, "Unsupported framebuffer attachment!");
        return false;
    }
    const bool isDepthFormat = tex->format() == kDepthFormat;
    if (isColorIndex(index) == isDepthFormat) {  // color exige formato != 0xd; profundidad/stencil exigen == 0xd
        error(kBaseFile, 300, "Invalid texture storage type! Make sure it matches the framebuffer attachment.");
        return false;
    }
    releaseAttachment(index);
    Attachment& a = attachments_[static_cast<std::size_t>(index)];
    a.renderbuffer = nullptr;
    a.texture = tex;
    a.mipLevel = level;
    a.samples = samples;
    a.owned = owned;
    return true;
}

// --- mtFramebufferGL ---------------------------------------------------------------------------------------------------------

// Adjunta un renderbuffer al framebuffer y se lo comunica a GL (glFramebufferRenderbuffer). Falla con un mensaje si el FBO no es propio.
// `owned` indica si el framebuffer debera destruir el renderbuffer al liberarse.
bool FramebufferGL::attachInternal(bool owned, int index, IRenderbuffer* rb) {
    if (!baseAttach(owned, index, rb)) return false;
    if (glName_ == 0 || !ownsName_) {
        error(kGlFile, 380, "Trying to attach to a framebuffer that hasn't been inited or has adopted an external ID!");
        return false;
    }
    s_.host.bindFramebuffer(this);
    s_.gl.framebufferRenderbuffer(kFramebuffer, glAttachment(index), kRenderbuffer, rb->glId());
    return true;
}

// Adjunta un nivel de una textura (o una cara si es un cubo) y se lo comunica a GL. Con muestras >= 1 usa la variante multisample, que
// solo existe si el hardware la admite; si no, da un error.
bool FramebufferGL::attachInternal(bool owned, int index, IFramebufferTexture* tex, int cubeFace, int level, int samples) {
    if (!baseAttach(owned, index, tex, level, samples)) return false;
    if (glName_ == 0 || !ownsName_) {
        error(kGlFile, 398, "Trying to attach to a framebuffer that hasn't been inited or has adopted an external ID!");
        return false;
    }
    if (samples >= 1 && !isMultisampleTextureSupported(s_.caps)) {
        error(kGlFile, 404, "Trying to render multisampled to texture, not supported!");
        return false;
    }
    const gl::Enum target = tex->isCube() ? gl::kTextureCubeMapPositiveX + static_cast<gl::Enum>(cubeFace) : gl::kTexture2D;
    s_.host.bindFramebuffer(this);
    if (samples < 1) {
        s_.gl.framebufferTexture2D(kFramebuffer, glAttachment(index), target, tex->glName(), level);
    } else {
        s_.gl.framebufferTexture2DMultisample(kFramebuffer, glAttachment(index), target, tex->glName(), level, samples);
    }
    return true;
}

// Desengancha el renderbuffer de un indice en GL y en el objeto sin destruirlo (se pierde la propiedad).
void FramebufferGL::detachRenderbuffer(int index) {
    if (glName_ == 0 || !ownsName_) {
        error(kGlFile, 430, "Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!");
        return;
    }
    s_.host.bindFramebuffer(this);
    s_.gl.framebufferRenderbuffer(kFramebuffer, glAttachment(index), kRenderbuffer, 0);
    Attachment& a = attachments_[static_cast<std::size_t>(index)];  // mtFramebuffer::DetachRenderbuffer: solo olvida, no libera
    if (a.renderbuffer) {
        a.owned = false;
        a.renderbuffer = nullptr;
    }
}

// Desengancha la textura de un indice en GL y en el objeto sin soltarla (se pierde la propiedad).
void FramebufferGL::detachTexture(int index) {
    if (glName_ == 0 || !ownsName_) {
        error(kGlFile, 444, "Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!");
        return;
    }
    s_.host.bindFramebuffer(this);
    s_.gl.framebufferTexture2D(kFramebuffer, glAttachment(index), gl::kTexture2D, 0, 0);
    Attachment& a = attachments_[static_cast<std::size_t>(index)];
    if (a.texture) {
        a.owned = false;
        a.texture = nullptr;
    }
}

// Vacia un indice: lo desengancha en GL (segun sea textura o renderbuffer) y libera el objeto si el framebuffer era su dueno.
void FramebufferGL::detach(int index) {
    if (glName_ == 0 || !ownsName_) {
        error(kGlFile, 458, "Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!");
        return;
    }
    Attachment& a = attachments_[static_cast<std::size_t>(index)];
    if (a.texture) {
        s_.host.bindFramebuffer(this);
        s_.gl.framebufferTexture2D(kFramebuffer, glAttachment(index), gl::kTexture2D, 0, 0);
    } else if (a.renderbuffer) {
        s_.host.bindFramebuffer(this);
        s_.gl.framebufferRenderbuffer(kFramebuffer, glAttachment(index), kRenderbuffer, 0);
    }
    releaseAttachment(index);  // mtFramebuffer::Detach (0x12b7668): este si libera lo que sea propio
    a = Attachment{};
}

// Pregunta a GL si el framebuffer esta completo y por tanto se puede dibujar en el. Si no, imprime el motivo ("Frame buffer error: ...").
bool FramebufferGL::isRenderable() {
    if (glName_ == 0) return false;
    s_.host.bindFramebuffer(this);
    const gl::Enum status = s_.gl.checkFramebufferStatus(kFramebuffer);
    if (status == kComplete) return true;
    s_.host.printError("Frame buffer error: ");
    if (status == kUnsupported) {
        s_.host.printError("GL_FRAMEBUFFER_UNSUPPORTED\n");
    } else if (status == kIncompleteMissingAttachment) {
        s_.host.printError("GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT\n");
    } else if (status == kIncompleteAttachment) {
        s_.host.printError("GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT\n");
    } else {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "Unknown - %#x\n", static_cast<unsigned>(status));
        s_.host.printError(buf);
    }
    return false;
}

// --- capacidades ------------------------------------------------------------------------------------------------------------

// --- Capacidades: dependen de la version de OpenGL ES y de extensiones; sin contexto GL todas devuelven false.
// Texturas de profundidad como adjunto: OpenGL ES 3 o superior.
bool FramebufferGL::isDepthTextureSupported(const FramebufferCaps& c) { return c.contextKind != 0 && c.glMajorVersion > 2; }

// Formato combinado profundidad+stencil: por extension o con ES 3.
bool FramebufferGL::isPackedDepthStencilSupported(const FramebufferCaps& c) {
    if (c.contextKind == 0) return false;
    return c.f3f || c.glMajorVersion > 2;
}

// Renderizar a texturas de coma flotante: por extension o con ES 3 (las banderas exactas se infieren del orden de comprobacion).
bool FramebufferGL::isFloatSupported(const FramebufferCaps& c) {
    if (c.contextKind == 0) return false;
    if ((c.f4a || c.glMajorVersion > 2) && c.f69) return true;
    if (c.fbe || c.glMajorVersion > 2) return c.fbf;
    return false;
}

// Antialiasing multimuestra del framebuffer: cualquiera de varias extensiones, o ES 3.
bool FramebufferGL::isMultisampleSupported(const FramebufferCaps& c) {
    if (c.contextKind == 0) return false;
    if (c.f73 || c.f8a || c.f5f) return true;
    if (c.fb5 && c.fb4) return true;
    if (c.f56 && c.f55) return true;
    return c.glMajorVersion > 2;
}

// Renderizar multimuestra directamente a una textura: solo con dos extensiones concretas.
bool FramebufferGL::isMultisampleTextureSupported(const FramebufferCaps& c) { return c.contextKind != 0 && (c.f73 || c.f8a); }

}  // namespace rr3::render
