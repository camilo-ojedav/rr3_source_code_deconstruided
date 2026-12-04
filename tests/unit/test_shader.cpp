// Pruebas unitarias de rr3::render::ShaderGL (reconstruccion parcial de mtShaderGL, 14.0.1).
//
// Las secuencias esperadas salen del pseudo-C de Ghidra de mtShaderGL (0x1385324..0x1387268). Prueban que la reconstruccion
// hace lo que dice el pseudo-C, NO que coincida con el binario en ejecucion (estado TESTED, no VERIFIED).
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "rr3/render/ShaderGL.hpp"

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

void expectCalls(const char* what, const Calls& got, const Calls& want, int line) {
    if (got == want) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s (linea %d): secuencia distinta\n  obtenida:\n", what, line);
    for (const auto& c : got) std::fprintf(stderr, "    %s\n", c.c_str());
    std::fprintf(stderr, "  esperada:\n");
    for (const auto& c : want) std::fprintf(stderr, "    %s\n", c.c_str());
}
#define EXPECT_CALLS(got, ...) expectCalls(#got, got, Calls{__VA_ARGS__}, __LINE__)

std::string n(unsigned v) { return std::to_string(v); }

struct Rig;

struct FakeGl : IShaderGlApi {
    Calls& log;
    std::uint32_t nextName = 10;
    std::map<std::uint32_t, int> compileStatus;  // por nombre de shader; por defecto 1
    std::vector<int> compileResults;             // si no esta vacio, se consumen en orden en vez de compileStatus
    int linkStatus = 1;
    int infoLogLength = 0;
    int programBinaryLength = 0;
    int formats = 1;
    int binaryLinkStatus = 1;
    std::vector<gl::Enum> errors;  // cola de glGetError (vacia = sin error)
    std::uint32_t binaryFormat = 0x8e00;
    std::vector<std::uint8_t> binaryData;
    explicit FakeGl(Calls& l) : log(l) {}

    std::uint32_t createShader(gl::Enum type) override { log.push_back("createShader " + n(type)); return nextName++; }
    void shaderSource(std::uint32_t s, const char* src) override { log.push_back("shaderSource " + n(s) + " " + src); }
    void compileShader(std::uint32_t s) override { log.push_back("compileShader " + n(s)); }
    void getShaderiv(std::uint32_t s, gl::Enum p, int* out) override {
        log.push_back("getShaderiv " + n(s) + " " + n(p));
        if (p == gl::kCompileStatus) {
            if (!compileResults.empty()) { *out = compileResults.front(); compileResults.erase(compileResults.begin()); }
            else { auto it = compileStatus.find(s); *out = it == compileStatus.end() ? 1 : it->second; }
        } else {
            *out = infoLogLength;
        }
    }
    std::string getShaderInfoLog(std::uint32_t s, int len) override { log.push_back("getShaderInfoLog " + n(s) + " " + n(len)); return "LOG"; }
    void deleteShader(std::uint32_t s) override { log.push_back("deleteShader " + n(s)); }
    std::uint32_t createProgram() override { log.push_back("createProgram"); return nextName++; }
    void programParameteri(std::uint32_t p, gl::Enum pn, int v) override { log.push_back("programParameteri " + n(p) + " " + n(pn) + " " + n(v)); }
    void attachShader(std::uint32_t p, std::uint32_t s) override { log.push_back("attachShader " + n(p) + " " + n(s)); }
    void linkProgram(std::uint32_t p) override { log.push_back("linkProgram " + n(p)); }
    void getProgramiv(std::uint32_t p, gl::Enum pn, int* out) override {
        log.push_back("getProgramiv " + n(p) + " " + n(pn));
        if (pn == gl::kLinkStatus) *out = binaryLoad ? binaryLinkStatus : linkStatus;
        else if (pn == gl::kProgramBinaryLength) *out = programBinaryLength;
        else *out = infoLogLength;
    }
    std::string getProgramInfoLog(std::uint32_t p, int len) override { log.push_back("getProgramInfoLog " + n(p) + " " + n(len)); return "PLOG"; }
    void deleteProgram(std::uint32_t p) override { log.push_back("deleteProgram " + n(p)); }
    gl::Enum getError() override {
        log.push_back("getError");
        if (errors.empty()) return gl::kNoError;
        const gl::Enum e = errors.front();
        errors.erase(errors.begin());
        return e;
    }
    void getIntegerv(gl::Enum pn, int* out) override { log.push_back("getIntegerv " + n(pn)); *out = formats; }
    void programBinary(bool core, std::uint32_t p, std::uint32_t fmt, const void*, int len) override {
        log.push_back(std::string("programBinary") + (core ? "" : "OES") + " " + n(p) + " " + n(fmt) + " " + n(static_cast<unsigned>(len)));
        binaryLoad = true;
    }
    void getProgramBinary(bool core, std::uint32_t p, int size, int* length, std::uint32_t* fmt, void* buf) override {
        log.push_back(std::string("getProgramBinary") + (core ? "" : "OES") + " " + n(p) + " " + n(static_cast<unsigned>(size)));
        *length = static_cast<int>(binaryData.size());
        *fmt = binaryFormat;
        for (std::size_t i = 0; i < binaryData.size(); ++i) static_cast<std::uint8_t*>(buf)[i] = binaryData[i];
    }
    bool binaryLoad = false;
};

