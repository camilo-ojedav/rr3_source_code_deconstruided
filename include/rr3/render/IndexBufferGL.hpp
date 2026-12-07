// rr3::render::IndexBufferGL - reconstruccion de mtIndexBufferGL (src/mt3D/OpenGL/mtIndexBufferGL.{cpp,h}) junto con su base
// mtIndexBuffer y la rama GL de mtIndexBuffer::createInstance. Real Racing 3 14.0.1 ARM64.
//
// Fuente: pseudo-C de Ghidra de 0x1583ad8 (constructor), 0x1583d8c/0x1583bfc/0x1583cc4/0x1583e5c (destructores y thunks),
// 0x1583f2c (updateBufferData), 0x15840a8 (restoreBufferData), 0x1584154 (bind), 0x15841e4 (unbind), 0x1584200 (setBufferData),
// FUN_015841f8 (getData), FUN_01584090 / FUN_01584098 (mapBuffer/unMapBuffer), FUN_0158434c / FUN_01584354 (si es de GPU); de la base:
// 0x15792a8 (constructor), 0x15792d4 (destructor), 0x1579084 / 0x15790a0 (set), 0x15790bc / 0x15790d0 (update), 0x15790e4..0x15790f4
// (getStride/getCount/getDataType); 0x1579408 (createInstance) y 0x157691c (mtFactory::newIndexBuffer); y de la vtable de mtIndexBufferGL
// (0x1fd6e90), leida del binario. Direcciones con base de carga 0x100000. Estado: RECONSTRUCTED + TESTED con un GL falso; nada VERIFIED.
//
// Dos modos (campo +0x4c, el primer argumento del constructor): "GPU" = el buffer vive en un objeto de GL y se guarda una copia en memoria
// para recrearlo tras perder el contexto; "cliente" = no hay objeto GL, solo se recuerda el puntero de datos que da el llamador.
// El objeto hereda tambien de VolatileObject (subobjeto en +0x30); su slot +0x10 (FUN_01584354) devuelve "es de GPU": al perder el contexto
// solo se invalidan los buffers con objeto GL.
//
// Que NO esta reconstruido: mtIndexBufferNull (lo que crea la fabrica sin contexto GL, objeto de 0x38 bytes) y por tanto la rama sin GL de
// createInstance; el uso del buffer al dibujar. El original reserva ademas una etiqueta estatica "geometry_index_buffer" en setBufferData
// (solo inicializacion, sin efecto observable); aqui se omite.
//
// Disposicion del objeto original (offsets; (i) = inferido del uso):
//   +0x08 enlazado (bind lo pone a 1)  +0x09 modificado (i: update lo pone a 1, bind lo borra)  +0x0c bytes por indice (getStride)
//   +0x10 numero de indices (getCount)  +0x14 tipo de dato (getDataType: 3 tras construir y con indices de 16 bits, 5 con 32 bits; i)
//   +0x18..+0x28 copia en memoria (vector<char>, de la base)  +0x30 VolatileObject (+0x48 su palabra)  +0x4c modo GPU  +0x50 nombre GL
//   +0x58 puntero de datos del llamador (modo cliente). Tamano 0x60.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "rr3/render/BufferGL.hpp"

namespace rr3::render {

class IndexBufferGL;
using IndexBufferManager = BufferManager<IndexBufferGL>;  // mtIBManager

// Globales de mtIndexBuffer(GL). Estan en .bss en el binario, asi que empiezan a cero.
struct IndexBufferGlobals {
    std::uint32_t boundElementArrayBuffer = 0;  // *PTR_DAT_0207a220: ELEMENT_ARRAY enlazado (cache para no repetir glBindBuffer)
    const IndexBufferGL* current = nullptr;     // *PTR_DAT_0207a0d8: buffer de indices activo
    IndexBufferManager* manager = nullptr;      // *PTR_DAT_0207a0f8: lista de mtIBManager; el destructor de la base se quita de ella
};

struct IndexBufferServices {
    IBufferGlApi& gl;
    IErrorLog& log;
    IndexBufferGlobals& globals;
    VolatileManager& volatileManager;  // el gestor unico del motor (PTR_DAT_02070428)
};

class IndexBufferGL {
public:
    // Tipos de dato de getDataType (inferidos de set: 16 bits -> 3, 32 bits -> 5).
    static constexpr int kUnsignedShortType = 3, kUnsignedIntType = 5;

