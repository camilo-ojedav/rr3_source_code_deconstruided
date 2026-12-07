// Verificacion con archivos REALES del juego: carga la tabla de features de un dispositivo (feats/<dispositivo>.feats) y todos los
// pares de shaders (.vsh/.fsh) de Shaders/, usando zlib real y la clave de cifrado real. Si la reconstruccion es correcta no hay
// errores, avisos ni mensajes. Ademas monta las variaciones de cada shader con ShaderGL (defines comunes + defines de features + fuente)
// sobre un GL falso que acepta todo, asi que solo comprueba el montaje de las fuentes, no que compilen en una GPU.
// Los archivos salen de la carpeta .depot del juego instalado en Android (ver README.md).
// Uso: rr3_real_shaders <carpeta .depot> <dispositivo>      p. ej.: rr3_real_shaders data/depot AndroidHigh
#include <zlib.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "rr3/render/ShaderBackendGL.hpp"
#include "rr3/render/ShaderKey.hpp"
#include "rr3/render/ShaderManager.hpp"

using namespace rr3::render;
namespace fs = std::filesystem;

struct RealInflater : IInflater {
    int uncompress(std::uint8_t* d, std::uint32_t* dl, const std::uint8_t* s, std::uint32_t sl) override {
        uLongf out = *dl;
        const int rc = ::uncompress(d, &out, s, sl);
        *dl = static_cast<std::uint32_t>(out);
        return rc;
    }
};
struct Log : IShaderLog {
    int errors = 0, warnings = 0;
    void error(const std::string& t) override { ++errors; std::printf("  E: %s", t.c_str()); }
    void warning(const std::string& t) override { ++warnings; std::printf("  W: %s", t.c_str()); }
    void info(const std::string& t) override { std::printf("  I: %s", t.c_str()); }
};
struct Msg : IMessageSink {
    int n = 0;
    void error(const std::string&, const std::string& t) override { ++n; std::printf("  MSG: %s\n", t.substr(0, 90).c_str()); }
};
struct Store : IShaderFileStore {
    fs::path root;
    std::optional<std::vector<std::uint8_t>> readFile(const std::string& n) override {
        std::ifstream f(n.rfind("feats/", 0) == 0 ? root / n : root / "Shaders" / n, std::ios::binary);
        if (!f) return std::nullopt;
        return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
    }
};

// GL falso: todo compila y enlaza; solo cuenta los programas y guarda la ultima fuente de fragmentos.
struct AcceptingGl : IShaderGlApi {
    std::uint32_t next = 1;
    std::uint32_t createShader(gl::Enum) override { return next++; }
    void shaderSource(std::uint32_t, const char*) override {}
    void compileShader(std::uint32_t) override {}
    void getShaderiv(std::uint32_t, gl::Enum p, int* out) override { *out = p == gl::kCompileStatus ? 1 : 0; }
    std::string getShaderInfoLog(std::uint32_t, int) override { return ""; }
    void deleteShader(std::uint32_t) override {}
    std::uint32_t createProgram() override { return next++; }
    void programParameteri(std::uint32_t, gl::Enum, int) override {}
    void attachShader(std::uint32_t, std::uint32_t) override {}
    void linkProgram(std::uint32_t) override {}
    void getProgramiv(std::uint32_t, gl::Enum p, int* out) override { *out = p == gl::kLinkStatus ? 1 : 0; }
    std::string getProgramInfoLog(std::uint32_t, int) override { return ""; }
    void deleteProgram(std::uint32_t) override {}
    gl::Enum getError() override { return gl::kNoError; }
    void getIntegerv(gl::Enum, int* out) override { *out = 0; }
    void programBinary(bool, std::uint32_t, std::uint32_t, const void*, int) override {}
    void getProgramBinary(bool, std::uint32_t, int, int*, std::uint32_t*, void*) override {}
};
struct OpenGate : ICompileInfoGate {
    bool isBlocked(bool) override { return false; }
    void add(bool) override {}
};
struct NoCache : IBinaryCacheStore {
    void prepareDirectory() override {}
    bool exists(const std::string&) override { return false; }
    std::optional<std::vector<std::uint8_t>> read(const std::string&) override { return std::nullopt; }
    bool write(const std::string&, const std::uint8_t*, std::size_t) override { return false; }
    bool listKeys(std::vector<std::string>&) override { return false; }
    void remove(const std::string&) override {}
};
struct NoHasher : IHasher {
    std::string md5Hex(std::string_view, std::string_view) override { return ""; }
};
struct NoHooks : IShaderHooks {
    void flipPrecision(std::string&) override {}
    int attributeLayoutIndex(std::uint32_t, int) override { return 0; }
    std::unique_ptr<IShaderUniformCache> createUniformCache(std::uint32_t) override { return std::make_unique<IShaderUniformCache>(); }
};

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("uso: rr3_real_shaders <carpeta .depot> <dispositivo>\n");
        return 2;
    }
    Store store;
    store.root = argv[1];
    RealInflater inf;
    Log log;
    Msg msg;
    AcceptingGl gl;
    OpenGate gate;
    NoCache cache;
    NoHasher hasher;
    NoHooks hooks;
    ShaderCaps caps;
    ShaderGlobals globals;
    VolatileManager volatiles;
    ShaderBackendGL be(ShaderServices{gl, log, gate, msg, cache, hasher, hooks, caps, globals}, volatiles);
    ShaderManager mgr(ShaderManagerServices{store, inf, log, msg, be, std::string(kShaderScrambleKey)});
    be.attach(mgr);
    mgr.reloadShaderFeatures(argv[2]);
    int supported = 0;
    for (auto w : mgr.supportedFeatures().words) supported += __builtin_popcount(w);
    std::printf("features: id(FOG)=%u id(MOTION_BLUR_CAMERA_WRITE_ALPHA)=%u soportadas=%d ultima=%s\n", mgr.shaderFeatureFromString("FOG", false),
                mgr.shaderFeatureFromString("MOTION_BLUR_CAMERA_WRITE_ALPHA", false), supported, mgr.featureName(189).c_str());

    int shaders = 0, pairs = 0, variations = 0, withDiscard = 0;
    for (auto& e : fs::directory_iterator(store.root / "Shaders")) {
        const std::string v = e.path().filename().string();
        if (v.size() < 5 || v.substr(v.size() - 4) != ".vsh") continue;
        const std::string f = v.substr(0, v.size() - 4) + ".fsh";
        if (!fs::exists(store.root / "Shaders" / f)) continue;
        ShaderEntry* s = mgr.loadShader(v, f, FeatureSet{});
        ++shaders;
        pairs += static_cast<int>(s->featurePairs.size());
        if (const ShaderGL* sh = be.shaderFor(*s)) {
            variations += static_cast<int>(sh->variationCount());
            for (std::size_t i = 0; i < sh->variationCount(); ++i) withDiscard += sh->variation(i)->usesDiscard() ? 1 : 0;
        }
    }
    std::printf("shaders=%d pares=%d errores=%d avisos=%d mensajes=%d\n", shaders, pairs, log.errors, log.warnings, msg.n);
    std::printf("variaciones=%d con_discard=%d objetos_volatiles=%u\n", variations, withDiscard, volatiles.objectCount());
}
