// Pruebas de rr3::render::Framebuffer / FramebufferGL (mtFramebuffer + mtFramebufferGL, 14.0.1) con un GL, un host y un renderizador falsos.
// Las secuencias esperadas salen del pseudo-C (0x12b64e8..0x12b78f8 de mtFramebuffer, 0x12d73d4..0x12d7f60 de mtFramebufferGL, 0x1576ae8 y
// 0x1576a94) y del orden de las vtables del binario; son pruebas de que la reconstruccion hace lo que dice el pseudo-C, NO de que coincida
// con el binario en ejecucion (TESTED, no VERIFIED).
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "rr3/render/FramebufferGL.hpp"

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

struct FakeGl : IFramebufferGlApi {
    Calls& log;
    std::uint32_t nextId = 7;
    gl::Enum status = 0x8CD5;
    std::map<gl::Enum, int> ints;
    bool skipMissingWrites = false;
    explicit FakeGl(Calls& l) : log(l) {}
    void genFramebuffers(int n, std::uint32_t* ids) override {
        log.push_back("gen " + std::to_string(n));
        ids[0] = nextId++;
    }
    void framebufferRenderbuffer(gl::Enum t, gl::Enum a, gl::Enum rt, std::uint32_t rb) override {
        log.push_back("fbRb " + hex(t) + " " + hex(a) + " " + hex(rt) + " " + std::to_string(rb));
    }
    void framebufferTexture2D(gl::Enum t, gl::Enum a, gl::Enum tt, std::uint32_t tex, int level) override {
        log.push_back("fbTex " + hex(t) + " " + hex(a) + " " + hex(tt) + " " + std::to_string(tex) + " " + std::to_string(level));
    }
    void framebufferTexture2DMultisample(gl::Enum t, gl::Enum a, gl::Enum tt, std::uint32_t tex, int level, int samples) override {
        log.push_back("fbTexMS " + hex(t) + " " + hex(a) + " " + hex(tt) + " " + std::to_string(tex) + " " + std::to_string(level) + " " +
                      std::to_string(samples));
    }
    gl::Enum checkFramebufferStatus(gl::Enum t) override {
        log.push_back("status " + hex(t));
        return status;
    }
    int getIntegerv(gl::Enum p) override {
        log.push_back("get " + hex(p));
        const auto it = ints.find(p);
        return it == ints.end() ? 0 : it->second;
    }
    void getIntegerv(gl::Enum p, int* out) override {
        if (skipMissingWrites && ints.find(p) == ints.end()) {
            log.push_back("get " + hex(p));
            return;
        }
        *out = getIntegerv(p);
    }
};

struct FakeRb : IRenderbuffer {
    Calls& log;
    int type, w, h;
    std::uint32_t id;
    FakeRb(Calls& l, int t, int ww, int hh, std::uint32_t i) : log(l), type(t), w(ww), h(hh), id(i) {}
    int storageType() const override { return type; }
    int width() const override { return w; }
    int height() const override { return h; }
    std::uint32_t glId() const override { return id; }
    void destroy() override { log.push_back("rb destroy " + std::to_string(id)); }
};

struct FakeTex : IFramebufferTexture {
    int w, h;
    std::uint32_t fmt, name;
    bool cube;
    FakeTex(int ww, int hh, std::uint32_t f, std::uint32_t n, bool c = false) : w(ww), h(hh), fmt(f), name(n), cube(c) {}
    int storageWidth() const override { return w; }
    int storageHeight() const override { return h; }
    std::uint32_t format() const override { return fmt; }
    bool isCube() const override { return cube; }
    std::uint32_t glName() const override { return name; }
};

// Host falso: registra las llamadas y crea renderbuffers (ids desde 200) y texturas (nombres desde 300) que guarda el mismo.
struct FakeHost : IFramebufferHost {
    Calls& log;
    std::vector<std::unique_ptr<FakeRb>> rbs;
    std::vector<std::unique_ptr<FakeTex>> texs;
    std::uint32_t nextRb = 200, nextTex = 300;
    bool failTextures = false;
    bool rendererPresent = true;
    bool hasRenderer() const override { return rendererPresent; }
    explicit FakeHost(Calls& l) : log(l) {}
    void bindFramebuffer(const void*) override { log.push_back("bind"); }
    void setCurrentFramebuffer(const void*) override { log.push_back("setCurrent"); }
    void deleteFramebuffers(int n, const std::uint32_t* ids) override { log.push_back("delete " + std::to_string(n) + " " + std::to_string(ids[0])); }
    void framebufferDestroyed(const void*) override { log.push_back("destroyed"); }
    void releaseTexture(IFramebufferTexture* t) override { log.push_back("release tex " + std::to_string(t->glName())); }
    void printError(const std::string& s) override { log.push_back("print " + s); }
    IRenderbuffer* newRenderbuffer(int type, int w, int h, std::uint32_t fmt, int samples) override {
        log.push_back("newRb " + std::to_string(type) + " " + std::to_string(w) + "x" + std::to_string(h) + " " + hex(fmt) + " " +
                      std::to_string(samples));
        rbs.push_back(std::make_unique<FakeRb>(log, type, w, h, nextRb++));
        return rbs.back().get();
    }
    IFramebufferTexture* createTexture(int w, int h, std::uint32_t fmt) override {
        log.push_back("newTex " + std::to_string(w) + "x" + std::to_string(h) + " " + hex(fmt));
        if (failTextures) return nullptr;
        texs.push_back(std::make_unique<FakeTex>(w, h, fmt, nextTex++));
        return texs.back().get();
    }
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
    FramebufferServices services{gl, host, msg, caps, manager};
    FramebufferGL fb{services};
    void clear() { log.clear(); }
};

const char* kBase = "mtFramebuffer.cpp:";
const char* kGl = "mtFramebufferGL.cpp:";

std::string baseMsg(int line, const char* text) { return std::string("msg ") + kBase + std::to_string(line) + " " + text; }