struct FakeLog : IShaderLog {
    Calls& log;
    explicit FakeLog(Calls& l) : log(l) {}
    void error(const std::string& t) override { log.push_back("E:" + t); }
    void warning(const std::string& t) override { log.push_back("W:" + t); }
};

struct FakeGate : ICompileInfoGate {
    Calls& log;
    bool blockedError = false, blockedWarning = false;
    explicit FakeGate(Calls& l) : log(l) {}
    bool isBlocked(bool e) override { log.push_back(std::string("isBlocked ") + (e ? "1" : "0")); return e ? blockedError : blockedWarning; }
    void add(bool e) override { log.push_back(std::string("addInfo ") + (e ? "1" : "0")); }
};

struct FakeMessages : IMessageSink {
    Calls& log;
    explicit FakeMessages(Calls& l) : log(l) {}
    void error(const std::string& loc, const std::string& text) override { log.push_back("msg " + loc.substr(loc.rfind(':') + 1) + " " + text); }
};

struct FakeStore : IBinaryCacheStore {
    Calls& log;
    std::map<std::string, std::vector<std::uint8_t>> files;
    bool listOk = true;
    bool writeOk = true;
    explicit FakeStore(Calls& l) : log(l) {}
    void prepareDirectory() override { log.push_back("prepareDirectory"); }
    bool exists(const std::string& k) override { log.push_back("exists " + k); return files.count(k) != 0; }
    std::optional<std::vector<std::uint8_t>> read(const std::string& k) override {
        log.push_back("read " + k);
        auto it = files.find(k);
        if (it == files.end()) return std::nullopt;
        return it->second;
    }
    bool write(const std::string& k, const std::uint8_t* d, std::size_t sz) override {
        log.push_back("write " + k + " " + n(static_cast<unsigned>(sz)));
        if (writeOk) files[k].assign(d, d + sz);
        return writeOk;
    }
    bool listKeys(std::vector<std::string>& keys) override {
        if (!listOk) return false;
        for (auto& f : files) keys.push_back(f.first);
        return true;
    }
    void remove(const std::string& k) override { log.push_back("remove " + k); files.erase(k); }
};

struct FakeHasher : IHasher {
    std::string md5Hex(std::string_view a, std::string_view b) override { return std::string(a) + "|" + std::string(b); }
};

struct FakeHooks : IShaderHooks {
    Calls& log;
    explicit FakeHooks(Calls& l) : log(l) {}
    void flipPrecision(std::string& s) override { log.push_back("flipPrecision"); s += "#flipped"; }
    int attributeLayoutIndex(std::uint32_t p, int v) override { log.push_back("layout " + n(p) + " " + n(static_cast<unsigned>(v))); return 7; }
    void resetVariation(int v, int layout) override { log.push_back("resetVariation " + n(static_cast<unsigned>(v)) + " " + n(static_cast<unsigned>(layout))); }
};

