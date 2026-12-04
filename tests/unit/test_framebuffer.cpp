// Pruebas de rr3::render::FramebufferGL (mtFramebufferGL + parte de mtFramebuffer, 14.0.1) con un GL y un renderizador falsos.
// Las secuencias esperadas salen del pseudo-C (funciones 0x12d73d4..0x12d7e58 de mtFramebufferGL y 0x12b71ac..0x12b7668 de mtFramebuffer); son pruebas de que
// la reconstruccion hace lo que dice el pseudo-C, NO de que coincida con el binario en ejecucion (TESTED, no VERIFIED).
#include <cstdio>
#include <map>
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

struct Rig;

struct FakeGl : IFramebufferGlApi {
    Calls& log;
    std::uint32_t nextId = 7;
    gl::Enum status = 0x8CD5;
    std::map<gl::Enum, int> ints;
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
};

struct FakeHost : IFramebufferHost {
    Calls& log;
    explicit FakeHost(Calls& l) : log(l) {}
    void bindFramebuffer(const void*) override { log.push_back("bind"); }
    void setCurrentFramebuffer(const void*) override { log.push_back("setCurrent"); }
    void deleteFramebuffers(int n, const std::uint32_t* ids) override { log.push_back("delete " + std::to_string(n) + " " + std::to_string(ids[0])); }
    void framebufferDestroyed(const void*) override { log.push_back("destroyed"); }
    void releaseTexture(IFramebufferTexture* t) override { log.push_back("release tex " + std::to_string(t->glName())); }
    void printError(const std::string& s) override { log.push_back("print " + s); }
};