// El constructor (0x1576ae8) deja el framebuffer vacio y lo registra en el gestor con el handler nulo, que no hace nada.
void testConstructorAndVolatile() {
    Rig r;
    EXPECT_CALLS(r.log);  // construir no toca GL
    CHECK(r.manager.objectCount() == 1);
    CHECK(r.fb.handler() == &NullVolatileHandler::instance() && &NullVolatileHandler::instance() == &NullVolatileHandler::instance());
    CHECK(r.fb.isValid() && r.fb.index() == 0 && r.fb.word() == 0x80000000u);
    CHECK(r.fb.glName() == 0 && !r.fb.ownsName() && r.fb.width() == 0 && r.fb.height() == 0);
    CHECK(r.fb.readBuffer() == 0 && r.fb.drawBufferCount() == 0 && r.fb.drawBuffer(0) == 0);
    for (int i = 0; i < Framebuffer::kAttachmentCount; ++i) {
        CHECK(r.fb.attachment(i).renderbuffer == nullptr && r.fb.attachment(i).texture == nullptr && !r.fb.attachment(i).owned);
    }
    {
        FramebufferGL second(r.services);
        CHECK(r.manager.objectCount() == 2 && second.index() == 1);
    }
    CHECK(r.manager.objectCount() == 1);  // el destructor lo da de baja
    r.clear();
    // contexto perdido: el framebuffer queda invalido y el gestor llama al handler nulo, que no hace nada
    r.manager.invalidateAllObjects();
    CHECK(!r.fb.isValid() && r.manager.invalidObjectCount() == 1);
    r.manager.handleAllObjects();
    CHECK(r.manager.handlerCount() == 1);
    EXPECT_CALLS(r.log);
}

void testInit() {
    Rig r;
    r.fb.init(256, 128);
    EXPECT_CALLS(r.log, "gen 1");
    CHECK(r.fb.glName() == 7 && r.fb.ownsName() && r.fb.width() == 256 && r.fb.height() == 128);
    CHECK(r.fb.readBuffer() == 2 && r.fb.drawBufferCount() == 1 && r.fb.drawBuffer(0) == 2 && r.fb.drawBuffer(1) == 0 && r.fb.drawBuffer(5) == 0);
}

void testGlAttachment() {
    const std::uint32_t want[6] = {0x8CE0, 0x8CE1, 0x8CE2, 0x8CE3, 0x8D00, 0x8D20};
    for (int i = 0; i < 6; ++i) CHECK(FramebufferGL::glAttachment(i) == want[i]);
    CHECK(FramebufferGL::glAttachment(6) == 0 && FramebufferGL::glAttachment(8) == 0 && FramebufferGL::glAttachment(-1) == 0);
}

void testAttachRenderbuffer() {
    Rig r;
    r.fb.init(64, 32);
    r.clear();
    FakeRb color(r.log, 0, 64, 32, 11), depth(r.log, 1, 64, 32, 12), stencil(r.log, 2, 64, 32, 13), packed(r.log, 3, 64, 32, 14);
    CHECK(r.fb.attachInternal(false, 0, &color));
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8ce0 8d41 11");
    r.clear();
    CHECK(r.fb.attachInternal(false, 4, &depth) && r.fb.attachInternal(false, 5, &stencil));
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8d00 8d41 12", "bind", "fbRb 8d40 8d20 8d41 13");
    r.clear();
    CHECK(r.fb.attachInternal(false, 7, &packed) && r.fb.attachInternal(false, 8, &packed));  // el tipo 3 vale para profundidad y stencil
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 0 8d41 14", "bind", "fbRb 8d40 0 8d41 14");  // indices 6..8: DAT_00615a58 no llega, atributo 0
    r.clear();
    // errores de la base (no tocan GL)
    FakeRb small(r.log, 0, 32, 32, 20), wrongType(r.log, 1, 64, 32, 21);
    CHECK(!r.fb.attachInternal(false, 1, &small));
    CHECK(!r.fb.attachInternal(false, 1, &wrongType));  // profundidad en un indice de color
    CHECK(!r.fb.attachInternal(false, 4, &color));      // color en un indice de profundidad
    CHECK(!r.fb.attachInternal(false, 5, &depth));      // profundidad pura en un indice de stencil
    CHECK(!r.fb.attachInternal(false, 9, &color));
    EXPECT_CALLS(r.log, baseMsg(223, "Renderbuffer size doesn't match framebuffer size! All attachments must have the same size!"),
                 baseMsg(255, "Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment."),
                 baseMsg(255, "Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment."),
                 baseMsg(255, "Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment."),
                 baseMsg(248, "Unsupported framebuffer attachment!"));
}

void testAttachNotInited() {
    Rig r;  // con tamano pero sin nombre GL (freeId lo deja a 0)
    r.fb.init(8, 8);
    r.fb.freeId();
    r.clear();
    FakeRb rb(r.log, 0, 8, 8, 1);
    CHECK(!r.fb.attachInternal(false, 0, &rb));
    EXPECT_CALLS(r.log, std::string("msg ") + kGl + "380 Trying to attach to a framebuffer that hasn't been inited or has adopted an external ID!");
    CHECK(r.fb.attachment(0).renderbuffer == &rb);  // el original ya lo habia guardado en la base antes de fallar
    r.clear();
    FakeTex tex(8, 8, 1, 5);
    CHECK(!r.fb.attachInternal(false, 1, &tex, 0, 0, 0));
    EXPECT_CALLS(r.log, std::string("msg ") + kGl + "398 Trying to attach to a framebuffer that hasn't been inited or has adopted an external ID!");
}

void testAttachTexture() {
    Rig r;
    r.fb.init(64, 32);
    r.clear();
    FakeTex color(64, 32, 1, 30), depth(64, 32, 0xd, 31), mip(256, 128, 1, 32), cube(64, 32, 1, 33, true), tiny(1, 1, 1, 34);
    CHECK(r.fb.attachInternal(false, 0, &color, 0, 0, 0));
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce0 de1 30 0");
    r.clear();
    CHECK(r.fb.attachInternal(false, 4, &depth, 0, 0, 0));
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8d00 de1 31 0");
    r.clear();
    CHECK(r.fb.attachInternal(false, 1, &mip, 0, 2, 0));  // 256>>2 = 64, 128>>2 = 32
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce1 de1 32 2");
    CHECK(r.fb.attachment(1).mipLevel == 2);
    r.clear();
    CHECK(r.fb.attachInternal(false, 2, &cube, 3, 0, 0));  // cara 3 -> 0x8515 + 3
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce2 8518 33 0");
    r.clear();
    // formatos cruzados y tamano
    CHECK(!r.fb.attachInternal(false, 0, &depth, 0, 0, 0));
    CHECK(!r.fb.attachInternal(false, 4, &color, 0, 0, 0));
    CHECK(!r.fb.attachInternal(false, 0, &tiny, 0, 0, 0));
    CHECK(!r.fb.attachInternal(false, 9, &color, 0, 0, 0));
    EXPECT_CALLS(r.log, baseMsg(300, "Invalid texture storage type! Make sure it matches the framebuffer attachment."),
                 baseMsg(300, "Invalid texture storage type! Make sure it matches the framebuffer attachment."),
                 baseMsg(268, "Texture size doesn't match framebuffer size! All attachments must have the same size!"),
                 baseMsg(293, "Unsupported framebuffer attachment!"));
}

