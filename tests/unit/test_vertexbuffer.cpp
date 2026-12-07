// Pruebas de rr3::render::VertexBuffer / VertexBufferNull / VertexBufferGL / VertexBufferGLPP y de BufferManager (mtVBManager), 14.0.1,
// con un GL falso. Las secuencias esperadas salen del pseudo-C (0x15834a8..0x1583aa0, 0x1588f28..0x1589754, 0x158fb00..0x158fc24,
// 0x15769ac, 0x1583604, 0x15836a8..0x15839cc): TESTED, no VERIFIED contra el binario en ejecucion.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "rr3/render/VertexBufferGL.hpp"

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
    int arrayBinding = 0;        // lo que devuelve GL_ARRAY_BUFFER_BINDING
    bool writeBinding = true;
    std::vector<char> lastUpload;  // copia de lo que se subio en el ultimo bufferData con datos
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
    void getIntegerv(gl::Enum p, int* out) override {
        log.push_back("get " + hex(p));
        if (writeBinding) *out = arrayBinding;
    }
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
    VertexBufferGlobals globals;
    VolatileManager manager;
    VertexBufferGlServices services{gl, err, globals, manager};
    void clear() { log.clear(); }
};

const std::string kGenError = "error mtVertexBufferGL: failed to generate vertex buffer ID!";

// Base: cada buffer toma el siguiente id del contador; todo lo demas a cero. bind/unbind tocan solo campos y el global de buffer activo.
void testBase() {
    VertexBufferGlobals g;
    g.nextId = 7;
    VertexBufferNull a(g), b(g);
    CHECK(a.id() == 7 && b.id() == 8 && g.nextId == 9);
    CHECK(!a.isBound() && !a.isDirty() && a.stride() == 0 && a.count() == 0 && a.attributeMask() == 0 && a.byteSize() == 0);
    for (int i = 0; i < VertexBuffer::kAttributeCount; ++i) CHECK(a.attributeOffset(i) == 0);
    a.setStride(12);
    a.setCount(5);
    a.setAttributeMask(0x81);
    a.setAttributeOffset(7, 8);
    CHECK(a.byteSize() == 60 && a.attributeMask() == 0x81 && a.attributeOffset(7) == 8 && a.attributeOffset(6) == 0);
    CHECK(a.bind() && a.isBound() && g.current == &a);
    b.bind();
    CHECK(g.current == &b && a.isBound());  // bind de otro no desenlaza el anterior
    a.unbind();
    CHECK(!a.isBound() && g.current == nullptr);  // unbind borra el activo aunque fuera otro
    CHECK(b.isBound());
}

// mtVertexBufferNull: no guarda nada ni toca GL.
void testNull() {
    Rig r;
    VertexBufferNull n(r.globals);
    const char data[4] = {1, 2, 3, 4};
    n.setStride(2);
    n.setCount(2);
    n.setBufferData(data);
    n.updateBufferData(data, 0, 2);
    n.setType(0, 1.0f);
    n.restoreBufferData();
    n.unMapBuffer();
    CHECK(n.mapBuffer() == nullptr && !n.isDirty());
    EXPECT_CALLS(r.log);
}

void testCtor() {
    Rig r;
    VertexBufferGL gpu(r.services, true, nullptr);
    EXPECT_CALLS(r.log, "gen 1");
    CHECK(gpu.isGpu() && gpu.glName() == 5 && gpu.clientData() == nullptr && gpu.shadowCopy().empty() && gpu.id() == 0);
    for (int i = 0; i < VertexBuffer::kAttributeCount; ++i) CHECK(gpu.attributeType(i) == 0 && gpu.attributePointer(i) == 0);
    r.clear();
    VertexBufferGL cli(r.services, false, nullptr);
    EXPECT_CALLS(r.log);  // el modo cliente no toca GL
    CHECK(!cli.isGpu() && cli.glName() == 0 && cli.id() == 1);
    CHECK(r.manager.objectCount() == 2);
    // si GL no da nombre, mensaje
    r.clear();
    r.gl.nextId = 0;
    VertexBufferGL bad(r.services, true, nullptr);
    EXPECT_CALLS(r.log, "gen 1", kGenError);
}

