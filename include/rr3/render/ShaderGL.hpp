// rr3::render::ShaderGL - reconstruccion de mtShaderGL (src/mt3D/OpenGL/PP/mtShaderGL.cpp del original, RR3 14.0.1), de su variacion
// mtShaderVariationGL y de la parte de las bases mtShader / mtShader::mtShaderVariation que usan.
//
// Fuente: pseudo-C de Ghidra de 0x1384134..0x1387444 y 0x1388144..0x13890ac (mtShaderGL), 0x12c3570..0x12c377c y 0x12c585c (mtShader),
// direcciones con base de carga 0x100000, con nombres trasladados desde una version anterior (7.6.0). Los slots de las vtables se han
// comprobado leyendo las reubicaciones del binario: mtShaderGL +0x00 GetVariation (0x1388238), +0x08 GetErrorShader (0x138740c),
// +0x10/+0x18 destructores, +0x20 FUN_01387444 (aqui createVariations), +0x28 toggleVertexArrays; mtShaderVariationGL +0x10 createUniforms
// (0x13890ac); el slot +0x10 de los dos VolatileObject es 0xd85a98 (devuelve true). Estado: RECONSTRUCTED + TESTED (pruebas propias con
// un GL falso); NADA esta VERIFIED contra el binario en ejecucion.
//
// Reconstruido: constructor (0x1384134; 0x13842b0 es el mismo con handler nulo) y destructor, variaciones (GetVariation, CreateVariations,
// borrado FUN_012c377c, destructor de la variacion 0x1384b20, createUniforms), defines comunes (FUN_01384384), sustitucion de cadenas
// (FUN_013845f8), precision forzada a highp (FUN_01388144), GetErrorShader, compilacion de un shader (FUN_01385974), printShaderInfoLog,
// printSourceWithLineNumbers, loadProgram, loadProgramFromSrc, InitCache, GetSourceMd5, LoadCachedBinary, StoreCachedBinary y
// CleanupBinaryCache.
//
// NO reconstruido: getAttributeLayoutIndex, toggleVertexArrays, loadShader (lee un "MSL" cifrado de la cache; no se ha visto usado en
// Android), el cambio de precision FUN_01386100, los nombres de la ruta/extension de la cache, la caja de uniformes mtShaderUniformCacheGL
// (FUN_012f936c) y el texto de los shaders de error (globales DAT_020a9840/DAT_020a9860, se rellenan fuera de este modulo). Todo eso entra
// por IShaderHooks / IBinaryCacheStore / ShaderGlobals.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "rr3/render/Backend.hpp"
#include "rr3/render/ShaderFeatureSet.hpp"
#include "rr3/render/VolatileManager.hpp"

