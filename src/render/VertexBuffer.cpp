#include "rr3/render/VertexBuffer.hpp"

namespace rr3::render {

// Crea un buffer vacio (sin enlazar, sin formato) con el siguiente id del contador global.
VertexBuffer::VertexBuffer(VertexBufferGlobals& globals) : globals_(globals), id_(globals.nextId++) {}

// Al destruirse se quita de la lista de mtVBManager para que no se intente recrear un buffer que ya no existe.
VertexBuffer::~VertexBuffer() {
    if (globals_.manager != nullptr) globals_.manager->remove(this);
}

// Deja este buffer como el activo y borra la marca de modificado. Siempre devuelve true.
bool VertexBuffer::bind() {
    bound_ = true;
    globals_.current = this;
    dirty_ = false;
    return true;
}

// Ya no esta enlazado y no hay buffer activo (aunque el activo fuera otro: el original no lo comprueba).
void VertexBuffer::unbind() {
    bound_ = false;
    globals_.current = nullptr;
}

}  // namespace rr3::render
