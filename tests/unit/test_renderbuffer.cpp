// Pruebas de rr3::render::Renderbuffer / RenderbufferGL (mtRenderbuffer + mtRenderbufferGL, 14.0.1) con un GL y un renderizador falsos.
// Las secuencias esperadas salen del pseudo-C (0x12d6c38..0x12d7358, FUN_01576c94, 0x1576c24, FUN_012b6574) y del orden de las vtables
// del binario; son pruebas de que la reconstruccion hace lo que dice el pseudo-C, NO de que coincida con el binario en ejecucion
// (TESTED, no VERIFIED).
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "rr3/render/RenderbufferGL.hpp"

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

struct FakeGl : IRenderbufferGlApi {
    Calls& log;
    std::uint32_t nextId = 9;
    bool writeMaxSamples = true;
    int maxSamples = 4;
    int paramW = 64, paramH = 32;
    bool writeParamW = true, writeParamH = true;
    const VolatileManager* watch = nullptr;  // si esta puesto, deleteRenderbuffers anota cuantos objetos hay registrados
    explicit FakeGl(Calls& l) : log(l) {}
    void genRenderbuffers(int n, std::uint32_t* ids) override {
        log.push_back("gen " + std::to_string(n));
        ids[0] = nextId++;
    }
    void deleteRenderbuffers(int n, const std::uint32_t* ids) override {
        std::string s = "delete " + std::to_string(n) + " " + std::to_string(ids[0]);
        if (watch) s += " objetos=" + std::to_string(const_cast<VolatileManager*>(watch)->objectCount());
        log.push_back(s);
    }
    void bindRenderbuffer(gl::Enum t, std::uint32_t id) override { log.push_back("bind " + hex(t) + " " + std::to_string(id)); }
    void renderbufferStorage(gl::Enum t, gl::Enum f, int w, int h) override {
        log.push_back("storage " + hex(t) + " " + hex(f) + " " + std::to_string(w) + "x" + std::to_string(h));
    }
    void renderbufferStorageMultisample(gl::Enum t, int s, gl::Enum f, int w, int h) override {
        log.push_back("storageMS " + hex(t) + " " + std::to_string(s) + " " + hex(f) + " " + std::to_string(w) + "x" + std::to_string(h));
    }
    void getIntegerv(gl::Enum p, int* out) override {
        log.push_back("get " + hex(p));
        if (writeMaxSamples) *out = maxSamples;
    }
    void getRenderbufferParameteriv(gl::Enum t, gl::Enum p, int* out) override {
        log.push_back("param " + hex(t) + " " + hex(p));
        if (p == 0x8D42 ? writeParamW : writeParamH) *out = p == 0x8D42 ? paramW : paramH;
    }
};

struct FakeHost : IRenderbufferHost {
    Calls& log;
    explicit FakeHost(Calls& l) : log(l) {}
    void checkErrors(const char* where) override { log.push_back(std::string("check ") + where); }
};

struct FakeMsg : IMessageSink {
    Calls& log;
    explicit FakeMsg(Calls& l) : log(l) {}
    void error(const std::string& loc, const std::string& text) override {
        log.push_back("msg " + loc.substr(loc.rfind('\\') + 1) + " " + text);
    }
};

struct Rig {
    Calls log;
    FakeGl gl{log};
    FakeHost host{log};
    FakeMsg msg{log};
    FramebufferCaps caps;
    VolatileManager manager;
    RenderbufferServices services{gl, host, msg, caps, manager};
    RenderbufferGL rb{services};
    void clear() { log.clear(); }
};

const char* kFile = "mtFramebufferGL.cpp:";

// El constructor (FUN_01576c94) deja los valores de rodata (tipo 0, formato 0x36, 0x0, sin muestras), sin nombre GL, y registra el
// renderbuffer en el gestor con el handler nulo.
void testConstructor() {
    Rig r;
    EXPECT_CALLS(r.log);
    CHECK(r.rb.storageType() == 0 && r.rb.format() == 0x36 && r.rb.width() == 0 && r.rb.height() == 0 && r.rb.samples() == 0);
    CHECK(r.rb.glId() == 0 && !r.rb.ownsName());
    CHECK(r.manager.objectCount() == 1 && r.rb.handler() == &NullVolatileHandler::instance() && r.rb.isValid() && r.rb.index() == 0);
    {
        RenderbufferGL other(r.services);
        CHECK(r.manager.objectCount() == 2 && other.index() == 1);
    }
    CHECK(r.manager.objectCount() == 1);
}

