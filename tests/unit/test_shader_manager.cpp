// Pruebas unitarias de rr3::render::ShaderManager (reconstruccion parcial de mtShaderManager y mtShader, 14.0.1).
//
// Los resultados esperados salen del pseudo-C de Ghidra de mtShaderManager (0x12c3820..0x12cd108). Prueban que la reconstruccion hace lo
// que dice el pseudo-C, NO que coincida con el binario en ejecucion (estado TESTED, no VERIFIED). La clave de cifrado es sintetica.
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "rr3/render/ShaderBackendGL.hpp"
#include "rr3/render/ShaderKey.hpp"
#include "rr3/render/ShaderManager.hpp"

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

const std::string kKey = "KEY";  // clave sintetica (esta prueba usa una clave inventada; la real esta en ShaderKey.hpp)

// Archivo "cifrado": tamano (4 bytes LE) + carga, todo con XOR ciclico. El inflater falso trata la carga como texto sin comprimir.
std::vector<std::uint8_t> scramble(const std::string& text, std::uint32_t declaredSize = 0xffffffffu) {
    std::vector<std::uint8_t> plain;
    const std::uint32_t size = declaredSize == 0xffffffffu ? static_cast<std::uint32_t>(text.size()) : declaredSize;
    for (int i = 0; i < 4; ++i) plain.push_back(static_cast<std::uint8_t>(size >> (8 * i)));
    plain.insert(plain.end(), text.begin(), text.end());
    for (std::size_t i = 0; i < plain.size(); ++i) plain[i] = static_cast<std::uint8_t>(plain[i] ^ static_cast<std::uint8_t>(kKey[i % kKey.size()]));
    return plain;
}

struct FakeInflater : IInflater {
    int result = 0;
    int calls = 0;
    int uncompress(std::uint8_t* dest, std::uint32_t* destLen, const std::uint8_t* src, std::uint32_t srcLen) override {
        ++calls;
        if (result != 0) return result;
        const std::uint32_t n = srcLen < *destLen ? srcLen : *destLen;
        for (std::uint32_t i = 0; i < n; ++i) dest[i] = src[i];
        *destLen = n;
        return 0;
    }
};

struct FakeLog : IShaderLog {
    Calls& log;
    explicit FakeLog(Calls& l) : log(l) {}
    void error(const std::string& t) override { log.push_back("E:" + t); }
    void warning(const std::string& t) override { log.push_back("W:" + t); }
    void info(const std::string& t) override { log.push_back("I:" + t); }
};

struct FakeMessages : IMessageSink {
    Calls& log;
    explicit FakeMessages(Calls& l) : log(l) {}
    void error(const std::string& loc, const std::string& text) override { log.push_back("msg " + loc.substr(loc.rfind(':') + 1) + " " + text); }
};

struct FakeStore : IShaderFileStore {
    Calls& log;
    std::map<std::string, std::vector<std::uint8_t>> files;
    explicit FakeStore(Calls& l) : log(l) {}
    std::optional<std::vector<std::uint8_t>> readFile(const std::string& name) override {
        log.push_back("read " + name);
        const auto it = files.find(name);
        if (it == files.end()) return std::nullopt;
        return it->second;
    }
    void put(const std::string& name, const std::string& text) { files[name] = scramble(text); }
};

struct FakeBackend : IShaderBackend {
    Calls& log;
    std::vector<FeatureSet> lastApplied;
    std::map<std::string, std::vector<FeatureSet>> keysFor;  // claves que devuelve variationKeys por "vertice_fragmento"
    explicit FakeBackend(Calls& l) : log(l) {}
    void errorSources(std::string& vs, std::string& fs) override { log.push_back("errorSources"); vs = "ERR_VS"; fs = "ERR_FS"; }
    void applyFeatureSets(ShaderEntry&, const std::vector<FeatureSet>& sets) override {
        log.push_back("apply " + std::to_string(sets.size()));
        lastApplied = sets;
    }
    void clearVariations(ShaderEntry& s) override { log.push_back("clear " + s.vertexName + "_" + s.fragmentName); }
    std::vector<FeatureSet> variationKeys(const ShaderEntry& s) override {
        log.push_back("keys " + s.vertexName + "_" + s.fragmentName);
        return keysFor[s.vertexName + "_" + s.fragmentName];
    }
    void destroy(ShaderEntry& s) override { log.push_back("destroy " + s.vertexName + "_" + s.fragmentName); }
};

struct Rig {
    Calls log;
    FakeLog logger{log};
    FakeMessages msg{log};
    FakeStore store{log};
    FakeInflater inflater;
    FakeBackend backend{log};
    ShaderManager mgr{ShaderManagerServices{store, inflater, logger, msg, backend, kKey}};
    bool load(const std::string& n, std::string& out) { return loadFileSource(store, inflater, logger, kKey, n, out); }
};

FeatureSet setOf(std::initializer_list<std::uint32_t> ids) {
    FeatureSet f;
    for (auto id : ids) f.words[id / 32] |= 1u << (id & 31);
    return f;
}

void testDecode() {
    Rig r;
    std::string text = "hello shader";
    auto ok = decodeShaderFile(scramble(text), kKey, r.inflater, r.logger);
    CHECK(ok && *ok == text);

    // La clave da la vuelta: un archivo mas largo que la clave se descifra bien.
    const std::string longText(40, 'x');
    ok = decodeShaderFile(scramble(longText), kKey, r.inflater, r.logger);
    CHECK(ok && *ok == longText);

    CHECK(!decodeShaderFile(scramble("abc", 0x40001), kKey, r.inflater, r.logger));  // > 0x40000: falla sin mensaje
    CHECK(r.log.empty());
    CHECK(decodeShaderFile(scramble("abc", 0x40000), kKey, r.inflater, r.logger).has_value());  // justo el maximo: pasa
    CHECK(!decodeShaderFile({1, 2, 3}, kKey, r.inflater, r.logger));                            // menos de 4 bytes
    CHECK(!decodeShaderFile(scramble("abc"), "", r.inflater, r.logger));                        // sin clave

    for (int rc : {-5, -4, -3, -2}) {
        r.log.clear();
        r.inflater.result = rc;
        CHECK(!decodeShaderFile(scramble("abc"), kKey, r.inflater, r.logger));
        CHECK(r.log.size() == 1);
    }
    r.log.clear();
    r.inflater.result = -5;
    decodeShaderFile(scramble("abc"), kKey, r.inflater, r.logger);
    r.inflater.result = -4;
    decodeShaderFile(scramble("abc"), kKey, r.inflater, r.logger);
    r.inflater.result = -3;
    decodeShaderFile(scramble("abc"), kKey, r.inflater, r.logger);
    r.inflater.result = 7;
    decodeShaderFile(scramble("abc"), kKey, r.inflater, r.logger);
    EXPECT_CALLS(r.log, "I:deScrambleData Decompression error: Z_BUF_ERROR\n", "I:deScrambleData Decompression error: Z_MEM_ERROR\n",
                 "I:deScrambleDataDecompression error: Z_DATA_ERROR\n", "I:deScrambleData error: Unknown Decompression Error\n");
}

