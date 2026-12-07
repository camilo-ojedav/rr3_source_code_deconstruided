// rr3::render::VertexBufferGL - reconstruccion de mtVertexBufferGL (src/mt3D/OpenGL/mtVertexBufferGL.{cpp,h}), de su subclase
// mtVertexBufferGLPP y de las partes de mtFactory::newVertexBuffer / mtVertexBuffer::createInstance que los crean. Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x1588f28 (constructor), FUN_01589080 / 0x1589230 / 0x1589158 / FUN_01589310 (destructores y thunks),
// 0x158945c (bind), FUN_015894ec (unbind), FUN_01589318 / FUN_01589320 (mapBuffer/unMapBuffer), 0x1589500 (setBufferData), 0x15896b0
// (updateBufferData), FUN_01589714..FUN_01589754 (setType), 0x1589330 (restoreBufferData), FUN_01589764 / FUN_0158976c (si es de GPU),
// 0x158fb00..0x158fc24 (mtVertexBufferGLPP), 0x15769ac (mtFactory::newVertexBuffer) y 0x1583604 (mtVertexBuffer::createInstance); y de las
// vtables de mtVertexBufferGL (0x1fd7748) y mtVertexBufferGLPP (0x1fd7f08), leidas del binario. Direcciones con base de carga 0x100000.
// Estado: RECONSTRUCTED + TESTED con un GL falso; nada VERIFIED contra el binario en ejecucion.
//
// Dos modos (campo +0x5c, el primer argumento del constructor): "GPU" = los vertices viven en un VBO de GL y se guarda una copia en memoria
// para recrearlo tras perder el contexto; "cliente" = no hay objeto GL, solo se recuerda el puntero que da el llamador (vertex arrays).
// El objeto hereda tambien de VolatileObject (subobjeto en +0x40). Su slot +0x10, el que consulta VolatileManager::invalidateAllObjects,
// devuelve "es de GPU": al perder el contexto solo se invalidan los buffers que tienen VBO.
//
// Que NO esta reconstruido: el resto de mtFactory (texturas, shaders...) ni las plantillas getInstance<...>. El original reserva ademas una
// etiqueta estatica "geometry_vertex_buffer" en setBufferData (solo inicializacion, sin efecto observable); aqui se omite.
//
// Disposicion del objeto original (offsets; (i) = inferido del uso), ademas de los de mtVertexBuffer (+0x00..+0x3f):
//   +0x40 VolatileObject (+0x58 su palabra de estado)  +0x5c modo GPU  +0x60 nombre GL  +0x68 puntero de datos del llamador (modo cliente)
//   +0x70..+0xaf tipo GL de cada atributo (GL_BYTE.. GL_FLOAT)  +0xb0..+0x12f los 16 desplazamientos como u64 (i: los rellena
//   restoreBufferData; el constructor no los inicializa)  +0x130..+0x147 copia en memoria (vector<char>). Tamano 0x148.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "rr3/render/VertexBuffer.hpp"

namespace rr3::render {

struct VertexBufferGlServices {
    IBufferGlApi& gl;
    IErrorLog& log;
    VertexBufferGlobals& globals;
    VolatileManager& volatileManager;  // el gestor unico del motor (PTR_DAT_02070428)
};

class VertexBufferGL : public VertexBuffer {
public:
    // 0x1588f28: `gpu` elige el modo; en modo GPU crea ya el nombre GL (con mensaje si GL da 0). `handler` es el dueno que recreara el
    // buffer tras perder el contexto (createInstance pasa mtVBManager).
    VertexBufferGL(const VertexBufferGlServices& services, bool gpu, VolatileHandler* handler);
    // FUN_01589080 (+ delete en 0x1589230): en modo GPU borra el nombre GL si el contexto sigue vivo; olvida el ARRAY_BUFFER enlazado si era este.
    ~VertexBufferGL() override;