// Color sin MSAA: la tabla de formatos da RGBA8 (0x8058) para el formato de textura 1.
void testColor() {
    Rig r;
    r.rb.init(Renderbuffer::kColor, 256, 128, 1, 0);
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 9", "storage 8d41 8058 256x128", "bind 8d41 0");
    CHECK(r.rb.glId() == 9 && r.rb.ownsName());
    CHECK(r.rb.storageType() == 0 && r.rb.width() == 256 && r.rb.height() == 128 && r.rb.format() == 1 && r.rb.samples() == 0);
    // Cada formato soportado usa su entrada de la tabla DAT_00615a24.
    const struct { std::uint32_t tex; unsigned gl; } want[] = {{0, 0x80e1}, {1, 0x8058}, {2, 0x8051}, {7, 0x8056}, {8, 0x8d62}};
    for (const auto& w : want) {
        Rig q;
        q.rb.init(0, 4, 4, w.tex, 0);
        CHECK(q.log[2] == "storage 8d41 " + hex(w.gl) + " 4x4");
    }
}

// Los formatos fuera de la mascara dan mensaje y formato 0, pero el almacenamiento se reserva igualmente.
void testUnsupportedColorFormat() {
    Rig r;
    r.rb.init(0, 8, 8, 3, 0);
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 9", std::string("msg ") + kFile + "87 Unsupported buffer format!", "storage 8d41 0 8x8", "bind 8d41 0");
}

// 32F/16F (formatos 9..12) solo con soporte de float; sin el, mensaje y sin nombre GL (pero los campos ya estan guardados).
void testFloatFormats() {
    Rig r;
    r.rb.init(0, 16, 16, 9, 0);
    EXPECT_CALLS(r.log, std::string("msg ") + kFile + "29 32F/16F renderbuffer format not supported!");
    CHECK(r.rb.glId() == 0 && !r.rb.ownsName());
    CHECK(r.rb.width() == 16 && r.rb.format() == 9);

    Rig ok;
    ok.caps.fbf = true;  // GL3 + fbf: float soportado
    ok.rb.init(0, 16, 16, 9, 0);
    CHECK(ok.log[2] == "storage 8d41 8814 16x16");

    // el formato 0x36 es desconocido
    Rig u;
    u.rb.init(0, 4, 4, 0x36, 0);
    EXPECT_CALLS(u.log, std::string("msg ") + kFile + "36 Unknown renderbuffer format!");
    // la comprobacion solo existe para el tipo color
    Rig d;
    d.rb.init(1, 4, 4, 9, 0);
    CHECK(d.log[0] == "gen 1");
}

void testCheckBufferFormatSupported() {
    Calls log;
    FakeMsg msg(log);
    FramebufferCaps caps;
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 1));
    CHECK(!RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 12));
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 13));  // justo fuera del rango 9..12
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 8));
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 1, 12));
    CHECK(!RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 0x36));
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 2, 0x36));
    caps.fbf = true;
    CHECK(RenderbufferGL::checkBufferFormatSupported(caps, msg, 0, 12));
    CHECK(RenderbufferGL::bufferFormatFromTexFormat(msg, 12) == 0x881b);
    CHECK(RenderbufferGL::bufferFormatFromTexFormat(msg, 13) == 0);
    CHECK(RenderbufferGL::bufferFormatFromTexFormat(msg, 5) == 0);  // bit 5 de 0x1f87 apagado
}

// Profundidad sin MSAA: 24 bits (f37), si no 16 NONLINEAR (f95), si no 16.
void testDepth() {
    Rig a;
    a.caps.f37 = true;
    a.caps.f95 = true;  // f37 manda
    a.rb.init(1, 32, 16, 0, 0);
    EXPECT_CALLS(a.log, "gen 1", "bind 8d41 9", "storage 8d41 81a6 32x16", "bind 8d41 0");
    Rig b;
    b.caps.f95 = true;
    b.rb.init(1, 32, 16, 0, 0);
    CHECK(b.log[2] == "storage 8d41 8e2c 32x16");
    Rig c;
    c.rb.init(1, 32, 16, 0, 0);
    CHECK(c.log[2] == "storage 8d41 81a5 32x16");
}