void testLoadFileSource() {
    Rig r;
    std::string out = "previo";
    CHECK(!r.load("nope", out));  // sin archivo: false y no toca la salida
    CHECK(out == "previo");

    r.store.put("a.vsh", "void main(){}");
    CHECK(r.load("a.vsh", out) && out == "void main(){}");

    r.store.put("nul.vsh", std::string("ab\0cd", 5));  // assign(const char*) corta en el primer NUL
    CHECK(r.load("nul.vsh", out) && out == "ab");

    r.log.clear();
    r.store.files["plain.vsh"] = {'p', 'l', 'a', 'i', 'n'};  // no cifrado: size basura => falla => se usa tal cual, con aviso
    r.inflater.result = -3;
    CHECK(r.load("plain.vsh", out));
    CHECK(out.size() == 5);
    CHECK(!r.log.empty() && r.log.back() == "W:mtShader::loadFileSource: Failed to descramble shader, attempting to load unscrambled: plain.vsh \n");
}

void testIncludes() {
    Rig r;
    r.store.put("inc", "INC");
    r.store.put("outer", "<//%include inc\n>");  // el nombre solo acaba en espacio, tab, CR o LF
    auto loader = [&](const std::string& n, std::string& o) { return r.load(n, o); };

    std::string s = "a\n//%include inc\nb";
    processIncludes(s, loader, r.logger);
    CHECK(s == "a\nINC\nb");

    s = "//%include inc";  // el nombre llega hasta el final del texto
    processIncludes(s, loader, r.logger);
    CHECK(s == "INC");

    s = "x//%include inc\r\ny";  // el CR termina el nombre y se conserva
    processIncludes(s, loader, r.logger);
    CHECK(s == "xINC\r\ny");

    s = "//%include inc\t//%include inc";  // varias directivas
    processIncludes(s, loader, r.logger);
    CHECK(s == "INC\tINC");

    s = "//%include outer";  // includes anidados: se vuelve a buscar desde el mismo punto
    processIncludes(s, loader, r.logger);
    CHECK(s == "<INC\n>");

    r.log.clear();
    s = "//%include missing\n//%include inc";  // falla: la directiva se queda y se sigue despues del nombre
    processIncludes(s, loader, r.logger);
    CHECK(s == "//%include missing\nINC");
    EXPECT_CALLS(r.log, "read missing", "E:Failed to load include: 'missing'\n", "read inc");

    s = "//%include missing";  // fallo en el ultimo nombre del texto: termina
    processIncludes(s, loader, r.logger);
    CHECK(s == "//%include missing");

    s = "//%include";  // sin el espacio final: no es una directiva
    processIncludes(s, loader, r.logger);
    CHECK(s == "//%include");
}

void testFeatures() {
    Rig r;
    r.mgr.declareFeature("FOG", 1);
    r.mgr.declareFeature("SHADOW", 33);
    r.mgr.declareFeature("HIGH", 255);
    CHECK(r.mgr.shaderFeatureFromString("FOG", true) == 1);
    CHECK(r.log.empty());
    CHECK(r.mgr.shaderFeatureFromString("NOPE", false) == 0xff);
    CHECK(r.log.empty());
    CHECK(r.mgr.shaderFeatureFromString("NOPE", true) == 0xff);
    EXPECT_CALLS(r.log, "msg 307 Undeclared shader feature \"NOPE\". If you are running a Jenkins build, this should go away after the updated "
                        "features file is downloaded. If you are running a local build, you might need to rebuild assets. If it still persists, "
                        "it's a bug.");

    CHECK((r.mgr.splitFeatureList("FOG, SHADOW,,HIGH") == std::vector<std::string>{"FOG", "SHADOW", "HIGH"}));
    CHECK(r.mgr.splitFeatureList("").empty());

    r.log.clear();
    CHECK(r.mgr.shaderFeaturesFromStringList("FOG, SHADOW", true) == setOf({1, 33}));
    CHECK(r.mgr.shaderFeaturesFromStringList("HIGH", true) == setOf({255}));
    CHECK(r.mgr.shaderFeaturesFromStringList("FOG, NOPE", false) == setOf({1, 0xff}));  // la desconocida marca el bit 0xff
    CHECK(r.log.empty());
    CHECK(r.mgr.shaderFeaturesFromStringList("", true) == FeatureSet{});
    r.mgr.declareFeature("TOOBIG", 300);
    CHECK(r.mgr.shaderFeaturesFromStringList("TOOBIG", true) == FeatureSet{});  // fuera de rango: se ignora
}

void testCombine() {
    FeatureSetPair p;
    p.first = setOf({1});
    p.second = setOf({1, 2, 40});
    FeatureSet req = setOf({2, 3, 40});
    req.header = 9;
    const FeatureSet out = combineFeatureSets(p, req);
    CHECK(out == [&] { FeatureSet f = setOf({1, 2, 40}); f.header = 9; return f; }());  // (first | req) & second
}

void testGate() {
    Calls log;
    FakeLog logger(log);
    CompileInfoGate g(logger);
    for (int i = 0; i < 5; ++i) {  // sin limite: nunca bloquea y no cuenta
        CHECK(!g.isBlocked(true));
        g.add(true);
    }
    CHECK(g.errorCount() == 0);

    g.setLimits(2, 1);
    CHECK(!g.isBlocked(true));
    g.add(true);
    CHECK(!g.isBlocked(true));
    g.add(true);
    CHECK(g.isBlocked(true));  // contador >= limite
    CHECK(!g.isBlocked(false));
    g.add(false);
    CHECK(g.isBlocked(false));
    g.add(true);  // sigue contando por encima del limite
    g.add(true);

    g.unblock();  // 4 errores con limite 2 => 2 ocultos; 1 aviso con limite 1 => diferencia 0: no informa
    EXPECT_CALLS(log, "E:2 other shader compile errors hidden.\n");
    CHECK(g.errorCount() == 0 && !g.isBlocked(true));

    log.clear();
    g.unblock();  // rareza: sin limite informa de "contador + 1"
    EXPECT_CALLS(log, "E:1 other shader compile errors hidden.\n", "W:1 other shader compile warnings hidden.\n");
}