void testMipClamp() {
    Rig r;
    r.fb.init(1, 1);
    FakeTex big(64, 32, 1, 45);
    CHECK(r.fb.attachInternal(false, 0, &big, 0, 6, 0));  // 64>>6 = 1 y 32>>6 = 0, que se sube a 1
    FakeTex tiny(2, 2, 1, 46);
    CHECK(r.fb.attachInternal(false, 1, &tiny, 0, 1, 0));  // 2>>1 = 1
}

void testMultisample() {
    Rig r;
    r.fb.init(64, 32);
    FakeTex color(64, 32, 1, 40);
    r.clear();
    CHECK(!r.fb.attachInternal(false, 0, &color, 0, 0, 1));  // con una sola muestra ya cuenta como multisample
    r.clear();
    CHECK(!r.fb.attachInternal(false, 0, &color, 0, 0, 4));  // sin soporte
    EXPECT_CALLS(r.log, std::string("msg ") + kGl + "404 Trying to render multisampled to texture, not supported!");
    r.clear();
    r.caps.f8a = true;
    CHECK(!r.fb.attachInternal(false, 0, &color, 0, 1, 4));  // tamano: 64>>1 != 64 -> falla antes de llegar a GL
    CHECK(r.log.size() == 1);                                  // solo el aviso de tamano
    r.clear();
    FakeTex ok(128, 64, 1, 41);
    CHECK(r.fb.attachInternal(false, 0, &ok, 0, 1, 4));
    EXPECT_CALLS(r.log, "bind", "fbTexMS 8d40 8ce0 de1 41 1 4");
    CHECK(r.fb.attachment(0).samples == 4);
}

void testDetach() {
    Rig r;
    r.fb.init(64, 32);
    FakeRb rb(r.log, 0, 64, 32, 50);
    FakeTex tex(64, 32, 1, 51);
    CHECK(r.fb.attachInternal(true, 0, &rb));
    CHECK(r.fb.attachInternal(true, 1, &tex, 0, 0, 0));
    r.clear();
    r.fb.detach(0);  // renderbuffer propio: se desengancha en GL y se destruye
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8ce0 8d41 0", "rb destroy 50");
    r.clear();
    r.fb.detach(1);  // textura propia: se suelta
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce1 de1 0 0", "release tex 51");
    r.clear();
    r.fb.detach(2);  // vacio: no toca GL
    EXPECT_CALLS(r.log);
    CHECK(r.fb.attachment(0).renderbuffer == nullptr && r.fb.attachment(1).texture == nullptr);
    // DetachRenderbuffer / DetachTexture solo olvidan: no destruyen aunque sean propios
    FakeRb rb2(r.log, 0, 64, 32, 52);
    FakeTex tex2(64, 32, 1, 53);
    CHECK(r.fb.attachInternal(true, 0, &rb2));
    CHECK(r.fb.attachInternal(true, 1, &tex2, 0, 0, 0));
    r.clear();
    r.fb.detachRenderbuffer(0);
    r.fb.detachTexture(1);
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8ce0 8d41 0", "bind", "fbTex 8d40 8ce1 de1 0 0");
    CHECK(r.fb.attachment(0).renderbuffer == nullptr && !r.fb.attachment(0).owned && r.fb.attachment(1).texture == nullptr);
    // sin nombre propio
    r.clear();
    r.fb.adopt(99);
    r.clear();
    r.fb.detach(0);
    r.fb.detachRenderbuffer(0);
    r.fb.detachTexture(0);
    EXPECT_CALLS(r.log, std::string("msg ") + kGl + "458 Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!",
                 std::string("msg ") + kGl + "430 Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!",
                 std::string("msg ") + kGl + "444 Trying to detach from a framebuffer that hasn't been inited or has adopted an external ID!");
}

void testReplaceAndSharing() {
    Rig r;
    r.fb.init(64, 32);
    FakeRb a(r.log, 0, 64, 32, 60), b(r.log, 0, 64, 32, 61);
    CHECK(r.fb.attachInternal(true, 0, &a));
    CHECK(r.fb.attachInternal(true, 3, &a));  // el mismo renderbuffer en dos adjuntos
    r.clear();
    CHECK(r.fb.attachInternal(true, 0, &b));  // reemplaza el 0: `a` sigue usado por el 3, no se destruye
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8ce0 8d41 61");
    r.clear();
    CHECK(r.fb.attachInternal(false, 3, &b));  // ahora si: `a` ya no lo usa nadie y era propio
    EXPECT_CALLS(r.log, "rb destroy 60", "bind", "fbRb 8d40 8ce3 8d41 61");
    r.clear();
    // un adjunto no propio no se destruye al reemplazarlo
    FakeRb c(r.log, 0, 64, 32, 62);
    CHECK(r.fb.attachInternal(false, 1, &c));
    CHECK(r.fb.attachInternal(false, 1, &a));
    for (const auto& l : r.log) CHECK(l.rfind("rb destroy", 0) != 0);
}

void testFreeAndDestroy() {
    Rig r;
    {
        r.fb.init(64, 32);
        FakeRb a(r.log, 0, 64, 32, 70);
        FakeTex t(64, 32, 1, 71);
        CHECK(r.fb.attachInternal(true, 0, &a));
        CHECK(r.fb.attachInternal(true, 1, &t, 0, 0, 0));
        r.clear();
        r.fb.free();
        EXPECT_CALLS(r.log, "rb destroy 70", "release tex 71", "delete 1 7");
        CHECK(r.fb.glName() == 0 && !r.fb.ownsName() && r.fb.attachment(0).renderbuffer == nullptr);
        r.clear();
        r.fb.free();  // idempotente
        EXPECT_CALLS(r.log);
    }
    {  // contexto perdido (bit 31 apagado): el nombre ya no existe en GL y no se borra, pero se olvida
        Rig v;
        v.fb.init(8, 8);
        v.manager.invalidateAllObjects();
        v.clear();
        v.fb.freeId();
        EXPECT_CALLS(v.log);
        CHECK(v.fb.glName() == 0 && !v.fb.ownsName());
    }
    {  // de nuevo valido (bit 31 puesto): vuelve a borrar
        Rig v;
        v.fb.init(8, 8);
        v.manager.invalidateAllObjects();
        v.fb.markValid();
        v.clear();
        v.fb.freeId();
        EXPECT_CALLS(v.log, "delete 1 7");
    }
    {  // nombre adoptado: no es nuestro
        Rig v;
        v.fb.adopt(55);
        v.clear();
        v.fb.freeId();
        EXPECT_CALLS(v.log);
    }
    {  // el destructor: nombre, adjuntos, aviso al renderizador
        Calls log;
        FakeGl gl(log);
        FakeHost host(log);
        FakeMsg msg(log);
        FramebufferCaps caps;
        VolatileManager manager;
        FakeRb a(log, 0, 8, 8, 80);
        {
            FramebufferGL fb(FramebufferServices{gl, host, msg, caps, manager});
            fb.init(8, 8);
            fb.attachInternal(true, 0, &a);
            log.clear();
        }
        EXPECT_CALLS(log, "delete 1 7", "rb destroy 80", "destroyed");
        CHECK(manager.objectCount() == 0);
    }
    {  // destructor con el contexto perdido: no borra el FBO, pero si libera los adjuntos y avisa
        Calls log;
        FakeGl gl(log);
        FakeHost host(log);
        FakeMsg msg(log);
        FramebufferCaps caps;
        VolatileManager manager;
        FakeRb a(log, 0, 8, 8, 81);
        {
            FramebufferGL fb(FramebufferServices{gl, host, msg, caps, manager});
            fb.init(8, 8);
            fb.attachInternal(true, 0, &a);
            manager.invalidateAllObjects();
            log.clear();
        }
        EXPECT_CALLS(log, "rb destroy 81", "destroyed");
    }
}

