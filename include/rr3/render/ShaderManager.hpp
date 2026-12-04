// rr3::render::ShaderManager - reconstruccion parcial de mtShaderManager y de la lectura de archivos de shader (mtShader),
// src/mt3D/mtShaderManager.cpp y mtShader.cpp del original (RR3 14.0.1).
//
// Fuente: pseudo-C de Ghidra de las funciones 0x12c3820..0x12cd108 (direcciones con base de carga 0x100000) con nombres trasladados
// desde una version anterior (7.6.0). Estado: RECONSTRUCTED + TESTED con
// dobles de prueba; NADA esta VERIFIED contra el binario en ejecucion.
//
// Reconstruido: LoadFileSource, el decodificador de archivos (los nombres DeScrambleData/ScrambleData estan al reves: la funcion
// `mtShader::ScrambleData` es la que DESCIFRA), ProcessIncludes, ShaderFeatureFromString, ShaderFeaturesFromStringList,
// LoadShader, ReleaseShader, ParseFeatures (directivas //%feature, //%debugfeature, //%debugshader, //%precompile, //%attributeID) y el
// contador de avisos de compilacion (IsCompileInfoBlocked / AddCompileInfoCount / UnblockCompileInfo).
//
// NO reconstruido: mtShaderManager::UpdateShaderFeatureVars (15 664 bytes), ReloadShaderFeatures, ClearAllShaderVariations, la
// carga del archivo de features y la transformacion de ruta de DeScrambleData (inserta un prefijo; no se leyo). Entran por
// IShaderBackend / IShaderFileStore.
//
// La clave de cifrado de los archivos de shader esta en rr3/render/ShaderKey.hpp; el gestor la recibe por inyeccion (las pruebas usan una sintetica).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rr3/render/ShaderFeatureVars.hpp"
#include "rr3/render/ShaderGL.hpp"
#include "rr3/render/ShaderFeaturesFile.hpp"