void testStencil() {
    Rig r;
    r.rb.init(2, 20, 10, 0, 0);
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 9", "storage 8d41 8d48 20x10", "bind 8d41 0");
}

// Profundidad+stencil: soportado con f3f o GL >= 3; si no, mensaje y sin almacenamiento (pero se enlaza y desenlaza).
void testDepthStencil() {
    Rig a;  // glMajorVersion = 3 por defecto
    a.rb.init(3, 20, 10, 0, 0);
    EXPECT_CALLS(a.log, "gen 1", "bind 8d41 9", "storage 8d41 88f0 20x10", "bind 8d41 0");
    Rig b;
    b.caps.glMajorVersion = 2;
    b.rb.init(3, 20, 10, 0, 0);
    EXPECT_CALLS(b.log, "gen 1", "bind 8d41 9",
                 std::string("msg ") + kFile + "188 Trying to create packed depth/stencil renderbuffer, but the driver does not support it!", "bind 8d41 0");
    Rig c;
    c.caps.glMajorVersion = 2;
    c.caps.f3f = true;  // extension de profundidad+stencil empaquetado
    c.rb.init(3, 20, 10, 0, 0);
    CHECK(c.log[2] == "storage 8d41 88f0 20x10");
}

// Con MSAA se consulta GL_MAX_SAMPLES, se limita el valor y se usa la variante multimuestra.
void testMultisample() {
    Rig r;
    r.gl.maxSamples = 2;
    r.rb.init(0, 8, 8, 1, 8);
    EXPECT_CALLS(r.log, "get 8d57", "check MSAA glGetIntegerv(GL_MAX_SAMPLES)\n", "gen 1", "bind 8d41 9", "storageMS 8d41 2 8058 8x8", "bind 8d41 0");
    CHECK(r.rb.samples() == 2);
    // si pide menos de lo que da GL, se queda con lo pedido
    Rig m;
    m.gl.maxSamples = 16;
    m.rb.init(0, 8, 8, 1, 4);
    CHECK(m.log[4] == "storageMS 8d41 4 8058 8x8" && m.rb.samples() == 4);
    // si GL no escribe, el valor previo del original es 4
    Rig d;
    d.gl.writeMaxSamples = false;
    d.rb.init(0, 8, 8, 1, 8);
    CHECK(d.log[4] == "storageMS 8d41 4 8058 8x8");
    // profundidad MSAA: siempre DEPTH_COMPONENT16, aunque haya soporte de 24 bits
    Rig p;
    p.caps.f37 = true;
    p.rb.init(1, 8, 8, 0, 4);
    CHECK(p.log[4] == "storageMS 8d41 4 81a5 8x8");
    // stencil y profundidad+stencil MSAA
    Rig s;
    s.rb.init(2, 8, 8, 0, 4);
    CHECK(s.log[4] == "storageMS 8d41 4 8d48 8x8");
    Rig ds;
    ds.rb.init(3, 8, 8, 0, 4);
    CHECK(ds.log[4] == "storageMS 8d41 4 88f0 8x8");
    // sin MSAA no se pregunta nada a GL
    Rig n;
    n.rb.init(0, 8, 8, 1, 0);
    CHECK(n.log[0] == "gen 1");
}

// Un tipo desconocido no reserva almacenamiento pero si crea y desenlaza el nombre.
void testUnknownType() {
    Rig r;
    r.rb.init(7, 4, 4, 0, 0);
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 9", "bind 8d41 0");
}

// Free/FreeID: solo borran si hay nombre, es propio y el objeto volatil sigue vivo (bit 31 de su palabra puesto).
void testFree() {
    Rig r;
    r.rb.init(1, 4, 4, 0, 0);
    r.clear();
    r.rb.free();
    EXPECT_CALLS(r.log, "delete 1 9");
    CHECK(r.rb.glId() == 0 && !r.rb.ownsName());
    r.clear();
    r.rb.free();  // ya sin nombre
    r.rb.freeId();
    EXPECT_CALLS(r.log);

    Rig v;  // contexto perdido: no borra, pero olvida el nombre
    v.rb.init(1, 4, 4, 0, 0);
    v.manager.invalidateAllObjects();
    v.clear();
    v.rb.freeId();
    EXPECT_CALLS(v.log);
    CHECK(v.rb.glId() == 0 && !v.rb.ownsName());

    Rig w;  // vuelto a marcar como vivo: borra de nuevo
    w.rb.init(1, 4, 4, 0, 0);
    w.manager.invalidateAllObjects();
    w.rb.markValid();
    w.clear();
    w.rb.free();
    EXPECT_CALLS(w.log, "delete 1 9");

    Rig a;  // adoptado: no es nuestro
    a.rb.adopt(5);
    a.clear();
    a.rb.free();
    EXPECT_CALLS(a.log);
}