void testBind() {
    Rig r;
    VertexBufferGL a(r.services, true, nullptr);  // 5
    VertexBufferGL b(r.services, true, nullptr);  // 6
    r.clear();
    a.updateBufferData(nullptr, 0, 0);  // modo GPU: no hace nada
    CHECK(a.bind() && a.isBound() && r.globals.current == &a);
    EXPECT_CALLS(r.log, "bind 8892 5");
    CHECK(r.globals.boundArrayBuffer == 5);
    r.clear();
    a.bind();
    EXPECT_CALLS(r.log);  // ya enlazado
    b.bind();
    EXPECT_CALLS(r.log, "bind 8892 6");
    r.clear();
    b.unbind();  // el de la base: sin GL
    EXPECT_CALLS(r.log);
    CHECK(!b.isBound() && r.globals.current == nullptr && r.globals.boundArrayBuffer == 6);

    VertexBufferGL c(r.services, false, nullptr);  // modo cliente: enlaza 0
    c.bind();
    EXPECT_CALLS(r.log, "bind 8892 0");
    r.clear();
    c.bind();
    EXPECT_CALLS(r.log);
    // bind borra la marca de modificado
    const char d[2] = {1, 2};
    c.setStride(1);
    c.setCount(2);
    c.updateBufferData(d, 0, 2);
    CHECK(c.isDirty());
    c.bind();
    CHECK(!c.isDirty());
}

