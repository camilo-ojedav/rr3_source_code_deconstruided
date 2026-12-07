// Pruebas unitarias de rr3::render::ShaderGL (reconstruccion de mtShaderGL y de sus variaciones, 14.0.1).
//
// Las secuencias esperadas salen del pseudo-C de Ghidra de mtShaderGL (0x1384134..0x1387444, 0x1388144..0x13890ac) y de mtShader
// (0x12c3570..0x12c377c). Prueban que la reconstruccion hace lo que dice el pseudo-C, NO que coincida con el binario en ejecucion
// (estado TESTED, no VERIFIED).
#include <cstdio>
#include <map>
#include <memory>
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

// Caja de uniformes falsa: al destruirse anota el programa y cuantos objetos quedan en el gestor volatil (para comprobar el orden de destruccion).
struct FakeUniforms : IShaderUniformCache {
    Calls& log;
    std::uint32_t program;
    VolatileManager* vm;
    FakeUniforms(Calls& l, std::uint32_t p, VolatileManager* m) : log(l), program(p), vm(m) {}
    ~FakeUniforms() override { log.push_back("uniforms gone " + n(program) + " objects=" + n(vm ? vm->objectCount() : 0)); }
};

struct FakeHooks : IShaderHooks {
    Calls& log;
    VolatileManager* vm = nullptr;
    bool failUniforms = false;
    explicit FakeHooks(Calls& l) : log(l) {}
    void flipPrecision(std::string& s) override { log.push_back("flipPrecision"); s += "#flipped"; }
    int attributeLayoutIndex(std::uint32_t p, int v) override { log.push_back("layout " + n(p) + " " + n(static_cast<unsigned>(v))); return 7; }
    std::unique_ptr<IShaderUniformCache> createUniformCache(std::uint32_t p) override {
        log.push_back("uniforms " + n(p));
        if (failUniforms) return nullptr;
        return std::make_unique<FakeUniforms>(log, p, vm);
    }
};

// Gestor de shaders falso para las variaciones: archivos en memoria, includes que anaden " lowp" (para ver el orden con la precision) y
// defines de features "#define F<id>".
struct FakeSources : IShaderSourceProvider {
    Calls& log;
    std::map<std::string, std::string> files{{"vs.glsl", "VS"}, {"ps.glsl", "PS"}};
    FeatureSet supported;
    bool forceHigh = false;
    explicit FakeSources(Calls& l) : log(l) { supported.words.fill(0xffffffffu); }
    bool loadSource(const std::string& name, std::string& out) override {
        log.push_back("load " + name);
        const auto it = files.find(name);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    }
    void expandIncludes(std::string& s) override { s += " lowp"; }
    const FeatureSet& supportedFeatures() const override { return supported; }
    void writeFeatureDefines(const FeatureSet& key, std::string& out) const override {
        for (std::uint32_t id = 0; id < 256; ++id) {
            if (hasFeature(key, id)) out += "#define F" + n(id) + "\n";
        }
    }
    bool forceHighPrecision() const override { return forceHigh; }
};

struct FakeHandler : VolatileHandler {
    int calls = 0;
    void handleVolatile() override { ++calls; }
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
    VolatileManager vm;
    FakeSources sources{log};
    FakeHandler handler;
    ShaderServices services{gl, logger, gate, msg, store, hasher, hooks, caps, globals};
    ShaderVariationServices variationServices{vm, sources};
    ShaderGL shader{services, variationServices, &handler, "vs.glsl", "ps.glsl"};
    Rig() { hooks.vm = &vm; }
};

FeatureSet setOf(std::initializer_list<std::uint32_t> ids, std::uint32_t header = 0) {
    FeatureSet f;
    f.header = header;
    for (auto id : ids) f.words[id / 32] |= 1u << (id & 31);
    return f;
}

// Primer texto pasado a glShaderSource para ese nombre de shader ("" si no hay).
std::string sourceOf(const Calls& log, std::uint32_t shader) {
    const std::string prefix = "shaderSource " + n(shader) + " ";
    for (const auto& c : log) {
        if (c.rfind(prefix, 0) == 0) return c.substr(prefix.size());
    }
    return "";
}

int countOf(const Calls& log, const std::string& entry) {
    int count = 0;
    for (const auto& c : log) count += c == entry ? 1 : 0;
    return count;
}