// Renderbuffer falso que ademas es un objeto volatil del mismo gestor: al destruirse anota cuantos objetos quedan registrados.
struct FakeVolatileRb : FakeRb, VolatileObjectGL {
    VolatileManager& manager;
    FakeVolatileRb(Calls& l, VolatileManager& m, std::uint32_t id) : FakeRb(l, 0, 8, 8, id), VolatileObjectGL(m, nullptr), manager(m) {}
    void destroy() override { log.push_back("rb destroy " + std::to_string(id) + " objetos=" + std::to_string(manager.objectCount())); }
};

// Orden del destructor del original: borra el FBO, se da de baja del gestor (VolatileObject) y despues la base libera los adjuntos y avisa.
// Cuando el adjunto se destruye el framebuffer ya no esta en el gestor.
void testDestructorOrder() {
    Calls log;
    FakeGl gl(log);
    FakeHost host(log);
    FakeMsg msg(log);
    FramebufferCaps caps;
    VolatileManager manager;
    FakeVolatileRb rb(log, manager, 90);
    {
        FramebufferGL fb(FramebufferServices{gl, host, msg, caps, manager});
        CHECK(manager.objectCount() == 2);
        fb.init(8, 8);
        fb.attachInternal(true, 0, &rb);
        log.clear();
    }
    EXPECT_CALLS(log, "delete 1 7", "rb destroy 90 objetos=1", "destroyed");
}

void testAdopt() {
    Rig r;
    r.fb.init(16, 16);
    FakeRb a(r.log, 0, 16, 16, 90);
    r.fb.attachInternal(true, 0, &a);
    r.gl.ints[0x0C02] = 0x8CE1;  // READ_BUFFER = COLOR_ATTACHMENT1
    r.gl.ints[0x8824] = 4;       // MAX_DRAW_BUFFERS
    r.gl.ints[0x8825] = 0x8CE0;
    r.gl.ints[0x8826] = 0x0405;  // BACK
    r.gl.ints[0x8827] = 0;       // NONE
    r.gl.ints[0x8828] = 0x8CE3;
    r.clear();
    r.fb.adopt(123);
    EXPECT_CALLS(r.log, "rb destroy 90", "delete 1 7", "setCurrent", "get c02", "get 8824", "get 8825", "get 8826", "get 8827", "get 8828");
    CHECK(r.fb.glName() == 123 && !r.fb.ownsName() && r.fb.width() == 0 && r.fb.height() == 0);
    CHECK(r.fb.readBuffer() == 3);
    CHECK(r.fb.drawBuffer(0) == 2 && r.fb.drawBuffer(1) == 1 && r.fb.drawBuffer(2) == 0 && r.fb.drawBuffer(3) == 5 && r.fb.drawBuffer(4) == 0 &&
          r.fb.drawBuffer(5) == 0);
    CHECK(r.fb.drawBufferCount() == 4);  // el ultimo con codigo != 0
    r.gl.ints[0x8824] = 2;  // [COLOR0, NONE]: el recuento llega hasta el ultimo con codigo
    r.gl.ints[0x8826] = 0;
    r.fb.adopt(122);
    CHECK(r.fb.drawBufferCount() == 1);
    // mas de 6 draw buffers: solo se leen 6
    r.gl.ints[0x8824] = 8;
    r.clear();
    r.fb.adopt(124);
    int draws = 0;
    for (const auto& l : r.log) draws += l.rfind("get 88", 0) == 0 && l != "get 8824";
    CHECK(draws == 6);
    // sin draw buffers: el memset del original borra las seis entradas
    r.gl.ints[0x8824] = 0;
    r.fb.adopt(125);
    CHECK(r.fb.drawBufferCount() == 0);
    for (int i = 0; i < 6; ++i) CHECK(r.fb.drawBuffer(i) == 0);
    // GL <= 2: no se lee nada
    Rig old;
    old.caps.glMajorVersion = 2;
    old.fb.init(4, 4);
    old.clear();
    old.fb.adopt(7);
    EXPECT_CALLS(old.log, "delete 1 7");
    CHECK(old.fb.glName() == 7 && old.fb.readBuffer() == 2);  // el estado anterior queda como estaba
}

