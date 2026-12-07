// Pruebas de rr3::render::IndexBufferGL (mtIndexBufferGL + base mtIndexBuffer, 14.0.1) con un GL falso.
// Las secuencias esperadas salen del pseudo-C (0x1583ad8..0x1584354, 0x1579084..0x15790f4, 0x1579408): TESTED, no VERIFIED contra el
// binario en ejecucion.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "rr3/render/IndexBufferGL.hpp"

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

using Calls = std::vector<std::string>;

void expectCalls(const Calls& got, const Calls& want, int line) {
    if (got == want) return;
    ++failures;
    std::fprintf(stderr, "FAIL (linea %d): secuencia distinta\n  obtenida:\n", line);
    for (const auto& c : got) std::fprintf(stderr, "    %s\n", c.c_str());
    std::fprintf(stderr, "  esperada:\n");
    for (const auto& c : want) std::fprintf(stderr, "    %s\n", c.c_str());
}
#define EXPECT_CALLS(got, ...) expectCalls(got, Calls{__VA_ARGS__}, __LINE__)

std::string hex(unsigned v) {
    char b[24];
    std::snprintf(b, sizeof(b), "%x", v);
    return b;
}

struct FakeGl : IBufferGlApi {
    Calls& log;
    std::uint32_t nextId = 5;
    std::vector<char> lastUpload;
    explicit FakeGl(Calls& l) : log(l) {}
    void genBuffers(int n, std::uint32_t* ids) override {
        log.push_back("gen " + std::to_string(n));
        ids[0] = nextId++;
    }
    void deleteBuffers(int n, const std::uint32_t* ids) override { log.push_back("delete " + std::to_string(n) + " " + std::to_string(ids[0])); }
    void bindBuffer(gl::Enum t, std::uint32_t id) override { log.push_back("bind " + hex(t) + " " + std::to_string(id)); }
    void bufferData(gl::Enum t, std::int64_t size, const void* data, gl::Enum usage) override {
        log.push_back("data " + hex(t) + " " + std::to_string(size) + (data ? " ptr " : " null ") + hex(usage));
        if (data) lastUpload.assign(static_cast<const char*>(data), static_cast<const char*>(data) + size);
        else lastUpload.clear();
    }
    void getIntegerv(gl::Enum, int*) override { log.push_back("get"); }
};

struct FakeLog : IErrorLog {
    Calls& log;
    explicit FakeLog(Calls& l) : log(l) {}
    void printError(const std::string& s) override { log.push_back("error " + s); }
};

struct Rig {
    Calls log;
    FakeGl gl{log};
    FakeLog err{log};
    IndexBufferGlobals globals;
    VolatileManager manager;
    IndexBufferServices services{gl, err, globals, manager};
    void clear() { log.clear(); }
};

void testCtor() {
    Rig r;
    IndexBufferGL gpu(r.services, true, nullptr);
    EXPECT_CALLS(r.log, "gen 1");
    CHECK(gpu.isGpu() && gpu.glName() == 5 && !gpu.isBound() && !gpu.isDirty() && gpu.getData() == nullptr && gpu.shadowCopy().empty());
    CHECK(gpu.stride() == 0 && gpu.count() == 0 && gpu.dataType() == 3 && gpu.byteSize() == 0);  // la base deja el tipo en 3
    r.clear();
    IndexBufferGL cli(r.services, false, nullptr);
    EXPECT_CALLS(r.log);  // el modo cliente no toca GL
    CHECK(!cli.isGpu() && cli.glName() == 0);
    CHECK(r.manager.objectCount() == 2);
}

void testBind() {
    Rig r;
    IndexBufferGL a(r.services, true, nullptr);  // id 5
    IndexBufferGL b(r.services, true, nullptr);  // id 6
    r.clear();
    CHECK(a.bind() && a.isBound() && r.globals.current == &a);
    EXPECT_CALLS(r.log, "bind 8893 5");
    CHECK(r.globals.boundElementArrayBuffer == 5);
    r.clear();
    a.bind();  // ya enlazado: sin llamadas
    EXPECT_CALLS(r.log);
    b.bind();
    EXPECT_CALLS(r.log, "bind 8893 6");
    CHECK(r.globals.current == &b);
    r.clear();
    b.unbind();
    CHECK(!b.isBound() && r.globals.current == nullptr);
    EXPECT_CALLS(r.log);  // unbind no toca GL ni la cache
    CHECK(r.globals.boundElementArrayBuffer == 6);
    // bind borra la marca de modificado que pone update
    const std::uint16_t idx[2] = {1, 2};
    b.update(idx, 0, 2);
    CHECK(b.isDirty());
    b.bind();
    CHECK(!b.isDirty());

    IndexBufferGL c(r.services, false, nullptr);  // modo cliente: enlaza 0
    r.clear();
    c.bind();
    EXPECT_CALLS(r.log, "bind 8893 0");
    r.clear();
    c.bind();
    EXPECT_CALLS(r.log);  // ya estaba a 0
}