struct Rig {
    Calls log;
    FakeGl gl{log};
    FakeLog logger{log};
    FakeGate gate{log};
    FakeMessages msg{log};
    FakeStore store{log};
    FakeHasher hasher;
    FakeHooks hooks{log};
    ShaderCaps caps;
    ShaderGlobals globals;
    ShaderGL shader{ShaderServices{gl, logger, gate, msg, store, hasher, hooks, caps, globals}, "vs.glsl", "ps.glsl"};
};

const char* kDashes = "E:-----------------------------------------\n";

void testPrintSource() {
    Rig r;
    printSourceWithLineNumbers(r.logger, "a\nb", true);
    EXPECT_CALLS(r.log, "E:1: a\n", "E:2: b\n");
    r.log.clear();
    printSourceWithLineNumbers(r.logger, "a\nb\n", false);
    EXPECT_CALLS(r.log, "W:1: a\n", "W:2: b\n", "W:3: \n");  // fuente que acaba en '\n': linea final vacia (eofbit)
    r.log.clear();
    printSourceWithLineNumbers(r.logger, "", true);
    EXPECT_CALLS(r.log, "E:1: \n");
}

void testCompileOk() {
    Rig r;
    CHECK(r.shader.compileShader(gl::kVertexShader, "SRC") == 10);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 SRC", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716");
}

void testCompileOkWithWarnings() {
    Rig r;
    r.gl.infoLogLength = 5;
    CHECK(r.shader.compileShader(gl::kFragmentShader, "L1\nL2") == 10);
    EXPECT_CALLS(r.log, "createShader 35632", "shaderSource 10 L1\nL2", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 0", "W:-----------------------------------------\n", "W:1: L1\n", "W:2: L2\n",
                 "W:-----------------------------------------\n", "getShaderInfoLog 10 5", "W:Shader vs.glsl  ps.glsl compile info:\nLOG\n",
                 "addInfo 0");
}

void testInfoLogLengthOneIsEmpty() {
    Rig r;
    r.gl.infoLogLength = 1;  // solo el terminador: se trata como sin registro (umbral < 2) y no cuenta
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 10);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716");
}

void testCompileZeroHandle() {
    Rig r;
    r.gl.nextName = 0;  // createShader devuelve 0 (nextName++ devuelve 0 la primera vez)
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    EXPECT_CALLS(r.log, "createShader 35633");
}

void testCompileFailNoLog() {
    Rig r;
    r.gl.compileStatus[10] = 0;
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 1", "E:Shader vs.glsl / ps.glsl failed to compile: no log exists.", "addInfo 1", "deleteShader 10");
}

void testCompileFailWithLogBlocked() {
    Rig r;
    r.gl.compileStatus[10] = 0;
    r.gl.infoLogLength = 9;
    r.gate.blockedError = true;
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 1", "addInfo 1", "deleteShader 10");
}

void testCompileFailWithLog() {
    Rig r;
    r.gl.compileStatus[10] = 0;
    r.gl.infoLogLength = 9;
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 1", kDashes, "E:1: S\n", kDashes, "getShaderInfoLog 10 9", "E:Shader vs.glsl  ps.glsl compile info:\nLOG\n",
                 "addInfo 1", "deleteShader 10");
}

void testTegraRetrySucceeds() {
    Rig r;
    r.globals.tegraWorkaround = true;
    r.gl.compileResults = {0, 1};  // falla, y el reintento con precision invertida funciona
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 10);
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 1", "E:Shader vs.glsl / ps.glsl failed to compile: no log exists.", "addInfo 1",
                 "W:Failed loading shader on Tegra GPU, trying again with flipped precision...", "flipPrecision",
                 "shaderSource 10 S#flipped", "compileShader 10", "getShaderiv 10 35713");
}

void testTegraRetryFailsTwice() {
    Rig r;
    r.globals.tegraWorkaround = true;
    r.gl.compileResults = {0, 0};
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    // Segunda vuelta: vuelve a leer el registro y a imprimir, y no hay un tercer intento; despues borra el shader.
    EXPECT_CALLS(r.log, "createShader 35633", "shaderSource 10 S", "compileShader 10", "getShaderiv 10 35713", "getShaderiv 10 35716",
                 "isBlocked 1", "E:Shader vs.glsl / ps.glsl failed to compile: no log exists.", "addInfo 1",
                 "W:Failed loading shader on Tegra GPU, trying again with flipped precision...", "flipPrecision",
                 "shaderSource 10 S#flipped", "compileShader 10", "getShaderiv 10 35713",
                 "getShaderiv 10 35716", "isBlocked 1", "E:Shader vs.glsl / ps.glsl failed to compile: no log exists.", "addInfo 1",
                 "deleteShader 10");
}