// Destructor: borra el nombre (si es propio y vivo) mientras el objeto sigue registrado; despues se da de baja del gestor.
void testDestructor() {
    Calls log;
    FakeGl gl(log);
    FakeHost host(log);
    FakeMsg msg(log);
    FramebufferCaps caps;
    VolatileManager manager;
    gl.watch = &manager;
    {
        RenderbufferGL rb(RenderbufferServices{gl, host, msg, caps, manager});
        rb.init(1, 4, 4, 0, 0);
        log.clear();
    }
    EXPECT_CALLS(log, "delete 1 9 objetos=1");
    CHECK(manager.objectCount() == 0);
    // destroy() = delete this (por el puntero a la interfaz)
    auto* heap = new RenderbufferGL(RenderbufferServices{gl, host, msg, caps, manager});
    heap->init(2, 4, 4, 0, 0);
    log.clear();
    static_cast<IRenderbuffer*>(heap)->destroy();
    EXPECT_CALLS(log, "delete 1 10 objetos=1");
    CHECK(manager.objectCount() == 0);
    // con el contexto perdido no se borra nada
    {
        RenderbufferGL rb(RenderbufferServices{gl, host, msg, caps, manager});
        rb.init(1, 4, 4, 0, 0);
        manager.invalidateAllObjects();
        log.clear();
    }
    EXPECT_CALLS(log);
}

// Adopt libera el nombre propio anterior, lee ancho y alto, y deja el nombre como ajeno.
void testAdopt() {
    Rig r;
    r.rb.init(1, 4, 4, 0, 0);
    r.clear();
    r.rb.adopt(42);
    EXPECT_CALLS(r.log, "delete 1 9", "bind 8d41 42", "param 8d41 8d42", "param 8d41 8d43");
    CHECK(r.rb.glId() == 42 && !r.rb.ownsName() && r.rb.width() == 64 && r.rb.height() == 32);
    // si GL da un tamano no positivo, ambos a 0
    r.gl.paramH = 0;
    r.rb.adopt(43);
    CHECK(r.rb.width() == 0 && r.rb.height() == 0);
    r.gl.paramW = -1;
    r.gl.paramH = 10;
    r.rb.adopt(44);
    CHECK(r.rb.width() == 0 && r.rb.height() == 0);
    // por un puntero a la base tambien se usa la version GL (metodos virtuales)
    Renderbuffer& base = r.rb;
    r.gl.paramW = 8;
    r.gl.paramH = 8;
    r.clear();
    base.adopt(45);
    EXPECT_CALLS(r.log, "bind 8d41 45", "param 8d41 8d42", "param 8d41 8d43");
    CHECK(base.glId() == 45 && base.width() == 8);
}

// La base (mtRenderbuffer, lo que da la fabrica sin contexto): Init solo guarda; Adopt y Free no hacen nada; sin nombre GL.
void testBaseRenderbuffer() {
    Renderbuffer rb;
    CHECK(rb.storageType() == 0 && rb.format() == Renderbuffer::kNoFormat && rb.width() == 0 && rb.height() == 0 && rb.samples() == 0);
    rb.init(3, 32, 16, 7, 4);
    CHECK(rb.storageType() == 3 && rb.width() == 32 && rb.height() == 16 && rb.format() == 7 && rb.samples() == 4);
    rb.adopt(99);
    rb.free();
    CHECK(rb.glId() == 0 && rb.width() == 32 && rb.storageType() == 3);
}