FeatureSet allOnes() {
    FeatureSet f;
    f.words.fill(0xffffffffu);
    return f;
}
FeatureSet allExcept(std::initializer_list<std::uint32_t> ids) {
    FeatureSet f = allOnes();
    for (auto id : ids) f.words[id / 32] &= ~(1u << (id & 31));
    return f;
}

void declareAll(ShaderManager& m) {
    m.declareFeature("A", 1);
    m.declareFeature("B", 2);
    m.declareFeature("C", 3);
    m.declareFeature("D", 4);
    m.declareFeature("X", 40);  // otra palabra del conjunto
}

void testKey() {
    // La clave real: 64 caracteres hexadecimales ASCII, usados como bytes (comprobada con los 64 archivos de .depot/Shaders de una instalacion real).
    CHECK(kShaderScrambleKey.size() == 64);
    for (char c : kShaderScrambleKey) CHECK((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'));
    CHECK(kShaderScrambleKey.substr(0, 8) == "B91BBEDD" && kShaderScrambleKey.substr(58) == "BE71F2");
}

void testCombinations() {
    // Orden de FUN_012c4e98: k = 0..n, mascara con los k ultimos a 1 y next_permutation.
    CHECK(featureCombinations({}) == std::vector<FeatureSet>{FeatureSet{}});
    CHECK((featureCombinations({1, 2}) == std::vector<FeatureSet>{setOf({}), setOf({2}), setOf({1}), setOf({1, 2})}));
    CHECK((featureCombinations({1, 2, 3}) ==
           std::vector<FeatureSet>{setOf({}), setOf({3}), setOf({2}), setOf({1}), setOf({2, 3}), setOf({1, 3}), setOf({1, 2}), setOf({1, 2, 3})}));
    CHECK((featureCombinations({33}) == std::vector<FeatureSet>{setOf({}), setOf({33})}));
}

void testAttributeIds() {
    CHECK(attributeIdFromName("MT_POS") == 0 && attributeIdFromName("MT_POS4") == 1 && attributeIdFromName("MT_NORMAL") == 2);
    CHECK(attributeIdFromName("MT_COLOUR") == 5 && attributeIdFromName("MT_UV_0") == 7 && attributeIdFromName("MT_UV_3") == 10);
    CHECK(attributeIdFromName("MT_USER_0") == 0xb && attributeIdFromName("MT_USER_3") == 0xe && attributeIdFromName("MT_POS2") == 0xf);
    CHECK(attributeIdFromName("MT_LIGHTMAP_SCALE_BIAS") == 0x13 && attributeIdFromName("MT_BBOX_SIZE") == 0x12);
    CHECK(attributeIdFromName("MT_POS5") == -1 && attributeIdFromName("mt_pos") == -1 && attributeIdFromName("") == -1);
}

void testParseFeatures() {
    {  // feature, debugfeature, debugshader
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "void main(){}\n//%feature A\n  //%debugfeature  X \r\n//%debugshader\n");
        CHECK(s.allFeatures == setOf({1, 40}));
        CHECK(s.debugFeatures == setOf({40}));
        CHECK(s.debugShader);
        CHECK(s.featurePairs.empty() && s.attributes.empty());
        EXPECT_CALLS(r.log);
    }
    {  // feature no declarada: error y el id 0xff
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%feature NOPE\n");
        CHECK(s.allFeatures == setOf({0xff}));
        CHECK(r.log.size() == 1 && r.log[0].rfind("msg 307 Undeclared shader feature \"NOPE\"", 0) == 0);
    }
    {  // sin directivas ni marcador: no hace nada; "//%" incompleto o desconocido se salta
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "");
        r.mgr.parseFeatures(s, "//%");
        r.mgr.parseFeatures(s, "//%unknown A\n//%featur A\n");
        CHECK(s.allFeatures == FeatureSet{} && !s.debugShader);
        EXPECT_CALLS(r.log);
    }
    {  // "//%precompile" sin lista: un par {nada, todo}
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%precompile\nvoid main(){}");
        CHECK(s.featurePairs.size() == 1 && s.featurePairs[0].first == FeatureSet{} && s.featurePairs[0].second == allOnes());
        EXPECT_CALLS(r.log);
    }
    {  // obligatorias, apagadas y opcionales: pares en el orden (on externo, off interno)
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%precompile A, [B], -C, [-D]\n");
        CHECK(s.featurePairs.size() == 4);
        if (s.featurePairs.size() == 4) {
            CHECK(s.featurePairs[0].first == setOf({1}) && s.featurePairs[0].second == allExcept({3}));
            CHECK(s.featurePairs[1].first == setOf({1}) && s.featurePairs[1].second == allExcept({3, 4}));
            CHECK(s.featurePairs[2].first == setOf({1, 2}) && s.featurePairs[2].second == allExcept({3}));
            CHECK(s.featurePairs[3].first == setOf({1, 2}) && s.featurePairs[3].second == allExcept({3, 4}));
        }
        EXPECT_CALLS(r.log);
    }
    {  // sin duplicados, ni entre lineas ni dentro de la misma
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%precompile A\n//%precompile A\n//%precompile [A], A\n");
        CHECK(s.featurePairs.size() == 1);
        r.mgr.parseFeatures(s, "//%precompile B\n");  // otro par distinto se anade
        CHECK(s.featurePairs.size() == 2);
    }
    {  // una feature opcional repetida en on y en off, y una feature de otra palabra
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%precompile [X], -X\n");  // `-X` obligatoria: X nunca esta en `second`, pero [X] la deja en `first`
        CHECK(s.featurePairs.size() == 2);
        if (s.featurePairs.size() == 2) {
            CHECK(s.featurePairs[0].first == FeatureSet{} && s.featurePairs[0].second == allExcept({40}));
            CHECK(s.featurePairs[1].first == setOf({40}) && s.featurePairs[1].second == allExcept({40}));
        }
    }
    {  // lista con tabuladores/finales CRLF y feature no declarada dentro de la lista
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%precompile\tA, NOPE\r\nresto");
        CHECK(s.featurePairs.size() == 1 && s.featurePairs[0].first == setOf({1, 0xff}));
        CHECK(r.log.size() == 1 && r.log[0].rfind("msg 307 ", 0) == 0);
    }
    {  // directiva sin argumento al final: el original lanzaria out_of_range; aqui se ignora
        Rig r;
        declareAll(r.mgr);
        ShaderEntry s;
        r.mgr.parseFeatures(s, "//%feature  ");
        CHECK(s.allFeatures == FeatureSet{});
        EXPECT_CALLS(r.log);
    }
}