void testTegraRetryRequiresExactlyOne() {
    Rig r;
    r.globals.tegraWorkaround = true;
    r.gl.compileResults = {0, 2, 0};  // el reintento da 2 (no 1): el original no lo acepta
    CHECK(r.shader.compileShader(gl::kVertexShader, "S") == 0);
    CHECK(r.log.back() == "deleteShader 10");
}

void testLoadProgramOk() {
    Rig r;
    CHECK(r.shader.loadProgram(3, 4, "V", "F") == 10);
    // initCache en frio: prepareDirectory + (major > 2) getError/getIntegerv(0x87fe)/getError; cacheSupported=true => hint de binario
    EXPECT_CALLS(r.log, "createProgram", "prepareDirectory", "getError", "getIntegerv 34814", "getError", "attachShader 10 3",
                 "attachShader 10 4", "linkProgram 10", "getProgramiv 10 35714");
    r.log.clear();
    r.caps.hasProgramParameteri = true;
    r.globals.cacheSupported = true;
    CHECK(r.shader.loadProgram(3, 4, "V", "F") == 11);
    EXPECT_CALLS(r.log, "createProgram", "programParameteri 11 33367 1", "attachShader 11 3", "attachShader 11 4", "linkProgram 11",
                 "getProgramiv 11 35714");
}

void testLoadProgramLinkFails() {
    Rig r;
    r.globals.cacheInitialised = true;  // sin cache: no hay hint
    r.gl.linkStatus = 0;
    r.gl.infoLogLength = 6;
    CHECK(r.shader.loadProgram(3, 4, "V", "F") == 0);
    EXPECT_CALLS(r.log, "createProgram", "attachShader 10 3", "attachShader 10 4", "linkProgram 10", "getProgramiv 10 35714",
                 "getProgramiv 10 35716", "isBlocked 1", kDashes, "E:1: V\n", kDashes, "E:1: F\n", kDashes, "E:Program linking failed:",
                 "getProgramInfoLog 10 6", "E:PLOG", "addInfo 1", "deleteProgram 10");
    r.log.clear();
    r.gl.infoLogLength = 1;  // < 2: " no log exists.\n"
    r.gl.nextName = 20;
    CHECK(r.shader.loadProgram(3, 4, "V", "F") == 0);
    CHECK(r.log[12] == "E:Program linking failed:");
    CHECK(r.log[13] == "E: no log exists.\n");
}

void testInitCache() {
    {
        Rig r;
        CHECK(r.shader.initCache());
        CHECK(r.shader.initCache());  // segunda llamada: no vuelve a consultar
        EXPECT_CALLS(r.log, "prepareDirectory", "getError", "getIntegerv 34814", "getError");
    }
    {
        Rig r;
        r.caps.deviceField4fc = 1;
        r.caps.deviceField500 = 1000;
        CHECK(!r.shader.initCache());  // perfil de dispositivo sin cache
        EXPECT_CALLS(r.log, "prepareDirectory");
    }
    {
        Rig r;
        r.caps.glMajorVersion = 2;  // GL ES 2 sin los indicadores: no se consulta
        CHECK(!r.shader.initCache());
        EXPECT_CALLS(r.log, "prepareDirectory");
        r.caps.flagBd = true;
        Rig r2;
        r2.caps.glMajorVersion = 2;
        r2.caps.flagBd = true;
        CHECK(r2.shader.initCache());
    }
    {
        Rig r;
        r.gl.errors = {gl::kNoError, 0x502};  // error tras getIntegerv: no se admite
        CHECK(!r.shader.initCache());
        Rig r2;
        r2.gl.formats = 0;
        CHECK(!r2.shader.initCache());
    }
}

void testMd5Order() {
    Rig r;
    CHECK(r.shader.getSourceMd5("VERT", "FRAG") == "VERT|FRAG");
}

