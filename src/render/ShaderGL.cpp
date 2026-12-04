// Reconstruccion parcial de mtShaderGL (ver include/rr3/render/ShaderGL.hpp para fuentes, alcance y limites).
#include "rr3/render/ShaderGL.hpp"

#include <utility>

namespace rr3::render {

namespace {

constexpr const char* kDashes = "-----------------------------------------\n";

// Ubicaciones que el original pasa a ShowMessageWithCancelId (lineas 767, 775 y 784 de mtShaderGL.cpp).
constexpr const char* kLocVertex = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\OpenGL\\PP\\mtShaderGL.cpp:767";
constexpr const char* kLocFragment = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\OpenGL\\PP\\mtShaderGL.cpp:775";
constexpr const char* kLocLink = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\OpenGL\\PP\\mtShaderGL.cpp:784";

}  // namespace

// Escribe el codigo fuente de un shader en el registro, una linea por mensaje y numerada ("1: ..."), como error o como aviso.
// Se usa para que un fallo de compilacion o enlace se pueda ubicar en el texto.
void printSourceWithLineNumbers(IShaderLog& log, const std::string& source, bool asError) {
    std::size_t pos = 0;
    for (int lineNo = 1;; ++lineNo) {
        const std::size_t nl = source.find('\n', pos);
        const bool hitEof = nl == std::string::npos;
        const std::string line = hitEof ? source.substr(pos) : source.substr(pos, nl - pos);
        pos = hitEof ? source.size() : nl + 1;
        const std::string text = std::to_string(lineNo) + ": " + line + "\n";
        if (asError) {
            log.error(text);
        } else {
            log.warning(text);
        }
        if (hitEof) break;
    }
}

// Crea el objeto de un shader identificado por dos nombres (vertice y fragmento, solo para los mensajes).
ShaderGL::ShaderGL(const ShaderServices& services, std::string nameA, std::string nameB)
    : s_(services), nameA_(std::move(nameA)), nameB_(std::move(nameB)) {}

// Decide si los binarios de programa se guardan/cargan con las funciones del nucleo de OpenGL (ES 3 o bandera equivalente) o con la
// extension OES, que es lo que usa el original en GL ES 2.
bool ShaderGL::useCoreProgramBinary() const {
    // Original: si (!flagBd && major < 3) || !hasProgramBinaryCore => variante OES (solo si el puntero existe); si no, la del nucleo.
    return (s_.caps.flagBd || s_.caps.glMajorVersion >= 3) && s_.caps.hasProgramBinaryCore;
}

// Muestra el registro de compilacion de un shader (fuente numerada + mensaje del compilador) si lo hay. La puerta `gate` limita cuantos
// mensajes de este tipo se imprimen para no inundar el registro.
void ShaderGL::printShaderInfoLog(const std::string& source, std::uint32_t shader, bool asError) {
    int length = 0;
    s_.gl.getShaderiv(shader, gl::kInfoLogLength, &length);
    if (length < 2) return;  // sin registro: tampoco se cuenta
    if (!s_.gate.isBlocked(asError)) {
        auto print = [&](const std::string& text) { asError ? s_.log.error(text) : s_.log.warning(text); };
        print(kDashes);
        printSourceWithLineNumbers(s_.log, source, asError);
        print(kDashes);
        const std::string infoLog = s_.gl.getShaderInfoLog(shader, length);
        print("Shader " + nameA_ + "  " + nameB_ + " compile info:\n" + infoLog + "\n");
    }
    s_.gate.add(asError);
}

// Compila un shader (vertice o fragmento) y devuelve su nombre GL, o 0 si falla. Si compila, muestra los avisos del compilador. Si
// falla, muestra el error y, en GPUs Tegra con el apaño activado, reintenta una vez con la precision de los flotantes invertida.
std::uint32_t ShaderGL::compileShader(gl::Enum type, const std::string& source) {
    const std::uint32_t shader = s_.gl.createShader(type);
    if (shader == 0) return 0;
    s_.gl.shaderSource(shader, source.c_str());
    s_.gl.compileShader(shader);
    int status = 0;
    s_.gl.getShaderiv(shader, gl::kCompileStatus, &status);
    if (status != 0) {
        printShaderInfoLog(source, shader, false);  // avisos de un shader que si compilo
        return shader;
    }

    bool tegra = s_.globals.tegraWorkaround;
    bool again;
    do {
        int length = 0;
        s_.gl.getShaderiv(shader, gl::kInfoLogLength, &length);
        if (length < 2) {
            if (!s_.gate.isBlocked(true)) {
                s_.log.error("Shader " + nameA_ + " / " + nameB_ + " failed to compile: no log exists.");
            }
        } else if (!s_.gate.isBlocked(true)) {
            s_.log.error(kDashes);
            printSourceWithLineNumbers(s_.log, source, true);  // siempre la fuente original, tambien tras el reintento de Tegra
            s_.log.error(kDashes);
            const std::string infoLog = s_.gl.getShaderInfoLog(shader, length);
            s_.log.error("Shader " + nameA_ + "  " + nameB_ + " compile info:\n" + infoLog + "\n");
        }
        s_.gate.add(true);

        if (tegra && s_.globals.tegraWorkaround) {
            s_.log.warning("Failed loading shader on Tegra GPU, trying again with flipped precision...");
            std::string flipped = source;
            s_.hooks.flipPrecision(flipped);
            s_.gl.shaderSource(shader, flipped.c_str());
            s_.gl.compileShader(shader);
            int retryStatus = 0;
            s_.gl.getShaderiv(shader, gl::kCompileStatus, &retryStatus);
            if (retryStatus == 1) return shader;  // el original compara con 1, no con != 0
        }
        again = tegra;
        tegra = false;
    } while (again);

    s_.gl.deleteShader(shader);
    return 0;
}

// Enlaza un programa con los dos shaders ya compilados. Si el enlace falla, muestra las dos fuentes y el registro y devuelve 0.
// Si la cache de binarios esta disponible, pide a GL que el programa sea recuperable para poder guardarlo.
std::uint32_t ShaderGL::loadProgram(std::uint32_t vertexShader, std::uint32_t fragmentShader, const std::string& vertexSource,
                                    const std::string& fragmentSource) {
    const std::uint32_t program = s_.gl.createProgram();
    if (program == 0) return 0;
    if (initCache() && s_.caps.hasProgramParameteri) {
        s_.gl.programParameteri(program, gl::kProgramBinaryRetrievableHint, 1);
    }
    s_.gl.attachShader(program, vertexShader);
    s_.gl.attachShader(program, fragmentShader);
    s_.gl.linkProgram(program);
    int linked = 0;
    s_.gl.getProgramiv(program, gl::kLinkStatus, &linked);
    if (linked != 0) return program;

    int length = 0;
    s_.gl.getProgramiv(program, gl::kInfoLogLength, &length);
    if (!s_.gate.isBlocked(true)) {
        s_.log.error(kDashes);
        printSourceWithLineNumbers(s_.log, vertexSource, true);
        s_.log.error(kDashes);
        printSourceWithLineNumbers(s_.log, fragmentSource, true);
        s_.log.error(kDashes);
        s_.log.error("Program linking failed:");
        if (length < 2) {
            s_.log.error(" no log exists.\n");
        } else {
            // El formato es la cadena DAT_00490014; se supone "%s" (inferido).
            s_.log.error(s_.gl.getProgramInfoLog(program, length));
        }
    }
    s_.gate.add(true);
    s_.gl.deleteProgram(program);
    return 0;
}

// Obtiene un programa listo para usar a partir del codigo fuente: lo busca en la cache de binarios (clave = MD5 de ambas fuentes) y,
// si no esta, compila, enlaza y lo guarda en la cache. Despues reinicia la variacion indicada del shader.
std::uint32_t ShaderGL::loadProgramFromSrc(const std::string& vertexSource, const std::string& fragmentSource, int variationIndex) {
    std::string key;
    std::uint32_t program = 0;
    bool compiled = true;  // false: el programa salio de la cache
    if (initCache()) {
        key = getSourceMd5(vertexSource, fragmentSource);
        program = loadCachedBinary(key);
        compiled = program == 0;
    }
    if (compiled) {
        const std::uint32_t vs = compileShader(gl::kVertexShader, vertexSource);
        if (vs == 0) {
            s_.messages.error(kLocVertex, "Failed to load vertex shader!");
            return 0;
        }
        const std::uint32_t fs = compileShader(gl::kFragmentShader, fragmentSource);
        if (fs == 0) {
            s_.messages.error(kLocFragment, "Failed to load fragment shader!");
            s_.gl.deleteShader(vs);
            return 0;
        }
        program = loadProgram(vs, fs, vertexSource, fragmentSource);
        if (program == 0) {
            s_.messages.error(kLocLink, "Failed to link shading program!");
        } else if (initCache()) {
            storeCachedBinary(key, program);
        }
        s_.gl.deleteShader(vs);
        s_.gl.deleteShader(fs);
    }
    // Tambien se ejecuta con programa 0 si fallo el enlace (el original salta aqui tras borrar los shaders).
    // El original escribe +0x18 = 0 antes de llamar a getAttributeLayoutIndex y +0x84 despues; aqui es una sola llamada.
    s_.hooks.resetVariation(variationIndex, s_.hooks.attributeLayoutIndex(program, variationIndex));
    return program;
}

// Inicializa una sola vez la cache de binarios de programa: prepara el directorio y consulta a GL si admite binarios
// (GL_NUM_PROGRAM_BINARY_FORMATS > 0). Devuelve si la cache se puede usar.
bool ShaderGL::initCache() {
    if (!s_.globals.cacheInitialised) {
        s_.globals.cacheInitialised = true;
        s_.cache.prepareDirectory();
        if (s_.caps.deviceField4fc == 1 && s_.caps.deviceField500 == 1000) return false;
        if (s_.caps.glMajorVersion > 2 || s_.caps.flag3d || s_.caps.flagBd) {
            s_.gl.getError();  // limpia errores previos
            int formats = 0;
            s_.gl.getIntegerv(gl::kNumProgramBinaryFormats, &formats);
            if (s_.gl.getError() == gl::kNoError && formats > 0) s_.globals.cacheSupported = true;
        }
    }
    return s_.globals.cacheSupported;
}

// Clave de cache de un par de fuentes: el MD5 del vertice y el fragmento.
std::string ShaderGL::getSourceMd5(const std::string& vertex, const std::string& fragment) {
    return s_.hasher.md5Hex(vertex, fragment);
}

// Intenta crear un programa desde la cache. El archivo guarda 4 bytes con el formato del binario (little endian) y despues el binario.
// Devuelve el nombre del programa, o 0 si no hay archivo o el binario no enlaza. Marca la clave como usada para que no se borre.
std::uint32_t ShaderGL::loadCachedBinary(const std::string& key) {
    if (!initCache()) return 0;
    s_.globals.usedKeys.insert(key);
    if (!s_.cache.exists(key)) return 0;
    const auto buffer = s_.cache.read(key);
    if (!buffer || buffer->size() < 5) return 0;

    std::uint32_t format = 0;
    for (int i = 0; i < 4; ++i) format |= static_cast<std::uint32_t>((*buffer)[static_cast<std::size_t>(i)]) << (8 * i);  // little endian
    const int length = static_cast<int>(buffer->size()) - 4;
    s_.gl.getError();
    const std::uint32_t program = s_.gl.createProgram();
    const bool core = useCoreProgramBinary();
    if (core || s_.caps.hasProgramBinaryOes) {
        s_.gl.programBinary(core, program, format, buffer->data() + 4, length);
    }
    if (s_.gl.getError() == gl::kNoError) {
        int linked = 0;
        s_.gl.getProgramiv(program, gl::kLinkStatus, &linked);
        if (linked == 0) {
            s_.gl.deleteProgram(program);
            return 0;
        }
    }
    // Rareza del original: si glGetError devuelve un error, el programa se devuelve igualmente sin comprobar el enlace.
    return program;
}

// Guarda en la cache el binario de un programa ya enlazado (formato de 4 bytes + datos). Devuelve false si GL no lo permite o falla
// la escritura.
bool ShaderGL::storeCachedBinary(const std::string& key, std::uint32_t program) {
    if (!initCache()) return false;
    s_.gl.getError();
    int length = 0;
    s_.gl.getProgramiv(program, gl::kProgramBinaryLength, &length);
    if (s_.gl.getError() != gl::kNoError || length <= 0) return false;

    std::vector<std::uint8_t> binary(static_cast<std::size_t>(length), 0);
    int written = 0;
    std::uint32_t format = 0;
    const bool core = useCoreProgramBinary();
    if (core || s_.caps.hasGetProgramBinaryOes) {
        s_.gl.getProgramBinary(core, program, length, &written, &format, binary.data());
    }
    if (s_.gl.getError() != gl::kNoError) return false;

    // Archivo: formato (4 bytes, little endian) + `written` bytes (el original escribe la longitud devuelta por el driver).
    std::vector<std::uint8_t> file;
    for (int i = 0; i < 4; ++i) file.push_back(static_cast<std::uint8_t>(format >> (8 * i)));
    const std::size_t payload = written < 0 ? 0 : static_cast<std::size_t>(written) <= binary.size() ? static_cast<std::size_t>(written) : binary.size();
    file.insert(file.end(), binary.begin(), binary.begin() + static_cast<std::ptrdiff_t>(payload));
    return s_.cache.write(key, file.data(), file.size());
}

// Borra de la cache los binarios que esta sesion no ha usado (archivos de shaders que ya no existen o cambiaron).
void ShaderGL::cleanupBinaryCache() {
    std::vector<std::string> keys;
    if (!s_.cache.listKeys(keys)) return;
    for (const auto& key : keys) {
        if (s_.globals.usedKeys.find(key) == s_.globals.usedKeys.end()) s_.cache.remove(key);
    }
}

}  // namespace rr3::render