void testParseAttributes() {
    {  // se registran y se ordenan por id; el texto despues del id no importa
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s,
                            "attribute highp vec2 a_Uv;\t//%attributeID MT_UV_0 comentario\n"
                            "attribute vec3 a_Pos; //%attributeID MT_POS\r\n"
                            "attribute lowp vec4 a_Col;//%attributeID MT_COLOUR\n");
        CHECK(s.attributes.size() == 3);
        if (s.attributes.size() == 3) {
            CHECK(s.attributes[0].name == "a_Pos" && s.attributes[0].id == 0);
            CHECK(s.attributes[1].name == "a_Col" && s.attributes[1].id == 5);
            CHECK(s.attributes[2].name == "a_Uv" && s.attributes[2].id == 7);
        }
        EXPECT_CALLS(r.log);
    }
    {  // id desconocido: solo ese mensaje
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "attribute vec3 a_Pos; //%attributeID MT_NOPE\n");
        CHECK(s.attributes.empty());
        EXPECT_CALLS(r.log, "E:Unknown attribute ID: MT_NOPE\n");
    }
    {  // sin ';' antes de la directiva (comentada, o el ';' esta en otra linea): linea invalida con el texto previo al marcador
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "int x;\n//attribute vec3 a_Pos //%attributeID MT_POS\n");
        CHECK(s.attributes.empty());
        EXPECT_CALLS(r.log, "E:Invalid attribute line: \"//attribute vec3 a_Pos \"\n");
    }
    {  // ';' despues de la directiva: tampoco vale (rfind busca hacia atras desde el marcador)
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "attribute vec3 a_Pos //%attributeID MT_POS ;\n");
        CHECK(s.attributes.empty());
        EXPECT_CALLS(r.log, "E:Invalid attribute line: \"attribute vec3 a_Pos \"\n");
    }
    {  // sin espacio antes del nombre: invalida
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "a_Pos; //%attributeID MT_POS\n");
        CHECK(s.attributes.empty());
        EXPECT_CALLS(r.log, "E:Invalid attribute line: \"a_Pos; \"\n");
    }
    {  // el unico blanco antes del nombre es el primer caracter de la linea: el original exige que este DESPUES del inicio de linea
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "\ta_Pos; //%attributeID MT_POS\n");
        CHECK(s.attributes.empty());
        EXPECT_CALLS(r.log, "E:Invalid attribute line: \"\ta_Pos; \"\n");
    }
    {  // mismo nombre e id: se ignora; mismo nombre con otro id: error y ademas linea invalida
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "attribute vec3 a_Pos; //%attributeID MT_POS\nattribute vec3 a_Pos; //%attributeID MT_POS\n");
        CHECK(s.attributes.size() == 1);
        EXPECT_CALLS(r.log);
        r.mgr.parseFeatures(s, "attribute vec3 a_Pos; //%attributeID MT_NORMAL\n");
        CHECK(s.attributes.size() == 1 && s.attributes[0].id == 0);
        EXPECT_CALLS(r.log, "E:Error: Attribute name specified twice with a different attribute ID.\n",
                     "E:Invalid attribute line: \"attribute vec3 a_Pos; \"\n");
    }
    {  // dos fuentes (vertices y fragmentos) acumulan en el mismo shader y se reordenan en cada llamada
        Rig r;
        ShaderEntry s;
        r.mgr.parseFeatures(s, "attribute vec3 a_N; //%attributeID MT_NORMAL\n");
        r.mgr.parseFeatures(s, "attribute vec3 a_P; //%attributeID MT_POS\n");
        CHECK(s.attributes.size() == 2 && s.attributes[0].name == "a_P" && s.attributes[1].name == "a_N");
    }
}

std::vector<std::uint8_t> bytesOf(const std::string& s) { return std::vector<std::uint8_t>(s.begin(), s.end()); }

void testFeaturesCrypt() {
    // Flujo de clave tras descartar 133 bytes (vector calculado con una RC4 independiente que descifra los .feats reales).
    const auto ks = cryptFeaturesFile(std::vector<std::uint8_t>(8, 0));
    const std::vector<std::uint8_t> want = {0xda, 0xd5, 0x18, 0xa8, 0x2c, 0x06, 0x85, 0xed};
    CHECK(ks == want);
    const auto text = bytesOf("<ShaderFeatures/>");
    CHECK(cryptFeaturesFile(cryptFeaturesFile(text)) == text && cryptFeaturesFile(text) != text);
    CHECK(cryptFeaturesFile({}).empty());
}

void testFeaturesXml() {
    auto r = parseFeaturesXml("<?xml version=\"1.0\"?>\n<!-- c -->\n<ShaderFeatures>\n  <Device name=\"Dev\">\n    <Key>A</Key>\n    <Value>true</Value>\n"
                              "    <Other/>\n    <Key>B</Key><Value>false</Value>\n  </Device>\n</ShaderFeatures>\n");
    CHECK(r.wellFormed && r.device && r.device->name == "Dev");
    if (r.device) {
        CHECK(r.device->items.size() == 4 && r.device->items[0] == std::make_pair(true, std::string("A")) &&
              r.device->items[1] == std::make_pair(false, std::string("true")) && r.device->items[2].second == "B");
    }
    r = parseFeaturesXml("<ShaderFeatures><Device name='X'></Device></ShaderFeatures>");  // comillas simples, sin elementos
    CHECK(r.wellFormed && r.device && r.device->name == "X" && r.device->items.empty());
    r = parseFeaturesXml("<Other/>");  // bien formado pero sin ShaderFeatures: nombre vacio
    CHECK(r.wellFormed && r.device && r.device->name.empty());
    CHECK(!parseFeaturesXml("<ShaderFeatures><Device>").wellFormed);        // sin cerrar
    CHECK(!parseFeaturesXml("<a></b>").wellFormed);                         // etiquetas cruzadas
    CHECK(!parseFeaturesXml("<a x=1></a>").wellFormed);                     // atributo sin comillas
    CHECK(!parseFeaturesXml("<!-- sin cierre").wellFormed);
    CHECK(parseFeaturesXml("<a></b>").error == "Start-end tags mismatch");
}

