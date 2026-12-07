// rr3::render::VertexBuffer - reconstruccion de la base mtVertexBuffer (src/mt3D/mtVertexBuffer.*) y de mtVertexBufferNull (la variante
// sin GL que crea la fabrica cuando no hay contexto). Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x15834a8 (constructor), 0x15834ec (destructor), 0x1583738 (bind), 0x1579144 (unbind), 0x1583a98 /
// 0x1583aa0 (mapBuffer/unMapBuffer de la base), 0x157916c..0x157917c (setType, vacios en la base), 0x1579120..0x1579180 (mtVertexBufferNull)
// y de la vtable de la base (0x1fd6db8) y de mtVertexBufferNull (0x1fd6048), leidas del binario. Direcciones con base de carga 0x100000.
// Estado: RECONSTRUCTED + TESTED con fakes; nada VERIFIED contra el binario en ejecucion.
//
// Formato de vertice: hasta 16 atributos. `attributeMask` dice cuales hay (bit i = atributo i) y `attributeOffset(i)` en que byte del
// vertice empieza cada uno; el tipo GL de cada atributo lo guarda la version GL (setType). mtRenderGLPP::applyState (0x158adec) llama a
// glVertexAttribPointer(..., tipo[i], ..., stride, datosCliente + offset[i]) para cada atributo del shader: con VBO los datos de cliente
// son 0 y el puntero es el desplazamiento dentro del buffer.
//
// Que NO esta reconstruido: las plantillas getInstance<mtVertexPT<...>> (p. ej. 0x12990a4) que reutilizan buffers por formato; escriben
// los campos de la base directamente, por eso aqui hay setters (nombres *inferidos*).
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x00 vtable  +0x08 enlazado (bind lo pone a 1)  +0x09 modificado (i: updateBufferData lo pone a 1, bind lo borra)
//   +0x0c bytes por vertice (stride)  +0x10 numero de vertices  +0x14 id unico (contador global)  +0x18 mascara de atributos (i)
//   +0x1c..+0x3b desplazamiento (u16) de cada uno de los 16 atributos (i). Tamano 0x40 (mtVertexBufferNull no anade nada).
#pragma once

#include <array>
#include <cstdint>

#include "rr3/render/BufferGL.hpp"

namespace rr3::render {

class VertexBuffer;
using VertexBufferManager = BufferManager<VertexBuffer>;  // mtVBManager (vtable 0x1fd6e38)

// Globales de mtVertexBuffer y mtVertexBufferGL. Los cuatro estan en .bss en el binario, asi que empiezan a cero.
struct VertexBufferGlobals {
    const VertexBuffer* current = nullptr;   // *PTR_DAT_0207a0e0: buffer de vertices activo (bind/unbind)
    int nextId = 0;                          // *PTR_DAT_0207a200: contador del que sale el id (+0x14) de cada buffer
    VertexBufferManager* manager = nullptr;  // *PTR_DAT_0207a208: lista de mtVBManager; el destructor de la base se quita de ella
    std::uint32_t boundArrayBuffer = 0;      // *PTR_DAT_0207a240: ARRAY_BUFFER enlazado (cache de mtVertexBufferGL para no repetir glBindBuffer)
};

class VertexBuffer {
public:
    static constexpr int kAttributeCount = 16;

    // 0x15834a8: todo a cero salvo el id, que toma el valor del contador global y lo incrementa.
    explicit VertexBuffer(VertexBufferGlobals& globals);
    // 0x15834ec: se quita de la lista de mtVBManager si esta.
    virtual ~VertexBuffer();
    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;

    // --- vtable (desplazamiento desde el punto de entrada; los nombres de los slots salen de mtVertexBufferNull, que ocupa los mismos)
    virtual bool bind();                                    // +0x10, 0x1583738
    virtual void unbind();                                  // +0x18, 0x1579144
    virtual void* mapBuffer() { return nullptr; }           // +0x20, 0x1583a98: la base no tiene memoria que dar
    virtual void unMapBuffer() {}                           // +0x28, 0x1583aa0
    virtual void setBufferData(const void* data) = 0;       // +0x30 (virtual pura en la base)
    virtual void updateBufferData(const void* data, unsigned first, unsigned count) = 0;  // +0x38 (virtual pura)
    // +0x40..+0x60: tipo de componente del atributo `attribute`; el segundo argumento solo elige la sobrecarga. Vacios en la base.
    virtual void setType(unsigned /*attribute*/, char) {}            // 0x157916c
    virtual void setType(unsigned /*attribute*/, unsigned char) {}   // 0x1579170
    virtual void setType(unsigned /*attribute*/, short) {}           // 0x1579174
    virtual void setType(unsigned /*attribute*/, unsigned short) {}  // 0x1579178
    virtual void setType(unsigned /*attribute*/, float) {}           // 0x157917c
    virtual void restoreBufferData() = 0;                   // +0x68 (virtual pura): lo llama mtVBManager::handleVolatile

    // --- campos de la base
    bool isBound() const { return bound_; }                 // +0x08
    bool isDirty() const { return dirty_; }                 // +0x09
    int stride() const { return stride_; }                  // +0x0c
    int count() const { return count_; }                    // +0x10
    int id() const { return id_; }                          // +0x14
    std::uint32_t attributeMask() const { return attributeMask_; }  // +0x18
    std::uint16_t attributeOffset(int attribute) const { return offsets_[static_cast<std::size_t>(attribute)]; }  // +0x1c + 2*i
    // Bytes del buffer: stride * numero de vertices (como el original, producto de dos int).
    std::uint32_t byteSize() const { return static_cast<std::uint32_t>(stride_ * count_); }

    // Setters de los campos que escriben directamente las plantillas getInstance<...> (inferidos).
    void setStride(int stride) { stride_ = stride; }
    void setCount(int count) { count_ = count; }
    void setAttributeMask(std::uint32_t mask) { attributeMask_ = mask; }
    void setAttributeOffset(int attribute, std::uint16_t offset) { offsets_[static_cast<std::size_t>(attribute)] = offset; }

protected:
    void markDirty() { dirty_ = true; }
    VertexBufferGlobals& globals_;

private:
    bool bound_ = false;
    bool dirty_ = false;
    int stride_ = 0;
    int count_ = 0;
    int id_;
    std::uint32_t attributeMask_ = 0;
    std::array<std::uint16_t, kAttributeCount> offsets_{};
};

// mtVertexBufferNull (objeto de 0x40 bytes, vtable 0x1fd6048): la fabrica lo crea cuando no hay contexto GL (tipo 0). No guarda nada.
class VertexBufferNull final : public VertexBuffer {
public:
    using VertexBuffer::VertexBuffer;
    void* mapBuffer() override { return nullptr; }                       // 0x1579158
    void unMapBuffer() override {}                                       // 0x1579160
    void setBufferData(const void*) override {}                          // 0x1579164
    void updateBufferData(const void*, unsigned, unsigned) override {}   // 0x1579168
    void restoreBufferData() override {}                                 // 0x1579180
};

}  // namespace rr3::render