namespace rr3::render {

// Llamadas a OpenGL que usa mtShaderGL (envoltorios wrapper_gl* del original).
class IShaderGlApi {
public:
    virtual ~IShaderGlApi() = default;
    virtual std::uint32_t createShader(gl::Enum type) = 0;                                     // wrapper_glCreateShader
    virtual void shaderSource(std::uint32_t shader, const char* source) = 0;                   // wrapper_glShaderSource(count=1, length=null)
    virtual void compileShader(std::uint32_t shader) = 0;                                      // wrapper_glCompileShader
    virtual void getShaderiv(std::uint32_t shader, gl::Enum pname, int* out) = 0;              // wrapper_glGetShaderiv
    virtual std::string getShaderInfoLog(std::uint32_t shader, int length) = 0;                // wrapper_glGetShaderInfoLog
    virtual void deleteShader(std::uint32_t shader) = 0;                                       // wrapper_glDeleteShader
    virtual std::uint32_t createProgram() = 0;                                                 // wrapper_glCreateProgram
    virtual void programParameteri(std::uint32_t program, gl::Enum pname, int value) = 0;      // wrapper_glProgramParameteriMT
    virtual void attachShader(std::uint32_t program, std::uint32_t shader) = 0;                // wrapper_glAttachShader
    virtual void linkProgram(std::uint32_t program) = 0;                                       // wrapper_glLinkProgram
    virtual void getProgramiv(std::uint32_t program, gl::Enum pname, int* out) = 0;            // wrapper_glGetProgramiv
    virtual std::string getProgramInfoLog(std::uint32_t program, int length) = 0;              // wrapper_glGetProgramInfoLog
    virtual void deleteProgram(std::uint32_t program) = 0;                                     // wrapper_glDeleteProgram
    virtual gl::Enum getError() = 0;                                                           // wrapper_glGetError
    virtual void getIntegerv(gl::Enum pname, int* out) = 0;                                    // wrapper_glGetIntegerv
    // glProgramBinary (nucleo) y glProgramBinaryOES comparten firma; `core` elige cual de los dos envoltorios se usa.
    virtual void programBinary(bool core, std::uint32_t program, std::uint32_t format, const void* data, int length) = 0;
    // glGetProgramBinary / glGetProgramBinaryOES(program, bufSize, &length, &format, buffer)
    virtual void getProgramBinary(bool core, std::uint32_t program, int bufSize, int* length, std::uint32_t* format, void* buffer) = 0;
};

// printf_error__q / printf_warning__q ya con el texto formateado (cada llamada es un mensaje; las lineas llevan su '\n').
class IShaderLog {
public:
    virtual ~IShaderLog() = default;
    virtual void error(const std::string& text) = 0;
    virtual void warning(const std::string& text) = 0;
    virtual void info(const std::string& text) { warning(text); }  // printf_info__q; por omision se trata como aviso
};

// mtShaderManager::IsCompileInfoBlocked(bool isError) y AddCompileInfoCount(bool isError): limitan cuanto texto de compilacion se imprime.
class ICompileInfoGate {
public:
    virtual ~ICompileInfoGate() = default;
    virtual bool isBlocked(bool isError) = 0;
    virtual void add(bool isError) = 0;
};

// Cache de binarios de programa en disco. Cada entrada se identifica por la clave MD5 (cadena hexadecimal) de las fuentes.
// La ruta (directorio de la cache + clave + extension) y la creacion del directorio las hace el original con Asset::MakePath,
// ndPlatformJNI y FileSystem::GetDirListingAbsolute; aqui quedan fuera.
class IBinaryCacheStore {
public:
    virtual ~IBinaryCacheStore() = default;
    virtual void prepareDirectory() = 0;                                        // primera parte de InitCache (rutas de la cache; no reconstruida)
    virtual bool exists(const std::string& key) = 0;                            // Asset::FileExists(ruta, 2)
    virtual std::optional<std::vector<std::uint8_t>> read(const std::string& key) = 0;  // Asset::LoadFileBuffer(ruta, 1); nullopt si no hay buffer
    virtual bool write(const std::string& key, const std::uint8_t* data, std::size_t size) = 0;  // Asset::MakePath + fopen("wb") + fwrite
    virtual bool listKeys(std::vector<std::string>& keys) = 0;                  // FileSystem::GetDirListingAbsolute (false = fallo)
    virtual void remove(const std::string& key) = 0;                            // remove(ruta)
};

class IHasher {
public:
    virtual ~IHasher() = default;
    // GetSourceMd5: MD5 de (fuente de vertices || fuente de fragmentos) en hexadecimal (cc::crypto::Md5DigestToString).
    virtual std::string md5Hex(std::string_view first, std::string_view second) = 0;
};

// Caja de uniformes de una variacion (+0x88 de la variacion). La crea createUniforms con FUN_012f936c (mtShaderUniformCacheGL, no
// reconstruida) y la borra el destructor de mtShaderVariation con su destructor virtual (slot +0x08).
class IShaderUniformCache {
public:
    virtual ~IShaderUniformCache() = default;
};

// Partes de mtShaderGL que dependen de estructuras sin reconstruir.
class IShaderHooks {
public:
    virtual ~IShaderHooks() = default;
    virtual void flipPrecision(std::string& source) = 0;  // FUN_01386100: 3 pasadas de reemplazo de cadenas de precision (Tegra)
    virtual int attributeLayoutIndex(std::uint32_t program, int variationIndex) = 0;  // mtShaderGL::getAttributeLayoutIndex (0x1384ef4)
    // FUN_012f936c: caja de uniformes del programa; nullptr si no se pudo crear.
    virtual std::unique_ptr<IShaderUniformCache> createUniformCache(std::uint32_t program) = 0;
};

// Lo que CreateVariations pide fuera del shader: al gestor de shaders global (*PTR_DAT_02073038) y a las funciones de archivo de mtShader.
// ShaderManager lo implementa.
class IShaderSourceProvider {
public:
    virtual ~IShaderSourceProvider() = default;
    virtual bool loadSource(const std::string& name, std::string& out) = 0;                // mtShader::LoadFileSource (0x12c3ac8)
    virtual void expandIncludes(std::string& source) = 0;                                  // mtShader::ProcessIncludes (0x12c3820)
    virtual const FeatureSet& supportedFeatures() const = 0;                               // mtShaderManager +0x58 (palabras en +0x5c)
    virtual void writeFeatureDefines(const FeatureSet& key, std::string& out) const = 0;  // FUN_012cc620
    virtual bool forceHighPrecision() const = 0;                                           // mtShaderManager +0x8c
};

// Capacidades y ajustes que lee mtShaderGL. Los nombres de los campos sin significado confirmado llevan el offset.
struct ShaderCaps {
    int glMajorVersion = 3;               // *PTR_DAT_0206f970 + 0x0c
    bool flag3d = false;                  // +0x3d (InitCache: cualquiera de major>2 / +0x3d / +0xbd activa la consulta de formatos)
    bool flagBd = false;                  // +0xbd (con major<3 y flagBd==false se usa la variante OES)
    int deviceField4fc = 0;               // **PTR_DAT_0206e540 + 0x4fc
    int deviceField500 = 0;               // idem + 0x500; (1, 1000) desactiva la cache (InitCache devuelve false)
    bool hasProgramParameteri = false;    // *PTR_DAT_0206f948 != 0 (glProgramParameteriMT cargado)
    bool hasProgramBinaryCore = false;    // *PTR_DAT_020777f8 != 0
    bool hasProgramBinaryOes = false;     // *PTR_DAT_02077800 != 0
    bool hasGetProgramBinaryOes = false;  // *PTR_DAT_02077808 != 0
    // Entradas de los defines comunes (FUN_01384384). Salen de otros objetos del original; se agrupan aqui.
    bool gamma = false;                   // *PTR_DAT_0206df48 + 0x1ef -> "#define GAMMA"
    bool tonemap = false;                 // *PTR_DAT_0206df48 + 0x1f0 -> "#define TONEMAP"
    std::uint32_t carShaderFlags = 0;     // *PTR_DAT_020777a0: bit 3, bit 2 y bit 8 (ver writeCommonDefines)
    std::optional<std::string> renderer;  // mtRender vtable +0x20: cadena del renderizador GL (nullopt = el original recibe un puntero nulo)
    bool mipMapBiasUniform = false;       // **(*PTR_DAT_0206d670 + 0xb10)
    float mipMapBias = 0.0f;              // mtRender vtable +0x320 (solo se consulta si mipMapBiasUniform es false)
};

// Estado global compartido por todos los shaders.
struct ShaderGlobals {
    bool cacheInitialised = false;        // *PTR_DAT_020777f0: InitCache ya consulto el hardware
    bool cacheSupported = false;          // *PTR_DAT_020777e8: el hardware admite binarios de programa
    bool tegraWorkaround = false;         // *PTR_DAT_020777a8: reintentar con precision invertida (lo escribe writeCommonDefines)
    std::set<std::string> usedKeys;       // PTR_DAT_020777c8: claves tocadas esta sesion (CleanupBinaryCache borra el resto)
    std::string errorVertexSource;        // DAT_020a9840: fuente de vertices del shader de error (quien la rellena no se ha reconstruido)
    std::string errorFragmentSource;      // DAT_020a9860: fuente de fragmentos del shader de error
    bool mipMapBiasUniformActive = false; // *PTR_DAT_0206d670 + 0xb08: writeCommonDefines copia aqui ShaderCaps::mipMapBiasUniform
};

struct ShaderServices {
    IShaderGlApi& gl;
    IShaderLog& log;
    ICompileInfoGate& gate;
    IMessageSink& messages;
    IBinaryCacheStore& cache;
    IHasher& hasher;
    IShaderHooks& hooks;
    const ShaderCaps& caps;
    ShaderGlobals& globals;
};

// Lo que necesitan las variaciones ademas de ShaderServices.
struct ShaderVariationServices {
    VolatileManager& volatileManager;  // gestor unico de objetos volatiles (PTR_DAT_02070428)
    IShaderSourceProvider& sources;    // gestor de shaders global (PTR_DAT_02073038) y lectura de archivos de mtShader
};

// Imprime la fuente numerada como el original: `std::istream::getline` sobre un istringstream y "%d: %s\n" por linea. El bucle
// del original termina al ver eofbit, asi que una fuente que acaba en '\n' imprime una linea final vacia y una fuente vacia
// imprime "1: ". (Un getline de 1024 o mas caracteres dejaria el bucle sin salida en el original; no se reproduce.)
void printSourceWithLineNumbers(IShaderLog& log, const std::string& source, bool asError);

// FUN_013845f8: sustituye cada aparicion de `from` por `to`. Tras cada sustitucion vuelve a buscar desde la posicion siguiente a la del
// hallazgo (pos + 1), no desde el final del texto insertado. Con `from` vacio el original no termina; aqui no hace nada.
void replaceAllFrom(std::string& text, std::string_view from, std::string_view to);

// FUN_01388144: fuerza la precision alta: "mediump" -> "highp" y despues "lowp" -> "highp".
void forceHighPrecision(std::string& source);

// FUN_01384384: defines comunes a todas las variaciones (version de GL, GAMMA, TONEMAP, ANDROID, banderas del coche, TEGRA y el sesgo de
// mipmaps). Actualiza globals.tegraWorkaround (renderizador con "Tegra" o "tegra") y globals.mipMapBiasUniformActive.
void writeCommonDefines(const ShaderCaps& caps, ShaderGlobals& globals, std::string& out);

// Variacion de un shader para un conjunto de features: mtShader::mtShaderVariation + mtShaderGL::mtShaderVariationGL (objeto de 0xb0 bytes
// que crea CreateVariations). Disposicion: +0x08 el fragmento usa "discard;", +0x10 programa GL, +0x18 campo de 8 bytes que loadProgramFromSrc
// pone a 0 (uso no reconstruido), +0x60 clave (FeatureSet), +0x84 indice de layout de atributos (-1 al crear), +0x88 caja de uniformes,
// +0x90 VolatileObject (+0xa8 su palabra).
class ShaderVariationGL {
public:
    ShaderVariationGL(IShaderGlApi& gl, IShaderHooks& hooks, VolatileManager& manager, VolatileHandler* handler);
    // 0x1384b20: borra el programa GL si el contexto sigue vivo (palabra volatil negativa), lo pone a 0, se da de baja del gestor volatil
    // y, ya en la base (0x12c359c), borra la caja de uniformes.
    ~ShaderVariationGL();
    ShaderVariationGL(const ShaderVariationGL&) = delete;
    ShaderVariationGL& operator=(const ShaderVariationGL&) = delete;