// mtFactory::newRenderbuffer: sin contexto la base (no registrada), con contexto el de GL (registrado). createRenderbuffer llama a Init.
void testFactory() {
    Rig r;
    r.caps.contextKind = 0;
    Renderbuffer* plain = createRenderbuffer(r.services, Renderbuffer::kDepth, 8, 4, Renderbuffer::kNoFormat, 0);
    CHECK(dynamic_cast<RenderbufferGL*>(plain) == nullptr && r.manager.objectCount() == 1);
    CHECK(plain->storageType() == 1 && plain->width() == 8 && plain->height() == 4 && plain->glId() == 0);
    EXPECT_CALLS(r.log);  // sin GL
    plain->destroy();
    r.caps.contextKind = 1;
    Renderbuffer* real = createRenderbuffer(r.services, Renderbuffer::kStencil, 8, 4, Renderbuffer::kNoFormat, 0);
    CHECK(dynamic_cast<RenderbufferGL*>(real) != nullptr && r.manager.objectCount() == 2);
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 9", "storage 8d41 8d48 8x4", "bind 8d41 0");
    CHECK(real->glId() == 9);
    r.clear();
    real->destroy();
    EXPECT_CALLS(r.log, "delete 1 9");
    CHECK(r.manager.objectCount() == 1);
}

// --- integracion con FramebufferGL::createAttachments --------------------------------------------------------------------------

struct FbGl : IFramebufferGlApi {
    Calls& log;
    explicit FbGl(Calls& l) : log(l) {}
    void genFramebuffers(int, std::uint32_t* ids) override {
        log.push_back("genFb");
        ids[0] = 50;
    }
    void framebufferRenderbuffer(gl::Enum, gl::Enum a, gl::Enum, std::uint32_t rb) override {
        log.push_back("fbRb " + hex(a) + " " + std::to_string(rb));
    }
    void framebufferTexture2D(gl::Enum, gl::Enum, gl::Enum, std::uint32_t, int) override { log.push_back("fbTex"); }
    void framebufferTexture2DMultisample(gl::Enum, gl::Enum, gl::Enum, std::uint32_t, int, int) override { log.push_back("fbTexMS"); }
    gl::Enum checkFramebufferStatus(gl::Enum) override { return 0x8CD5; }
    int getIntegerv(gl::Enum) override { return 0; }
};

// Host de framebuffer que crea renderbuffers reales con la fabrica (lo que hace CreateAttachments en el original).
struct FbHost : IFramebufferHost {
    Calls& log;
    const RenderbufferServices& rbServices;
    FbHost(Calls& l, const RenderbufferServices& s) : log(l), rbServices(s) {}
    void bindFramebuffer(const void*) override {}
    void setCurrentFramebuffer(const void*) override {}
    void deleteFramebuffers(int, const std::uint32_t* ids) override { log.push_back("deleteFb " + std::to_string(ids[0])); }
    void framebufferDestroyed(const void*) override { log.push_back("destroyed"); }
    void releaseTexture(IFramebufferTexture*) override {}
    void printError(const std::string&) override {}
    IRenderbuffer* newRenderbuffer(int type, int w, int h, std::uint32_t fmt, int samples) override {
        return createRenderbuffer(rbServices, type, w, h, fmt, samples);
    }
    IFramebufferTexture* createTexture(int, int, std::uint32_t) override { return nullptr; }
};

// CreateAttachments con renderbuffers reales: todos quedan en el mismo gestor; tras perder el contexto, destruir el framebuffer no
// borra ningun nombre GL (ni el FBO ni los renderbuffers) pero si los da de baja.
void testCreateAttachmentsIntegration() {
    for (const bool lost : {false, true}) {
        Calls log;
        FakeGl rbGl(log);
        FakeHost rbHost(log);
        FakeMsg msg(log);
        FramebufferCaps caps;
        VolatileManager manager;
        RenderbufferServices rbServices{rbGl, rbHost, msg, caps, manager};
        FbGl fbGl(log);
        FbHost fbHost(log, rbServices);
        {
            FramebufferGL fb(FramebufferServices{fbGl, fbHost, msg, caps, manager});
            fb.init(32, 16);
            CHECK(fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 0));
            CHECK(manager.objectCount() == 3);  // framebuffer + color + profundidad/stencil empaquetado
            CHECK(fb.attachment(0).renderbuffer->glId() == 9 && fb.attachment(4).renderbuffer->glId() == 10 &&
                  fb.attachment(5).renderbuffer == fb.attachment(4).renderbuffer);
            if (lost) manager.invalidateAllObjects();
            log.clear();
        }
        if (lost) {
            EXPECT_CALLS(log, "destroyed");
        } else {
            EXPECT_CALLS(log, "deleteFb 50", "delete 1 9", "delete 1 10", "destroyed");
        }
        CHECK(manager.objectCount() == 0);
    }
}