void testIsRenderable() {
    Rig r;
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log);
    r.fb.init(4, 4);
    r.clear();
    CHECK(r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40");
    r.gl.status = 0x8CDD;
    r.clear();
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40", "print Frame buffer error: ", "print GL_FRAMEBUFFER_UNSUPPORTED\n");
    r.gl.status = 0x8CD7;
    r.clear();
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40", "print Frame buffer error: ", "print GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT\n");
    r.gl.status = 0x8CD6;
    r.clear();
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40", "print Frame buffer error: ", "print GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT\n");
    r.gl.status = 0x8CDB;
    r.clear();
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40", "print Frame buffer error: ", "print Unknown - 0x8cdb\n");
    r.gl.status = 0;
    r.clear();
    CHECK(!r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40", "print Frame buffer error: ", "print Unknown - 0\n");  // %#x de 0 no lleva prefijo
}

// La base (mtFramebuffer, lo que da la fabrica sin contexto): no toca GL ni el gestor volatil; sus metodos por defecto solo llevan la
// cuenta de los adjuntos.
void testBaseFramebuffer() {
    Rig r;
    r.clear();
    FakeRb rb(r.log, 0, 64, 32, 10), rb2(r.log, 0, 64, 32, 11);  // antes que `base`: deben vivir mas que el
    FakeTex tex(64, 32, 1, 20), tex2(64, 32, 1, 21);
    {
        Framebuffer base(r.services);
        CHECK(r.manager.objectCount() == 1);  // solo el FramebufferGL del Rig
        base.init(64, 32);
        base.adopt(5);
        CHECK(base.width() == 64 && base.height() == 32);  // adopt no hace nada
        CHECK(base.isRenderable() && base.glName() == 0 && !base.ownsName());
        CHECK(base.attachInternal(true, 0, &rb) && base.attachInternal(true, 1, &tex, 5, 0, 0));
        EXPECT_CALLS(r.log);  // sin GL
        // detachRenderbuffer sobre un indice con textura (y al reves) no cambia nada
        base.detachRenderbuffer(1);
        base.detachTexture(0);
        CHECK(base.attachment(1).texture == &tex && base.attachment(1).owned && base.attachment(0).renderbuffer == &rb && base.attachment(0).owned);
        // detachRenderbuffer/detachTexture solo olvidan
        base.detachRenderbuffer(0);
        base.detachTexture(1);
        EXPECT_CALLS(r.log);
        CHECK(base.attachment(0).renderbuffer == nullptr && !base.attachment(0).owned && base.attachment(1).texture == nullptr &&
              !base.attachment(1).owned);
        // detach libera lo propio y vacia el indice
        CHECK(base.attachInternal(true, 2, &rb2) && base.attachInternal(true, 3, &tex2, 0, 0, 3));
        base.detach(2);
        CHECK(base.attachment(3).samples == 3);
        base.detach(3);
        EXPECT_CALLS(r.log, "rb destroy 11", "release tex 21");
        CHECK(base.attachment(3).texture == nullptr && base.attachment(3).samples == 0 && base.attachment(3).mipLevel == 0);
        // free = liberar los adjuntos
        CHECK(base.attachInternal(true, 0, &rb));
        r.clear();
        base.free();
        EXPECT_CALLS(r.log, "rb destroy 10");
        CHECK(base.attachment(0).renderbuffer == nullptr);
        CHECK(base.attachInternal(true, 0, &rb2));
        r.clear();
    }
    EXPECT_CALLS(r.log, "rb destroy 11", "destroyed");  // el destructor de la base libera y avisa
}

// mtFactory::newFramebuffer: sin contexto la base, con contexto el de GL (registrado en el gestor).
void testNewFramebuffer() {
    Rig r;
    r.caps.contextKind = 0;
    Framebuffer* plain = newFramebuffer(r.services);
    CHECK(dynamic_cast<FramebufferGL*>(plain) == nullptr && r.manager.objectCount() == 1);
    plain->init(4, 4);
    EXPECT_CALLS(r.log);
    r.caps.contextKind = 1;
    Framebuffer* glfb = newFramebuffer(r.services);
    auto* asGl = dynamic_cast<FramebufferGL*>(glfb);
    CHECK(asGl != nullptr && r.manager.objectCount() == 2 && asGl->index() == 1);
    glfb->init(4, 4);  // virtual: crea el FBO
    EXPECT_CALLS(r.log, "gen 1");
    r.clear();
    delete plain;
    delete glfb;
    EXPECT_CALLS(r.log, "destroyed", "delete 1 7", "destroyed");
    CHECK(r.manager.objectCount() == 1);
}

// Los Attach publicos reenvian a attachInternal (virtual) sin propiedad.
void testAttachVariants() {
    Rig r;
    r.fb.init(64, 32);
    FakeRb rb(r.log, 0, 64, 32, 15);
    FakeTex mip(256, 128, 1, 25), cube(64, 32, 1, 26, true), ms(64, 32, 1, 27);
    r.clear();
    CHECK(r.fb.attach(0, &rb));
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 8ce0 8d41 15");
    CHECK(!r.fb.attachment(0).owned);
    r.clear();
    CHECK(r.fb.attach(1, &mip, 2, 0));  // nivel 2, cara 0
    CHECK(r.fb.attach(2, &cube, 0, 0));
    CHECK(r.fb.attach(3, &cube, 4, 0, 0));
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce1 de1 25 2", "bind", "fbTex 8d40 8ce2 8515 26 0", "bind", "fbTex 8d40 8ce3 8519 26 0");
    CHECK(!r.fb.attachment(1).owned && !r.fb.attachment(3).owned);
    // Attach(indice, adjunto): renderbuffer si lo hay; si no, textura con su nivel y muestras; vacio = false
    Framebuffer::Attachment withRb;
    withRb.renderbuffer = &rb;
    withRb.texture = &ms;  // se ignora: manda el renderbuffer
    r.clear();
    CHECK(r.fb.attach(6, withRb));
    EXPECT_CALLS(r.log, "bind", "fbRb 8d40 0 8d41 15");
    r.caps.f8a = true;
    Framebuffer::Attachment withTex;
    withTex.texture = &ms;
    withTex.mipLevel = 0;
    withTex.samples = 4;
    withTex.owned = true;  // tampoco cuenta: Attach nunca da la propiedad
    r.clear();
    CHECK(r.fb.attach(0, withTex));
    EXPECT_CALLS(r.log, "bind", "fbTexMS 8d40 8ce0 de1 27 0 4");
    CHECK(!r.fb.attachment(0).owned && r.fb.attachment(0).samples == 4);
    withTex.mipLevel = 1;
    withTex.samples = 0;
    FakeTex big(128, 64, 1, 28);
    withTex.texture = &big;
    r.clear();
    CHECK(r.fb.attach(1, withTex));
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce1 de1 28 1");
    r.clear();
    CHECK(!r.fb.attach(2, Framebuffer::Attachment{}));
    EXPECT_CALLS(r.log);
}

// --- CreateAttachments (0x12b6954) --------------------------------------------------------------------------------------------

// Las banderas son los bits que prueba el original (el resto de pruebas las usa por nombre).
void testCreateFlagValues() {
    CHECK(Framebuffer::kColorRenderbuffer == 0x01 && Framebuffer::kColorTexture == 0x02 && Framebuffer::kDepthRenderbuffer == 0x04 &&
          Framebuffer::kDepthTexture == 0x08 && Framebuffer::kStencil == 0x10 && Framebuffer::kColorAlpha == 0x20 &&
          Framebuffer::kColorFloat == 0x40 && Framebuffer::kColorBgra == 0x80);
    CHECK(Framebuffer::kAttachmentCount == 9 && Framebuffer::kDrawBufferSlots == 6);
}

// Prepara un framebuffer GL de 64x32 listo para crear adjuntos.
void prepare(Rig& r) {
    r.fb.init(64, 32);
    r.clear();
}

void testCreateColor() {
    {
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 0));
        EXPECT_CALLS(r.log, "newRb 0 64x32 2 0", "bind", "fbRb 8d40 8ce0 8d41 200");
        CHECK(r.fb.attachment(0).owned && r.fb.attachment(0).renderbuffer != nullptr);
    }
    // formatos de color: alfa -> 1, alfa+BGRA -> 0, BGRA sin alfa -> 2
    const struct { std::uint32_t flags; const char* fmt; } formats[] = {
        {Framebuffer::kColorRenderbuffer | Framebuffer::kColorAlpha, "1"},
        {Framebuffer::kColorRenderbuffer | Framebuffer::kColorAlpha | Framebuffer::kColorBgra, "0"},
        {Framebuffer::kColorRenderbuffer | Framebuffer::kColorBgra, "2"},
        {Framebuffer::kColorRenderbuffer | Framebuffer::kColorFloat | Framebuffer::kColorAlpha, "1"},  // sin soporte de float
    };
    for (const auto& f : formats) {
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(f.flags, 0));
        CHECK(!r.log.empty() && r.log[0] == std::string("newRb 0 64x32 ") + f.fmt + " 0");
    }
    {  // con soporte de float: 16F con alfa (0xb) y sin alfa (0xc)
        Rig r;
        r.caps.fbf = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kColorFloat | Framebuffer::kColorAlpha, 0));
        CHECK(r.log[0] == "newRb 0 64x32 b 0");
        r.clear();
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kColorFloat, 0));
        CHECK(r.log.size() >= 2 && r.log[0] == "rb destroy 200" && r.log[1] == "newRb 0 64x32 c 0");  // primero libera el anterior
    }
    {  // color en textura
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorTexture | Framebuffer::kColorAlpha, 0));
        EXPECT_CALLS(r.log, "newTex 64x32 1", "bind", "fbTex 8d40 8ce0 de1 300 0");
        CHECK(r.fb.attachment(0).owned && r.fb.attachment(0).texture != nullptr);
    }
    {  // sin banderas: nada que crear
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(0, 0));
        EXPECT_CALLS(r.log);
    }
    {  // si el host no puede crear la textura no se adjunta nada (el original fallaria)
        Rig r;
        r.host.failTextures = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorTexture, 0));
        EXPECT_CALLS(r.log, "newTex 64x32 2");
        CHECK(r.fb.attachment(0).texture == nullptr);
    }
}