int indexOf(const Calls& log, const std::string& entry) {
    for (std::size_t i = 0; i < log.size(); ++i) {
        if (log[i] == entry) return static_cast<int>(i);
    }
    return -1;
}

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
                 "getProgramiv 12 35714", "deleteShader 10", "deleteShader 11", "layout 12 3");  // sin variacion 3: solo se consulta el layout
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
    CHECK(r.log.back() == "layout 12 1");

    r.log.clear();
    r.gl.binaryLoad = false;
    CHECK(r.shader.loadProgramFromSrc("V", "F", 1) == 13);  // segunda vez: sale de la cache y no compila
    for (const auto& c : r.log) CHECK(c.rfind("createShader", 0) != 0);
    CHECK(r.log.back() == "layout 13 1");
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
        for (const auto& c : r.log) CHECK(c.rfind("layout", 0) != 0);  // no se prepara la variacion si falta un shader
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
        // rareza: aun con fallo de enlace se borran los shaders y se prepara la variacion con el programa 0
        CHECK(r.log[r.log.size() - 3] == "deleteShader 10");
        CHECK(r.log.back() == "layout 0 4");
    }
}

// --- constructor, variaciones y defines -----------------------------------------------------------------------------------------

void testConstructor() {
    Rig r;
    CHECK(r.vm.objectCount() == 1);  // el objeto volatil del shader (+0xf8)
    CHECK(r.shader.volatileObject().handler() == &r.handler);
    CHECK(r.shader.volatileObject().isValid());
    CHECK(r.shader.vertexName() == "vs.glsl" && r.shader.fragmentName() == "ps.glsl");
    CHECK(r.shader.variationCount() == 0 && r.shader.variationIndexSize() == 0);
    CHECK(r.shader.variation(0) == nullptr);
    {
        ShaderGL other(r.services, r.variationServices, nullptr, "a", "b");  // 0x13842b0: handler nulo
        CHECK(r.vm.objectCount() == 2);
        CHECK(other.volatileObject().handler() == nullptr);
    }
    CHECK(r.vm.objectCount() == 1);
    CHECK(r.log.empty());  // construir no toca GL ni lee archivos
}

void testVariationKey() {
    const FeatureSet all = setOf({1, 2, 3, 40});
    const FeatureSet supported = setOf({1, 3, 5, 40});
    const FeatureSet key = ShaderGL::variationKey(setOf({1, 2, 40, 70}, 9), all, supported);
    CHECK(key == setOf({1, 40}, 9));  // pedidas & shader & soportadas, cabecera la pedida
    // bit 30 de la ultima palabra (feature 254): camino normal
    FeatureSet near = setOf({254}, 3);
    CHECK(ShaderGL::variationKey(near, setOf({254}), setOf({254})) == setOf({254}, 3));
    // bit 31 de la ultima palabra (feature 0xff): clave fija, cabecera 0, aunque haya otras features
    const FeatureSet unknown = ShaderGL::variationKey(setOf({1, 0xff}, 7), all, supported);
    FeatureSet want;
    want.words[7] = 0x80000000u;
    CHECK(unknown == want);
    // el orden del indice solo mira las palabras
    FeatureWordsLess less;
    CHECK(!less(setOf({1}, 1), setOf({1}, 2)) && !less(setOf({1}, 2), setOf({1}, 1)));
    CHECK(less(setOf({1}), setOf({2})) && less(setOf({33}), setOf({0, 33})) && less(setOf({33}), setOf({0})));  // manda la palabra 0
}

const std::string kCommon2 =  // defines comunes con GL 2 y todo apagado + ENABLE_SHADER_FEATURES
    "#define ANDROID\n\n// Mipmapping stuff\n#define texture2DWithBias( X, Y ) texture2D( X, Y )\n#define ENABLE_SHADER_FEATURES\n";