void testLoadCachedBinary() {
    Rig r;
    r.globals.cacheInitialised = true;
    r.globals.cacheSupported = true;
    CHECK(r.shader.loadCachedBinary("k") == 0);  // no existe, pero la clave queda marcada como usada
    CHECK(r.globals.usedKeys.count("k") == 1);
    EXPECT_CALLS(r.log, "exists k");
    r.log.clear();

    r.store.files["k"] = {1, 2, 3, 4};  // 4 bytes: demasiado corto (hace falta > 4)
    CHECK(r.shader.loadCachedBinary("k") == 0);
    EXPECT_CALLS(r.log, "exists k", "read k");
    r.log.clear();

    r.store.files["k"] = {0x00, 0x8e, 0, 0, 9, 9, 9};  // formato 0x8e00 + 3 bytes
    r.caps.glMajorVersion = 3;
    r.caps.hasProgramBinaryCore = true;
    CHECK(r.shader.loadCachedBinary("k") == 10);
    EXPECT_CALLS(r.log, "exists k", "read k", "getError", "createProgram", "programBinary 10 36352 3", "getError", "getProgramiv 10 35714");
}

void testLoadCachedBinaryLinkFailAndOes() {
    Rig r;
    r.globals.cacheInitialised = true;
    r.globals.cacheSupported = true;
    r.store.files["k"] = {0, 0, 0, 0, 5};
    r.gl.binaryLinkStatus = 0;
    r.caps.glMajorVersion = 2;  // major < 3 y flagBd == false => variante OES
    r.caps.hasProgramBinaryOes = true;
    CHECK(r.shader.loadCachedBinary("k") == 0);
    EXPECT_CALLS(r.log, "exists k", "read k", "getError", "createProgram", "programBinaryOES 10 0 1", "getError", "getProgramiv 10 35714",
                 "deleteProgram 10");
}

void testLoadCachedBinaryErrorKeepsProgram() {
    Rig r;
    r.globals.cacheInitialised = true;
    r.globals.cacheSupported = true;
    r.store.files["k"] = {0, 0, 0, 0, 5};
    r.caps.hasProgramBinaryCore = true;
    r.gl.errors = {gl::kNoError, 0x500};  // el segundo glGetError (tras glProgramBinary) falla
    CHECK(r.shader.loadCachedBinary("k") == 10);  // rareza: se devuelve el programa sin comprobar el enlace ni borrarlo
    CHECK(r.log.back() == "getError");
}

void testStoreCachedBinary() {
    Rig r;
    r.globals.cacheInitialised = true;
    r.globals.cacheSupported = true;
    r.caps.hasProgramBinaryCore = true;
    r.gl.programBinaryLength = 3;
    r.gl.binaryData = {7, 8, 9};
    r.gl.binaryFormat = 0x01020304;
    CHECK(r.shader.storeCachedBinary("k", 5));
    EXPECT_CALLS(r.log, "getError", "getProgramiv 5 34625", "getError", "getProgramBinary 5 3", "getError", "write k 7");
    const std::vector<std::uint8_t> want{4, 3, 2, 1, 7, 8, 9};
    CHECK(r.store.files["k"] == want);

    r.log.clear();
    r.gl.programBinaryLength = 0;  // sin binario: no se escribe nada
    CHECK(!r.shader.storeCachedBinary("k2", 5));
    EXPECT_CALLS(r.log, "getError", "getProgramiv 5 34625", "getError");

    r.log.clear();
    r.gl.programBinaryLength = 3;
    r.store.writeOk = false;
    CHECK(!r.shader.storeCachedBinary("k3", 5));
}

void testCleanup() {
    Rig r;
    r.store.files = {{"a", {}}, {"b", {}}, {"c", {}}};
    r.globals.usedKeys = {"b"};
    r.shader.cleanupBinaryCache();
    EXPECT_CALLS(r.log, "remove a", "remove c");
    r.log.clear();
    r.store.files = {{"a", {}}};
    r.store.listOk = false;
    r.shader.cleanupBinaryCache();
    EXPECT_CALLS(r.log);
}

