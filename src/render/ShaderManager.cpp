// Reconstruccion parcial de mtShaderManager / lectura de archivos de shader (ver include/rr3/render/ShaderManager.hpp).
#include "rr3/render/ShaderManager.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace rr3::render {

namespace {

constexpr const char* kLoc = "E:\\dev\\builds\\r3_update_a\\source\\src\\mt3D\\mtShaderManager.cpp:";

constexpr std::string_view kIncludeMarker = "//%include ";  // 11 caracteres, tal cual (0x4645f1 en el .so de la 14.0.1)

// Recorta una cadena en el primer caracter nulo (los archivos de shader pueden traer relleno a cero al final).
std::string untilNul(std::string s) {
    const std::size_t nul = s.find('\0');
    if (nul != std::string::npos) s.resize(nul);
    return s;
}

}  // namespace

// Combina un par de conjuntos de features de un shader con las pedidas: (primero | pedidas) & segundo. El primero fuerza features
// obligatorias y el segundo es la mascara de las permitidas.
FeatureSet combineFeatureSets(const FeatureSetPair& pair, const FeatureSet& requested) {
    FeatureSet out;
    out.header = requested.header;
    for (std::size_t i = 0; i < out.words.size(); ++i) out.words[i] = (pair.first.words[i] | requested.words[i]) & pair.second.words[i];
    return out;
}

// Descifra un archivo de shader del juego. Formato: todo el archivo esta cifrado con XOR repitiendo la clave de 64 caracteres; al
// descifrarlo, los 4 primeros bytes (little endian) dan el tamano del texto y el resto es un flujo zlib. Devuelve el texto, o nada si
// el archivo es demasiado corto, el tamano excede el maximo o zlib falla (mensajes con los mismos textos del original).
std::optional<std::string> decodeShaderFile(const std::vector<std::uint8_t>& data, std::string_view key, IInflater& inflater, IShaderLog& log) {
    if (data.size() < 4 || key.empty()) return std::nullopt;
    std::vector<std::uint8_t> plain(data.size());
    for (std::size_t i = 0; i < data.size(); ++i) plain[i] = static_cast<std::uint8_t>(data[i] ^ static_cast<std::uint8_t>(key[i % key.size()]));
    std::uint32_t size = 0;
    for (int i = 0; i < 4; ++i) size |= static_cast<std::uint32_t>(plain[static_cast<std::size_t>(i)]) << (8 * i);
    if (size > kMaxShaderFileSize) return std::nullopt;

    std::vector<std::uint8_t> out(static_cast<std::size_t>(size) + 1, 0);
    std::uint32_t destLen = size;
    const int rc = inflater.uncompress(out.data(), &destLen, plain.data() + 4, static_cast<std::uint32_t>(plain.size() - 4));
    switch (rc) {
        case 0:
            if (destLen > size) return std::nullopt;
            return std::string(reinterpret_cast<const char*>(out.data()), destLen);
        case -5: log.info("deScrambleData Decompression error: Z_BUF_ERROR\n"); break;
        case -4: log.info("deScrambleData Decompression error: Z_MEM_ERROR\n"); break;
        case -3: log.info("deScrambleDataDecompression error: Z_DATA_ERROR\n"); break;  // sin espacio, tal cual el original
        default: log.info("deScrambleData error: Unknown Decompression Error\n"); break;
    }
    return std::nullopt;
}

// Lee un archivo de shader por su nombre y lo descifra. Si no se puede descifrar, lo usa tal cual como texto plano (con un aviso), que es
// lo que hace el original con shaders sin cifrar. Devuelve false solo si el archivo no existe.
bool loadFileSource(IShaderFileStore& store, IInflater& inflater, IShaderLog& log, std::string_view key, const std::string& name,
                    std::string& out) {
    const auto raw = store.readFile(name);
    if (!raw) return false;
    if (auto decoded = decodeShaderFile(*raw, key, inflater, log)) {
        out = untilNul(std::move(*decoded));
    } else {
        log.warning("mtShader::loadFileSource: Failed to descramble shader, attempting to load unscrambled: " + name + " \n");
        out = untilNul(std::string(raw->begin(), raw->end()));
    }
    return true;
}