void testCreateMultisample() {
    {  // GL3: multimuestra soportada; sin textura multimuestra, el color va a un renderbuffer con muestras
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 4));
        EXPECT_CALLS(r.log, "newRb 0 64x32 2 4", "bind", "fbRb 8d40 8ce0 8d41 200");
    }
    {  // con textura multimuestra (f8a): el color va a una textura multimuestra
        Rig r;
        r.caps.f8a = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 4));
        EXPECT_CALLS(r.log, "newTex 64x32 2", "bind", "fbTexMS 8d40 8ce0 de1 300 0 4");
    }
    {  // una sola muestra ya es multimuestra
        Rig r;
        r.caps.f73 = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 1));
        CHECK(r.log[0] == "newTex 64x32 2");
    }
    {  // con textura multimuestra disponible pero sin muestras: renderbuffer normal
        Rig r;
        r.caps.f8a = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 0));
        CHECK(r.log[0] == "newRb 0 64x32 2 0");
    }
    {  // textura de color + multimuestra con profundidad+stencil empaquetado: el resultado sigue siendo false
        Rig r;
        prepare(r);
        CHECK(!r.fb.createAttachments(Framebuffer::kColorTexture | Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 2));
        EXPECT_CALLS(r.log, baseMsg(99, "Multisampling is not compatible with colour texture!"), "newRb 3 64x32 36 2", "bind",
                     "fbRb 8d40 8d00 8d41 200", "bind", "fbRb 8d40 8d20 8d41 200");
    }
    {  // textura de color + multimuestra: mensaje y false, pero se sigue con la profundidad
        Rig r;
        prepare(r);
        CHECK(!r.fb.createAttachments(Framebuffer::kColorTexture | Framebuffer::kDepthRenderbuffer, 2));
        EXPECT_CALLS(r.log, baseMsg(99, "Multisampling is not compatible with colour texture!"), "newRb 1 64x32 36 2", "bind",
                     "fbRb 8d40 8d00 8d41 200");
    }
    {  // sin soporte (GL2 sin extensiones): mensaje, false y nada creado, pero los adjuntos anteriores se liberan
        Rig r;
        r.caps.glMajorVersion = 2;
        prepare(r);
        FakeRb old(r.log, 0, 64, 32, 99);
        CHECK(r.fb.attachInternal(true, 0, &old));
        r.clear();
        CHECK(!r.fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kDepthRenderbuffer, 2));
        EXPECT_CALLS(r.log, "rb destroy 99", baseMsg(84, "Trying to create multisample attachments, not supported!"));
        CHECK(r.fb.attachment(0).renderbuffer == nullptr);
    }
    {  // cada extension de multimuestra basta (comprobacion de isMultisampleSupported)
        Rig r;
        r.caps.glMajorVersion = 2;
        r.caps.f5f = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer, 2));
        CHECK(r.log[0] == "newRb 0 64x32 2 2");
    }
}