void putFeats(Rig& r, const std::string& device, const std::string& xml) { r.store.files["feats/" + device + ".feats"] = cryptFeaturesFile(bytesOf(xml)); }

void testReloadFeatures() {
    {  // camino normal: ids en orden, soportadas = "true" sin distinguir mayusculas, repetidas ignoradas
        Rig r;
        putFeats(r, "Dev1", "<ShaderFeatures><Device name=\"Dev\"><Key>FOG</Key><Value>TRUE</Value><Key>NIGHT</Key><Value>false</Value>"
                            "<Key>FOG</Key><Value>false</Value><Key>X</Key><Value>True</Value></Device></ShaderFeatures>");
        r.mgr.declareFeature("OLD", 7);  // la tabla anterior se vacia
        r.mgr.reloadShaderFeatures("Dev1");
        EXPECT_CALLS(r.log, "I:Loading shader features file: Dev1.feats\n", "read feats/Dev1.feats");
        CHECK(r.mgr.shaderFeatureFromString("FOG", false) == 0 && r.mgr.shaderFeatureFromString("NIGHT", false) == 1 &&
              r.mgr.shaderFeatureFromString("X", false) == 2 && r.mgr.shaderFeatureFromString("OLD", false) == kUnknownFeatureId);
        CHECK(r.mgr.supportedFeatures() == setOf({0, 2}));
        CHECK(r.mgr.featureName(1) == "NIGHT" && r.mgr.featureName(3).empty());
        CHECK(r.log.size() == 2);  // camino normal: ningun mensaje de "Undeclared" (report = false)
        CHECK(r.mgr.featureVar(0) == 0 && r.mgr.featureVar(1) == kUnknownFeatureId);  // FOG declarada; ADD_FOG no
    }
    {  // archivo ausente
        Rig r;
        r.mgr.reloadShaderFeatures("Nope");
        // tras el 146, updateShaderFeatureVars(true) avisa de cada una de las 190 features (la tabla esta vacia)
        CHECK(r.log.size() == 3 + kShaderFeatureVarCount);
        CHECK(r.log[0] == "I:Loading shader features file: Nope.feats\n" && r.log[1] == "read feats/Nope.feats" &&
              r.log[2] == "msg 146 Failed to load shader features file!\n");
        CHECK(r.log[3].rfind("msg 307 Undeclared shader feature \"FOG\"", 0) == 0);
        CHECK(r.mgr.featureVar(0) == kUnknownFeatureId);
    }
    {  // el nombre pedido debe EMPEZAR por el del <Device>
        Rig r;
        putFeats(r, "iPad2,1", "<ShaderFeatures><Device name=\"iPad2\"><Key>A</Key><Value>true</Value></Device></ShaderFeatures>");
        r.mgr.reloadShaderFeatures("iPad2,1");
        CHECK(r.mgr.shaderFeatureFromString("A", false) == 0);
        putFeats(r, "Other", "<ShaderFeatures><Device name=\"iPad\"><Key>A</Key><Value>true</Value></Device></ShaderFeatures>");
        r.log.clear();
        r.mgr.reloadShaderFeatures("Other");
        EXPECT_CALLS(r.log, "I:Loading shader features file: Other.feats\n", "read feats/Other.feats", "msg 131 Shader features file corrupted!\n");
        CHECK(r.mgr.shaderFeatureFromString("A", false) == kUnknownFeatureId);
    }
    {  // XML mal formado y <Device> sin nombre
        Rig r;
        putFeats(r, "Bad", "<ShaderFeatures><Device name=\"Bad\">");
        r.mgr.reloadShaderFeatures("Bad");
        CHECK(r.log.back() == "msg 137 Shader features load failure: Start-end tags mismatch\n");
        r.log.clear();
        putFeats(r, "NoName", "<ShaderFeatures><Device><Key>A</Key><Value>true</Value></Device></ShaderFeatures>");
        r.mgr.reloadShaderFeatures("NoName");
        CHECK(r.log.back() == "msg 131 Shader features file corrupted!\n");
    }
    {  // <Value> sin <Key> previa se ignora; hay un tope de 0xfe features
        Rig r;
        std::string xml = "<ShaderFeatures><Device name=\"Big\"><Value>true</Value>";
        for (int i = 0; i < 256; ++i) xml += "<Key>F" + std::to_string(i) + "</Key><Value>true</Value>";
        xml += "</Device></ShaderFeatures>";
        putFeats(r, "Big", xml);
        r.mgr.reloadShaderFeatures("Big");
        CHECK(r.mgr.shaderFeatureFromString("F0", false) == 0 && r.mgr.shaderFeatureFromString("F253", false) == 253);
        CHECK(r.mgr.shaderFeatureFromString("F254", false) == kUnknownFeatureId);
        int tooMany = 0;
        for (const auto& l : r.log) tooMany += l == "msg 122 Too many shader features (max 254 supported)!";
        CHECK(tooMany == 2);
        CHECK(r.mgr.supportedFeatures().words[7] == 0x3fffffffu);  // ids 224..253
    }
}

