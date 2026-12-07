#include "rr3/render/VertexBufferGL.hpp"

#include <string>

namespace rr3::render {

namespace {

constexpr gl::Enum kArrayBuffer = 0x8892;
constexpr gl::Enum kArrayBufferBinding = 0x8894;
constexpr gl::Enum kStaticDraw = 0x88E4;
constexpr gl::Enum kByte = 0x1400;
constexpr gl::Enum kUnsignedByte = 0x1401;
constexpr gl::Enum kShort = 0x1402;
constexpr gl::Enum kUnsignedShort = 0x1403;
constexpr gl::Enum kFloat = 0x1406;

const char kGenError[] = "mtVertexBufferGL: failed to generate vertex buffer ID!";

}  // namespace

// Crea el buffer: se registra como objeto volatil con su handler; en modo GPU pide ya un nombre GL y avisa si GL devuelve 0.
VertexBufferGL::VertexBufferGL(const VertexBufferGlServices& services, bool gpu, VolatileHandler* handler)
    : VertexBuffer(services.globals), s_(services), gpu_(gpu), volatile_(services.volatileManager, handler, *this) {
    if (!gpu_) return;
    s_.gl.genBuffers(1, &glName_);
    if (glName_ == 0) s_.log.printError(kGenError);
}

// Si es de GPU, tiene nombre y el contexto sigue vivo (bit 31 de la palabra volatil) borra el VBO; si era el ARRAY_BUFFER enlazado, la cache
// vuelve a 0. Despues se liberan la copia en memoria y el VolatileObject, y la base se quita de la lista de mtVBManager.
VertexBufferGL::~VertexBufferGL() {
    if (gpu_ && glName_ != 0 && volatile_.isValid()) {
        s_.gl.deleteBuffers(1, &glName_);
        if (glName_ == s_.globals.boundArrayBuffer) s_.globals.boundArrayBuffer = 0;
    }
}

// Enlaza `id` como ARRAY_BUFFER solo si no era ya el enlazado.
void VertexBufferGL::bindArrayBuffer(std::uint32_t id) {
    if (s_.globals.boundArrayBuffer == id) return;
    s_.globals.boundArrayBuffer = id;
    s_.gl.bindBuffer(kArrayBuffer, id);
}

// Sustituye la copia en memoria por `bytes` bytes de `data`. Se copia a un vector nuevo por si `data` apunta a la propia copia
// (unMapBuffer), que std::vector::assign no permite.
void VertexBufferGL::assignShadow(const void* data, std::size_t bytes) {
    const char* p = static_cast<const char*>(data);
    shadow_ = std::vector<char>(p, p + bytes);
}

// Activa el buffer (base: enlazado, activo y sin marca de modificado) y enlaza su VBO; en modo cliente desenlaza cualquier ARRAY_BUFFER
// porque los atributos se leen de memoria.
bool VertexBufferGL::bind() {
    const bool ok = VertexBuffer::bind();
    if (ok) bindArrayBuffer(gpu_ ? glName_ : 0);
    return ok;
}

// Da la copia en memoria para modificarla en sitio (nulo si nunca se ha reservado).
void* VertexBufferGL::mapBuffer() { return shadow_.data(); }

// Vuelve a subir la copia en memoria (por la vtable, como el original).
void VertexBufferGL::unMapBuffer() { setBufferData(shadow_.data()); }

// Modo cliente: solo recuerda el puntero. Modo GPU: guarda el ARRAY_BUFFER que tenga GL enlazado, enlaza el propio, sube byteSize() bytes
// (STATIC_DRAW), vuelve a enlazar el que habia y deja la copia en memoria igual: con datos, copia de los datos; sin datos, se ajusta al
// tamano nuevo (rellena con ceros si crece).
void VertexBufferGL::setBufferData(const void* data) {
    if (!gpu_) {
        clientData_ = data;
        return;
    }
    int previous = 0;
    s_.gl.getIntegerv(kArrayBufferBinding, &previous);
    bindArrayBuffer(glName_);
    s_.gl.bufferData(kArrayBuffer, static_cast<std::int64_t>(stride() * count()), data, kStaticDraw);
    bindArrayBuffer(static_cast<std::uint32_t>(previous));
    const std::size_t bytes = byteSize();
    if (data != nullptr) assignShadow(data, bytes);
    else shadow_.resize(bytes);
}

// Solo modo cliente y solo si el puntero cambia: lo recuerda, rehace la copia en memoria y marca el buffer como modificado.
// `first` y `count` no se usan (tampoco en el original).
void VertexBufferGL::updateBufferData(const void* data, unsigned, unsigned) {
    if (gpu_ || clientData_ == data) return;
    clientData_ = data;
    shadow_.clear();
    if (data != nullptr) assignShadow(data, byteSize());  // el original copiaria tambien con puntero nulo (fallo); aqui se evita
    markDirty();
}

// Guarda el tipo GL de un atributo. El original no comprueba el indice; aqui se ignoran los de fuera de 0..15.
void VertexBufferGL::setAttributeType(unsigned attribute, gl::Enum type) {
    if (attribute < static_cast<unsigned>(kAttributeCount)) types_[attribute] = type;
}

void VertexBufferGL::setType(unsigned attribute, char) { setAttributeType(attribute, kByte); }
void VertexBufferGL::setType(unsigned attribute, unsigned char) { setAttributeType(attribute, kUnsignedByte); }
void VertexBufferGL::setType(unsigned attribute, short) { setAttributeType(attribute, kShort); }
void VertexBufferGL::setType(unsigned attribute, unsigned short) { setAttributeType(attribute, kUnsignedShort); }
void VertexBufferGL::setType(unsigned attribute, float) { setAttributeType(attribute, kFloat); }

// Recrea el VBO tras perder el contexto (solo modo GPU): nombre nuevo (con mensaje si GL da 0), bind por la vtable, subida de byteSize()
// bytes desde la copia en memoria, copia de los 16 desplazamientos a la tabla de punteros y unbind por la vtable.
void VertexBufferGL::restoreBufferData() {
    if (!gpu_) return;
    s_.gl.genBuffers(1, &glName_);
    if (glName_ == 0) s_.log.printError(kGenError);
    bind();
    s_.gl.bufferData(kArrayBuffer, static_cast<std::int64_t>(stride() * count()), shadow_.data(), kStaticDraw);
    for (int i = 0; i < kAttributeCount; ++i) pointers_[static_cast<std::size_t>(i)] = attributeOffset(i);
    unbind();
}

// Elige la clase segun el contexto: 0 = sin GL, 4 = GL (GLPP); el bit 0 de `flags` es el modo GPU.
std::unique_ptr<VertexBuffer> newVertexBuffer(int contextKind, unsigned flags, VolatileHandler* handler, const VertexBufferGlServices& services) {
    if (contextKind == 0) return std::make_unique<VertexBufferNull>(services.globals);
    if (contextKind == 4) return std::make_unique<VertexBufferGLPP>(services, (flags & 1u) != 0, handler);
    return nullptr;
}

// Crea el buffer con mtVBManager como handler volatil y lo da de alta en su lista.
std::unique_ptr<VertexBuffer> createVertexBufferInstance(int contextKind, unsigned flags, const VertexBufferGlServices& services) {
    VertexBufferManager* manager = services.globals.manager;
    std::unique_ptr<VertexBuffer> buffer = newVertexBuffer(contextKind, flags, manager, services);
    if (manager != nullptr) manager->add(buffer.get());
    return buffer;
}

}  // namespace rr3::render