void testAuditZeroMaxSamples() {
    for (int type = 0; type < 4; ++type) {
        Rig r; r.gl.maxSamples = 0; r.rb.init(type, 8, 8, 1, 4);
        const char* expected[] = {"storageMS 8d41 0 8058 8x8", "storage 8d41 81a5 8x8", "storage 8d41 8d48 8x8", "storage 8d41 88f0 8x8"};
        EXPECT_CALLS(r.log, "get 8d57", "check MSAA glGetIntegerv(GL_MAX_SAMPLES)\n", "gen 1", "bind 8d41 9", expected[type], "bind 8d41 0");
        CHECK(r.rb.samples() == 0);
    }
}
void testAuditNegativeSamples() {
    Rig r; r.rb.init(1, 8, 8, 0, -1);
    EXPECT_CALLS(r.log, "get 8d57", "check MSAA glGetIntegerv(GL_MAX_SAMPLES)\n", "gen 1", "bind 8d41 9", "storageMS 8d41 -1 81a5 8x8", "bind 8d41 0");
    CHECK(r.rb.samples() == -1);
}
void testAuditMask() {
    Rig r;
    for (unsigned i : {3u, 4u, 5u, 6u, 13u, 32u, 0xffffffffu}) {
        r.clear(); CHECK(RenderbufferGL::bufferFormatFromTexFormat(r.msg, i) == 0);
        EXPECT_CALLS(r.log, std::string("msg ") + kFile + "87 Unsupported buffer format!");
    }
}
// INFERIDO: protege la tabla reconstruida, no demuestra sus valores originales.
void testAuditInferredFormats() {
    Rig r; r.caps.fbf = true;
    CHECK(RenderbufferGL::bufferFormatFromTexFormat(r.msg, 10) == 0x8815);
    CHECK(RenderbufferGL::bufferFormatFromTexFormat(r.msg, 11) == 0x881a);
    EXPECT_CALLS(r.log);
}
void testAuditAdoptNoWrite() {
    Rig r; r.gl.writeParamW = false; r.gl.paramH = 32; r.rb.adopt(45);
    CHECK(r.rb.width() == 0 && r.rb.height() == 0);
    r.gl.writeParamW = true; r.gl.writeParamH = false; r.rb.adopt(46);
    CHECK(r.rb.width() == 0 && r.rb.height() == 0);
}
void testAuditAdoptPreservesFields() {
    Rig r; r.rb.init(2, 4, 4, 7, 3); r.rb.adopt(45);
    CHECK(r.rb.storageType() == 2 && r.rb.format() == 7 && r.rb.samples() == 3);
}

void testAuditRejectedReinit() {
    Rig r; r.rb.init(0, 8, 8, 1, 0); r.clear();
    r.rb.init(0, 16, 32, 0x36, 2);
    CHECK(r.rb.glId() == 9 && r.rb.ownsName());
    CHECK(r.rb.width() == 16 && r.rb.height() == 32 && r.rb.format() == 0x36 && r.rb.samples() == 2);
    EXPECT_CALLS(r.log, std::string("msg ") + kFile + "36 Unknown renderbuffer format!");
}
void testAuditInitAfterInvalidation() {
    Rig r; r.rb.init(0, 8, 8, 1, 0); r.manager.invalidateAllObjects(); r.clear();
    r.rb.init(1, 8, 8, 0x36, 0); CHECK(!r.rb.isValid());
    r.rb.freeId();
    EXPECT_CALLS(r.log, "gen 1", "bind 8d41 10", "storage 8d41 81a5 8x8", "bind 8d41 0");
}
}  // namespace

int main() {
    testAuditRejectedReinit();
    testAuditInitAfterInvalidation();
    testAuditZeroMaxSamples();
    testAuditNegativeSamples();
    testAuditMask();
    testAuditInferredFormats();
    testAuditAdoptNoWrite();
    testAuditAdoptPreservesFields();

    testConstructor();
    testColor();
    testUnsupportedColorFormat();
    testFloatFormats();
    testCheckBufferFormatSupported();
    testDepth();
    testStencil();
    testDepthStencil();
    testMultisample();
    testUnknownType();
    testFree();
    testDestructor();
    testAdopt();
    testBaseRenderbuffer();
    testFactory();
    testCreateAttachmentsIntegration();
    if (failures == 0) std::puts("rr3_renderbuffer_tests: OK");
    return failures == 0 ? 0 : 1;
}