void testLoadShaderFlow() {
    Rig r;
    r.mgr.declareFeature("FOG", 1);
    r.mgr.declareFeature("NIGHT", 2);
    r.store.put("V.vsh", "V_BODY //inc\n//%include common");
    r.store.put("F.fsh", "F_BODY");
    r.store.put("common", "//%precompile FOG, -NIGHT\n");  // el include aporta la directiva: ParseFeatures corre sobre el texto expandido

    FeatureSet req = setOf({2});
    ShaderEntry* s = r.mgr.loadShader("V.vsh", "F.fsh", req);
    CHECK(s && s->refCount == 1 && s->vertexName == "V.vsh" && s->fragmentName == "F.fsh");
    CHECK(r.mgr.shaderCount() == 1);
    EXPECT_CALLS(r.log, "read V.vsh", "read F.fsh", "read common", "apply 1");
    CHECK(s->featurePairs.size() == 1);
    CHECK(s->featurePairs[0].first == setOf({1}));
    FeatureSet allButNight;
    allButNight.words.fill(0xffffffffu);
    allButNight.words[0] &= ~(1u << 2);
    CHECK(s->featurePairs[0].second == allButNight);
    CHECK(r.backend.lastApplied.size() == 1 && r.backend.lastApplied[0] == combineFeatureSets(s->featurePairs[0], req));

    r.log.clear();
    ShaderEntry* again = r.mgr.loadShader("V.vsh", "F.fsh", setOf({}));  // ya cargado: no vuelve a leer ni a parsear
    CHECK(again == s && s->refCount == 2);
    EXPECT_CALLS(r.log, "apply 1");

    r.log.clear();
    r.mgr.releaseShader(s);
    CHECK(s->refCount == 1 && r.mgr.shaderCount() == 1);
    EXPECT_CALLS(r.log);
    r.mgr.releaseShader(s);
    EXPECT_CALLS(r.log, "destroy V.vsh_F.fsh");
    CHECK(r.mgr.shaderCount() == 0);
    r.mgr.releaseShader(nullptr);  // se ignora
}

void testLoadShaderMissingFiles() {
    {
        Rig r;  // falta el de vertices: ni se intenta leer el de fragmentos
        ShaderEntry* s = r.mgr.loadShader("V.vsh", "F.fsh", FeatureSet{});
        CHECK(s != nullptr);
        EXPECT_CALLS(r.log, "read V.vsh", "msg 234 Failed to load vertex shader file source: V.vsh\n", "errorSources", "apply 0");
    }
    {
        Rig r;  // falta el de fragmentos: se sustituyen las dos fuentes
        r.store.put("V.vsh", "VV");
        r.mgr.loadShader("V.vsh", "F.fsh", FeatureSet{});
        EXPECT_CALLS(r.log, "read V.vsh", "read F.fsh", "msg 239 Failed to load fragment shader file source: F.fsh\n", "errorSources",
                     "apply 0");
    }
}

void testReleaseErrors() {
    Rig r;
    ShaderEntry stranger;
    stranger.vertexName = "X";
    stranger.fragmentName = "Y";
    r.mgr.releaseShader(&stranger);
    EXPECT_CALLS(r.log, "msg 288 Trying to release unmapped shader X/Y!");

    r.log.clear();
    r.store.put("X", "x");
    r.store.put("Y", "y");
    ShaderEntry* real = r.mgr.loadShader("X", "Y", FeatureSet{});
    r.log.clear();
    r.mgr.releaseShader(&stranger);  // misma clave, otro puntero
    EXPECT_CALLS(r.log, "msg 283 Trying to release shader with mismatching pointer!\n");
    CHECK(real->refCount == 1);

    real->refCount = 0;  // contador ya en 0 (o negativo): al soltar se destruye igualmente (old < 1)
    r.log.clear();
    r.mgr.releaseShader(real);
    EXPECT_CALLS(r.log, "destroy X_Y");
}

// --- final de ReloadShaderFeatures, soportadas, variaciones y handleVolatile ------------------------------------------------------

const char* kFbfFeats = "<ShaderFeatures><Device name=\"Dev\"><Key>FOG</Key><Value>true</Value><Key>FRAMEBUFFER_FETCH</Key><Value>true</Value>"
                        "</Device></ShaderFeatures>";

void testReloadClearsFramebufferFetch() {
    const auto reload = [](int context, bool fetch) {
        Rig r;
        putFeats(r, "Dev", kFbfFeats);
        r.mgr.setFeatureCaps(ShaderManagerCaps{context, fetch});
        r.mgr.reloadShaderFeatures("Dev");
        return r.mgr.supportedFeatures();
    };
    CHECK(reload(0, false) == setOf({0, 1}));  // sin contexto GL no se toca
    CHECK(reload(0, true) == setOf({0, 1}));
    CHECK(reload(1, false) == setOf({0}));     // con contexto y sin framebuffer fetch: FRAMEBUFFER_FETCH (id 1) deja de estar soportada
    CHECK(reload(4, false) == setOf({0}));     // cualquier contexto distinto de 0
    CHECK(reload(1, true) == setOf({0, 1}));
    {
        Rig r;  // por omision (sin setFeatureCaps) es "sin contexto"
        putFeats(r, "Dev", kFbfFeats);
        r.mgr.reloadShaderFeatures("Dev");
        CHECK(r.mgr.supportedFeatures() == setOf({0, 1}));
        CHECK(r.mgr.featureVar(kFramebufferFetchVar) == 1);
        r.mgr.reloadShaderFeatures("Nope");  // cada recarga empieza con las palabras de soportadas a cero
        CHECK(r.mgr.supportedFeatures() == setOf({}));
    }
}

void testSupportedFeatureSetters() {
    Rig r;
    r.mgr.setSupportedFeature(3, true);
    r.mgr.setSupportedFeature(40, true);
    r.mgr.setSupportedFeature(255, true);
    CHECK(r.mgr.supportedFeatures() == setOf({3, 40, 255}));
    r.mgr.setSupportedFeature(40, false);
    r.mgr.setSupportedFeature(256, true);  // fuera de rango: se ignora
    CHECK(r.mgr.supportedFeatures() == setOf({3, 255}));
    // updateSupportedFeatures usa el id resuelto de FRAMEBUFFER_FETCH
    r.mgr.declareFeature("FRAMEBUFFER_FETCH", 3);
    r.mgr.updateShaderFeatureVars(false);
    r.mgr.updateSupportedFeatures();  // sin contexto: nada
    CHECK(r.mgr.supportedFeatures() == setOf({3, 255}));
    r.mgr.setFeatureCaps(ShaderManagerCaps{1, false});
    r.mgr.updateSupportedFeatures();
    CHECK(r.mgr.supportedFeatures() == setOf({255}));
    // sin declarar, el id es 0xff y se borra ese bit (como en el original)
    Rig u;
    u.mgr.setSupportedFeature(255, true);
    u.mgr.setSupportedFeature(7, true);
    u.mgr.updateShaderFeatureVars(false);
    u.mgr.setFeatureCaps(ShaderManagerCaps{1, false});
    u.mgr.updateSupportedFeatures();
    CHECK(u.mgr.supportedFeatures() == setOf({7}));
}