namespace rr3::render {

// --- conjuntos de features -------------------------------------------------------------------------------------------------------

// 0x24 bytes: un entero de cabecera (+0) y 8 palabras de bits (+4); la feature `id` es el bit id%32 de la palabra id/32 (id 0xff = "desconocida",
// tambien se marca). Lo escribe ShaderFeaturesFromStringList y lo combina LoadShader.
struct FeatureSet {
    std::uint32_t header = 0;
    std::array<std::uint32_t, 8> words{};
    bool operator==(const FeatureSet&) const = default;
};
inline constexpr std::uint32_t kUnknownFeatureId = 0xff;

// Elemento de 0x48 bytes del vector de +0xc0 de mtShader: dos FeatureSet que rellena ParseFeatures: `first` = features que se encienden (obligatorias | opcionales), `second` = mascara de las permitidas (todo 1 menos las apagadas).
struct FeatureSetPair {
    FeatureSet first;
    FeatureSet second;
};

// LoadShader: cabecera = la del conjunto pedido; palabras = (pair.first | pedido) & pair.second, palabra a palabra.
FeatureSet combineFeatureSets(const FeatureSetPair& pair, const FeatureSet& requested);

// --- archivos de shader ----------------------------------------------------------------------------------------------------------

class IShaderFileStore {
public:
    virtual ~IShaderFileStore() = default;
    // Asset::LoadReadOnlyMappedFile(ruta, 1) tras DeScrambleData (que antepone un prefijo a la ruta). nullopt si no existe.
    virtual std::optional<std::vector<std::uint8_t>> readFile(const std::string& name) = 0;
};

// FUN_016c0b18: zlib uncompress(dest, &destLen, src, srcLen). Devuelve el codigo de zlib (0 = Z_OK, -3 Z_DATA_ERROR, -4 Z_MEM_ERROR, -5 Z_BUF_ERROR).
class IInflater {
public:
    virtual ~IInflater() = default;
    virtual int uncompress(std::uint8_t* dest, std::uint32_t* destLen, const std::uint8_t* src, std::uint32_t srcLen) = 0;
};

inline constexpr std::uint32_t kMaxShaderFileSize = 0x40000;  // el tamano descomprimido (4 primeros bytes) debe ser <= esto

// mtShader::ScrambleData (0x12c5364): XOR ciclico con `key` (la cadena se recorre con indice que vuelve a 0 al llegar al final), los 4 primeros
// bytes son el tamano descomprimido (little endian, <= 0x40000) y el resto es zlib. Devuelve el texto o nullopt si falla; los errores de zlib
// se informan con log.info-equivalente (aqui `log.error`, el original usa printf_info).
// Un archivo de menos de 4 bytes: el original lee basura; aqui es un fallo.
std::optional<std::string> decodeShaderFile(const std::vector<std::uint8_t>& data, std::string_view key, IInflater& inflater, IShaderLog& log);

// mtShader::LoadFileSource (0x12c3ac8). false solo si no hay archivo. Si no se puede descifrar, avisa y usa el contenido tal cual. Como el
// original asigna con `string::assign(const char*)`, el resultado se corta en el primer NUL.
bool loadFileSource(IShaderFileStore& store, IInflater& inflater, IShaderLog& log, std::string_view key, const std::string& name,
                    std::string& out);

// mtShader::ProcessIncludes (0x12c3820): sustituye cada directiva "//%include <nombre>" (el nombre acaba en espacio, tab, CR o LF o en el
// final del texto) por el contenido del archivo y vuelve a buscar desde el mismo punto, asi que los includes anidados se expanden (y uno
// recursivo no termina, como en el original). Si falla la carga, avisa y sigue buscando DESPUES del nombre sin tocar la directiva.
void processIncludes(std::string& source, const std::function<bool(const std::string&, std::string&)>& loader, IShaderLog& log);

// --- gestor ------------------------------------------------------------------------------------------------------------------------

// Atributo de vertices declarado en el shader con "//%attributeID" (elemento de 0x20 bytes del vector de +0xd8: string + id).
struct ShaderAttribute {
    std::string name;
    int id = 0;  // valor de FUN_00c7e3e0 (0 = MT_POS ... 0x13 = MT_LIGHTMAP_SCALE_BIAS)
};

struct ShaderEntry {
    std::string vertexName;                      // +0x40
    std::string fragmentName;                    // +0x58
    FeatureSet allFeatures;                      // +0x70: features nombradas con "//%feature" o "//%debugfeature" (nombre propio)
    FeatureSet debugFeatures;                    // +0x94: las de "//%debugfeature" (nombre propio)
    bool debugShader = false;                    // +0xb8: "//%debugshader"
    std::vector<FeatureSetPair> featurePairs;    // +0xc0..+0xc8 (lo rellena ParseFeatures)
    std::vector<ShaderAttribute> attributes;     // +0xd8..+0xe0, ordenado por id al final de ParseFeatures
    int refCount = 0;                            // +0xf0
    void* backendData = nullptr;                 // libre para el backend (en el original el objeto es la subclase mtShaderGL)
};

// FUN_00c7e3e0 (con longitud 0, es decir comparacion completa): nombre de atributo -> id, o -1 si no existe.
// MT_POS 0, MT_POS4 1, MT_NORMAL 2, MT_TANGENT 3, MT_BITANGENT 4, MT_COLOUR 5, MT_INDEX 6, MT_UV_0..3 7..10, MT_USER_0..3 0xb..0xe,
// MT_POS2 0xf, MT_MODEL_TO_PROJ 0x10, MT_MODEL_TO_WORLD 0x11, MT_BBOX_SIZE 0x12, MT_LIGHTMAP_SCALE_BIAS 0x13.
int attributeIdFromName(const std::string& name);

// FUN_012c4e98: todas las combinaciones de los ids dados, como conjuntos de features. Para k = 0..n, mascara de n bits con los k ultimos a 1
// y std::next_permutation (el simbolo del pseudo-C lo dice) hasta agotarla: devuelve 2^n conjuntos, el primero vacio. Con una lista vacia
// devuelve un unico conjunto vacio.
std::vector<FeatureSet> featureCombinations(const std::vector<std::uint32_t>& ids);

class IShaderBackend {
public:
    virtual ~IShaderBackend() = default;
    virtual void errorSources(std::string& vertex, std::string& fragment) = 0;   // vtable +0x08 = mtShaderGL::GetErrorShader (0x138740c)
    virtual void applyFeatureSets(ShaderEntry& shader, const std::vector<FeatureSet>& sets) = 0;  // vtable +0x20 (nombre inferido)
    virtual void destroy(ShaderEntry& shader) = 0;
};

// Contador de avisos de compilacion (mtShaderManager +0x7c..+0x88). Un limite negativo = sin limite.
class CompileInfoGate : public ICompileInfoGate {
public:
    explicit CompileInfoGate(IShaderLog& log) : log_(log) {}
    bool isBlocked(bool isError) override;     // 0x12cd0c4: limite >= 0 y contador >= limite
    void add(bool isError) override;           // 0x12cd108: suma solo si el limite es >= 0
    void unblock();                            // 0x12cd064: informa de los ocultos y restablece (limites -1, contadores 0)
    void setLimits(int errors, int warnings) { errorLimit_ = errors; warningLimit_ = warnings; }  // nombre propio (quien lo escribe no se ha leido)
    int errorCount() const { return errorCount_; }
    int warningCount() const { return warningCount_; }

private:
    IShaderLog& log_;
    int errorLimit_ = -1;     // +0x7c
    int warningLimit_ = -1;   // +0x80
    int errorCount_ = 0;      // +0x84
    int warningCount_ = 0;    // +0x88
};

struct ShaderManagerServices {
    IShaderFileStore& files;
    IInflater& inflater;
    IShaderLog& log;
    IMessageSink& messages;
    IShaderBackend& backend;
    std::string scrambleKey;  // cadena de PTR_PTR_020766e0: ver kShaderScrambleKey en rr3/render/ShaderKey.hpp
};

class ShaderManager {
public:
    explicit ShaderManager(ShaderManagerServices services) : s_(std::move(services)) {}