    // 0x13890ac (slot +0x10): crea la caja de uniformes del programa; true si se pudo.
    bool createUniforms(std::uint32_t program);

    bool usesDiscard() const { return usesDiscard_; }            // +0x08
    std::uint32_t program() const { return program_; }           // +0x10
    std::uint64_t field18() const { return field18_; }           // +0x18
    const FeatureSet& key() const { return key_; }               // +0x60
    int layoutIndex() const { return layoutIndex_; }             // +0x84
    IShaderUniformCache* uniforms() const { return uniforms_.get(); }  // +0x88
    VolatileObject& volatileObject() { return volatile_; }       // +0x90
    const VolatileObject& volatileObject() const { return volatile_; }

private:
    friend class ShaderGL;
    IShaderGlApi& gl_;
    IShaderHooks& hooks_;
    bool usesDiscard_ = false;
    std::uint32_t program_ = 0;
    std::uint64_t field18_ = 0;
    FeatureSet key_;
    int layoutIndex_ = -1;
    std::unique_ptr<IShaderUniformCache> uniforms_;  // se destruye despues del VolatileObject, como en el original
    VolatileObjectGL volatile_;
};

class ShaderGL {
public:
    // Valor del indice de variaciones que obliga a crearla (el original compara con -1).
    static constexpr std::uint32_t kNoVariation = 0xffffffffu;