void testLoadProgramFromSrcNoCache() {
    Rig r;
    r.caps.glMajorVersion = 2;  // sin cache
    CHECK(r.shader.loadProgramFromSrc("V", "F", 3) == 12);
    EXPECT_CALLS(r.log, "prepareDirectory", "createShader 35633", "shaderSource 10 V", "compileShader 10", "getShaderiv 10 35713",
                 "getShaderiv 10 35716", "createShader 35632", "shaderSource 11 F", "compileShader 11", "getShaderiv 11 35713",
                 "getShaderiv 11 35716", "createProgram", "attachShader 12 10", "attachShader 12 11", "linkProgram 12",
                 "getProgramiv 12 35714", "deleteShader 10", "deleteShader 11", "layout 12 3", "resetVariation 3 7");
}

void testLoadProgramFromSrcStoresAndHitsCache() {
    Rig r;
    r.caps.hasProgramParameteri = true;
    r.caps.hasProgramBinaryCore = true;
    r.gl.programBinaryLength = 2;
    r.gl.binaryData = {1, 2};
    CHECK(r.shader.loadProgramFromSrc("V", "F", 1) == 12);
    CHECK(r.store.files.count("V|F") == 1);  // la clave es md5(vertice || fragmento)
    CHECK(r.globals.usedKeys.count("V|F") == 1);
    CHECK(r.log.back() == "resetVariation 1 7");

    r.log.clear();
    r.gl.binaryLoad = false;
    CHECK(r.shader.loadProgramFromSrc("V", "F", 1) != 0);  // segunda vez: sale de la cache y no compila
    for (const auto& c : r.log) CHECK(c.rfind("createShader", 0) != 0);
    CHECK(r.log.back() == "resetVariation 1 7");
}

void testLoadProgramFromSrcFailures() {
    {
        Rig r;
        r.caps.glMajorVersion = 2;
        r.gl.compileStatus[10] = 0;
        CHECK(r.shader.loadProgramFromSrc("V", "F", 0) == 0);
        bool found = false;
        for (const auto& c : r.log) found = found || c == "msg 767 Failed to load vertex shader!";
        CHECK(found);
        CHECK(r.log.back() != "resetVariation 0 7");  // no se prepara la variacion si falta un shader
    }
    {
        Rig r;
        r.caps.glMajorVersion = 2;
        r.gl.compileStatus[11] = 0;
        CHECK(r.shader.loadProgramFromSrc("V", "F", 0) == 0);
        CHECK(r.log.back() == "deleteShader 10");  // se libera el shader de vertices
        bool found = false;
        for (const auto& c : r.log) found = found || c == "msg 775 Failed to load fragment shader!";
        CHECK(found);
    }
    {
        Rig r;
        r.caps.glMajorVersion = 2;
        r.gl.linkStatus = 0;
        CHECK(r.shader.loadProgramFromSrc("V", "F", 4) == 0);
        bool found = false;
        for (const auto& c : r.log) found = found || c == "msg 784 Failed to link shading program!";
        CHECK(found);
        // rareza: aun con fallo de enlace se borran los shaders y se llama a la variacion con el programa 0
        CHECK(r.log[r.log.size() - 4] == "deleteShader 10");
        CHECK(r.log.back() == "resetVariation 4 7");
    }
}

}  // namespace

int main() {
    testPrintSource();
    testCompileOk();
    testCompileOkWithWarnings();
    testInfoLogLengthOneIsEmpty();
    testCompileZeroHandle();
    testCompileFailNoLog();
    testCompileFailWithLogBlocked();
    testCompileFailWithLog();
    testTegraRetrySucceeds();
    testTegraRetryFailsTwice();
    testTegraRetryRequiresExactlyOne();
    testLoadProgramOk();
    testLoadProgramLinkFails();
    testInitCache();
    testMd5Order();
    testLoadCachedBinary();
    testLoadCachedBinaryLinkFailAndOes();
    testLoadCachedBinaryErrorKeepsProgram();
    testStoreCachedBinary();
    testCleanup();
    testLoadProgramFromSrcNoCache();
    testLoadProgramFromSrcStoresAndHitsCache();
    testLoadProgramFromSrcFailures();
    if (failures == 0) std::printf("rr3_shader_tests: OK\n");
    return failures == 0 ? 0 : 1;
}