// Expande las directivas "//%include <nombre>": sustituye cada una por el contenido del archivo indicado y sigue buscando desde ese punto,
// de modo que los includes pueden anidarse. Si un include no se carga, avisa y deja la directiva donde estaba.
void processIncludes(std::string& source, const std::function<bool(const std::string&, std::string&)>& loader, IShaderLog& log) {
    static constexpr std::string_view kEnd = " \t\r\n";
    std::size_t pos = 0;
    for (;;) {
        pos = source.find(kIncludeMarker, pos);
        if (pos == std::string::npos) break;
        const std::size_t nameStart = pos + kIncludeMarker.size();
        const std::size_t end = nameStart < source.size() ? source.find_first_of(kEnd, nameStart) : std::string::npos;
        const std::string name = source.substr(nameStart, end == std::string::npos ? std::string::npos : end - nameStart);
        std::string included;
        if (!loader(name, included)) {
            log.error("Failed to load include: '" + name + "'\n");
            if (end == std::string::npos) break;
            pos = end;  // la directiva se queda; se sigue buscando despues del nombre
        } else {
            source.replace(pos, end == std::string::npos ? std::string::npos : end - pos, included);  // y se vuelve a buscar desde `pos`
        }
        if (pos > source.size()) break;
    }
}

// Identificador numerico de un atributo de vertice por su nombre (MT_POS = 0 ... MT_LIGHTMAP_SCALE_BIAS = 0x13), o -1 si no existe.
int attributeIdFromName(const std::string& name) {
    static constexpr std::string_view kNames[] = {
        "MT_POS",  "MT_POS4", "MT_NORMAL", "MT_TANGENT", "MT_BITANGENT", "MT_COLOUR", "MT_INDEX", "MT_UV_0",           "MT_UV_1",
        "MT_UV_2", "MT_UV_3", "MT_USER_0", "MT_USER_1",  "MT_USER_2",    "MT_USER_3", "MT_POS2",  "MT_MODEL_TO_PROJ", "MT_MODEL_TO_WORLD",
        "MT_BBOX_SIZE",       "MT_LIGHTMAP_SCALE_BIAS"};
    for (std::size_t i = 0; i < std::size(kNames); ++i) {
        if (name == kNames[i]) return static_cast<int>(i);
    }
    return -1;
}

// Genera todas las combinaciones (2^n) de las features opcionales indicadas, empezando por el conjunto vacio y de menos a mas
// features activas. Se usa para precompilar todas las variantes que un shader declara como opcionales.
std::vector<FeatureSet> featureCombinations(const std::vector<std::uint32_t>& ids) {
    std::vector<FeatureSet> out;
    const std::size_t n = ids.size();
    for (std::size_t k = 0; k <= n; ++k) {
        std::vector<bool> mask(n, false);
        for (std::size_t i = n - k; i < n; ++i) mask[i] = true;  // los k ultimos
        do {
            FeatureSet set;
            for (std::size_t i = 0; i < n; ++i) {
                if (mask[i] && ids[i] / 32 < set.words.size()) set.words[ids[i] / 32] |= 1u << (ids[i] & 31);
            }
            out.push_back(set);
        } while (std::next_permutation(mask.begin(), mask.end()));
    }
    return out;
}

// --- CompileInfoGate -------------------------------------------------------------------------------------------------------------

// Indica si ya se alcanzo el limite de mensajes de este tipo (error o aviso) y hay que callar el siguiente.
bool CompileInfoGate::isBlocked(bool isError) {
    const int limit = isError ? errorLimit_ : warningLimit_;
    const int count = isError ? errorCount_ : warningCount_;
    return limit >= 0 && limit <= count;
}

// Cuenta un mensaje mas del tipo indicado (solo si hay limite activo).
void CompileInfoGate::add(bool isError) {
    const int limit = isError ? errorLimit_ : warningLimit_;
    if (limit >= 0) ++(isError ? errorCount_ : warningCount_);
}

// Quita el limite de mensajes. Antes informa de cuantos errores y avisos de compilacion se ocultaron por haberlo superado.
void CompileInfoGate::unblock() {
    // Rareza conservada: sin limite (-1) la diferencia es contador + 1, asi que informaria de "ocultos" que no lo estaban.
    if (const int hidden = errorCount_ - errorLimit_; hidden != 0 && errorLimit_ <= errorCount_) {
        log_.error(std::to_string(hidden) + " other shader compile errors hidden.\n");
    }
    if (const int hidden = warningCount_ - warningLimit_; hidden != 0 && warningLimit_ <= warningCount_) {
        log_.warning(std::to_string(hidden) + " other shader compile warnings hidden.\n");
    }
    errorLimit_ = warningLimit_ = -1;
    errorCount_ = warningCount_ = 0;
}

// --- ShaderManager ---------------------------------------------------------------------------------------------------------------