    // 0x1384134: construye la base mtShader vacia (FUN_012c35e0) y registra el objeto volatil del shader (+0xf8) con `handler` (el gestor
    // de shaders lo crea con su propio VolatileHandler). 0x13842b0 es el mismo constructor con handler nulo. Los nombres son los archivos de
    // vertices (+0x40) y de fragmentos (+0x58): CreateVariations los lee con LoadFileSource.
    ShaderGL(const ShaderServices& services, const ShaderVariationServices& variations, VolatileHandler* handler, std::string vertexName,
             std::string fragmentName);
    // 0x1384208: se da de baja del gestor volatil y destruye la base (0x12c3634), que borra todas las variaciones.
    ~ShaderGL();
    ShaderGL(const ShaderGL&) = delete;
    ShaderGL& operator=(const ShaderGL&) = delete;

    const std::string& vertexName() const { return vertexName_; }       // +0x40
    const std::string& fragmentName() const { return fragmentName_; }   // +0x58
    const FeatureSet& features() const { return features_; }            // +0x70: features que nombra el shader
    void setFeatures(const FeatureSet& features) { features_ = features; }  // en el original lo rellena mtShader::ParseFeatures
    VolatileObject& volatileObject() { return *volatile_; }             // +0xf8

    std::size_t variationCount() const { return variations_.size(); }                // vector de +0x10
    ShaderVariationGL* variation(std::size_t index) const;                           // nullptr fuera de rango
    std::optional<std::uint32_t> variationIndexOf(const FeatureSet& key) const;      // indice de +0x28 (nullopt si no esta)
    std::size_t variationIndexSize() const { return variationIndex_.size(); }