void testClearAllAndHandleVolatile() {
    Rig r;
    r.store.put("C.vsh", "c");
    r.store.put("C.fsh", "c");
    r.store.put("A.vsh", "a");
    r.store.put("A.fsh", "a");
    r.mgr.loadShader("C.vsh", "C.fsh", FeatureSet{});
    r.mgr.loadShader("A.vsh", "A.fsh", FeatureSet{});
    r.log.clear();
    r.mgr.clearAllShaderVariations();
    EXPECT_CALLS(r.log, "clear A.vsh_A.fsh", "clear C.vsh_C.fsh");  // en orden de clave
    r.backend.keysFor["A.vsh_A.fsh"] = {setOf({1}), setOf({2, 3})};
    r.log.clear();
    r.mgr.handleVolatile();
    EXPECT_CALLS(r.log, "keys A.vsh_A.fsh", "clear A.vsh_A.fsh", "apply 2", "keys C.vsh_C.fsh", "clear C.vsh_C.fsh", "apply 0");
    // las claves se piden antes de borrar y se pasan tal cual
    r.backend.keysFor["C.vsh_C.fsh"] = {setOf({4})};
    r.log.clear();
    r.mgr.handleVolatile();
    CHECK(r.log[2] == "apply 2" && r.log[5] == "apply 1" && r.backend.lastApplied == std::vector<FeatureSet>{setOf({4})});
    Rig empty;
    empty.mgr.clearAllShaderVariations();
    empty.mgr.handleVolatile();
    CHECK(empty.log.empty());
}

void testSourceProvider() {
    Rig r;
    putFeats(r, "Dev", "<ShaderFeatures><Device name=\"Dev\"><Key>A</Key><Value>true</Value><Key>B</Key><Value>true</Value>"
                       "<Key>C</Key><Value>false</Value></Device></ShaderFeatures>");
    r.mgr.reloadShaderFeatures("Dev");  // A=0, B=1, C=2
    std::string out = "x";
    r.mgr.writeFeatureDefines(setOf({2, 0, 9}), out);  // 9 no esta declarada
    CHECK(out == "x#ifndef A\n#define A\n#endif\n#ifndef C\n#define C\n#endif\n");  // en orden de id
    out.clear();
    r.mgr.writeFeatureDefines(setOf({}), out);
    CHECK(out.empty());

    r.store.put("main", "M //%include inc");
    r.store.put("inc", "I");
    std::string src;
    CHECK(r.mgr.loadSource("main", src) && src == "M //%include inc");
    CHECK(!r.mgr.loadSource("nope", src));
    r.mgr.expandIncludes(src);
    CHECK(src == "M I");
    CHECK(!r.mgr.forceHighPrecision());
    r.mgr.setForceHighPrecision(true);
    CHECK(r.mgr.forceHighPrecision());
    const IShaderSourceProvider& p = r.mgr;
    CHECK(&p.supportedFeatures() == &r.mgr.supportedFeatures());
}

// --- integracion: ShaderManager + ShaderBackendGL + ShaderGL con un GL falso ---------------------------------------------------------

struct MiniGl : IShaderGlApi {
    Calls& log;
    std::uint32_t next = 1;
    std::vector<std::string> sources;
    explicit MiniGl(Calls& l) : log(l) {}
    std::uint32_t createShader(gl::Enum) override { return next++; }
    void shaderSource(std::uint32_t, const char* s) override { sources.push_back(s); }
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
    void deleteProgram(std::uint32_t p) override { log.push_back("deleteProgram " + std::to_string(p)); }
    gl::Enum getError() override { return gl::kNoError; }
    void getIntegerv(gl::Enum, int* out) override { *out = 0; }
    void programBinary(bool, std::uint32_t, std::uint32_t, const void*, int) override {}
    void getProgramBinary(bool, std::uint32_t, int, int*, std::uint32_t*, void*) override {}
};
struct MiniGate : ICompileInfoGate {
    bool isBlocked(bool) override { return false; }
    void add(bool) override {}
};
struct MiniCache : IBinaryCacheStore {
    void prepareDirectory() override {}
    bool exists(const std::string&) override { return false; }
    std::optional<std::vector<std::uint8_t>> read(const std::string&) override { return std::nullopt; }
    bool write(const std::string&, const std::uint8_t*, std::size_t) override { return false; }
    bool listKeys(std::vector<std::string>&) override { return false; }
    void remove(const std::string&) override {}
};
struct MiniHasher : IHasher {
    std::string md5Hex(std::string_view, std::string_view) override { return ""; }
};
struct MiniHooks : IShaderHooks {
    void flipPrecision(std::string&) override {}
    int attributeLayoutIndex(std::uint32_t, int) override { return 0; }
    std::unique_ptr<IShaderUniformCache> createUniformCache(std::uint32_t) override { return std::make_unique<IShaderUniformCache>(); }
};

struct GlRig {
    Calls log;
    FakeLog logger{log};
    FakeMessages msg{log};
    FakeStore store{log};
    FakeInflater inflater;
    MiniGl gl{log};
    MiniGate gate;
    MiniCache cache;
    MiniHasher hasher;
    MiniHooks hooks;
    ShaderCaps caps;
    ShaderGlobals globals;
    VolatileManager vm;
    ShaderBackendGL backend{ShaderServices{gl, logger, gate, msg, cache, hasher, hooks, caps, globals}, vm};
    ShaderManager mgr{ShaderManagerServices{store, inflater, logger, msg, backend, kKey}};
    GlRig() {
        caps.glMajorVersion = 2;
        backend.attach(mgr);
    }
};

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

int programDeletes(const Calls& log) {
    int count = 0;
    for (const auto& c : log) count += c.rfind("deleteProgram", 0) == 0 ? 1 : 0;
    return count;
}

