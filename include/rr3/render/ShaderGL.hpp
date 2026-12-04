// rr3::render::ShaderGL - reconstruccion parcial de mtShaderGL (src/mt3D/OpenGL/PP/mtShaderGL.cpp del original, RR3 14.0.1).
//
// Fuente: pseudo-C de Ghidra de las funciones 0x1385324..0x1387268 (direcciones con base de carga 0x100000), con nombres
// trasladados desde una version anterior (7.6.0) del juego. Estado: RECONSTRUCTED + TESTED (pruebas propias con un GL falso); NADA esta VERIFIED contra el binario en ejecucion.
//
// Reconstruido: compilacion de un shader (FUN_01385974, sin nombre en la 14.0.1), printShaderInfoLog, printSourceWithLineNumbers,
// loadProgram, loadProgramFromSrc, InitCache, GetSourceMd5, LoadCachedBinary, StoreCachedBinary y CleanupBinaryCache.
//
// NO reconstruido: el constructor y las variaciones (0x1384134..0x13842b0, GetVariation, createUniforms), getAttributeLayoutIndex,
// toggleVertexArrays, loadShader (lee un "MSL" cifrado de la cache; no se ha visto usado en Android), el cambio de precision
// FUN_01386100 (usa cadenas de FUN_013883a0 que dependen de datos), los nombres de la ruta/extension de la cache y la caja de
// uniformes mtShaderUniformCacheGL. Todo eso entra por IShaderHooks / IBinaryCacheStore.
#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "rr3/render/Backend.hpp"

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
// Semantica interna no reconstruida.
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

// Partes de mtShaderGL que dependen de estructuras sin reconstruir.
class IShaderHooks {
public:
    virtual ~IShaderHooks() = default;
    virtual void flipPrecision(std::string& source) = 0;  // FUN_01386100: 3 pasadas de reemplazo de cadenas de precision (Tegra)
    virtual int attributeLayoutIndex(std::uint32_t program, int variationIndex) = 0;  // mtShaderGL::getAttributeLayoutIndex (0x1384ef4)
    // Escribe en la variacion (puntero en *(this+0x10)[indice]): +0x18 = 0 y +0x84 = indice de layout.
    virtual void resetVariation(int variationIndex, int layoutIndex) = 0;
};

// Capacidades que lee mtShaderGL (objeto *PTR_DAT_0206f970 y punteros a funciones GL cargados). Los nombres de los campos sin
// significado confirmado llevan el offset.
struct ShaderCaps {
    int glMajorVersion = 3;               // +0x0c
    bool flag3d = false;                  // +0x3d (InitCache: cualquiera de major>2 / +0x3d / +0xbd activa la consulta de formatos)
    bool flagBd = false;                  // +0xbd (con major<3 y flagBd==false se usa la variante OES)
    int deviceField4fc = 0;               // **PTR_DAT_0206e540 + 0x4fc
    int deviceField500 = 0;               // idem + 0x500; (1, 1000) desactiva la cache (InitCache devuelve false)
    bool hasProgramParameteri = false;    // *PTR_DAT_0206f948 != 0 (glProgramParameteriMT cargado)
    bool hasProgramBinaryCore = false;    // *PTR_DAT_020777f8 != 0
    bool hasProgramBinaryOes = false;     // *PTR_DAT_02077800 != 0
    bool hasGetProgramBinaryOes = false;  // *PTR_DAT_02077808 != 0
};

// Estado global compartido por todos los shaders.
struct ShaderGlobals {
    bool cacheInitialised = false;        // *PTR_DAT_020777f0: InitCache ya consulto el hardware
    bool cacheSupported = false;          // *PTR_DAT_020777e8: el hardware admite binarios de programa
    bool tegraWorkaround = false;         // *PTR_DAT_020777a8: reintentar con precision invertida
    std::set<std::string> usedKeys;       // PTR_DAT_020777c8: claves tocadas esta sesion (CleanupBinaryCache borra el resto)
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

// Imprime la fuente numerada como el original: `std::istream::getline` sobre un istringstream y "%d: %s\n" por linea. El bucle
// del original termina al ver eofbit, asi que una fuente que acaba en '\n' imprime una linea final vacia y una fuente vacia
// imprime "1: ". (Un getline de 1024 o mas caracteres dejaria el bucle sin salida en el original; no se reproduce.)
void printSourceWithLineNumbers(IShaderLog& log, const std::string& source, bool asError);

class ShaderGL {
public:
    // `nameA`/`nameB`: las dos cadenas de +0x40 y +0x58 del objeto que salen en los mensajes ("Shader %s  %s ..."). Su significado
    // exacto (archivo/variacion) es inferido.
    ShaderGL(const ShaderServices& services, std::string nameA, std::string nameB);

    // FUN_01385974: crea y compila un shader. Devuelve 0 si falla. Con el apaño de Tegra reintenta una vez con la precision invertida.
    std::uint32_t compileShader(gl::Enum type, const std::string& source);

    // 0x1385ee8: imprime el registro de compilacion de un shader si pesa mas de 1 byte. No incrementa el contador si no hay registro.
    void printShaderInfoLog(const std::string& source, std::uint32_t shader, bool asError);

    // 0x1386454: enlaza dos shaders. Devuelve el programa o 0 (y lo borra) si falla el enlace.
    std::uint32_t loadProgram(std::uint32_t vertexShader, std::uint32_t fragmentShader, const std::string& vertexSource,
                              const std::string& fragmentSource);

    // 0x13868d8: carga desde la cache o compila+enlaza. Si no devuelve 0 por falta de shader, deja la variacion preparada.
    std::uint32_t loadProgramFromSrc(const std::string& vertexSource, const std::string& fragmentSource, int variationIndex);

    bool initCache();                                                        // 0x1386768
    std::string getSourceMd5(const std::string& vertex, const std::string& fragment);  // 0x1386c2c
    std::uint32_t loadCachedBinary(const std::string& key);                  // 0x1386d50: programa o 0
    bool storeCachedBinary(const std::string& key, std::uint32_t program);   // 0x1386ffc
    void cleanupBinaryCache();                                               // 0x1387268

private:
    bool useCoreProgramBinary() const;

    ShaderServices s_;
    std::string nameA_;
    std::string nameB_;
};

}  // namespace rr3::render