    // Tabla de features (mtShaderManager +0x28). La llena el archivo de features (no reconstruido).
    void declareFeature(const std::string& name, std::uint32_t id) { features_[name] = id; }

    // 0x12caea0 + 0x12cb004: vacia la tabla y el conjunto de soportadas y carga "feats/<nombre>.feats" (RC4 + XML, ver ShaderFeaturesFile.hpp).
    // Cada <Key> nuevo recibe el siguiente id (0..0xfd; mas -> error "Too many shader features"); un <Value> "true" (sin distinguir mayusculas)
    // marca la feature como soportada. Claves repetidas se ignoran. Al final llama a updateShaderFeatureVars. NO reconstruido: el
    // final de la funcion borra un bit de soportadas (la global PTR_DAT_02076888 es la de FRAMEBUFFER_FETCH) segun dos globales sin identificar.
    void reloadShaderFeatures(const std::string& deviceName);
    // 0x12c7170: resuelve el id de cada una de las 190 features de kShaderFeatureVarNames (ShaderFeatureFromString(nombre, report)) y
    // lo guarda en las globales del original, aqui `featureVar(i)`. `report` = param_2 & 1: reloadShaderFeatures la llama con true si no
    // hay archivo (el "failed" de antes) y con false en el camino normal (inferido; el pseudo-C no muestra este argumento).
    void updateShaderFeatureVars(bool report);
    std::uint32_t featureVar(std::size_t index) const { return index < kShaderFeatureVarCount ? featureVars_[index] : kUnknownFeatureId; }
    const FeatureSet& supportedFeatures() const { return supported_; }  // +0x58 (cabecera) y +0x5c (palabras)
    std::string featureName(std::uint32_t id) const;                    // arbol id -> nombre de +0x10 ("" si no existe)

    // 0x12cc234: id de la feature o 0xff. Con `report` muestra el error "Undeclared shader feature".
    std::uint32_t shaderFeatureFromString(const std::string& name, bool report) const;
    // 0x12cc2b8: marca una feature por cada elemento de la lista. El texto se parte con los delimitadores ", " (inferido: el decompilador
    // perdio el argumento de la cadena y el nombre de la funcion de corte).
    FeatureSet shaderFeaturesFromStringList(const std::string& list, bool report) const;
    static std::vector<std::string> splitFeatureList(const std::string& list);

    // 0x12cbb0c: devuelve el shader de la pareja (vertice, fragmento), creandolo y leyendolo si hace falta; suma una referencia.
    ShaderEntry* loadShader(const std::string& vertexName, const std::string& fragmentName, const FeatureSet& requested);
    // 0x12cc04c: resta una referencia; al llegar a 0 destruye y borra. nullptr se ignora.
    void releaseShader(ShaderEntry* shader);

    std::size_t shaderCount() const { return shaders_.size(); }
    CompileInfoGate& gate() { return gate_; }

    static std::string makeKey(const std::string& vertexName, const std::string& fragmentName);  // FUN_012cb9c8: vertice + "_" + fragmento

    // mtShader::ParseFeatures (0x12c3c10): lee las directivas "//%..." de una fuente (ya con los includes expandidos) y rellena `shader`.
    // En el original es un metodo de mtShader que consulta el gestor global (PTR_DAT_02073038); aqui se pasa el gestor.
    //   //%feature X / //%debugfeature X : marca X en allFeatures (y en debugFeatures la segunda). Feature no declarada: error y id 0xff.
    //   //%debugshader                   : debugShader = true.
    //   //%precompile LISTA              : LISTA = elementos separados por ", ". `X` obligatoria, `-X` obligatoriamente apagada, `[X]` y
    //                                     `[-X]` opcionales (se generan todas las combinaciones). Cada combinacion anade un par
    //                                     {primero = obligatorias | opcionales_on, segundo = todo 1 menos apagadas y opcionales_off},
    //                                     sin duplicados (se comparan solo las palabras, no las cabeceras).
    //   //%attributeID MT_xxx            : en la misma linea, "<tipo> <nombre>;" antes de la directiva. Registra (nombre, id).
    // Al final ordena los atributos por id.
    void parseFeatures(ShaderEntry& shader, const std::string& source);

private:
    ShaderManagerServices s_;
    std::map<std::string, std::uint32_t> features_;
    std::map<std::uint32_t, std::string> featureNames_;  // +0x10
    FeatureSet supported_;
    std::array<std::uint32_t, kShaderFeatureVarCount> featureVars_{};  // globales PTR_DAT_02076700...
    std::map<std::string, std::unique_ptr<ShaderEntry>> shaders_;
    CompileInfoGate gate_{s_.log};
};

}  // namespace rr3::render