void testCreateVariations() {
    Rig r;
    r.caps.glMajorVersion = 2;  // sin cache de binarios
    r.sources.files["ps.glsl"] = "PS discard;";
    r.shader.setFeatures(setOf({1, 2, 3}));
    r.sources.supported = setOf({1, 3, 5});
    const int first = r.shader.createVariations({setOf({1, 2}), setOf({3}, 9), setOf({1, 7})});
    CHECK(first == 0);
    CHECK(r.shader.variationCount() == 2);  // {1,7} da la misma clave que {1,2}
    CHECK(countOf(r.log, "load vs.glsl") == 1 && countOf(r.log, "load ps.glsl") == 1);
    // fuentes finales: comunes + "\n" + defines de la clave + MT_VERTEX_SHADER / MT_FRAGMENT_SHADER + fuente (con includes)
    CHECK(sourceOf(r.log, 10) == kCommon2 + "\n#define F1\n\n\n#define MT_VERTEX_SHADER\nVS lowp");
    CHECK(sourceOf(r.log, 11) == kCommon2 + "\n#define F1\n\n\n#define MT_FRAGMENT_SHADER\nPS discard; lowp");
    CHECK(sourceOf(r.log, 13) == kCommon2 + "\n#define F3\n\n\n#define MT_VERTEX_SHADER\nVS lowp");
    const ShaderVariationGL* v0 = r.shader.variation(0);
    const ShaderVariationGL* v1 = r.shader.variation(1);
    CHECK(v0 && v1);
    CHECK(v0->program() == 12 && v1->program() == 15);
    CHECK(v0->key() == setOf({1}) && v1->key() == setOf({3}, 9));
    CHECK(v0->layoutIndex() == 7 && v0->field18() == 0 && v0->uniforms() != nullptr);
    CHECK(v0->usesDiscard() && v1->usesDiscard());
    CHECK(v0->volatileObject().handler() == &r.handler && v0->volatileObject().isValid());
    CHECK(r.vm.objectCount() == 3);
    CHECK(r.shader.variationIndexOf(setOf({1})) == 0u && r.shader.variationIndexOf(setOf({3})) == 1u);  // la cabecera no cuenta
    // la caja de uniformes se crea con el programa final, despues de preparar la variacion
    CHECK(indexOf(r.log, "layout 12 0") >= 0 && indexOf(r.log, "uniforms 12") == indexOf(r.log, "layout 12 0") + 1);
    CHECK(indexOf(r.log, "uniforms 15") == indexOf(r.log, "layout 15 1") + 1);

    // segunda llamada: las existentes no se recrean; el resultado es el indice del primer conjunto aunque sea viejo
    r.log.clear();
    CHECK(r.shader.createVariations({setOf({3}), setOf({1, 3})}) == 1);
    CHECK(r.shader.variationCount() == 3);
    CHECK(r.shader.variation(2)->key() == setOf({1, 3}));
    CHECK(countOf(r.log, "load vs.glsl") == 1);  // las fuentes se leen en cada llamada
    CHECK(sourceOf(r.log, 16) == kCommon2 + "\n#define F1\n#define F3\n\n\n#define MT_VERTEX_SHADER\nVS lowp");
    CHECK(r.shader.createVariations({}) == -1);
    CHECK(r.shader.variationCount() == 3);
}

void testCreateVariationsDiscardAndDefines() {
    Rig r;
    r.caps.glMajorVersion = 2;
    r.caps.gamma = true;
    r.shader.setFeatures(setOf({4}));
    r.globals.tegraWorkaround = true;  // writeCommonDefines lo recalcula (renderizador nulo -> false)
    r.shader.createVariations({setOf({4})});
    const ShaderVariationGL* v = r.shader.variation(0);
    CHECK(v && !v->usesDiscard());
    CHECK(!r.globals.tegraWorkaround);
    CHECK(sourceOf(r.log, 10) == "#define GAMMA\n" + kCommon2 + "\n#define F4\n\n\n#define MT_VERTEX_SHADER\nVS lowp");
    // "discard" sin ';' no cuenta
    Rig d;
    d.caps.glMajorVersion = 2;
    d.sources.files["ps.glsl"] = "discard ";
    d.shader.createVariations({setOf({})});
    CHECK(!d.shader.variation(0)->usesDiscard());
    Rig e;
    e.caps.glMajorVersion = 2;
    e.sources.files["ps.glsl"] = "x;discard;";
    e.shader.createVariations({setOf({})});
    CHECK(e.shader.variation(0)->usesDiscard());
}