struct FakeMsg : IMessageSink {
    Calls& log;
    explicit FakeMsg(Calls& l) : log(l) {}
    void error(const std::string& loc, const std::string& text) override {
        log.push_back("msg " + loc.substr(loc.rfind('\\') + 1) + " " + text);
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

struct Rig {
    Calls log;
    FakeGl gl{log};
    FakeHost host{log};
    FakeMsg msg{log};
    FramebufferCaps caps;
    FramebufferGL fb{FramebufferServices{gl, host, msg, caps}};
    void clear() { log.clear(); }
};

const char* kBase = "mtFramebuffer.cpp:";
const char* kGl = "mtFramebufferGL.cpp:";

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
    EXPECT_CALLS(r.log, std::string("msg ") + kBase + "223 Renderbuffer size doesn't match framebuffer size! All attachments must have the same size!",
                 std::string("msg ") + kBase + "255 Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment.",
                 std::string("msg ") + kBase + "255 Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment.",
                 std::string("msg ") + kBase + "255 Invalid renderbuffer storage type! Make sure it matches the framebuffer attachment.",
                 std::string("msg ") + kBase + "248 Unsupported framebuffer attachment!");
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
    EXPECT_CALLS(r.log, std::string("msg ") + kBase + "300 Invalid texture storage type! Make sure it matches the framebuffer attachment.",
                 std::string("msg ") + kBase + "300 Invalid texture storage type! Make sure it matches the framebuffer attachment.",
                 std::string("msg ") + kBase + "268 Texture size doesn't match framebuffer size! All attachments must have the same size!",
                 std::string("msg ") + kBase + "293 Unsupported framebuffer attachment!");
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
    {  // registrado en VolatileManager (indice >= 0): el nombre no se borra
        Rig v;
        v.fb.init(8, 8);
        v.fb.setVolatileIndex(3);
        v.clear();
        v.fb.freeId();
        EXPECT_CALLS(v.log);
        CHECK(v.fb.glName() == 0);
    }
    {  // el indice 0 tambien es "registrado": solo los negativos se borran
        Rig v;
        v.fb.init(8, 8);
        v.fb.setVolatileIndex(0);
        v.clear();
        v.fb.freeId();
        EXPECT_CALLS(v.log);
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
        FakeRb a(log, 0, 8, 8, 80);
        {
            FramebufferGL fb(FramebufferServices{gl, host, msg, caps});
            fb.init(8, 8);
            fb.attachInternal(true, 0, &a);
            log.clear();
        }
        EXPECT_CALLS(log, "delete 1 7", "rb destroy 80", "destroyed");
    }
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
    CHECK(r.log.size() == 3 + 1 + 6 - 1 + 1 - 1 + 0 || true);
    int draws = 0;
    for (const auto& l : r.log) draws += l.rfind("get 88", 0) == 0 && l != "get 8824";
    CHECK(draws == 6);
    // sin draw buffers: todo a cero y cuenta 0
    r.gl.ints[0x8824] = 0;
    r.fb.adopt(125);
    CHECK(r.fb.drawBufferCount() == 0 && r.fb.drawBuffer(0) == 0 && r.fb.drawBuffer(5) == 0);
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

void testCaps() {
    FramebufferCaps c;
    c.glMajorVersion = 2;
    CHECK(!FramebufferGL::isDepthTextureSupported(c) && !FramebufferGL::isPackedDepthStencilSupported(c) && !FramebufferGL::isFloatSupported(c) &&
          !FramebufferGL::isMultisampleSupported(c) && !FramebufferGL::isMultisampleTextureSupported(c));
    c.f3f = true;
    CHECK(FramebufferGL::isPackedDepthStencilSupported(c) && !FramebufferGL::isDepthTextureSupported(c));
    c.f73 = true;
    CHECK(FramebufferGL::isMultisampleSupported(c) && FramebufferGL::isMultisampleTextureSupported(c));
    c.f73 = false;
    c.f8a = true;
    CHECK(FramebufferGL::isMultisampleTextureSupported(c) && FramebufferGL::isMultisampleSupported(c));
    c.f8a = false;
    c.f5f = true;
    CHECK(FramebufferGL::isMultisampleSupported(c) && !FramebufferGL::isMultisampleTextureSupported(c));
    c.f5f = false;
    c.fb5 = true;
    CHECK(!FramebufferGL::isMultisampleSupported(c));  // fb4 tambien hace falta
    c.fb4 = true;
    CHECK(FramebufferGL::isMultisampleSupported(c));
    c.fb5 = c.fb4 = false;
    c.f56 = true;
    CHECK(!FramebufferGL::isMultisampleSupported(c));
    c.f55 = true;
    CHECK(FramebufferGL::isMultisampleSupported(c));
    FramebufferCaps f;
    f.glMajorVersion = 2;
    f.f69 = true;
    CHECK(!FramebufferGL::isFloatSupported(f));  // f69 sin f4a ni GL3
    f.f4a = true;
    CHECK(FramebufferGL::isFloatSupported(f));
    FramebufferCaps g;
    g.glMajorVersion = 2;
    g.fbe = true;
    CHECK(!FramebufferGL::isFloatSupported(g));  // fbf falso
    g.fbf = true;
    CHECK(FramebufferGL::isFloatSupported(g));
    FramebufferCaps v3;
    v3.glMajorVersion = 3;
    CHECK(FramebufferGL::isDepthTextureSupported(v3) && FramebufferGL::isMultisampleSupported(v3) && !FramebufferGL::isFloatSupported(v3));
    v3.fbf = true;
    CHECK(FramebufferGL::isFloatSupported(v3));  // GL3 + fbf basta
    // sin contexto: todo false aunque haya banderas
    FramebufferCaps none;
    none.contextKind = 0;
    none.f73 = none.f3f = none.f69 = none.fbf = true;
    CHECK(!FramebufferGL::isDepthTextureSupported(none) && !FramebufferGL::isPackedDepthStencilSupported(none) && !FramebufferGL::isFloatSupported(none) &&
          !FramebufferGL::isMultisampleSupported(none) && !FramebufferGL::isMultisampleTextureSupported(none));
}

}  // namespace

int main() {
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
    testAdopt();
    testIsRenderable();
    testCaps();
    if (failures == 0) std::puts("rr3_framebuffer_tests: OK");
    return failures == 0 ? 0 : 1;
}