void testGlIntegration() {
    GlRig r;
    r.store.files["feats/Dev.feats"] = cryptFeaturesFile(bytesOf(
        "<ShaderFeatures><Device name=\"Dev\"><Key>FOG</Key><Value>true</Value><Key>NIGHT</Key><Value>true</Value>"
        "<Key>RAIN</Key><Value>false</Value></Device></ShaderFeatures>"));
    r.mgr.reloadShaderFeatures("Dev");  // FOG=0, NIGHT=1, RAIN=2 (no soportada)
    r.store.put("V.vsh", "V //%include c");
    r.store.put("c", "//%feature FOG\n//%feature NIGHT\n//%feature RAIN\n//%precompile [FOG], NIGHT, [RAIN]\n");
    r.store.put("F.fsh", "F");
    ShaderEntry* s = r.mgr.loadShader("V.vsh", "F.fsh", FeatureSet{});
    ShaderGL* gl = s ? r.backend.shaderFor(*s) : nullptr;
    CHECK(gl != nullptr);
    if (!gl) return;
    // 4 combinaciones de [FOG] y [RAIN]; RAIN no esta soportada, asi que quedan 2 claves: {NIGHT} (la primera combinacion es la vacia) y {FOG, NIGHT}
    CHECK(gl->variationCount() == 2);
    CHECK(gl->variation(0)->key() == setOf({1}) && gl->variation(1)->key() == setOf({0, 1}));
    CHECK(r.gl.sources.size() == 4);
    CHECK(contains(r.gl.sources[0], "\n#ifndef NIGHT\n#define NIGHT\n#endif\n\n\n#define MT_VERTEX_SHADER\nV //%feature FOG\n"));
    CHECK(!contains(r.gl.sources[0], "#define FOG") && !contains(r.gl.sources[0], "#define RAIN"));
    CHECK(contains(r.gl.sources[2], "#ifndef FOG\n#define FOG\n#endif\n#ifndef NIGHT\n#define NIGHT\n#endif\n"));
    CHECK(contains(r.gl.sources[3], "\n\n#define MT_FRAGMENT_SHADER\nF"));
    // todos los objetos volatiles (shader y variaciones) tienen al gestor como handler
    const VolatileHandler* handler = &r.mgr;
    CHECK(r.vm.objectCount() == 3);
    CHECK(gl->volatileObject().handler() == handler && gl->variation(1)->volatileObject().handler() == handler);
    CHECK(gl->getVariation(setOf({0, 1, 2})) == 1);  // RAIN se cae por no estar soportada

    // contexto perdido: el gestor recrea las variaciones con las mismas claves y sin borrar programas (ya no existen)
    const std::uint32_t oldProgram = gl->variation(0)->program();
    r.log.clear();
    r.vm.invalidateAllObjects();
    r.vm.handleAllObjects();
    CHECK(gl->variationCount() == 2);
    CHECK(gl->variation(0)->key() == setOf({1}) && gl->variation(1)->key() == setOf({0, 1}));
    CHECK(gl->variation(0)->program() != 0 && gl->variation(0)->program() != oldProgram);
    CHECK(programDeletes(r.log) == 0);
    CHECK(r.vm.objectCount() == 3 && r.vm.invalidObjectCount() == 1);  // solo sigue invalido el objeto del shader

    // ClearAllShaderVariations: con contexto vivo si se borran los programas
    r.log.clear();
    r.mgr.clearAllShaderVariations();
    CHECK(gl->variationCount() == 0 && programDeletes(r.log) == 2);
    CHECK(r.vm.objectCount() == 1);
    r.mgr.releaseShader(s);
    CHECK(r.backend.shaderCount() == 0 && r.vm.objectCount() == 0);
}

void testBackendWithoutManager() {
    Calls log;
    FakeLog logger{log};
    FakeMessages msg{log};
    MiniGl gl{log};
    MiniGate gate;
    MiniCache cache;
    MiniHasher hasher;
    MiniHooks hooks;
    ShaderCaps caps;
    ShaderGlobals globals;
    globals.errorVertexSource = "EV";
    globals.errorFragmentSource = "EF";
    VolatileManager vm;
    ShaderBackendGL backend{ShaderServices{gl, logger, gate, msg, cache, hasher, hooks, caps, globals}, vm};
    ShaderEntry e;
    backend.applyFeatureSets(e, {FeatureSet{}});  // sin gestor enlazado: no hace nada
    CHECK(backend.shaderCount() == 0 && backend.shaderFor(e) == nullptr && backend.variationKeys(e).empty());
    backend.clearVariations(e);
    std::string vs, fs;
    backend.errorSources(vs, fs);
    CHECK(vs == "EV" && fs == "EF");
}

}  // namespace

void testFeatureVars() {
    CHECK(kShaderFeatureVarCount == 190);
    CHECK(std::string(kShaderFeatureVarNames[0]) == "FOG" && std::string(kShaderFeatureVarNames[50]) == "FRAMEBUFFER_FETCH" &&
          std::string(kShaderFeatureVarNames[189]) == "MOTION_BLUR_CAMERA_WRITE_ALPHA");
    Rig r;
    CHECK(r.mgr.featureVar(190) == kUnknownFeatureId);
    // declaramos todas en orden inverso: cada global recibe el id de SU nombre, no el de su posicion
    for (std::size_t i = 0; i < kShaderFeatureVarCount; ++i) r.mgr.declareFeature(kShaderFeatureVarNames[i], static_cast<std::uint32_t>(189 - i));
    r.mgr.updateShaderFeatureVars(false);
    for (std::size_t i = 0; i < kShaderFeatureVarCount; ++i) CHECK(r.mgr.featureVar(i) == 189 - i);
    CHECK(r.log.empty());
    // una desaparecida: queda en 0xff y, con report, avisa una sola vez
    ShaderManager& m = r.mgr;
    m.reloadShaderFeatures("Nope");  // vacia la tabla (+ 3 + 190 mensajes)
    r.log.clear();
    m.declareFeature("FOG", 5);
    m.updateShaderFeatureVars(true);
    CHECK(m.featureVar(0) == 5 && m.featureVar(1) == kUnknownFeatureId);
    CHECK(r.log.size() == kShaderFeatureVarCount - 1);
}

int main() {
    testDecode();
    testLoadFileSource();
    testIncludes();
    testFeatures();
    testCombine();
    testGate();
    testKey();
    testFeaturesCrypt();
    testFeaturesXml();
    testReloadFeatures();
    testFeatureVars();
    testCombinations();
    testAttributeIds();
    testParseFeatures();
    testParseAttributes();
    testLoadShaderFlow();
    testLoadShaderMissingFiles();
    testReleaseErrors();
    testReloadClearsFramebufferFetch();
    testSupportedFeatureSetters();
    testClearAllAndHandleVolatile();
    testSourceProvider();
    testGlIntegration();
    testBackendWithoutManager();
    if (failures == 0) std::printf("rr3_shader_manager_tests: OK\n");
    return failures == 0 ? 0 : 1;
}
