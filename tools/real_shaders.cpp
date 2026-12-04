// Verificacion con archivos REALES del juego: carga la tabla de features de un dispositivo (feats/<dispositivo>.feats) y todos los
// pares de shaders (.vsh/.fsh) de Shaders/, usando zlib real y la clave de cifrado real. Si la reconstruccion es correcta no hay
// errores, avisos ni mensajes. Los archivos salen de la carpeta .depot del juego instalado en Android (ver README.md).
// Uso: rr3_real_shaders <carpeta .depot> <dispositivo>      p. ej.: rr3_real_shaders data/depot AndroidHigh
#include <zlib.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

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
struct Backend : IShaderBackend {
    void errorSources(std::string& v, std::string& f) override { v = f = ""; }
    void applyFeatureSets(ShaderEntry&, const std::vector<FeatureSet>&) override {}
    void destroy(ShaderEntry&) override {}
};

int main(int, char** argv) {
    Store store;
    store.root = argv[1];
    RealInflater inf;
    Log log;
    Msg msg;
    Backend be;
    ShaderManager mgr(ShaderManagerServices{store, inf, log, msg, be, std::string(kShaderScrambleKey)});
    mgr.reloadShaderFeatures(argv[2]);
    int supported = 0;
    for (auto w : mgr.supportedFeatures().words) supported += __builtin_popcount(w);
    std::printf("features: id(FOG)=%u id(MOTION_BLUR_CAMERA_WRITE_ALPHA)=%u soportadas=%d ultima=%s\n", mgr.shaderFeatureFromString("FOG", false),
                mgr.shaderFeatureFromString("MOTION_BLUR_CAMERA_WRITE_ALPHA", false), supported, mgr.featureName(189).c_str());

    int shaders = 0, pairs = 0;
    for (auto& e : fs::directory_iterator(store.root / "Shaders")) {
        const std::string v = e.path().filename().string();
        if (v.size() < 5 || v.substr(v.size() - 4) != ".vsh") continue;
        const std::string f = v.substr(0, v.size() - 4) + ".fsh";
        if (!fs::exists(store.root / "Shaders" / f)) continue;
        ShaderEntry* s = mgr.loadShader(v, f, FeatureSet{});
        ++shaders;
        pairs += static_cast<int>(s->featurePairs.size());
    }
    std::printf("shaders=%d pares=%d errores=%d avisos=%d mensajes=%d\n", shaders, pairs, log.errors, log.warnings, msg.n);
}