// set: 16 bits -> stride 2 y tipo 3; 32 bits -> stride 4 y tipo 5; despues setBufferData con los mismos datos.
void testSet() {
    Rig r;
    IndexBufferGL b(r.services, true, nullptr);
    r.clear();
    const std::uint16_t i16[4] = {1, 2, 3, 0x0102};
    b.set(i16, 4);
    EXPECT_CALLS(r.log, "bind 8893 5", "data 8893 8 ptr 88e4");
    CHECK(b.stride() == 2 && b.count() == 4 && b.dataType() == 3 && b.byteSize() == 8);
    CHECK(b.shadowCopy().size() == 8 && std::memcmp(b.shadowCopy().data(), i16, 8) == 0 && r.gl.lastUpload == b.shadowCopy());
    r.clear();
    const std::uint32_t i32[3] = {7, 8, 0x01020304};
    b.set(i32, 3);
    EXPECT_CALLS(r.log, "data 8893 12 ptr 88e4");  // ya enlazado
    CHECK(b.stride() == 4 && b.count() == 3 && b.dataType() == 5 && std::memcmp(b.shadowCopy().data(), i32, 12) == 0);
    b.set(static_cast<const std::uint16_t*>(nullptr), 2);
    CHECK(b.dataType() == 3 && b.shadowCopy().size() == 4);  // sin datos: la copia se recorta al tamano nuevo
}

void testSetBufferDataGpu() {
    Rig r;
    IndexBufferGL b(r.services, true, nullptr);
    const std::uint16_t src[4] = {0x0201, 0x0403, 0x0605, 0x0807};
    b.set(src, 4);  // 8 bytes
    // sin datos: reserva y la copia se ajusta al tamano nuevo (rellena con ceros al crecer)
    b.set(static_cast<const std::uint16_t*>(nullptr), 6);
    CHECK(b.shadowCopy().size() == 12 && b.shadowCopy()[0] == 1 && b.shadowCopy()[7] == 8 && b.shadowCopy()[8] == 0 && b.shadowCopy()[11] == 0);
    r.clear();
    b.setBufferData(nullptr);
    EXPECT_CALLS(r.log, "data 8893 12 null 88e4");
}

void testClientMode() {
    Rig r;
    IndexBufferGL b(r.services, false, nullptr);
    const std::uint16_t src[2] = {9, 8};
    b.set(src, 2);
    EXPECT_CALLS(r.log);  // solo recuerda el puntero
    CHECK(b.getData() == src && b.shadowCopy().empty() && b.byteSize() == 4);
    // update marca siempre; updateBufferData solo copia si cambia el puntero
    b.update(src, 0, 2);
    CHECK(b.isDirty() && b.shadowCopy().empty());
    const std::uint16_t other[2] = {1, 2};
    b.update(other, 0, 1);  // first/count no limitan la copia
    CHECK(b.getData() == other && b.shadowCopy().size() == 4 && std::memcmp(b.shadowCopy().data(), other, 4) == 0);
    const std::uint32_t wide[1] = {0x05050505};
    b.updateBufferData(wide, 0, 1);
    CHECK(std::memcmp(b.shadowCopy().data(), wide, 4) == 0);  // se sustituye, no se acumula
    b.updateBufferData(nullptr, 0, 0);
    CHECK(b.getData() == nullptr && b.shadowCopy().empty());
    EXPECT_CALLS(r.log);
    // en modo GPU updateBufferData no hace nada, pero update marca igual
    IndexBufferGL g(r.services, true, nullptr);
    g.set(static_cast<const std::uint16_t*>(nullptr), 2);
    r.clear();
    g.update(other, 0, 2);
    CHECK(g.isDirty() && g.getData() == nullptr && g.shadowCopy() == std::vector<char>(4, 0));
    EXPECT_CALLS(r.log);
    // update de 32 bits
    IndexBufferGL h(r.services, false, nullptr);
    h.update(wide, 0, 1);
    CHECK(h.isDirty() && h.getData() == wide);
    // restoreBufferData en modo cliente: nada
    r.clear();
    b.restoreBufferData();
    EXPECT_CALLS(r.log);
}

// mapBuffer da la copia en memoria; unMapBuffer la vuelve a subir.
void testMapUnmap() {
    Rig r;
    IndexBufferGL b(r.services, true, nullptr);
    CHECK(b.mapBuffer() == nullptr);
    const std::uint16_t src[2] = {1, 2};
    b.set(src, 2);
    auto* p = static_cast<char*>(b.mapBuffer());
    CHECK(p != nullptr);
    p[0] = 42;
    r.clear();
    b.unMapBuffer();
    EXPECT_CALLS(r.log, "data 8893 4 ptr 88e4");
    CHECK(r.gl.lastUpload[0] == 42 && b.shadowCopy()[0] == 42 && b.shadowCopy()[2] == 2);
}