// Si falla el programa con features, la misma variacion se rellena con el shader de error (defines comunes + fuentes de error, sin includes).
void testCreateVariationsErrorShader() {
    Rig r;
    r.caps.glMajorVersion = 2;
    r.globals.errorVertexSource = "EV";
    r.globals.errorFragmentSource = "EF discard;";
    r.gl.compileStatus[10] = 0;  // falla el shader de vertices con features
    CHECK(r.shader.createVariations({setOf({})}) == 0);
    CHECK(countOf(r.log, "msg 767 Failed to load vertex shader!") == 1);
    CHECK(sourceOf(r.log, 11) == kCommon2 + "EV");
    CHECK(sourceOf(r.log, 12) == kCommon2 + "EF discard;");
    const ShaderVariationGL* v = r.shader.variation(0);
    CHECK(v && v->program() == 13 && r.shader.variationCount() == 1);
    CHECK(!v->usesDiscard());  // se mira la fuente con features, no la de error
    CHECK(indexOf(r.log, "uniforms 13") >= 0 && countOf(r.log, "uniforms 0") == 0);

    // fallo de enlace: se prepara la variacion con 0 y despues con el programa de error
    Rig l;
    l.caps.glMajorVersion = 2;
    l.globals.errorVertexSource = "EV";
    l.globals.errorFragmentSource = "EF";
    l.gl.compileResults = {1, 1};  // los dos primeros compilan
    l.gl.linkStatus = 0;
    l.shader.createVariations({setOf({})});
    CHECK(indexOf(l.log, "layout 0 0") >= 0);
    CHECK(l.shader.variation(0)->program() == 0);  // el enlace sigue fallando tambien con el de error (linkStatus fijo)
    CHECK(countOf(l.log, "msg 784 Failed to link shading program!") == 2);

    // clave "desconocida": directamente el shader de error, sin intentar las fuentes con features
    Rig u;
    u.caps.glMajorVersion = 2;
    u.globals.errorVertexSource = "EV";
    u.globals.errorFragmentSource = "EF";
    CHECK(u.shader.createVariations({setOf({1, 0xff}, 5)}) == 0);
    CHECK(sourceOf(u.log, 10) == kCommon2 + "EV");
    FeatureSet want;
    want.words[7] = 0x80000000u;
    CHECK(u.shader.variation(0)->key() == want);
    CHECK(u.shader.variation(0)->program() == 12);
}

void testCreateVariationsMissingFiles() {
    {
        Rig r;
        r.caps.glMajorVersion = 2;
        r.globals.errorVertexSource = "EV";
        r.globals.errorFragmentSource = "EF";
        r.sources.files.erase("vs.glsl");
        r.shader.createVariations({setOf({})});
        CHECK(countOf(r.log, "msg 1179 Failed to load vertex shader file source: vs.glsl\n") == 1);
        CHECK(countOf(r.log, "load ps.glsl") == 0);  // no se intenta el de fragmentos
        CHECK(sourceOf(r.log, 10) == kCommon2 + "\n\n\n#define MT_VERTEX_SHADER\nEV lowp");  // las fuentes de error tambien pasan por includes
        CHECK(sourceOf(r.log, 11) == kCommon2 + "\n\n\n#define MT_FRAGMENT_SHADER\nEF lowp");
    }
    {
        Rig r;
        r.caps.glMajorVersion = 2;
        r.globals.errorVertexSource = "EV";
        r.globals.errorFragmentSource = "EF";
        r.sources.files.erase("ps.glsl");
        r.shader.createVariations({setOf({})});
        CHECK(countOf(r.log, "msg 1184 Failed to load fragment shader file source: ps.glsl\n") == 1);
        CHECK(sourceOf(r.log, 10) == kCommon2 + "\n\n\n#define MT_VERTEX_SHADER\nEV lowp");  // tambien se sustituye la de vertices
    }
}

void testCreateVariationsHighPrecision() {
    Rig r;
    r.caps.glMajorVersion = 2;
    r.sources.forceHigh = true;
    r.sources.files["vs.glsl"] = "mediump x";
    r.shader.createVariations({setOf({})});
    CHECK(sourceOf(r.log, 10) == kCommon2 + "\n\n\n#define MT_VERTEX_SHADER\nhighp x highp");  // despues de los includes
    CHECK(sourceOf(r.log, 11) == kCommon2 + "\n\n\n#define MT_FRAGMENT_SHADER\nPS highp");
}

