#include "rr3/render/IndexBufferGL.hpp"

namespace rr3::render {

namespace {

constexpr gl::Enum kElementArrayBuffer = 0x8893;
constexpr gl::Enum kStaticDraw = 0x88E4;

}  // namespace

// Crea el buffer: se registra como objeto volatil con su handler; en modo GPU reserva ya un nombre GL; en modo cliente no toca GL.
IndexBufferGL::IndexBufferGL(const IndexBufferServices& services, bool gpu, VolatileHandler* handler)
    : s_(services), gpu_(gpu), volatile_(services.volatileManager, handler, *this) {
    if (gpu_) s_.gl.genBuffers(1, &glName_);
}

// Si el buffer es de GPU, tiene nombre y el contexto sigue vivo (bit 31 de su palabra volatil puesto) borra el nombre GL; si era el enlazado,
// la cache de enlace vuelve a 0. Despues la base se quita de la lista de mtIBManager (0x15792d4) y el VolatileObject se da de baja.
IndexBufferGL::~IndexBufferGL() {
    if (gpu_ && glName_ != 0 && volatile_.isValid()) {
        s_.gl.deleteBuffers(1, &glName_);
        if (glName_ == s_.globals.boundElementArrayBuffer) s_.globals.boundElementArrayBuffer = 0;
    }
    if (s_.globals.manager != nullptr) s_.globals.manager->remove(this);
}

// Crea el buffer con mtIBManager como handler volatil y lo da de alta en su lista (regla de mtIBManager::add).
std::unique_ptr<IndexBufferGL> IndexBufferGL::createInstance(const IndexBufferServices& services, unsigned flags) {
    IndexBufferManager* manager = services.globals.manager;
    auto buffer = std::make_unique<IndexBufferGL>(services, (flags & 1u) != 0, manager);
    if (manager != nullptr) manager->add(buffer.get());
    return buffer;
}

// Enlaza `id` como ELEMENT_ARRAY_BUFFER solo si no era ya el enlazado.
void IndexBufferGL::bindElementArray(std::uint32_t id) {
    if (s_.globals.boundElementArrayBuffer == id) return;
    s_.globals.boundElementArrayBuffer = id;
    s_.gl.bindBuffer(kElementArrayBuffer, id);
}

// Sustituye la copia en memoria por `bytes` bytes de `data`. Se copia a un vector nuevo por si `data` apunta a la propia copia
// (unMapBuffer), que std::vector::assign no permite.
void IndexBufferGL::assignShadow(const void* data, std::size_t bytes) {
    const char* p = static_cast<const char*>(data);
    shadow_ = std::vector<char>(p, p + bytes);
}

// Indices de 16 bits: 2 bytes por indice y tipo 3; despues sube los datos.
void IndexBufferGL::set(const std::uint16_t* data, unsigned count) {
    stride_ = 2;
    count_ = static_cast<int>(count);
    dataType_ = kUnsignedShortType;
    setBufferData(data);
}

// Indices de 32 bits: 4 bytes por indice y tipo 5; despues sube los datos.
void IndexBufferGL::set(const std::uint32_t* data, unsigned count) {
    stride_ = 4;
    count_ = static_cast<int>(count);
    dataType_ = kUnsignedIntType;
    setBufferData(data);
}

// Marca el buffer como modificado (siempre, aunque updateBufferData no haga nada) y le pasa los datos.
void IndexBufferGL::update(const std::uint16_t* data, unsigned first, unsigned count) {
    dirty_ = true;
    updateBufferData(data, first, count);
}

void IndexBufferGL::update(const std::uint32_t* data, unsigned first, unsigned count) {
    dirty_ = true;
    updateBufferData(data, first, count);
}

// Deja este buffer como el activo y sin marca de modificado. En modo GPU enlaza su nombre; en modo cliente desenlaza cualquier buffer
// (los indices vienen de memoria).
bool IndexBufferGL::bind() {
    bound_ = true;
    s_.globals.current = this;
    dirty_ = false;
    bindElementArray(gpu_ ? glName_ : 0);
    return true;
}

// Ya no esta enlazado ni es el activo (no toca GL).
void IndexBufferGL::unbind() {
    bound_ = false;
    s_.globals.current = nullptr;
}

// Da la copia en memoria para modificarla en sitio (nulo si nunca se ha reservado).
void* IndexBufferGL::mapBuffer() { return shadow_.data(); }

// Vuelve a subir la copia en memoria.
void IndexBufferGL::unMapBuffer() { setBufferData(shadow_.data()); }

// Modo cliente: solo recuerda el puntero. Modo GPU: enlaza el buffer, sube byteSize() bytes (STATIC_DRAW) y deja la copia en memoria igual:
// con datos, copia de los datos; sin datos, se ajusta al tamano nuevo (rellena con ceros si crece).
void IndexBufferGL::setBufferData(const void* data) {
    if (!gpu_) {
        clientData_ = data;
        return;
    }
    bindElementArray(glName_);
    const std::size_t bytes = byteSize();
    s_.gl.bufferData(kElementArrayBuffer, static_cast<std::int64_t>(stride_ * count_), data, kStaticDraw);
    if (data != nullptr) assignShadow(data, bytes);
    else shadow_.resize(bytes);
}

// Solo modo cliente y solo si el puntero cambia: lo recuerda y rehace la copia en memoria (un puntero nulo la deja vacia).
void IndexBufferGL::updateBufferData(const void* data, unsigned, unsigned) {
    if (gpu_ || clientData_ == data) return;
    clientData_ = data;
    shadow_.clear();
    if (data != nullptr) assignShadow(data, byteSize());  // el original copiaria tambien con puntero nulo (fallo); aqui se evita
}

// Recrea el buffer tras perder el contexto: nombre nuevo (con mensaje si GL da 0), enlace y subida de la copia en memoria.
void IndexBufferGL::restoreBufferData() {
    if (!gpu_) return;
    s_.gl.genBuffers(1, &glName_);
    if (glName_ == 0) s_.log.printError("mtIndexBufferGL: failed to generate index buffer ID!");
    bindElementArray(glName_);
    s_.gl.bufferData(kElementArrayBuffer, static_cast<std::int64_t>(shadow_.size()), shadow_.data(), kStaticDraw);
}

}  // namespace rr3::render
