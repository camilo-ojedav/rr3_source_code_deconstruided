// rr3::render::VolatileManager - reconstruccion de VolatileManager / VolatileObject / VolatileHandler. Real Racing 3 14.0.1 ARM64.
//
// Para que sirve: los recursos GL (buffers, texturas, shaders...) mueren cuando Android destruye el contexto. Cada recurso es un
// VolatileObject registrado en un VolatileManager unico; al perder el contexto el gestor marca los objetos como invalidos y despues
// avisa a los VolatileHandler (los duenos de los recursos) para que los recreen.
//
// Fuente: pseudo-C de Ghidra de 0x1629f48 (constructor de VolatileObject), 0x1629f74 (registro), 0x162a0a0/0x162a1b8 (destructores),
// 0x162a134 (baja), 0x162a32c (constructor del gestor), 0x162a410..0x162a8a8 (recuentos, invalidacion, avisos a los handlers) y
// 0xd85a98 (la version GL del objeto). Direcciones con base de carga 0x100000. Estado: RECONSTRUCTED + TESTED con objetos y handlers falsos;
// nada VERIFIED contra el binario en ejecucion.
//
// Palabra de estado del objeto (+0x18 del original): bit 31 = "los recursos GL siguen vivos" (se pone al crear; la invalidacion lo apaga);
// bits 0..30 = posicion del objeto en el vector del gestor. Los recursos GL comprueban `(int)palabra < 0` (bit 31 puesto) antes de borrar su
// nombre GL: tras perder el contexto el nombre ya no existe y borrarlo seria un error.
//
// Que NO esta reconstruido: FUN_0162a258 (mover un objeto a otro gestor), FUN_0162a964 (volcado de objetos por clase, solo diagnostico),
// printObjectCounts (0x15bce1c) ni el hueco del slot +0x10 de VolatileManager. Los nombres de los metodos virtuales son *inferidos*.
#pragma once

#include <cstdint>
#include <cstddef>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace rr3::render {

class VolatileManager;

// Dueno de un recurso volatil (vtable +0x10 del handler en 0x162a7a4/0x162a844). Se le avisa cuando sus objetos han quedado invalidos.
class VolatileHandler {
public:
    virtual ~VolatileHandler() = default;
    virtual void handleVolatile() = 0;
};

// Un recurso volatil registrado en un gestor (objeto de 0x20 bytes: vtable, gestor +0x08, handler +0x10, palabra de estado +0x18).
class VolatileObject {
public:
    static constexpr std::uint32_t kValidBit = 0x80000000u;

    // 0x1629f48: guarda gestor y handler, deja la palabra en 0x80000000 y se registra (FUN_01629f74).
    VolatileObject(VolatileManager& manager, VolatileHandler* handler);
    // 0x162a0a0: se da de baja (intercambia su hueco con el ultimo del vector y lo recorta).
    virtual ~VolatileObject();
    VolatileObject(const VolatileObject&) = delete;
    VolatileObject& operator=(const VolatileObject&) = delete;

    // vtable +0x10 (inferido). Lo llama invalidateAllObjects; si devuelve true el objeto pasa a invalido. La version GL (0xd85a98) devuelve true: el binario tiene `mov w0,#1 ; ret` ahi.
    virtual bool invalidate() = 0;

    VolatileHandler* handler() const { return handler_; }                          // +0x10
    void setHandler(VolatileHandler* handler) { handler_ = handler; }              // FUN_0162a318
    bool isValid() const { return (word_ & kValidBit) != 0; }                      // bit 31; `(int)word < 0` en el original
    void markValid() { word_ |= kValidBit; }                                       // FUN_0162a944 (quien lo llama no se ha localizado)
    std::uint32_t index() const { return word_ & 0x7fffffffu; }                    // posicion en el gestor
    std::uint32_t word() const { return word_; }                                   // +0x18 completo

private:
    friend class VolatileManager;
    VolatileManager& manager_;
    VolatileHandler* handler_;
    std::uint32_t word_ = kValidBit;
};

// Version GL del objeto (0xd85a74): al perder el contexto siempre se invalida (0xd85a98 es `mov w0,#1 ; ret`).
class VolatileObjectGL : public VolatileObject {
public:
    using VolatileObject::VolatileObject;
    bool invalidate() override { return true; }  // FUN_00d85a98
};

class VolatileManager {
public:
    VolatileManager() = default;  // 0x162a32c: vacio

    // Recuentos (bajo el candado, como el original).
    std::uint32_t objectCount();          // 0x162a410
    std::uint32_t invalidObjectCount();   // 0x162a450: objetos con el bit 31 apagado

    // 0x162a59c: vacia la lista de handlers y llama a invalidate() de cada objeto; los que devuelven true pierden el bit 31.
    void invalidateAllObjects();
    // 0x162a7a4: reune los handlers de los objetos invalidos (sin repetir) y llama a handleVolatile() de cada uno.
    void handleAllObjects();
    // 0x162a844 / 0x162a8a8: lo mismo pero un handler por llamada, para repartir el trabajo entre fotogramas. Devuelven false al terminar.
    bool runFirstHandler();
    bool runNextHandler();
    std::uint32_t handlersRun() const { return handlersRun_; }       // +0x30: cuantos se han llamado en esta tanda
    std::uint32_t handlerCount() const { return static_cast<std::uint32_t>(handlers_.size()); }  // +0x48

private:
    friend class VolatileObject;
    void registerObject(VolatileObject& object);     // 0x1629f74: la posicion se guarda en los bits bajos de la palabra
    void unregisterObject(VolatileObject& object);   // 0x162a134
    void collectHandlers();                          // 0x162a648: handlers (sin repetir) de los objetos invalidos y con handler

    std::mutex mutex_;                               // +0x08 (fmMutex)
    std::vector<VolatileObject*> objects_;           // +0x18..+0x28
    std::set<VolatileHandler*> handlers_;            // +0x38: ordenado por direccion del handler, como el arbol del original
    std::set<VolatileHandler*>::iterator cursor_;    // +0x50
    bool cursorValid_ = false;
    std::uint32_t handlersRun_ = 0;                  // +0x30
};

}  // namespace rr3::render
