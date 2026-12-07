// rr3::render - piezas comunes de los buffers de vertices e indices (mtVertexBufferGL / mtIndexBufferGL): las llamadas a OpenGL que usan,
// los mensajes de error sin archivo/linea y la lista de buffers que los recrea tras perder el contexto (mtVBManager / mtIBManager).
// Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de mtVBManager (0x1583428 destructor, 0x15836a8 add, FUN_01583580 baja, FUN_0158375c busqueda,
// 0x15839cc handleVolatile) y de mtIBManager (0x1579228, 0x15794ac, FUN_01579384, FUN_0157953c, 0x15797ac). Los dos gestores son el mismo
// codigo con distinto tipo de buffer; aqui son una plantilla. Direcciones con base de carga 0x100000.
// Estado: RECONSTRUCTED + TESTED con buffers falsos; nada VERIFIED contra el binario en ejecucion.
//
// Disposicion del gestor original: +0x00 vtable (VolatileHandler)  +0x08 std::list<Buffer*> (nodo cabecera +0x08/+0x10, tamano +0x18).
// La vtable de mtVBManager tiene un cuarto slot (FUN_0162a954, imprime "VolatileHandler unknown") que no se reconstruye.
#pragma once

#include <cstdint>
#include <list>
#include <string>

#include "rr3/render/GlTypes.hpp"
#include "rr3/render/VolatileManager.hpp"

namespace rr3::render {

// Llamadas a OpenGL de los buffers (wrapper_glGenBuffers/DeleteBuffers/BindBuffer/BufferData/GetIntegerv). Los argumentos
// `archivo, linea` de los envoltorios se omiten.
class IBufferGlApi {
public:
    virtual ~IBufferGlApi() = default;
    virtual void genBuffers(int n, std::uint32_t* ids) = 0;
    virtual void deleteBuffers(int n, const std::uint32_t* ids) = 0;
    virtual void bindBuffer(gl::Enum target, std::uint32_t id) = 0;
    virtual void bufferData(gl::Enum target, std::int64_t size, const void* data, gl::Enum usage) = 0;
    // El original deja un valor inicial en `*out` y GL lo sobrescribe; una implementacion que no escriba lo conserva.
    virtual void getIntegerv(gl::Enum pname, int* out) = 0;
};

// Mensajes de error que no llevan archivo/linea (printf_error(char const*)).
class IErrorLog {
public:
    virtual ~IErrorLog() = default;
    virtual void printError(const std::string& text) = 0;
};

// Lista de buffers de un tipo (mtVBManager para vertices, mtIBManager para indices). Es el VolatileHandler de los buffers que crea
// createInstance: al recuperar el contexto, el gestor de objetos volatiles le avisa y el recrea todos sus buffers.
// `Buffer` solo necesita `void restoreBufferData()`.
template <class Buffer>
class BufferManager : public VolatileHandler {
public:
    // 0x15836a8 / 0x15794ac: anade al final salvo que ya este. Un puntero nulo se anade siempre (el original solo evita repetir no nulos).
    void add(Buffer* buffer) {
        if (buffer != nullptr && find(buffer) != nullptr) return;
        buffers_.push_back(buffer);
    }

    // FUN_01583580 / FUN_01579384: si esta, lo quita (todas sus apariciones, std::list::remove). Un nulo nunca se quita.
    // Tambien es lo que hace el destructor de la base del buffer (0x15834ec / 0x15792d4) consigo mismo.
    void remove(Buffer* buffer) {
        if (buffer != nullptr) buffers_.remove(buffer);
    }

    // FUN_0158375c / FUN_0157953c: el propio puntero si esta en la lista; si no, nulo.
    Buffer* find(Buffer* buffer) const {
        for (Buffer* b : buffers_) {
            if (b == buffer) return buffer;
        }
        return nullptr;
    }

    // 0x15839cc / 0x15797ac: recrea cada buffer de la lista, en orden de alta (vtable restoreBufferData de cada uno).
    // El original llamaria a traves de un puntero nulo si la lista tuviera uno; aqui se salta.
    void handleVolatile() override {
        for (Buffer* b : buffers_) {
            if (b != nullptr) b->restoreBufferData();
        }
    }

    const std::list<Buffer*>& buffers() const { return buffers_; }
    std::size_t size() const { return buffers_.size(); }  // +0x18

private:
    std::list<Buffer*> buffers_;  // +0x08 (el destructor solo vacia la lista: los buffers no son suyos)
};

}  // namespace rr3::render