void testGetVariation() {
    Rig r;
    r.caps.glMajorVersion = 2;
    r.shader.setFeatures(setOf({1, 2}));
    CHECK(r.shader.getVariation(setOf({1})) == 0);
    CHECK(countOf(r.log, "load vs.glsl") == 1);
    r.log.clear();
    CHECK(r.shader.getVariation(setOf({1})) == 0);
    CHECK(r.shader.getVariation(setOf({1, 9})) == 0);  // 9 no la nombra el shader
    CHECK(r.shader.getVariation(setOf({1}, 5)) == 0);  // la cabecera no cuenta en el indice
    CHECK(r.log.empty());
    CHECK(r.shader.getVariation(setOf({2}, 6)) == 1);
    CHECK(r.shader.variation(1)->key() == setOf({2}, 6));
    r.sources.supported = setOf({1});
    CHECK(r.shader.getVariation(setOf({2})) == 2);  // 2 ya no esta soportada: clave vacia, variacion nueva
    CHECK(r.shader.variation(2)->key() == setOf({}));
    CHECK(r.shader.getVariation(setOf({0xff})) == 3);
    CHECK(r.shader.getVariation(setOf({0xff, 1})) == 3);
    CHECK(r.shader.variationCount() == 4);
}

void testClearVariationsAndDestructor() {
    Rig r;
    r.caps.glMajorVersion = 2;
    r.shader.setFeatures(setOf({1}));
    r.shader.createVariations({setOf({}), setOf({1})});
    CHECK(r.vm.objectCount() == 3);
    r.log.clear();
    r.shader.clearVariations();
    // en orden; cada variacion borra su programa, se da de baja del gestor volatil y despues pierde su caja de uniformes
    EXPECT_CALLS(r.log, "deleteProgram 12", "uniforms gone 12 objects=2", "deleteProgram 15", "uniforms gone 15 objects=1");
    CHECK(r.shader.variationCount() == 0 && r.shader.variationIndexSize() == 0);
    CHECK(r.vm.objectCount() == 1);
    CHECK(r.shader.getVariation(setOf({1})) == 0);  // se puede volver a crear desde cero

    // tras perder el contexto los programas ya no existen: no se borran
    r.vm.invalidateAllObjects();
    r.log.clear();
    r.shader.clearVariations();
    EXPECT_CALLS(r.log, "uniforms gone 18 objects=1");

    // destructor: primero el objeto volatil del shader y despues las variaciones en orden
    Rig d;
    d.caps.glMajorVersion = 2;
    {
        ShaderGL s(d.services, d.variationServices, &d.handler, "vs.glsl", "ps.glsl");
        s.setFeatures(setOf({1}));
        s.createVariations({setOf({}), setOf({1})});
        CHECK(d.vm.objectCount() == 4);
        d.log.clear();
    }
    EXPECT_CALLS(d.log, "deleteProgram 12", "uniforms gone 12 objects=2", "deleteProgram 15", "uniforms gone 15 objects=1");
}

void testVariationUniforms() {
    Rig r;
    ShaderVariationGL v(r.gl, r.hooks, r.vm, &r.handler);
    CHECK(v.program() == 0 && v.layoutIndex() == -1 && v.field18() == 0 && !v.usesDiscard() && v.uniforms() == nullptr);
    CHECK(v.volatileObject().handler() == &r.handler);
    CHECK(v.createUniforms(5) && v.uniforms() != nullptr);
    r.hooks.failUniforms = true;
    CHECK(!v.createUniforms(6) && v.uniforms() == nullptr);
    CHECK(countOf(r.log, "uniforms gone 5 objects=2") == 1);  // la caja anterior se libera (el original la pierde)
}

void testErrorShader() {
    Rig r;
    r.globals.errorVertexSource = "EV";
    r.globals.errorFragmentSource = "EF";
    std::string vs = "x", fs = "y";
    r.shader.getErrorShader(vs, fs);
    CHECK(vs == "EV" && fs == "EF");
}

void testReplaceAndPrecision() {
    std::string s = "baa";
    replaceAllFrom(s, "ba", "b");
    CHECK(s == "ba");  // busca desde pos + 1: el "ba" que se forma en la posicion 0 no se vuelve a sustituir
    s = "mediump lowp mediump";
    replaceAllFrom(s, "mediump", "highp");
    CHECK(s == "highp lowp highp");
    s = "aXbXc";
    replaceAllFrom(s, "X", "");
    CHECK(s == "abc");
    s = "abc";
    replaceAllFrom(s, "", "Z");
    CHECK(s == "abc");
    s = "abc";
    replaceAllFrom(s, "zz", "Z");
    CHECK(s == "abc");
    s = "precision mediump float; lowp vec4 c; highp x";
    forceHighPrecision(s);
    CHECK(s == "precision highp float; highp vec4 c; highp x");
}