// Clave del registro de shaders: nombre del vertice + "_" + nombre del fragmento.
std::string ShaderManager::makeKey(const std::string& vertexName, const std::string& fragmentName) { return vertexName + "_" + fragmentName; }

// Devuelve el id (0..253) de una feature por su nombre, o 0xff si no esta declarada. Con `report` ademas muestra un error de
// "Undeclared shader feature".
std::uint32_t ShaderManager::shaderFeatureFromString(const std::string& name, bool report) const {
    if (const auto it = features_.find(name); it != features_.end()) return it->second;
    if (report) {
        s_.messages.error(std::string(kLoc) + "307",
                          "Undeclared shader feature \"" + name +
                              "\". If you are running a Jenkins build, this should go away after the updated features file is downloaded. If you "
                              "are running a local build, you might need to rebuild assets. If it still persists, it's a bug.");
    }
    return kUnknownFeatureId;
}

// Parte una lista de nombres separados por comas y/o espacios en palabras sueltas, ignorando separadores repetidos.
std::vector<std::string> ShaderManager::splitFeatureList(const std::string& list) {
    std::vector<std::string> tokens;
    std::size_t start = 0;
    while (start < list.size()) {
        const std::size_t end = list.find_first_of(", ", start);
        if (end == start) {
            ++start;
            continue;
        }
        tokens.push_back(list.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return tokens;
}

// Convierte una lista de nombres de features en un conjunto de bits (un bit por feature conocida).
FeatureSet ShaderManager::shaderFeaturesFromStringList(const std::string& list, bool report) const {
    FeatureSet out;
    for (const auto& token : splitFeatureList(list)) {
        const std::uint32_t id = shaderFeatureFromString(token, report);
        // El original no comprueba el rango; un id declarado >= 256 escribiria fuera del conjunto. Aqui se ignora.
        if (id / 32 < out.words.size()) out.words[id / 32] |= 1u << (id & 31);
    }
    return out;
}

// Devuelve el shader (vertice + fragmento) pedido, cargandolo la primera vez: lee y descifra los dos archivos, expande sus includes y
// extrae sus directivas con parseFeatures. Las siguientes veces solo aumenta el contador de referencias. Despues pide al backend que
// prepare las variantes (una por cada par de features declarado, combinado con las pedidas). Si falta un archivo usa el shader de error.
ShaderEntry* ShaderManager::loadShader(const std::string& vertexName, const std::string& fragmentName, const FeatureSet& requested) {
    const std::string key = makeKey(vertexName, fragmentName);
    ShaderEntry* shader;
    if (const auto it = shaders_.find(key); it != shaders_.end()) {
        shader = it->second.get();
        ++shader->refCount;
    } else {
        auto entry = std::make_unique<ShaderEntry>();
        shader = entry.get();
        shader->vertexName = vertexName;
        shader->fragmentName = fragmentName;
        shader->refCount = 1;
        shaders_.emplace(key, std::move(entry));  // se registra antes de leer los archivos, como en el original

        std::string vertexSource;
        std::string fragmentSource;
        const auto load = [&](const std::string& name, std::string& out) {
            return loadFileSource(s_.files, s_.inflater, s_.log, s_.scrambleKey, name, out);
        };
        if (!load(vertexName, vertexSource)) {
            s_.messages.error(std::string(kLoc) + "234", "Failed to load vertex shader file source: " + vertexName + "\n");
            s_.backend.errorSources(vertexSource, fragmentSource);
        } else if (!load(fragmentName, fragmentSource)) {
            s_.messages.error(std::string(kLoc) + "239", "Failed to load fragment shader file source: " + fragmentName + "\n");
            s_.backend.errorSources(vertexSource, fragmentSource);  // sustituye tambien la fuente de vertices ya leida
        }
        processIncludes(vertexSource, load, s_.log);
        processIncludes(fragmentSource, load, s_.log);
        parseFeatures(*shader, vertexSource);
        parseFeatures(*shader, fragmentSource);
    }

    std::vector<FeatureSet> sets;
    sets.reserve(shader->featurePairs.size());
    for (const auto& pair : shader->featurePairs) sets.push_back(combineFeatureSets(pair, requested));
    s_.backend.applyFeatureSets(*shader, sets);
    return shader;
}

// Lee las directivas "//%palabra argumentos" del texto de un shader y rellena su entrada:
//   //%feature X / //%debugfeature X  declaran que el shader usa la feature X (la de depuracion tambien se anota aparte)
//   //%debugshader                    marca el shader como de depuracion
//   //%precompile A, [B], -C, [-D]    variantes a precompilar: A obligatoria, [B] opcional, -C prohibida, [-D] prohibida opcional
//   //%attributeID MT_xxx             tras "<tipo> <nombre>;" en la misma linea, asocia la variable de entrada con ese atributo
// Al terminar ordena los atributos por id.
void ShaderManager::parseFeatures(ShaderEntry& shader, const std::string& s) {
    static constexpr std::string_view kMarker = "//%";
    static constexpr std::string_view kKeywords[] = {"feature", "precompile", "debugfeature", "debugshader", "attributeID"};
    enum Keyword { kFeature, kPrecompile, kDebugFeature, kDebugShader, kAttributeId };
    static constexpr std::string_view kBlank = " \t";
    static constexpr std::string_view kTokenEnd = " ,\t\r\n";
    static constexpr std::string_view kLineEnd = "\r\n";
    const auto setBit = [](FeatureSet& set, std::uint32_t id) {
        if (id / 32 < set.words.size()) set.words[id / 32] |= 1u << (id & 31);  // el original no comprueba el rango
    };

    std::size_t from = 0;
    while (from <= s.size() && s.size() - from >= 3) {
        const std::size_t marker = s.find(kMarker, from);
        if (marker == std::string::npos) break;
        const std::size_t after = marker + kMarker.size();
        int keyword = -1;
        for (std::size_t i = 0; i < std::size(kKeywords); ++i) {
            if (s.compare(after, kKeywords[i].size(), kKeywords[i]) == 0) {  // prefijo exacto: "featureX" tambien casa con "feature"
                keyword = static_cast<int>(i);
                break;
            }
        }
        if (keyword < 0) {
            from = after;
            continue;
        }
        const std::size_t arg = s.find_first_not_of(kBlank, after + kKeywords[static_cast<std::size_t>(keyword)].size());
        from = arg;  // el original sigue buscando desde el primer argumento (o termina si no hay)
        if (keyword == kDebugShader) {
            shader.debugShader = true;
            continue;
        }
        // Sin argumento al final del texto el original construye un substr fuera de rango (excepcion). Aqui se ignora la directiva.
        if (arg == std::string::npos) break;

        const std::size_t tokenEnd = s.find_first_of(kTokenEnd, arg);
        const std::string token = s.substr(arg, tokenEnd == std::string::npos ? std::string::npos : tokenEnd - arg);

        if (keyword == kFeature || keyword == kDebugFeature) {
            const std::uint32_t id = shaderFeatureFromString(token, true);
            setBit(shader.allFeatures, id);
            if (keyword == kDebugFeature) setBit(shader.debugFeatures, id);
        } else if (keyword == kPrecompile) {
            const std::size_t lineEnd = s.find_first_of(kLineEnd, arg);
            const std::string line = s.substr(arg, lineEnd == std::string::npos ? std::string::npos : lineEnd - arg);
            FeatureSet required;       // obligatorias encendidas (bits de `first`)
            FeatureSet allowed;        // todo a 1; las obligatoriamente apagadas se quitan (bits de `second`)
            allowed.words.fill(0xffffffffu);
            std::vector<std::uint32_t> optionalOn;
            std::vector<std::uint32_t> optionalOff;
            for (std::string item : splitFeatureList(line)) {
                bool optional = false;
                if (item.size() >= 2 && item.front() == '[' && item.back() == ']') {
                    item = item.substr(1, item.size() - 2);
                    optional = true;
                }
                const bool off = !item.empty() && item.front() == '-';
                if (off) item.erase(0, 1);
                const std::uint32_t id = shaderFeatureFromString(item, true);
                if (optional) {
                    (off ? optionalOff : optionalOn).push_back(id);
                } else if (off) {
                    if (id / 32 < allowed.words.size()) allowed.words[id / 32] &= ~(1u << (id & 31));
                } else {
                    setBit(required, id);
                }
            }
            const auto combosOn = featureCombinations(optionalOn);
            const auto combosOff = featureCombinations(optionalOff);
            for (const FeatureSet& on : combosOn) {
                for (const FeatureSet& offSet : combosOff) {
                    FeatureSetPair pair;
                    pair.first.header = required.header;
                    pair.second.header = allowed.header;
                    for (std::size_t i = 0; i < pair.first.words.size(); ++i) {
                        pair.first.words[i] = on.words[i] | required.words[i];
                        pair.second.words[i] = allowed.words[i] & ~offSet.words[i];
                    }
                    const bool known = std::any_of(shader.featurePairs.begin(), shader.featurePairs.end(), [&](const FeatureSetPair& p) {
                        return p.first.words == pair.first.words && p.second.words == pair.second.words;  // las cabeceras no se comparan
                    });
                    if (!known) shader.featurePairs.push_back(pair);
                }
            }
        } else {  // kAttributeId
            const int id = attributeIdFromName(token);
            if (id == -1) {
                s_.log.error("Unknown attribute ID: " + token + "\n");
                continue;
            }
            // La declaracion es "<tipo> <nombre>;" en la MISMA linea y ANTES de la directiva (rfind(';', marker), confirmado en el desensamblado).
            const std::size_t lineBreak = s.find_last_of(kLineEnd, marker);
            const std::size_t lineStart = lineBreak == std::string::npos ? 0 : lineBreak + 1;
            const std::size_t semicolon = s.rfind(';', marker);
            bool invalid = true;
            if (semicolon != std::string::npos && lineStart < semicolon) {
                const std::size_t blank = s.find_last_of(kBlank, semicolon);
                if (blank != std::string::npos && lineStart < blank) {
                    const std::string name = s.substr(blank + 1, semicolon - blank - 1);
                    const auto existing = std::find_if(shader.attributes.begin(), shader.attributes.end(),
                                                       [&](const ShaderAttribute& a) { return a.name == name; });
                    if (existing == shader.attributes.end()) {
                        shader.attributes.push_back({name, id});  // el pseudo-C pierde el argumento del constructor de string; se asume copia
                        invalid = false;
                    } else if (existing->id == id) {
                        invalid = false;
                    } else {
                        s_.log.error("Error: Attribute name specified twice with a different attribute ID.\n");  // y ademas "Invalid attribute line"
                    }
                }
            }
            if (invalid) s_.log.error("Invalid attribute line: \"" + s.substr(lineStart, marker - lineStart) + "\"\n");
        }
    }
    // FUN_012c5dd0 es una ordenacion (introsort de libc++) por id; con ids repetidos el orden de los empatados no esta garantizado.
    std::stable_sort(shader.attributes.begin(), shader.attributes.end(),
                     [](const ShaderAttribute& a, const ShaderAttribute& b) { return a.id < b.id; });
}

// Nombre de la feature con ese id, o cadena vacia si no existe.
std::string ShaderManager::featureName(std::uint32_t id) const {
    const auto it = featureNames_.find(id);
    return it == featureNames_.end() ? std::string() : it->second;
}

// Carga la tabla de features de un dispositivo desde "feats/<dispositivo>.feats" (archivo RC4 + XML). Vacia la tabla anterior; cada
// <Key> nueva recibe el siguiente id y un <Value> "true" la marca como soportada por ese dispositivo. Avisa si falta el archivo, si el
// XML no es valido, si el nombre no empieza por el del <Device> o si hay mas de 254 features. Al terminar resuelve las 190 variables
// globales de features (updateShaderFeatureVars).
void ShaderManager::reloadShaderFeatures(const std::string& deviceName) {
    features_.clear();
    featureNames_.clear();
    supported_.words = {};  // el original pone a cero +0x5c..+0x7b; la cabecera (+0x58) no se toca
    s_.log.info("Loading shader features file: " + deviceName + ".feats\n");

    const auto raw = s_.files.readFile("feats/" + deviceName + ".feats");
    if (!raw) {
        s_.messages.error(std::string(kLoc) + "146", "Failed to load shader features file!\n");
        updateShaderFeatureVars(true);
        updateSupportedFeatures();
        return;
    }
    const auto plain = cryptFeaturesFile(*raw);
    const auto parsed = parseFeaturesXml(std::string(plain.begin(), plain.end()));
    if (!parsed.wellFormed) {
        s_.messages.error(std::string(kLoc) + "137", "Shader features load failure: " + parsed.error + "\n");
    } else if (const FeaturesDevice& device = *parsed.device; device.name.empty() || deviceName.rfind(device.name, 0) != 0) {
        s_.messages.error(std::string(kLoc) + "131", "Shader features file corrupted!\n");  // el nombre pedido debe empezar por el del <Device>
    } else {
        std::string key;
        std::uint32_t next = 0;
        for (const auto& [isKey, text] : device.items) {
            if (isKey) {
                key = text;
            } else if (!key.empty() && features_.find(key) == features_.end()) {
                if (next < 0xfe) {
                    featureNames_[next] = key;
                    features_[key] = next;
                    std::string value = text;
                    for (char& c : value) {
                        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c | 0x20);
                    }
                    if (value == "true") supported_.words[next / 32] |= 1u << (next & 31);
                    ++next;
                } else {
                    s_.messages.error(std::string(kLoc) + "122", "Too many shader features (max 254 supported)!");
                }
            }
        }
    }
    updateShaderFeatureVars(false);  // el argumento de esta llamada no se ve en el pseudo-C (inferido: false)
    updateSupportedFeatures();
}

// Si hay contexto GL pero el driver no admite framebuffer fetch, la feature FRAMEBUFFER_FETCH deja de estar soportada aunque el archivo
// de features la marque. Usa el id ya resuelto en featureVar (si no estaba declarada es 0xff y se borra ese bit, como en el original).
void ShaderManager::updateSupportedFeatures() {
    if (caps_.contextKind == 0 || caps_.framebufferFetch) return;
    setSupportedFeature(featureVar(kFramebufferFetchVar), false);
}

// Enciende o apaga el bit de una feature en el conjunto de soportadas.
void ShaderManager::setSupportedFeature(std::uint32_t id, bool supported) {
    if (id / 32 >= supported_.words.size()) return;
    const std::uint32_t bit = 1u << (id & 31);
    if (supported) {
        supported_.words[id / 32] |= bit;
    } else {
        supported_.words[id / 32] &= ~bit;
    }
}

// Borra las variaciones de cada shader registrado (los shaders siguen cargados).
void ShaderManager::clearAllShaderVariations() {
    for (auto& [key, shader] : shaders_) s_.backend.clearVariations(*shader);
}

// Recrea todas las variaciones tras perder el contexto: para cada shader guarda las claves de sus variaciones (en orden), las borra y pide al
// backend que cree otra vez una por clave. Un shader sin variaciones tambien pasa por ahi (con lista vacia).
void ShaderManager::handleVolatile() {
    for (auto& [key, shader] : shaders_) {
        const std::vector<FeatureSet> keys = s_.backend.variationKeys(*shader);
        s_.backend.clearVariations(*shader);
        s_.backend.applyFeatureSets(*shader, keys);
    }
}

// Lee y descifra un archivo de shader con la clave del gestor.
bool ShaderManager::loadSource(const std::string& name, std::string& out) {
    return loadFileSource(s_.files, s_.inflater, s_.log, s_.scrambleKey, name, out);
}

// Expande los "//%include" de una fuente leyendo los archivos con este gestor.
void ShaderManager::expandIncludes(std::string& source) {
    processIncludes(source, [this](const std::string& name, std::string& out) { return loadSource(name, out); }, s_.log);
}

// Defines de las features de una variacion: por cada feature declarada (en orden de id) que este en la clave, un bloque
// "#ifndef NOMBRE\n#define NOMBRE\n#endif\n".
void ShaderManager::writeFeatureDefines(const FeatureSet& key, std::string& out) const {
    for (const auto& [id, name] : featureNames_) {
        if (!hasFeature(key, id)) continue;
        out += "#ifndef " + name + "\n";
        out += "#define " + name + "\n";
        out += "#endif\n";
    }
}

// Resuelve el id de cada una de las 190 features conocidas por el motor (kShaderFeatureVarNames) y lo guarda en featureVars_. Con
// `report` avisa de las que no esten declaradas.
void ShaderManager::updateShaderFeatureVars(bool report) {
    for (std::size_t i = 0; i < kShaderFeatureVarCount; ++i) featureVars_[i] = shaderFeatureFromString(kShaderFeatureVarNames[i], report);
}

// Libera una referencia a un shader. Al llegar a cero, el backend lo destruye y se quita del registro. Avisa si el shader no esta
// registrado o el puntero no coincide con el registrado.
void ShaderManager::releaseShader(ShaderEntry* shader) {
    if (!shader) return;
    const auto it = shaders_.find(makeKey(shader->vertexName, shader->fragmentName));
    if (it == shaders_.end()) {
        s_.messages.error(std::string(kLoc) + "288", "Trying to release unmapped shader " + shader->vertexName + "/" + shader->fragmentName + "!");
        return;
    }
    if (it->second.get() != shader) {
        s_.messages.error(std::string(kLoc) + "283", "Trying to release shader with mismatching pointer!\n");
        return;
    }
    const int before = shader->refCount--;
    if (shader->refCount == 0 || before < 1) {
        s_.backend.destroy(*shader);
        shaders_.erase(it);
    }
}

}  // namespace rr3::render