// Modo GPU: guarda el ARRAY_BUFFER de GL, enlaza el propio, sube stride*count bytes y vuelve a enlazar el de antes.
void testSetBufferDataGpu() {
    Rig r;
    VertexBufferGL b(r.services, true, nullptr);  // 5
    b.setStride(4);
    b.setCount(2);  // 8 bytes
    r.gl.arrayBinding = 3;
    r.clear();
    const char src[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    b.setBufferData(src);
    EXPECT_CALLS(r.log, "get 8894", "bind 8892 5", "data 8892 8 ptr 88e4", "bind 8892 3");
    CHECK(r.globals.boundArrayBuffer == 3);
    CHECK(b.shadowCopy() == std::vector<char>(src, src + 8) && r.gl.lastUpload == b.shadowCopy());
    // si GL ya tenia este buffer enlazado: no hay que restaurar nada
    r.gl.arrayBinding = 5;
    r.clear();
    b.setBufferData(src);
    EXPECT_CALLS(r.log, "get 8894", "bind 8892 5", "data 8892 8 ptr 88e4");
    // si GL no escribe el valor, el previo es 0
    r.gl.writeBinding = false;
    r.clear();
    b.setBufferData(src);
    EXPECT_CALLS(r.log, "get 8894", "data 8892 8 ptr 88e4", "bind 8892 0");
    // sin datos: reserva y la copia se ajusta al tamano nuevo (ceros al crecer, recorte al encoger)
    r.gl.writeBinding = true;
    r.gl.arrayBinding = 0;
    b.setCount(3);  // 12 bytes
    r.clear();
    b.setBufferData(nullptr);
    EXPECT_CALLS(r.log, "get 8894", "bind 8892 5", "data 8892 12 null 88e4", "bind 8892 0");
    CHECK(b.shadowCopy().size() == 12 && b.shadowCopy()[0] == 1 && b.shadowCopy()[7] == 8 && b.shadowCopy()[8] == 0 && b.shadowCopy()[11] == 0);
    b.setCount(1);
    b.setBufferData(nullptr);
    CHECK(b.shadowCopy().size() == 4 && b.shadowCopy()[3] == 4);
    CHECK(b.clientData() == nullptr);
}

// Modo cliente: setBufferData solo recuerda el puntero; updateBufferData copia y marca solo si el puntero cambia.
void testClientMode() {
    Rig r;
    VertexBufferGL b(r.services, false, nullptr);
    b.setStride(2);
    b.setCount(2);
    const char src[4] = {9, 8, 7, 6};
    b.setBufferData(src);
    CHECK(b.clientData() == src && b.shadowCopy().empty());
    b.updateBufferData(src, 0, 2);  // mismo puntero: nada
    CHECK(b.shadowCopy().empty() && !b.isDirty());
    const char other[4] = {1, 1, 2, 2};
    b.updateBufferData(other, 1, 1);  // first/count no limitan la copia
    CHECK(b.clientData() == other && b.shadowCopy() == std::vector<char>(other, other + 4) && b.isDirty());
    const char third[4] = {5, 5, 5, 5};
    b.updateBufferData(third, 0, 2);
    CHECK(b.shadowCopy() == std::vector<char>(third, third + 4));  // se sustituye, no se acumula
    b.updateBufferData(nullptr, 0, 0);
    CHECK(b.clientData() == nullptr && b.shadowCopy().empty());
    b.restoreBufferData();  // modo cliente: nada
    EXPECT_CALLS(r.log);
    // modo GPU: updateBufferData no hace nada
    VertexBufferGL g(r.services, true, nullptr);
    g.setStride(1);
    g.setCount(4);
    r.clear();
    g.updateBufferData(other, 0, 4);
    CHECK(g.clientData() == nullptr && g.shadowCopy().empty() && !g.isDirty());
    EXPECT_CALLS(r.log);
}

// setType guarda el tipo GL de cada atributo; la base no hace nada; los indices fuera de 0..15 se ignoran.
void testSetType() {
    Rig r;
    VertexBufferGL b(r.services, true, nullptr);
    b.setType(0, char{});
    b.setType(1, static_cast<unsigned char>(0));
    b.setType(2, short{});
    b.setType(3, static_cast<unsigned short>(0));
    b.setType(15, 0.0f);
    CHECK(b.attributeType(0) == 0x1400 && b.attributeType(1) == 0x1401 && b.attributeType(2) == 0x1402 && b.attributeType(3) == 0x1403 &&
          b.attributeType(15) == 0x1406 && b.attributeType(4) == 0);
    b.setType(16, 0.0f);  // fuera de rango: no se escribe nada (tampoco en la tabla de punteros que va detras)
    CHECK(b.attributeType(15) == 0x1406 && b.attributePointer(0) == 0);
    // por la base (vtable): llama a la version GL
    VertexBuffer& base = b;
    base.setType(4, 0.0f);
    CHECK(b.attributeType(4) == 0x1406);
}

// Tras perder el contexto: nombre nuevo, bind (por la vtable), subida desde la copia en memoria, tabla de punteros = desplazamientos, unbind.
void testRestore() {
    Rig r;
    VertexBufferGL b(r.services, true, nullptr);  // 5
    b.setStride(4);
    b.setCount(2);
    b.setAttributeOffset(0, 0);
    b.setAttributeOffset(7, 8);
    b.setAttributeOffset(15, 0xffff);
    const char src[8] = {4, 3, 2, 1, 0, 1, 2, 3};
    b.setBufferData(src);
    r.globals.boundArrayBuffer = 0;
    r.manager.invalidateAllObjects();
    r.clear();
    b.restoreBufferData();
    EXPECT_CALLS(r.log, "gen 1", "bind 8892 6", "data 8892 8 ptr 88e4");
    CHECK(b.glName() == 6 && r.gl.lastUpload == std::vector<char>(src, src + 8));
    CHECK(b.attributePointer(0) == 0 && b.attributePointer(7) == 8 && b.attributePointer(15) == 0xffff && b.attributePointer(1) == 0);
    CHECK(!b.isBound() && r.globals.current == nullptr);  // termina con unbind
    // el tamano subido es stride*count, no el de la copia
    b.setCount(1);
    r.clear();
    b.restoreBufferData();
    CHECK(r.log.size() == 3 && r.log[2] == "data 8892 4 ptr 88e4");
    // si GL no da nombre: mensaje, pero sigue
    r.gl.nextId = 0;
    r.clear();
    b.restoreBufferData();
    EXPECT_CALLS(r.log, "gen 1", kGenError, "bind 8892 0", "data 8892 4 ptr 88e4");
}

// mapBuffer da la copia en memoria; unMapBuffer la vuelve a subir con setBufferData.
void testMapUnmap() {
    Rig r;
    VertexBufferGL b(r.services, true, nullptr);
    CHECK(b.mapBuffer() == nullptr);  // sin copia todavia
    b.setStride(2);
    b.setCount(2);
    const char src[4] = {1, 2, 3, 4};
    b.setBufferData(src);
    char* p = static_cast<char*>(b.mapBuffer());
    CHECK(p != nullptr && p[0] == 1);
    p[0] = 42;
    r.clear();
    b.unMapBuffer();
    EXPECT_CALLS(r.log, "get 8894", "bind 8892 5", "data 8892 4 ptr 88e4", "bind 8892 0");  // la subida anterior restauro el 0
    CHECK(r.gl.lastUpload[0] == 42 && b.shadowCopy()[0] == 42 && b.shadowCopy()[3] == 4);
    // modo cliente: unMapBuffer pasa la copia (vacia) como puntero de datos
    VertexBufferGL c(r.services, false, nullptr);
    c.unMapBuffer();
    CHECK(c.clientData() == c.mapBuffer());
}

// Destructor: borra el VBO solo si es de GPU, tiene nombre y el contexto sigue vivo; limpia la cache si era el enlazado; se da de baja.
void testDestructor() {
    {
        Rig r;
        {
            VertexBufferGL b(r.services, true, nullptr);
            b.bind();
            r.clear();
        }
        EXPECT_CALLS(r.log, "delete 1 5");
        CHECK(r.globals.boundArrayBuffer == 0 && r.manager.objectCount() == 0);
    }
    {
        Rig r;  // otro buffer enlazado: la cache no se toca
        VertexBufferGL keep(r.services, true, nullptr);
        keep.bind();
        {
            VertexBufferGL b(r.services, true, nullptr);
            r.clear();
        }
        EXPECT_CALLS(r.log, "delete 1 6");
        CHECK(r.globals.boundArrayBuffer == 5);
    }
    {
        Rig r;  // contexto perdido: el nombre ya no existe, no se borra
        {
            VertexBufferGL b(r.services, true, nullptr);
            r.manager.invalidateAllObjects();
            r.clear();
        }
        EXPECT_CALLS(r.log);
    }
    {
        Rig r;  // modo cliente: nunca borra
        {
            VertexBufferGL b(r.services, false, nullptr);
            r.clear();
        }
        EXPECT_CALLS(r.log);
    }
    {
        Rig r;  // GL dio nombre 0: nada que borrar
        r.gl.nextId = 0;
        {
            VertexBufferGL b(r.services, true, nullptr);
            r.clear();
        }
        EXPECT_CALLS(r.log);
    }
}

// Al perder el contexto solo se invalidan los buffers de GPU (el slot +0x10 del VolatileObject devuelve "es de GPU").
void testVolatile() {
    Rig r;
    VertexBufferManager list;
    VertexBufferGL gpu(r.services, true, &list);
    VertexBufferGL cli(r.services, false, &list);
    CHECK(gpu.volatileObject().handler() == &list && gpu.volatileObject().isValid() && cli.volatileObject().isValid());
    r.manager.invalidateAllObjects();
    CHECK(!gpu.volatileObject().isValid() && cli.volatileObject().isValid());
    CHECK(r.manager.invalidObjectCount() == 1);
}

struct FakeBuffer {
    std::vector<int>* order;
    int id;
    void restoreBufferData() { order->push_back(id); }
};

// mtVBManager / mtIBManager: alta sin repetir (salvo nulos), baja de todas las apariciones, busqueda y recreacion en orden.
void testManager() {
    BufferManager<FakeBuffer> m;
    std::vector<int> order;
    FakeBuffer a{&order, 1}, b{&order, 2}, c{&order, 3};
    m.add(&a);
    m.add(&b);
    m.add(&a);  // ya esta
    CHECK(m.size() == 2);
    m.add(nullptr);
    m.add(nullptr);  // los nulos se repiten
    CHECK(m.size() == 4);
    CHECK(m.find(&a) == &a && m.find(&c) == nullptr && m.find(nullptr) == nullptr);
    m.add(&c);
    m.handleVolatile();  // en orden de alta, saltando los nulos
    CHECK((order == std::vector<int>{1, 2, 3}));
    m.remove(nullptr);  // un nulo nunca se quita
    CHECK(m.size() == 5);
    m.remove(&b);
    CHECK(m.size() == 4 && m.find(&b) == nullptr);
    m.remove(&b);  // ya no esta: nada
    CHECK(m.size() == 4);
    order.clear();
    m.handleVolatile();
    CHECK((order == std::vector<int>{1, 3}));
}

// mtFactory::newVertexBuffer: contexto 0 -> Null; 4 -> GLPP (modo GPU con el bit 0); otro -> nulo.
void testFactory() {
    Rig r;
    auto n = newVertexBuffer(0, 1, nullptr, r.services);
    CHECK(dynamic_cast<VertexBufferNull*>(n.get()) != nullptr);
    EXPECT_CALLS(r.log);
    auto g = newVertexBuffer(4, 3, nullptr, r.services);
    auto* pp = dynamic_cast<VertexBufferGLPP*>(g.get());
    CHECK(pp != nullptr && pp->isGpu());
    EXPECT_CALLS(r.log, "gen 1");
    auto c = newVertexBuffer(4, 2, nullptr, r.services);  // bit 0 apagado: modo cliente
    CHECK(dynamic_cast<VertexBufferGLPP*>(c.get()) != nullptr && !static_cast<VertexBufferGL*>(c.get())->isGpu());
    CHECK(newVertexBuffer(1, 1, nullptr, r.services) == nullptr && newVertexBuffer(2, 1, nullptr, r.services) == nullptr);
    // GLPP se comporta como GL
    r.clear();
    pp->bind();
    EXPECT_CALLS(r.log, "bind 8892 5");
}

// createInstance: la lista mtVBManager es el handler y el buffer entra en ella; al destruirse sale.
void testCreateInstance() {
    Rig r;
    VertexBufferManager list;
    r.globals.manager = &list;
    auto g = createVertexBufferInstance(4, 1, r.services);
    auto* gl = static_cast<VertexBufferGL*>(g.get());
    CHECK(gl->volatileObject().handler() == &list && list.find(g.get()) == g.get() && list.size() == 1);
    auto n = createVertexBufferInstance(0, 0, r.services);
    CHECK(list.size() == 2 && list.find(n.get()) == n.get());
    auto none = createVertexBufferInstance(9, 1, r.services);  // contexto desconocido: nulo, pero entra en la lista (como el original)
    CHECK(none == nullptr && list.size() == 3);
    // al recuperar el contexto, el gestor avisa a la lista y la lista recrea sus buffers de GPU
    gl->setStride(1);
    gl->setCount(2);
    const char src[2] = {7, 7};
    gl->setBufferData(src);
    r.manager.invalidateAllObjects();
    r.clear();
    r.manager.handleAllObjects();
    EXPECT_CALLS(r.log, "gen 1", "bind 8892 6", "data 8892 2 ptr 88e4");
    // destruir quita de la lista
    n.reset();
    CHECK(list.size() == 2 && list.find(gl) == gl);
    g.reset();
    CHECK(list.size() == 1);  // queda el nulo
    // sin lista: solo se crea
    VertexBufferGlobals noList;
    VertexBufferGlServices s2{r.gl, r.err, noList, r.manager};
    auto lone = createVertexBufferInstance(4, 0, s2);
    CHECK(lone != nullptr && static_cast<VertexBufferGL*>(lone.get())->volatileObject().handler() == nullptr);
}

}  // namespace

int main() {
    testBase();
    testNull();
    testCtor();
    testBind();
    testSetBufferDataGpu();
    testClientMode();
    testSetType();
    testRestore();
    testMapUnmap();
    testDestructor();
    testVolatile();
    testManager();
    testFactory();
    testCreateInstance();
    if (failures == 0) std::puts("rr3_vertexbuffer_tests: OK");
    return failures == 0 ? 0 : 1;
}