void testCommonDefines() {
    ShaderCaps caps;
    ShaderGlobals g;
    g.tegraWorkaround = true;
    std::string out;
    writeCommonDefines(caps, g, out);
    CHECK(out == "#define MT_GL_ES_3\n#define ANDROID\n\n// Mipmapping stuff\n#define texture2DWithBias( X, Y ) texture2D( X, Y )\n");
    CHECK(!g.tegraWorkaround && !g.mipMapBiasUniformActive);

    caps.glMajorVersion = 2;
    caps.gamma = caps.tonemap = true;
    caps.carShaderFlags = 0x10c;
    caps.renderer = "NVIDIA Tegra 3";
    out.clear();
    writeCommonDefines(caps, g, out);
    CHECK(out == "#define GAMMA\n#define TONEMAP\n#define ANDROID\n#define DONT_USE_CAR_REFLECTION\n#define DONT_USE_CAR_SPECULAR\n"
                 "#define PF_DONT_USE_CURRENT_COLOR\n#define TEGRA 1 \n\n// Mipmapping stuff\n#define texture2DWithBias( X, Y ) texture2D( X, Y )\n");
    CHECK(g.tegraWorkaround);

    const auto defines = [&](std::uint32_t flags) {
        ShaderCaps c;
        c.carShaderFlags = flags;
        ShaderGlobals gg;
        std::string o;
        writeCommonDefines(c, gg, o);
        return o;
    };
    CHECK(defines(0x8).find("REFLECTION") != std::string::npos && defines(0x8).find("SPECULAR") == std::string::npos);
    CHECK(defines(0x4).find("SPECULAR") != std::string::npos && defines(0x4).find("REFLECTION") == std::string::npos);
    CHECK(defines(0x100).find("PF_DONT_USE_CURRENT_COLOR") != std::string::npos);
    CHECK(defines(0x2f3) == defines(0));  // otros bits no cuentan

    const auto tegra = [&](const char* renderer, bool& flag) {
        ShaderCaps c;
        c.renderer = std::string(renderer);
        ShaderGlobals gg;
        std::string o;
        writeCommonDefines(c, gg, o);
        flag = gg.tegraWorkaround;
        return o.find("#define TEGRA 1 \n") != std::string::npos;
    };
    bool flag = false;
    CHECK(tegra("lowercase tegra k1", flag) && flag);
    CHECK(!tegra("Adreno (TM) 640", flag) && !flag);
    CHECK(!tegra("TEGRA", flag) && !flag);  // solo "Tegra" y "tegra"

    caps = ShaderCaps{};
    caps.mipMapBiasUniform = true;
    caps.mipMapBias = -1.0f;  // no se usa con el uniforme
    out.clear();
    writeCommonDefines(caps, g, out);
    CHECK(out == "#define MT_GL_ES_3\n#define ANDROID\n\n// Mipmapping stuff\nuniform highp float u_MipMapBias;\n"
                 "#define texture2DWithBias( X, Y ) texture2D( X, Y, u_MipMapBias )\n\n");
    CHECK(g.mipMapBiasUniformActive);

    caps = ShaderCaps{};
    caps.mipMapBias = -0.5f;
    out.clear();
    writeCommonDefines(caps, g, out);
    CHECK(!g.mipMapBiasUniformActive);
    CHECK(out.substr(out.find("#define texture2DWithBias")) == "#define texture2DWithBias( X, Y ) texture2D( X, Y, -0.500000 )\n");
    caps.mipMapBias = 1.0f;
    out.clear();
    writeCommonDefines(caps, g, out);
    CHECK(out.substr(out.find("#define texture2DWithBias")) == "#define texture2DWithBias( X, Y ) texture2D( X, Y, 1.00000 )\n");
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
    testConstructor();
    testVariationKey();
    testCreateVariations();
    testCreateVariationsDiscardAndDefines();
    testCreateVariationsErrorShader();
    testCreateVariationsMissingFiles();
    testCreateVariationsHighPrecision();
    testGetVariation();
    testClearVariationsAndDestructor();
    testVariationUniforms();
    testErrorShader();
    testReplaceAndPrecision();
    testCommonDefines();
    if (failures == 0) std::printf("rr3_shader_tests: OK\n");
    return failures == 0 ? 0 : 1;
}
