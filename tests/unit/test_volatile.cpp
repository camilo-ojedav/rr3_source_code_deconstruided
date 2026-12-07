// Pruebas de rr3::render::VolatileManager / VolatileObject (14.0.1) con objetos y handlers falsos.
// Las expectativas salen del pseudo-C (0x1629f48..0x162a8a8): TESTED, no VERIFIED contra el binario en ejecucion.
#include <cstdio>
#include <string>
#include <vector>

#include "rr3/render/VolatileManager.hpp"

using namespace rr3::render;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct FakeHandler : VolatileHandler {
    int calls = 0;
    std::vector<int>* order = nullptr;
    int id = 0;
    void handleVolatile() override {
        ++calls;
        if (order) order->push_back(id);
    }
};

// Objeto cuya invalidacion se decide desde la prueba (la version GL siempre devuelve true).
struct FakeObject : VolatileObject {
    bool result;
    int invalidateCalls = 0;
    FakeObject(VolatileManager& m, VolatileHandler* h, bool r) : VolatileObject(m, h), result(r) {}
    bool invalidate() override {
        ++invalidateCalls;
        return result;
    }
};

void testRegisterAndWord() {
    VolatileManager m;
    FakeHandler h;
    FakeObject a(m, &h, true), b(m, &h, true), c(m, &h, true);
    CHECK(m.objectCount() == 3);
    CHECK(a.index() == 0 && b.index() == 1 && c.index() == 2);
    CHECK(a.word() == 0x80000000u && b.word() == 0x80000001u && c.word() == 0x80000002u);  // bit 31 + posicion
    CHECK(a.isValid() && static_cast<int>(c.word()) < 0);
    CHECK(a.handler() == &h);
    VolatileObjectGL g(m, nullptr);
    CHECK(g.invalidate());  // INFERIDO: comportamiento actual, falta cuerpo 0xd85a98
}

// La baja intercambia con el ultimo: el que se mueve recibe la posicion nueva y conserva su bit 31.
void testUnregisterSwap() {
    VolatileManager m;
    FakeHandler h;
    FakeObject a(m, &h, true);
    FakeObject b(m, &h, true);
    auto* c = new FakeObject(m, &h, true);
    FakeObject d(m, &h, true);
    m.invalidateAllObjects();  // los apaga a todos
    d.markValid();
    CHECK(d.index() == 3 && d.isValid());
    delete c;  // d (el ultimo) ocupa la posicion 2
    CHECK(m.objectCount() == 3);
    CHECK(d.index() == 2 && d.isValid());
    CHECK(a.index() == 0 && b.index() == 1 && !a.isValid() && !b.isValid());
    // baja del ultimo: sin intercambio
    {
        FakeObject e(m, &h, true);
        CHECK(e.index() == 3 && m.objectCount() == 4);
    }
    CHECK(m.objectCount() == 3 && d.index() == 2);
}

void testInvalidate() {
    VolatileManager m;
    FakeHandler h;
    FakeObject yes(m, &h, true), no(m, &h, false);
    CHECK(m.invalidObjectCount() == 0);
    m.invalidateAllObjects();
    CHECK(yes.invalidateCalls == 1 && no.invalidateCalls == 1);
    CHECK(!yes.isValid() && no.isValid());  // solo el que devuelve true pierde el bit 31
    CHECK(yes.index() == 0 && no.index() == 1);  // la posicion no se toca
    CHECK(m.invalidObjectCount() == 1);
    CHECK(m.objectCount() == 2);
    yes.markValid();
    CHECK(yes.isValid() && m.invalidObjectCount() == 0);
}

// Cada handler se llama una sola vez, solo si tiene algun objeto invalido; los objetos sin handler se ignoran.
void testHandleAll() {
    VolatileManager m;
    FakeHandler h1, h2, h3;
    FakeObject a(m, &h1, true), b(m, &h1, true), c(m, &h2, true), keep(m, &h3, false), orphan(m, nullptr, true);
    m.invalidateAllObjects();
    m.handleAllObjects();
    CHECK(h1.calls == 1 && h2.calls == 1 && h3.calls == 0);
    CHECK(m.handlerCount() == 2);
    // sin objetos invalidos no hay llamadas
    VolatileManager n;
    FakeHandler hn;
    FakeObject x(n, &hn, true);
    n.handleAllObjects();
    CHECK(hn.calls == 0 && n.handlerCount() == 0);
}

// Tanda por pasos: un handler por llamada, en el orden del arbol (por direccion del handler).
void testStepwise() {
    VolatileManager m;
    std::vector<int> order;
    FakeHandler h[3];
    for (int i = 0; i < 3; ++i) {
        h[i].order = &order;
        h[i].id = i;
    }
    FakeObject a(m, &h[0], true), b(m, &h[1], true), c(m, &h[2], true);
    CHECK(!m.runNextHandler());  // sin tanda iniciada
    CHECK(!m.runFirstHandler());  // nada invalido todavia
    CHECK(m.handlersRun() == 0);
    m.invalidateAllObjects();
    CHECK(m.runFirstHandler() && m.handlersRun() == 1);
    CHECK(m.runNextHandler() && m.handlersRun() == 2);
    CHECK(m.runNextHandler() && m.handlersRun() == 3);
    CHECK(!m.runNextHandler() && m.handlersRun() == 3);
    CHECK(!m.runNextHandler());  // ya terminada
    CHECK(order.size() == 3);
    CHECK(h[0].calls == 1 && h[1].calls == 1 && h[2].calls == 1);
    // una tanda nueva empieza de cero
    CHECK(m.runFirstHandler() && m.handlersRun() == 1 && h[0].calls + h[1].calls + h[2].calls == 4);
    // invalidar en mitad de una tanda la cancela: runNextHandler ya no continua
    m.invalidateAllObjects();
    CHECK(!m.runNextHandler() && m.handlersRun() == 0);
}

void testSetHandler() {
    VolatileManager m;
    FakeHandler h1, h2;
    FakeObject a(m, &h1, true);
    a.setHandler(&h2);
    m.invalidateAllObjects();
    m.handleAllObjects();
    CHECK(h1.calls == 0 && h2.calls == 1);
}

}  // namespace

int main() {
    testRegisterAndWord();
    testUnregisterSwap();
    testInvalidate();
    testHandleAll();
    testStepwise();
    testSetHandler();
    if (failures == 0) std::puts("rr3_volatile_tests: OK");
    return failures == 0 ? 0 : 1;
}