void testCreateDepthStencil() {
    {  // solo profundidad
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthRenderbuffer, 0));
        EXPECT_CALLS(r.log, "newRb 1 64x32 36 0", "bind", "fbRb 8d40 8d00 8d41 200");
    }
    {  // solo stencil
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kStencil, 0));
        EXPECT_CALLS(r.log, "newRb 2 64x32 36 0", "bind", "fbRb 8d40 8d20 8d41 200");
    }
    {  // ambos con GL3: un renderbuffer empaquetado en 4 y 5; al liberar se destruye una sola vez
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 3));
        EXPECT_CALLS(r.log, "newRb 3 64x32 36 3", "bind", "fbRb 8d40 8d00 8d41 200", "bind", "fbRb 8d40 8d20 8d41 200");
        r.clear();
        r.fb.free();
        EXPECT_CALLS(r.log, "rb destroy 200", "delete 1 7");
    }
    {  // ambos con GL2 sin extension: separados
        Rig r;
        r.caps.glMajorVersion = 2;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 0));
        EXPECT_CALLS(r.log, "newRb 1 64x32 36 0", "bind", "fbRb 8d40 8d00 8d41 200", "newRb 2 64x32 36 0", "bind", "fbRb 8d40 8d20 8d41 201");
    }
    {  // ambos con GL2 y la extension (f3f): empaquetado
        Rig r;
        r.caps.glMajorVersion = 2;
        r.caps.f3f = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 0));
        CHECK(r.log[0] == "newRb 3 64x32 36 0");
    }
    {  // textura de profundidad (GL3): formato 0xd en 4 y en 5; al liberar se suelta una sola vez
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthTexture, 0));
        EXPECT_CALLS(r.log, "newTex 64x32 d", "bind", "fbTex 8d40 8d00 de1 300 0", "bind", "fbTex 8d40 8d20 de1 300 0");
        r.clear();
        r.fb.free();
        EXPECT_CALLS(r.log, "release tex 300", "delete 1 7");
    }
    {  // textura de profundidad + stencil: la misma textura, sin renderbuffer de stencil
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthTexture | Framebuffer::kStencil, 0));
        CHECK(r.log.size() == 5 && r.log[0] == "newTex 64x32 d");
    }
    {  // textura de profundidad con GL2: se degrada a renderbuffer de profundidad
        Rig r;
        r.caps.glMajorVersion = 2;
        r.caps.f3f = true;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kDepthTexture, 0));
        EXPECT_CALLS(r.log, "newRb 1 64x32 36 0", "bind", "fbRb 8d40 8d00 8d41 200");
    }
    {  // textura de profundidad + multimuestra: mensaje 161 (sin stencil) o 132 (con stencil); el color ya creado se queda
        Rig r;
        prepare(r);
        CHECK(!r.fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kDepthTexture, 2));
        EXPECT_CALLS(r.log, "newRb 0 64x32 2 2", "bind", "fbRb 8d40 8ce0 8d41 200",
                     baseMsg(161, "Multisampling is not compatible with depth texture!"));
        r.clear();
        CHECK(!r.fb.createAttachments(Framebuffer::kDepthTexture | Framebuffer::kStencil, 2));
        EXPECT_CALLS(r.log, "rb destroy 200", baseMsg(132, "Multisampling is not compatible with depth texture!"));
    }
    {  // todo junto, sin errores
        Rig r;
        prepare(r);
        CHECK(r.fb.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kColorAlpha | Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 0));
        EXPECT_CALLS(r.log, "newRb 0 64x32 1 0", "bind", "fbRb 8d40 8ce0 8d41 200", "newRb 3 64x32 36 0", "bind", "fbRb 8d40 8d00 8d41 201", "bind",
                     "fbRb 8d40 8d20 8d41 201");
    }
}

// Sin contexto: la base crea los renderbuffers (los del host) y los adjunta sin GL; nunca empaqueta ni admite multimuestra.
void testCreateWithoutContext() {
    Rig r;
    r.caps.contextKind = 0;
    r.clear();
    Framebuffer base(r.services);
    base.init(16, 16);
    CHECK(base.createAttachments(Framebuffer::kColorRenderbuffer | Framebuffer::kColorFloat | Framebuffer::kDepthTexture | Framebuffer::kStencil, 0));
    EXPECT_CALLS(r.log, "newRb 0 16x16 2 0", "newRb 1 16x16 36 0", "newRb 2 16x16 36 0");
    CHECK(base.attachment(0).renderbuffer != nullptr && base.attachment(4).renderbuffer != nullptr && base.attachment(5).renderbuffer != nullptr);
    r.clear();
    CHECK(!base.createAttachments(Framebuffer::kColorRenderbuffer, 1));
    EXPECT_CALLS(r.log, "rb destroy 200", "rb destroy 201", "rb destroy 202", baseMsg(84, "Trying to create multisample attachments, not supported!"));
    // sin contexto nunca se empaqueta, aunque la bandera de la extension este puesta
    r.caps.f3f = true;
    r.clear();
    CHECK(base.createAttachments(Framebuffer::kDepthRenderbuffer | Framebuffer::kStencil, 0));
    EXPECT_CALLS(r.log, "newRb 1 16x16 36 0", "newRb 2 16x16 36 0");
}

void testCaps() {
    FramebufferCaps c;
    c.glMajorVersion = 2;
    CHECK(!Framebuffer::isDepthTextureSupported(c) && !Framebuffer::isPackedDepthStencilSupported(c) && !Framebuffer::isFloatSupported(c) &&
          !Framebuffer::isMultisampleSupported(c) && !Framebuffer::isMultisampleTextureSupported(c));
    c.f3f = true;
    CHECK(Framebuffer::isPackedDepthStencilSupported(c) && !Framebuffer::isDepthTextureSupported(c));
    c.f73 = true;
    CHECK(Framebuffer::isMultisampleSupported(c) && Framebuffer::isMultisampleTextureSupported(c));
    c.f73 = false;
    c.f8a = true;
    CHECK(Framebuffer::isMultisampleTextureSupported(c) && Framebuffer::isMultisampleSupported(c));
    c.f8a = false;
    c.f5f = true;
    CHECK(Framebuffer::isMultisampleSupported(c) && !Framebuffer::isMultisampleTextureSupported(c));
    c.f5f = false;
    c.fb5 = true;
    CHECK(!Framebuffer::isMultisampleSupported(c));  // fb4 tambien hace falta
    c.fb4 = true;
    CHECK(Framebuffer::isMultisampleSupported(c));
    c.fb5 = c.fb4 = false;
    c.f56 = true;
    CHECK(!Framebuffer::isMultisampleSupported(c));
    c.f55 = true;
    CHECK(Framebuffer::isMultisampleSupported(c));
    FramebufferCaps f;
    f.glMajorVersion = 2;
    f.f69 = true;
    CHECK(!Framebuffer::isFloatSupported(f));  // f69 sin f4a ni GL3
    f.f4a = true;
    CHECK(Framebuffer::isFloatSupported(f));
    FramebufferCaps g;
    g.glMajorVersion = 2;
    g.fbe = true;
    CHECK(!Framebuffer::isFloatSupported(g));  // fbf falso
    g.fbf = true;
    CHECK(Framebuffer::isFloatSupported(g));
    FramebufferCaps v3;
    v3.glMajorVersion = 3;
    CHECK(Framebuffer::isDepthTextureSupported(v3) && Framebuffer::isMultisampleSupported(v3) && !Framebuffer::isFloatSupported(v3));
    v3.fbf = true;
    CHECK(Framebuffer::isFloatSupported(v3));  // GL3 + fbf basta
    // sin contexto: todo false aunque haya banderas
    FramebufferCaps none;
    none.contextKind = 0;
    none.f73 = none.f3f = none.f69 = none.fbf = true;
    CHECK(!Framebuffer::isDepthTextureSupported(none) && !Framebuffer::isPackedDepthStencilSupported(none) && !Framebuffer::isFloatSupported(none) &&
          !Framebuffer::isMultisampleSupported(none) && !Framebuffer::isMultisampleTextureSupported(none));
}