    // 0x1583ad8: `gpu` elige el modo; en modo GPU crea ya el nombre GL. `handler` es el dueno que recreara el buffer (puede ser nulo).
    IndexBufferGL(const IndexBufferServices& services, bool gpu, VolatileHandler* handler);
    // 0x1583d8c: en modo GPU borra el nombre GL si el contexto sigue vivo; olvida el buffer enlazado si era este; se quita de mtIBManager.
    ~IndexBufferGL();
    IndexBufferGL(const IndexBufferGL&) = delete;
    IndexBufferGL& operator=(const IndexBufferGL&) = delete;

    // 0x1579408 (solo la rama con contexto GL): crea un buffer con mtIBManager como handler (bit 0 de `flags` = modo GPU) y lo anade a la lista.
    static std::unique_ptr<IndexBufferGL> createInstance(const IndexBufferServices& services, unsigned flags);

    // --- estado (solo lectura)
    bool isGpu() const { return gpu_; }                                  // +0x4c (FUN_0158434c)
    std::uint32_t glName() const { return glName_; }                     // +0x50
    bool isBound() const { return bound_; }                              // +0x08
    bool isDirty() const { return dirty_; }                              // +0x09
    int stride() const { return stride_; }                               // +0x0c (getStride)
    int count() const { return count_; }                                 // +0x10 (getCount)
    int dataType() const { return dataType_; }                           // +0x14 (getDataType)
    const void* getData() const { return clientData_; }                  // +0x58 (FUN_015841f8, mismo slot que mtIndexBufferNull::getData)
    const std::vector<char>& shadowCopy() const { return shadow_; }      // +0x18..+0x28
    std::uint32_t byteSize() const { return static_cast<std::uint32_t>(stride_ * count_); }  // +0x0c * +0x10
    VolatileObject& volatileObject() { return volatile_; }
    const VolatileObject& volatileObject() const { return volatile_; }

    // 0x1579084 / 0x15790a0: fija el formato (16 o 32 bits por indice) y el numero de indices, y sube los datos con setBufferData.
    void set(const std::uint16_t* data, unsigned count);
    void set(const std::uint32_t* data, unsigned count);
    // 0x15790bc / 0x15790d0: marca el buffer como modificado y llama a updateBufferData con los mismos argumentos.
    void update(const std::uint16_t* data, unsigned first, unsigned count);
    void update(const std::uint32_t* data, unsigned first, unsigned count);

    bool bind();      // 0x1584154: deja el buffer como activo, borra la marca de modificado y enlaza el nombre GL (0 en modo cliente); siempre true
    void unbind();    // 0x15841e4: ya no esta enlazado ni es el activo
    void* mapBuffer();    // FUN_01584090: la copia en memoria
    void unMapBuffer();   // FUN_01584098: vuelve a subir la copia en memoria con setBufferData
    // 0x1584200: modo GPU: sube `data` (o reserva sin contenido si es nulo) y mantiene la copia en memoria; modo cliente: recuerda el puntero.
    void setBufferData(const void* data);
    // 0x1583f2c: solo modo cliente y solo si cambia el puntero: lo recuerda y rehace la copia en memoria. `first`/`count` no se usan.
    void updateBufferData(const void* data, unsigned first, unsigned count);
    // 0x15840a8: tras perder el contexto (solo GPU): pide un nombre GL nuevo, lo enlaza y vuelve a subir la copia en memoria.
    void restoreBufferData();

private:
    // Subobjeto VolatileObject (+0x30). Su slot +0x10 (FUN_01584354) responde "es de GPU": solo esos buffers se invalidan.
    class Volatile final : public VolatileObject {
    public:
        Volatile(VolatileManager& manager, VolatileHandler* handler, const IndexBufferGL& owner) : VolatileObject(manager, handler), owner_(owner) {}
        bool invalidate() override { return owner_.gpu_; }

    private:
        const IndexBufferGL& owner_;
    };

    void bindElementArray(std::uint32_t id);  // mtIndexBufferGL.h:0x50: glBindBuffer(ELEMENT_ARRAY) solo si cambia
    void assignShadow(const void* data, std::size_t bytes);

    IndexBufferServices s_;
    bool gpu_;
    Volatile volatile_;
    bool bound_ = false;
    bool dirty_ = false;
    int stride_ = 0, count_ = 0;
    int dataType_ = kUnsignedShortType;  // 3 en el constructor de la base
    std::vector<char> shadow_;
    std::uint32_t glName_ = 0;
    const void* clientData_ = nullptr;
};

}  // namespace rr3::render