    bool bind() override;    // 0x158945c: la base y despues enlaza el VBO (0 en modo cliente)
    // unbind: FUN_015894ec tiene el mismo codigo que la base (0x1579144); se hereda.
    void* mapBuffer() override;  // FUN_01589318: la copia en memoria (el llamador la modifica y luego llama a unMapBuffer)
    void unMapBuffer() override; // FUN_01589320: vuelve a subir la copia en memoria con setBufferData
    void setBufferData(const void* data) override;  // 0x1589500
    void updateBufferData(const void* data, unsigned first, unsigned count) override;  // 0x15896b0 (first/count no se usan)
    void setType(unsigned attribute, char) override;            // FUN_01589714: GL_BYTE
    void setType(unsigned attribute, unsigned char) override;   // FUN_01589724: GL_UNSIGNED_BYTE
    void setType(unsigned attribute, short) override;           // FUN_01589734: GL_SHORT
    void setType(unsigned attribute, unsigned short) override;  // FUN_01589744: GL_UNSIGNED_SHORT
    void setType(unsigned attribute, float) override;           // FUN_01589754: GL_FLOAT
    void restoreBufferData() override;  // 0x1589330

    // --- estado (solo lectura)
    bool isGpu() const { return gpu_; }                          // +0x5c (FUN_01589764)
    std::uint32_t glName() const { return glName_; }             // +0x60
    const void* clientData() const { return clientData_; }       // +0x68
    gl::Enum attributeType(int attribute) const { return types_[static_cast<std::size_t>(attribute)]; }              // +0x70 + 4*i
    std::uint64_t attributePointer(int attribute) const { return pointers_[static_cast<std::size_t>(attribute)]; }   // +0xb0 + 8*i
    const std::vector<char>& shadowCopy() const { return shadow_; }  // +0x130
    VolatileObject& volatileObject() { return volatile_; }
    const VolatileObject& volatileObject() const { return volatile_; }

private:
    // Subobjeto VolatileObject (+0x40). Su slot +0x10 (FUN_0158976c) responde "es de GPU": solo esos buffers se invalidan.
    class Volatile final : public VolatileObject {
    public:
        Volatile(VolatileManager& manager, VolatileHandler* handler, const VertexBufferGL& owner) : VolatileObject(manager, handler), owner_(owner) {}
        bool invalidate() override { return owner_.gpu_; }

    private:
        const VertexBufferGL& owner_;
    };

    void bindArrayBuffer(std::uint32_t id);  // mtVertexBufferGL.h:0x5d: glBindBuffer(ARRAY_BUFFER) solo si cambia
    void setAttributeType(unsigned attribute, gl::Enum type);
    void assignShadow(const void* data, std::size_t bytes);

    VertexBufferGlServices s_;
    bool gpu_;
    Volatile volatile_;
    std::uint32_t glName_ = 0;
    const void* clientData_ = nullptr;
    std::array<gl::Enum, kAttributeCount> types_{};
    std::array<std::uint64_t, kAttributeCount> pointers_{};  // el original no los inicializa en el constructor; aqui empiezan a 0
    std::vector<char> shadow_;
};

// mtVertexBufferGLPP (vtable 0x1fd7f08): lo que crea la fabrica con contexto GL. Su bind (0x158fb94), unbind (0x158fc24) y destructores
// (0x158fb48, 0x158fb6c, FUN_0158fb40) tienen el mismo codigo que los de mtVertexBufferGL, y el resto de slots son los de mtVertexBufferGL.
// Solo cambia el tipo dinamico (inferido: para que el renderizador GLPP lo distinga).
class VertexBufferGLPP final : public VertexBufferGL {
public:
    using VertexBufferGL::VertexBufferGL;  // 0x158fb00: constructor de mtVertexBufferGL y nada mas
};

// mtFactory::newVertexBuffer (0x15769ac). `contextKind` es el primer int de la fabrica (**PTR_DAT_0206df38): 0 = sin GL
// (mtVertexBufferNull), 4 = GL (mtVertexBufferGLPP en modo GPU si el bit 0 de `flags` esta puesto); cualquier otro, nulo.
std::unique_ptr<VertexBuffer> newVertexBuffer(int contextKind, unsigned flags, VolatileHandler* handler, const VertexBufferGlServices& services);

// mtVertexBuffer::createInstance (0x1583604): crea el buffer con la fabrica dando como handler la lista mtVBManager, y lo anade a esa
// lista (con la regla de mtVBManager::add: un nulo tambien se anade). Sin lista en `services.globals`, solo lo crea.
std::unique_ptr<VertexBuffer> createVertexBufferInstance(int contextKind, unsigned flags, const VertexBufferGlServices& services);

}  // namespace rr3::render