    // Clave de variacion que calculan GetVariation y CreateVariations: si el conjunto pedido tiene el bit 31 de la ultima palabra (la
    // feature 0xff, "desconocida"), la clave es solo ese bit (cabecera 0); si no, cabecera = la pedida y palabras = pedidas & features del
    // shader & soportadas por el dispositivo.
    static FeatureSet variationKey(const FeatureSet& requested, const FeatureSet& shaderFeatures, const FeatureSet& supported);

    // 0x1388238 (slot +0x00): indice de la variacion para ese conjunto; si no existe (o vale -1) la crea con createVariations({clave}).
    int getVariation(const FeatureSet& requested);
    // FUN_01387444 (slot +0x20, nombre propio): vuelve a leer las dos fuentes y crea una variacion por cada conjunto que aun no la tenga.
    // Devuelve el indice de la variacion del PRIMER conjunto (-1 si la lista esta vacia).
    int createVariations(const std::vector<FeatureSet>& sets);
    // FUN_012c377c: destruye todas las variaciones (el vector se vacia) y vacia el indice de claves.
    void clearVariations();
    // 0x138740c (slot +0x08): fuentes del shader de error.
    void getErrorShader(std::string& vertex, std::string& fragment) const;

    // FUN_01385974: crea y compila un shader. Devuelve 0 si falla. Con el apaño de Tegra reintenta una vez con la precision invertida.
    std::uint32_t compileShader(gl::Enum type, const std::string& source);

    // 0x1385ee8: imprime el registro de compilacion de un shader si pesa mas de 1 byte. No incrementa el contador si no hay registro.
    void printShaderInfoLog(const std::string& source, std::uint32_t shader, bool asError);

    // 0x1386454: enlaza dos shaders. Devuelve el programa o 0 (y lo borra) si falla el enlace.
    std::uint32_t loadProgram(std::uint32_t vertexShader, std::uint32_t fragmentShader, const std::string& vertexSource,
                              const std::string& fragmentSource);

    // 0x13868d8: carga desde la cache o compila+enlaza. Si no devuelve 0 por falta de shader, deja la variacion preparada (+0x18 = 0 y
    // +0x84 = indice de layout).
    std::uint32_t loadProgramFromSrc(const std::string& vertexSource, const std::string& fragmentSource, int variationIndex);

    bool initCache();                                                        // 0x1386768
    std::string getSourceMd5(const std::string& vertex, const std::string& fragment);  // 0x1386c2c
    std::uint32_t loadCachedBinary(const std::string& key);                  // 0x1386d50: programa o 0
    bool storeCachedBinary(const std::string& key, std::uint32_t program);   // 0x1386ffc
    void cleanupBinaryCache();                                               // 0x1387268

private:
    bool useCoreProgramBinary() const;

    ShaderServices s_;
    ShaderVariationServices v_;
    std::string vertexName_;
    std::string fragmentName_;
    FeatureSet features_;
    std::vector<std::unique_ptr<ShaderVariationGL>> variations_;                  // +0x10
    std::map<FeatureSet, std::uint32_t, FeatureWordsLess> variationIndex_;       // +0x28: clave -> indice en variations_
    std::optional<VolatileObjectGL> volatile_;  // +0xf8; opcional solo para poder destruirlo antes que las variaciones (0x1384208)
};

}  // namespace rr3::render