// Tras perder el contexto: nombre nuevo, enlace y subida de la copia en memoria (con su tamano, no stride*count).
void testRestore() {
    Rig r;
    IndexBufferGL b(r.services, true, nullptr);
    const std::uint32_t src[1] = {0x01020304};
    b.set(src, 1);
    r.clear();
    r.manager.invalidateAllObjects();
    b.restoreBufferData();
    EXPECT_CALLS(r.log, "gen 1", "bind 8893 6", "data 8893 4 ptr 88e4");
    CHECK(b.glName() == 6 && std::memcmp(r.gl.lastUpload.data(), src, 4) == 0);
    // si GL no da nombre: mensaje, pero sigue adelante con el 0
    r.clear();
    r.gl.nextId = 0;
    b.restoreBufferData();
    EXPECT_CALLS(r.log, "gen 1", "error mtIndexBufferGL: failed to generate index buffer ID!", "bind 8893 0", "data 8893 4 ptr 88e4");
}

// Destructor: borra el nombre solo si es GPU, tiene nombre y el contexto sigue vivo; limpia la cache de enlace si era el enlazado.
void testDestructor() {
    {
        Rig r;
        {
            IndexBufferGL b(r.services, true, nullptr);
            b.bind();
            r.clear();
        }
        EXPECT_CALLS(r.log, "delete 1 5");
        CHECK(r.globals.boundElementArrayBuffer == 0);
        CHECK(r.manager.objectCount() == 0);
    }
    {
        Rig r;  // otro buffer enlazado: la cache no se toca
        IndexBufferGL keep(r.services, true, nullptr);
        keep.bind();
        {
            IndexBufferGL b(r.services, true, nullptr);
            r.clear();
        }
        EXPECT_CALLS(r.log, "delete 1 6");
        CHECK(r.globals.boundElementArrayBuffer == 5);
    }
    {
        Rig r;  // contexto perdido: el nombre ya no existe, no se borra
        {
            IndexBufferGL b(r.services, true, nullptr);
            r.manager.invalidateAllObjects();
            r.clear();
        }
        EXPECT_CALLS(r.log);
    }
    {
        Rig r;  // modo cliente: nunca borra
        {
            IndexBufferGL b(r.services, false, nullptr);
            r.clear();
        }
        EXPECT_CALLS(r.log);
    }
}

struct CountingHandler : VolatileHandler {
    int calls = 0;
    void handleVolatile() override { ++calls; }
};

// Solo los buffers de GPU se invalidan al perder el contexto; el gestor avisa al handler.
void testVolatileIntegration() {
    Rig r;
    CountingHandler h;
    IndexBufferGL b(r.services, true, &h);
    IndexBufferGL c(r.services, false, &h);
    CHECK(b.volatileObject().handler() == &h && b.volatileObject().isValid());
    r.manager.invalidateAllObjects();
    CHECK(!b.volatileObject().isValid() && c.volatileObject().isValid() && r.manager.invalidObjectCount() == 1);
    r.manager.handleAllObjects();
    CHECK(h.calls == 1);
}

// createInstance (rama GL): mtIBManager es el handler, el buffer entra en su lista y sale al destruirse; la lista lo recrea.
void testCreateInstance() {
    Rig r;
    IndexBufferManager list;
    r.globals.manager = &list;
    auto g = IndexBufferGL::createInstance(r.services, 3);
    CHECK(g->isGpu() && g->volatileObject().handler() == &list && list.find(g.get()) == g.get() && list.size() == 1);
    auto c = IndexBufferGL::createInstance(r.services, 2);  // bit 0 apagado: modo cliente
    CHECK(!c->isGpu() && list.size() == 2);
    const std::uint16_t src[2] = {3, 4};
    g->set(src, 2);
    r.manager.invalidateAllObjects();
    r.clear();
    r.manager.handleAllObjects();
    EXPECT_CALLS(r.log, "gen 1", "bind 8893 6", "data 8893 4 ptr 88e4");
    c.reset();
    CHECK(list.size() == 1 && list.find(g.get()) == g.get());
    g.reset();
    CHECK(list.size() == 0);
    // sin lista: solo se crea
    IndexBufferGlobals noList;
    IndexBufferServices s2{r.gl, r.err, noList, r.manager};
    auto lone = IndexBufferGL::createInstance(s2, 1);
    CHECK(lone->volatileObject().handler() == nullptr);
}

}  // namespace

int main() {
    testCtor();
    testBind();
    testSet();
    testSetBufferDataGpu();
    testClientMode();
    testMapUnmap();
    testRestore();
    testDestructor();
    testVolatileIntegration();
    testCreateInstance();
    if (failures == 0) std::puts("rr3_indexbuffer_tests: OK");
    return failures == 0 ? 0 : 1;
}