// Pruebas de auditoria. Los valores de tablas GL siguen siendo inferidos.
void testAuditCreateFlagPrecedence() {
    Rig r; prepare(r);
    CHECK(r.fb.createAttachments(0x03, 0));
    EXPECT_CALLS(r.log, "newTex 64x32 2", "bind", "fbTex 8d40 8ce0 de1 300 0");
    r.clear();
    CHECK(!r.fb.createAttachments(0x03, 2));
    EXPECT_CALLS(r.log, "release tex 300", baseMsg(99, "Multisampling is not compatible with colour texture!"));
}
void testAuditNegativeSamples() {
    Rig r; r.caps.glMajorVersion = 2; prepare(r);
    CHECK(r.fb.createAttachments(0x01, -1));
    EXPECT_CALLS(r.log, "newRb 0 64x32 2 -1", "bind", "fbRb 8d40 8ce0 8d41 200");
}
void testAuditSharedBorrowedTexture() {
    Rig r; FakeTex t(64, 32, 1, 77); prepare(r);
    CHECK(r.fb.attachInternal(true, 0, &t, 0, 0, 0));
    CHECK(r.fb.attachInternal(false, 1, &t, 0, 0, 0));
    r.clear(); r.fb.detach(0);
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce0 de1 0 0");
    r.fb.detach(1); // liberar manualmente la referencia ajena antes de destruir t
}
void testAuditAdoptRenderable() {
    Rig r; r.fb.adopt(99); r.clear();
    CHECK(r.fb.isRenderable());
    EXPECT_CALLS(r.log, "bind", "status 8d40");
}
void testAuditDetachMetadata() {
    Rig r; FakeTex t(128, 64, 1, 77); prepare(r); r.caps.f73 = true;
    CHECK(r.fb.attachInternal(true, 0, &t, 0, 1, 3));
    r.clear(); r.fb.detachTexture(0);
    EXPECT_CALLS(r.log, "bind", "fbTex 8d40 8ce0 de1 0 0");
    const auto& a = r.fb.attachment(0);
    CHECK(a.texture == nullptr && !a.owned && a.mipLevel == 1 && a.samples == 3);
}
void testAuditAdoptZeroDraw() {
    Rig r; r.fb.init(16, 16); r.gl.ints[0x8824] = 0; r.clear(); r.fb.adopt(99);
    EXPECT_CALLS(r.log, "delete 1 7", "setCurrent", "get c02", "get 8824");
    CHECK(r.fb.drawBufferCount() == 0);
    for (int i = 0; i < 6; ++i) CHECK(r.fb.drawBuffer(i) == 0);
}
void testAuditAdoptUnsignedDraw() {
    Rig r; r.fb.init(16, 16); r.gl.ints[0x8824] = -1;
    r.gl.ints[0x8825] = 0x8CE1; r.gl.ints[0x882a] = 0x8CE3;
    r.clear(); r.fb.adopt(99);
    EXPECT_CALLS(r.log, "delete 1 7", "setCurrent", "get c02", "get 8824", "get 8825", "get 8826", "get 8827", "get 8828", "get 8829", "get 882a");
    CHECK(r.fb.drawBufferCount() == 6 && r.fb.drawBuffer(0) == 3 && r.fb.drawBuffer(5) == 5);
}

void testAuditNoRendererAtDestruction() {
    Rig r;
    r.host.rendererPresent = false;
    { Framebuffer base(r.services); }
    EXPECT_CALLS(r.log);
    r.host.rendererPresent = true;
    { Framebuffer base(r.services); }
    EXPECT_CALLS(r.log, "destroyed");
}
void testAuditAdoptNoWrites() {
    Rig r;
    r.fb.init(16, 16);
    r.gl.skipMissingWrites = true;
    r.gl.ints[0x8824] = 3;
    r.gl.ints[0x8825] = 0x8CE1;
    r.gl.ints[0x8827] = 0x8CE3;
    r.clear(); r.fb.adopt(99);
    EXPECT_CALLS(r.log, "delete 1 7", "setCurrent", "get c02", "get 8824", "get 8825", "get 8826", "get 8827");
    CHECK(r.fb.readBuffer() == 0 && r.fb.drawBufferCount() == 3);
    CHECK(r.fb.drawBuffer(0) == 3 && r.fb.drawBuffer(1) == 0 && r.fb.drawBuffer(2) == 5);
    r.gl.ints.clear(); r.clear(); r.fb.adopt(100);
    EXPECT_CALLS(r.log, "setCurrent", "get c02", "get 8824");
    CHECK(r.fb.drawBufferCount() == 0);
    for (int i = 0; i < 6; ++i) CHECK(r.fb.drawBuffer(i) == 0);
}
void testAuditFreeIdKeepsAttachments() {
    Rig r; FakeRb rb(r.log, 0, 16, 16, 99);
    r.fb.init(16, 16); CHECK(r.fb.attach(0, &rb));
    r.clear(); r.fb.freeId();
    EXPECT_CALLS(r.log, "delete 1 7");
    CHECK(r.fb.attachment(0).renderbuffer == &rb);
    r.fb.detach(0);
}
void testAuditInitAfterInvalidation() {
    Rig r; r.fb.init(16, 16); r.manager.invalidateAllObjects(); r.clear();
    r.fb.init(8, 8); CHECK(!r.fb.isValid());
    r.fb.freeId(); EXPECT_CALLS(r.log, "gen 1");
}
}  // namespace

int main() {
    testAuditNoRendererAtDestruction();
    testAuditAdoptNoWrites();
    testAuditFreeIdKeepsAttachments();
    testAuditInitAfterInvalidation();
    testAuditCreateFlagPrecedence();
    testAuditNegativeSamples();
    testAuditSharedBorrowedTexture();
    testAuditAdoptRenderable();
    testAuditDetachMetadata();
    testAuditAdoptZeroDraw();
    testAuditAdoptUnsignedDraw();

    testConstructorAndVolatile();
    testInit();
    testGlAttachment();
    testAttachRenderbuffer();
    testAttachNotInited();
    testAttachTexture();
    testMipClamp();
    testMultisample();
    testDetach();
    testReplaceAndSharing();
    testFreeAndDestroy();
    testDestructorOrder();
    testAdopt();
    testIsRenderable();
    testBaseFramebuffer();
    testNewFramebuffer();
    testAttachVariants();
    testCreateFlagValues();
    testCreateColor();
    testCreateMultisample();
    testCreateDepthStencil();
    testCreateWithoutContext();
    testCaps();
    if (failures == 0) std::puts("rr3_framebuffer_tests: OK");
    return failures == 0 ? 0 : 1;
}
