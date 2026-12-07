#include "rr3/render/RenderbufferGL.hpp"

#include <algorithm>
#include <string>

namespace rr3::render {

namespace {

constexpr gl::Enum kRenderbuffer = 0x8D41;
constexpr gl::Enum kRenderbufferWidth = 0x8D42;
constexpr gl::Enum kRenderbufferHeight = 0x8D43;
constexpr gl::Enum kMaxSamples = 0x8D57;
constexpr gl::Enum kDepth16 = 0x81A5;                 // DEPTH_COMPONENT16
constexpr gl::Enum kDepth24 = 0x81A6;                 // DEPTH_COMPONENT24
constexpr gl::Enum kDepth16NonLinear = 0x8E2C;        // DEPTH_COMPONENT16_NONLINEAR_NV
constexpr gl::Enum kStencil8 = 0x8D48;                // STENCIL_INDEX8
constexpr gl::Enum kDepth24Stencil8 = 0x88F0;         // DEPTH24_STENCIL8

const char kGlFile[] = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\OpenGL\\mtFramebufferGL.cpp";

// Formatos de textura (0..12) que tienen formato de renderbuffer: la mascara 0x1f87 del original (bits 0,1,2,7..12).
constexpr std::uint32_t kSupportedMask = 0x1f87;
// DAT_00615a24 (rodata, 13 entradas de 4 bytes leidas del binario); las entradas 3..6 no son accesibles por la mascara.
constexpr gl::Enum kBufferFormats[13] = {0x80E1, 0x8058, 0x8051, 0x8058, 0x8058, 0x8058, 0x8058,
                                         0x8056, 0x8D62, 0x8814, 0x8815, 0x881A, 0x881B};

}  // namespace

// --- mtRenderbuffer (base) -----------------------------------------------------------------------------------------------------

// La base solo guarda los cinco parametros (tipo, formato, ancho, alto, muestras); no hay objeto GL que crear.
void Renderbuffer::init(int type, int width, int height, std::uint32_t texFormat, int samples) {
    type_ = type;
    format_ = texFormat;
    width_ = width;
    height_ = height;
    samples_ = samples;
}

// La base no puede adoptar un renderbuffer de GL: no hace nada.
void Renderbuffer::adopt(std::uint32_t) {}

// La base no tiene nada que liberar.
void Renderbuffer::free() {}

// --- mtRenderbufferGL ----------------------------------------------------------------------------------------------------------

// Crea un renderbuffer vacio (sin nombre GL, no propio) y lo registra en el gestor de objetos volatiles con el handler nulo.
RenderbufferGL::RenderbufferGL(const RenderbufferServices& services)
    : VolatileObjectGL(services.volatileManager, &NullVolatileHandler::instance()), s_(services) {}

// Al destruirse borra el renderbuffer de GL si era propio y el contexto no se ha perdido; despues (destructor de la base volatil) se da
// de baja del gestor.
RenderbufferGL::~RenderbufferGL() { freeGlName(); }

// Muestra un error del motor con la ubicacion "<archivo>:<linea>" del original.
void RenderbufferGL::error(const char* file, int line, const char* text) {
    s_.messages.error(std::string(file) + ":" + std::to_string(line), text);
}

// Borra el renderbuffer de GL si es nuestro y su palabra volatil es negativa (bit 31 puesto: el contexto no se ha perdido); despues olvida el nombre.
void RenderbufferGL::freeGlName() {
    if (glName_ != 0 && ownsName_ && isValid()) s_.gl.deleteRenderbuffers(1, &glName_);
    glName_ = 0;
    ownsName_ = false;
}

// Suelta el nombre GL (lo borra si era propio y sigue vivo).
void RenderbufferGL::free() { freeGlName(); }

// Igual que free (el original tiene dos copias identicas).
void RenderbufferGL::freeId() { freeGlName(); }

// Los renderbuffers de color con formato de coma flotante (formatos 9..12) exigen soporte de float, y el formato 0x36 no existe.
bool RenderbufferGL::checkBufferFormatSupported(const FramebufferCaps& caps, IMessageSink& messages, int type, std::uint32_t texFormat) {
    if (type != kColor) return true;
    if (texFormat - 9u < 4u) {
        if (!Framebuffer::isFloatSupported(caps)) {
            messages.error(std::string(kGlFile) + ":29", "32F/16F renderbuffer format not supported!");
            return false;
        }
    } else if (texFormat == kNoFormat) {
        messages.error(std::string(kGlFile) + ":36", "Unknown renderbuffer format!");
        return false;
    }
    return true;
}

// Traduce un formato de textura al formato interno de renderbuffer; los que no estan en la mascara dan mensaje y 0.
gl::Enum RenderbufferGL::bufferFormatFromTexFormat(IMessageSink& messages, std::uint32_t texFormat) {
    if (texFormat < 13 && ((kSupportedMask >> texFormat) & 1u) != 0) return kBufferFormats[texFormat];
    messages.error(std::string(kGlFile) + ":87", "Unsupported buffer format!");
    return 0;
}

// Reserva un renderbuffer propio. Guarda tipo/tamano/formato/muestras ANTES de comprobar el formato (Init de la base), de modo que un
// formato no soportado deja los campos puestos pero sin nombre GL. Con muestras, las limita a GL_MAX_SAMPLES. El almacenamiento depende
// del tipo: color usa la tabla de formatos; profundidad elige 24 o 16 bits segun las capacidades (con MSAA siempre 16); stencil es STENCIL_INDEX8;
// profundidad+stencil es DEPTH24_STENCIL8 si el driver lo soporta (empaquetado o GL >= 3).
void RenderbufferGL::init(int type, int width, int height, std::uint32_t texFormat, int samples) {
    Renderbuffer::init(type, width, height, texFormat, samples);  // FUN_012b6574
    if (!checkBufferFormatSupported(s_.caps, s_.messages, type, texFormat)) return;

    if (samples != 0) {
        int maxSamples = 4;  // valor previo del original si GL no escribe
        s_.gl.getIntegerv(kMaxSamples, &maxSamples);
        s_.host.checkErrors("MSAA glGetIntegerv(GL_MAX_SAMPLES)\n");
        samples_ = std::min(samples_, maxSamples);
    }

    s_.gl.genRenderbuffers(1, &glName_);
    ownsName_ = true;
    s_.gl.bindRenderbuffer(kRenderbuffer, glName_);

    switch (type) {
        case kColor: {
            const gl::Enum fmt = bufferFormatFromTexFormat(s_.messages, texFormat);
            if (samples == 0) s_.gl.renderbufferStorage(kRenderbuffer, fmt, width, height);
            else s_.gl.renderbufferStorageMultisample(kRenderbuffer, samples_, fmt, width, height);
            break;
        }
        case kDepth:
            if (samples_ == 0) {
                const gl::Enum fmt = s_.caps.f37 ? kDepth24 : (s_.caps.f95 ? kDepth16NonLinear : kDepth16);
                s_.gl.renderbufferStorage(kRenderbuffer, fmt, width_, height_);
            } else {
                s_.gl.renderbufferStorageMultisample(kRenderbuffer, samples_, kDepth16, width_, height_);
            }
            break;
        case kStencil:
            if (samples_ == 0) s_.gl.renderbufferStorage(kRenderbuffer, kStencil8, width_, height_);
            else s_.gl.renderbufferStorageMultisample(kRenderbuffer, samples_, kStencil8, width_, height_);
            break;
        case kDepthStencil:
            if (!s_.caps.f3f && s_.caps.glMajorVersion < 3) {
                error(kGlFile, 188, "Trying to create packed depth/stencil renderbuffer, but the driver does not support it!");
            } else if (samples_ == 0) {
                s_.gl.renderbufferStorage(kRenderbuffer, kDepth24Stencil8, width_, height_);
            } else {
                s_.gl.renderbufferStorageMultisample(kRenderbuffer, samples_, kDepth24Stencil8, width_, height_);
            }
            break;
        default: break;  // tipo desconocido: no se reserva almacenamiento
    }
    s_.gl.bindRenderbuffer(kRenderbuffer, 0);
}

// Adopta un renderbuffer de GL ya creado (no lo borrara) y lee su ancho y alto; si alguno no es positivo ambos quedan a 0.
void RenderbufferGL::adopt(std::uint32_t glName) {
    free();  // vtable +0x10 (Free, segun la vtable del binario)
    glName_ = glName;
    ownsName_ = false;
    int w = -1, h = -1;
    s_.gl.bindRenderbuffer(kRenderbuffer, glName);
    s_.gl.getRenderbufferParameteriv(kRenderbuffer, kRenderbufferWidth, &w);
    s_.gl.getRenderbufferParameteriv(kRenderbuffer, kRenderbufferHeight, &h);
    if (w < 1 || h < 1) w = h = 0;
    width_ = w;
    height_ = h;
}

// --- mtFactory -----------------------------------------------------------------------------------------------------------------

// Sin contexto GL la fabrica da el renderbuffer base; con contexto, uno de OpenGL.
Renderbuffer* newRenderbuffer(const RenderbufferServices& services) {
    if (services.caps.contextKind == 0) return new Renderbuffer();
    return new RenderbufferGL(services);
}

// Pide un renderbuffer a la fabrica e inicializa su almacenamiento, como hace CreateAttachments.
Renderbuffer* createRenderbuffer(const RenderbufferServices& services, int type, int width, int height, std::uint32_t texFormat, int samples) {
    Renderbuffer* rb = newRenderbuffer(services);
    rb->init(type, width, height, texFormat, samples);
    return rb;
}

}  // namespace rr3::render
