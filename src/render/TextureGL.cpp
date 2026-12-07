#include "rr3/render/TextureGL.hpp"

#include <algorithm>
#include <bit>
#include <cstdarg>
#include <cstdio>
#include <vector>

namespace rr3::render {

namespace {

// Mensajes de ShowMessageWithCancelId: "<archivo>:<linea>" con la ruta recortada.
constexpr const char* kLoc858 = "mtTextureGL.cpp:858";
constexpr const char* kLoc912 = "mtTextureGL.cpp:912";
constexpr const char* kLoc309 = "mtTextureGL.cpp:309";
constexpr const char* kLoc983 = "mtTextureGL.cpp:983";
constexpr const char* kLoc627 = "mtTextureGL.cpp:627";
constexpr const char* kLoc658 = "mtTextureGL.cpp:658";

constexpr gl::Enum kPvrtcFirst = 0x8C00;  // GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG; 0x8C00..0x8C03 son los cuatro PVRTC
constexpr gl::Enum kPvrtc2bpp = 0x8C01;   // con el bit 1 quitado: 0x8C01 (RGB) y 0x8C03 (RGBA) son los de 2 bpp

// Formatea un texto al estilo printf (los mensajes del original llevan argumentos %d).
std::string formatText(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

int halveClamped(int v) {  // (int)v >> 1; if (< 2) = 1  ==  max(1, v >> 1)
    return std::max(1, v >> 1);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------- utilidades

// Decide el formato de archivo de una textura buscando la extension (.pvr, .dds o .tga, en mayusculas o minusculas) en cualquier parte del
// nombre. Con menos de 4 caracteres no se intenta.
TextureFileKind detectTextureFileKind(const std::string& name) {
    if (name.size() < 4) return TextureFileKind::Other;
    const auto has = [&](const char* ext) { return name.find(ext) != std::string::npos; };
    if (has(".pvr") || has(".PVR")) return TextureFileKind::Pvr;
    if (has(".dds") || has(".DDS")) return TextureFileKind::Dds;
    if (has(".tga") || has(".TGA")) return TextureFileKind::Tga;
    return TextureFileKind::Other;
}

// Elige cuantos niveles de mipmap se omiten al cargar: el valor del recurso si es >= 0, si no el global por defecto; el modo de
// calidad baja lo fuerza a 1.
int selectMipSkip(int resourceMipSkip, const TextureGlobals& globals, bool lowQualityFlag) {
    int skip = globals.defaultMipSkip;
    if (resourceMipSkip >= 0) skip = resourceMipSkip;
    if (lowQualityFlag) skip = 1;
    return skip;
}

// Indica si v es potencia de dos. Por la formula usada, 0 tambien cuenta como potencia de dos.
bool isPowerOfTwo(std::uint32_t v) { return (v & (v - 1)) == 0; }

// Redondea v hacia arriba a la siguiente potencia de dos (rellena con unos todos los bits bajos y suma 1).
std::uint32_t roundUpToPowerOfTwo(std::uint32_t v) {
    std::uint32_t x = v - 1;
    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    return x + 1;
}

// Indice del ultimo nivel de mipmap de una imagen: floor(log2(lado mayor)), o 0 si el lado mayor es menor que 2.
int maxMipLevelIndex(int width, int height) {
    int v = std::max(width, height);
    if (v < 2) return 0;
    int n = 0;
    bool again = false;
    do {
        ++n;
        again = 3 < v;
        v >>= 1;
    } while (again);
    return n;
}

// ---------------------------------------------------------------------------------------------------- vida del objeto

// Crea una textura 2D vacia sin nombre GL (las dimensiones empiezan en 100x100 como en mtTexture::mtTexture) y la registra en el gestor
// de objetos volatiles con su handler, que es quien la recreara si se pierde el contexto.
TextureGL::TextureGL(const TextureServices& services, VolatileHandler* handler)
    : s_(services), volatile_(services.volatileManager, handler) {}

// Al destruirse libera la textura GL si era propia.
TextureGL::~TextureGL() { releaseGlName(); }

// Actualiza el contador de bytes de esta textura y el total global (se suma solo la diferencia).
void TextureGL::setDataBytes(int bytes) {
    s_.globals.totalDataBytes += bytes - dataBytes_;
    dataBytes_ = bytes;
}

// Libera el nombre GL y pone a cero los contadores. glDeleteTextures solo se llama si la textura es nuestra: no la de error
// compartida, ni una adoptada como textura de error, ni sin contexto GL, y solo si la palabra volatil es negativa (bit 31 puesto: el
// contexto no se ha perdido; si se perdio, el nombre ya no existe).
void TextureGL::releaseGlName() {
    if (glName_ != 0 && static_cast<int>(glName_) != s_.globals.errorTextureName && !isErrorTexture_ &&
        s_.globals.contextKind != 0 && static_cast<std::int32_t>(volatile_.word()) < 0) {
        s_.render.deleteTextures(1, &glName_);
    }
    glName_ = 0;
    isErrorTexture_ = false;
    setDataBytes(0);
}

// Descarga la textura (mismo cuerpo que el destructor).
void TextureGL::unload() { releaseGlName(); }

// Adopta una textura GL ya creada por otro codigo: guarda sus tamanos y su nombre y la deja como textura 2D enlazada.
void TextureGL::adopt(int width, int height, int storageWidth, int storageHeight, std::uint32_t glName, int maxMipLevel) {
    width_ = width;
    height_ = height;
    storageWidth_ = storageWidth;
    storageHeight_ = storageHeight;
    glName_ = glName;
    isErrorTexture_ = false;
    isCube_ = false;
    target_ = TextureTarget::Texture2D;
    glTarget_ = gl::kTexture2D;
    s_.render.bindTexture(TextureTarget::Texture2D, glName);
    maxMipLevel_ = maxMipLevel;
}

// Entrega un nombre de textura GL. Para no llamar a glGenTextures cada vez, reserva 32 nombres de golpe y los reparte de uno en uno.
std::uint32_t TextureGL::allocateName() {
    TextureGlobals& g = s_.globals;
    if (g.namePoolNext > TextureGlobals::kPoolSize - 1) {
        s_.gl.genTextures(TextureGlobals::kPoolSize, g.namePool);
        g.namePoolNext = 0;
    }
    return g.namePool[g.namePoolNext++];
}

// ---------------------------------------------------------------------------------------------------- muestreo

// Limita el ultimo nivel de mipmap que usara GL (GL_TEXTURE_MAX_LEVEL). Solo si la textura tiene mipmaps y el GL es ES 3 o superior.
void TextureGL::setTextureMipmapMaxLevel(int level) {
    if (0 < maxMipLevel_) {
        s_.render.bindTexture(target_, glName_);
        if (2 < s_.caps.glMajorVersion) {  // GL_TEXTURE_MAX_LEVEL solo existe desde OpenGL ES 3
            s_.gl.texParameteri(glTarget_, gl::kTextureMaxLevel, level);
        }
    }
}

// Filtro bilineal (magnificacion lineal). Con mipmaps pedidos y disponibles, la minificacion es trilineal o bilineal con mipmaps segun
// la configuracion de renderizado, y con anisotropia activada se fija al maximo soportado. Sin mipmaps, minificacion lineal.
// Al final restablece el modo de repeticion.
void TextureGL::setLinearFilter(bool useMipmaps) {
    linearFilter_ = true;
    if (s_.globals.contextKind == 0) return;
    s_.render.bindTexture(target_, glName_);
    s_.gl.texParameteri(glTarget_, gl::kTextureMagFilter, gl::kLinear);
    if (maxMipLevel_ < 1 || !useMipmaps) {
        s_.gl.texParameteri(glTarget_, gl::kTextureMinFilter, gl::kLinear);
    } else {
        const gl::Enum minFilter =
            s_.render.shouldUseTrilinearFiltering() ? gl::kLinearMipmapLinear : gl::kLinearMipmapNearest;
        s_.gl.texParameteri(glTarget_, gl::kTextureMinFilter, static_cast<int>(minFilter));
        if (s_.globals.anisotropyEnabled && s_.caps.anisotropicFiltering) {
            float maxAnisotropy = 0.0f;
            s_.gl.getFloatv(gl::kMaxTextureMaxAnisotropy, &maxAnisotropy);
            s_.gl.texParameterf(glTarget_, gl::kTextureMaxAnisotropy, maxAnisotropy);
        }
    }
    setRepeat();  // el original llama a la ranura virtual +0x50 (= setRepeat en la vtable de la 14.0.1)
}

// Filtro del vecino mas cercano para ampliar y reducir; despues restablece el modo de repeticion.
void TextureGL::setNearestFilter() {
    linearFilter_ = false;
    if (s_.globals.contextKind == 0) return;
    s_.render.bindTexture(target_, glName_);
    s_.gl.texParameteri(glTarget_, gl::kTextureMagFilter, gl::kNearest);
    s_.gl.texParameteri(glTarget_, gl::kTextureMinFilter, gl::kNearest);
    setRepeat();
}

// Pide repeticion de la textura en S y T, pero GL solo la permite si el tamano de almacenamiento es potencia de dos; si no, usa
// CLAMP_TO_EDGE.
void TextureGL::setRepeat() {
    repeat_ = true;
    if (s_.globals.contextKind == 0) return;
    s_.render.bindTexture(target_, glName_);
    const bool pot = isPowerOfTwo(static_cast<std::uint32_t>(storageWidth_)) &&
                     isPowerOfTwo(static_cast<std::uint32_t>(storageHeight_));
    const gl::Enum wrap = pot ? gl::kRepeat : gl::kClampToEdge;
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapS, static_cast<int>(wrap));
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapT, static_cast<int>(wrap));
}

// Fuerza CLAMP_TO_EDGE en S y T (sin repeticion).
void TextureGL::setClamp() {
    repeat_ = false;
    if (s_.globals.contextKind == 0) return;
    s_.render.bindTexture(target_, glName_);
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapS, gl::kClampToEdge);
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapT, gl::kClampToEdge);
}

// Pide al renderizador que use esta textura como la actual de su destino (2D o cubo).
bool TextureGL::setAsCurrent() {
    s_.render.assignTexture(target_, glName_);
    return true;
}

// ---------------------------------------------------------------------------------------------------- creacion

// Crea una textura sin datos: reserva el almacenamiento de todos los niveles de mipmap (y las 6 caras si es un cubo). mipLevels < 0
// calcula los niveles automaticamente. En GL ES 2 una textura con mipmaps debe tener lados potencia de dos.
bool TextureGL::createEmpty(int width, int height, std::uint32_t format, bool cube, int mipLevels) {
    if (!s_.formats.isSupported(format)) return false;

    isCube_ = cube;
    glTarget_ = cube ? gl::kTextureCubeMap : gl::kTexture2D;
    faces_ = cube ? 6 : 1;
    storageWidth_ = width;
    storageHeight_ = height;
    width_ = width;
    height_ = height;
    format_ = format;
    target_ = cube ? TextureTarget::CubeMap : TextureTarget::Texture2D;
    maxMipLevel_ = mipLevels;

    bool mustBePowerOfTwo = false;
    if (mipLevels < 0) {  // automatico
        maxMipLevel_ = 0;
        if (1 < std::max(width, height)) {
            maxMipLevel_ = maxMipLevelIndex(width, height);
            mustBePowerOfTwo = true;
        }
    } else if (mipLevels != 0) {
        mustBePowerOfTwo = true;
    }
    if (mustBePowerOfTwo && s_.caps.glMajorVersion < 3 &&
        (!isPowerOfTwo(static_cast<std::uint32_t>(width)) || !isPowerOfTwo(static_cast<std::uint32_t>(height)))) {
        s_.messages.error(kLoc309, "Mipmapped texture must have power-of-two dimensions!");
        return false;
    }

    glName_ = allocateName();
    isErrorTexture_ = false;
    s_.render.bindTexture(target_, glName_);
    setLinearFilter(true);
    setClamp();

    const gl::Enum internalFormat = s_.formats.glInternalFormat(format);
    const gl::Enum dataFormat = s_.formats.glDataFormat(format);
    const gl::Enum dataType = s_.formats.glDataType(format);
    if (maxMipLevel_ >= 0) {
        int w = width;
        int h = height;
        for (int level = 0; level <= maxMipLevel_; ++level) {
            if (!cube) {
                s_.gl.texImage2D(glTarget_, level, internalFormat, w, h, 0, dataFormat, dataType, nullptr);
            } else {
                for (gl::Enum face = 0; face < gl::kTextureCubeMapFaces; ++face) {
                    s_.gl.texImage2D(gl::kTextureCubeMapPositiveX + face, level, internalFormat, w, h, 0, dataFormat,
                                     dataType, nullptr);
                }
            }
            w = halveClamped(w);
            h = halveClamped(h);
        }
    }
    setDataBytes(static_cast<int>(s_.formats.totalByteSize(format, width, height, maxMipLevel_ + 1, faces_)));
    return true;
}

// Crea una textura 2D de un solo nivel a partir de pixeles en memoria (comprimidos o no). Comprueba que los datos alcanzan para el
// formato y tamano. Si el hardware no admite texturas no potencia de dos (GL ES 1) reserva el tamano redondeado y copia la imagen
// dentro; eso no es posible con datos comprimidos.
bool TextureGL::createFromData(int width, int height, std::uint32_t internalFormat, std::uint32_t dataFormat,
                               const void* data, std::uint32_t dataSize) {
    if (s_.globals.contextKind == 0) return false;
    if (!s_.formats.isSupported(internalFormat)) return false;
    if (!s_.formats.isSupported(dataFormat)) return false;
    if (data != nullptr && s_.formats.totalByteSize(dataFormat, width, height, 1, 1) > dataSize) {
        s_.messages.error(kLoc858,
                          "mtTextureGL::createFromData: user data not large enough for given format and texture size!");
        return false;
    }

    const bool compressed = s_.formats.isCompressed(internalFormat);
    const gl::Enum glInternal = s_.formats.glInternalFormat(internalFormat);
    const gl::Enum glData = s_.formats.glDataFormat(dataFormat);
    const gl::Enum glType = s_.formats.glDataType(dataFormat);

    width_ = width;
    height_ = height;
    storageWidth_ = width;
    storageHeight_ = height;
    format_ = internalFormat;
    maxMipLevel_ = 0;
    faces_ = 1;
    target_ = TextureTarget::Texture2D;  // 0xa0/0xa4 = {0, GL_TEXTURE_2D} (DAT_0059c1c8, comprobado en el binario)
    glTarget_ = gl::kTexture2D;
    isCube_ = false;

    glName_ = allocateName();
    isErrorTexture_ = false;
    s_.render.selectTextureUnit(0);
    if (s_.globals.contextKind != 2 && s_.globals.contextKind != 4) s_.gl.enable(gl::kTexture2D);
    s_.render.bindTexture(target_, glName_);
    s_.gl.texParameteri(glTarget_, gl::kTextureMinFilter, gl::kLinear);
    s_.gl.texParameteri(glTarget_, gl::kTextureMagFilter, gl::kLinear);
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapS, gl::kClampToEdge);
    s_.gl.texParameteri(glTarget_, gl::kTextureWrapT, gl::kClampToEdge);
    s_.gl.pixelStorei(gl::kUnpackAlignment, 1);

    int storedW = width;
    int storedH = height;
    if (!s_.caps.npotSupported && s_.caps.glMajorVersion < 2) {
        const int potW = static_cast<int>(roundUpToPowerOfTwo(static_cast<std::uint32_t>(width)));
        const int potH = static_cast<int>(roundUpToPowerOfTwo(static_cast<std::uint32_t>(height)));
        if (potW != width || potH != height) {
            if (compressed) {
                s_.messages.error(kLoc912, "Can't scale compressed data to power-of-two!");
                return false;
            }
            storageWidth_ = potW;
            storageHeight_ = potH;
            s_.gl.texImage2D(glTarget_, 0, glInternal, potW, potH, 0, glData, glType, nullptr);
            if (data != nullptr) s_.gl.texSubImage2D(glTarget_, 0, 0, 0, width, height, glData, glType, data);
            storedW = potW;
            storedH = potH;
            setDataBytes(static_cast<int>(s_.formats.totalByteSize(internalFormat, storedW, storedH, 1, 1)));
            return true;
        }
    }
    if (!compressed) {
        s_.gl.texImage2D(glTarget_, 0, glInternal, width, height, 0, glData, glType, data);
    } else {
        s_.gl.compressedTexImage2D(glTarget_, 0, glInternal, width, height, 0, dataSize, data);
    }
    setDataBytes(static_cast<int>(s_.formats.totalByteSize(internalFormat, storedW, storedH, 1, 1)));
    return true;
}

// Sustituye los pixeles de un nivel de mipmap de una textura 2D ya creada. Falla si no hay contexto, si el formato no es valido, si es
// un cubo o si el nivel no existe, y comprueba que los datos alcanzan para ese nivel.
bool TextureGL::updateFromData(std::uint32_t format, const void* data, std::uint32_t size, int level) {
    if (s_.globals.contextKind == 0 || !s_.formats.isSupported(format) || format_ == kUnknownFormat ||
        target_ != TextureTarget::Texture2D || isCube_ || glName_ == 0 || level > maxMipLevel_) {
        return false;
    }
    const int w = std::max(1, storageWidth_ >> (level & 31));
    const int h = std::max(1, storageHeight_ >> (level & 31));
    if (data != nullptr && s_.formats.levelByteSize(format, w, h) > size) {
        s_.messages.error(kLoc983,
                          "mtTextureGL::updateFromData: user data not large enough for given format and mip level!");
        return false;
    }
    const bool compressed = s_.formats.isCompressed(format);
    const gl::Enum dataFormat = s_.formats.glDataFormat(format);
    const gl::Enum dataType = s_.formats.glDataType(format);
    s_.render.selectTextureUnit(0);
    s_.render.bindTexture(target_, glName_);
    s_.gl.pixelStorei(gl::kUnpackAlignment, 1);
    if (!compressed) {
        s_.gl.texSubImage2D(glTarget_, level, 0, 0, w, h, dataFormat, dataType, data);
    } else {
        s_.gl.compressedTexSubImage2D(glTarget_, level, 0, 0, w, h, dataFormat, size, data);
    }
    s_.render.checkErrors("mtTextureGL::updateFromData");
    return true;
}

// Pide a GL generar los mipmaps de la textura 2D. Si no hay error actualiza el nivel maximo (aqui el original guarda el numero de
// niveles, no el indice del ultimo).
bool TextureGL::generateMipmaps() {
    s_.render.bindTexture(target_, glName_);
    s_.gl.getError();
    s_.gl.generateMipmap(gl::kTexture2D);  // el original usa 0xde1 fijo, no glTarget_
    const gl::Enum error = s_.gl.getError();
    if (error == gl::kNoError) {
        maxMipLevel_ = 0;
        const int largest = std::max(storageWidth_, storageHeight_);
        // Observado: aqui se guarda "bit_width" (nº de niveles); createEmpty guarda floor(log2) (indice del ultimo nivel).
        if (largest != 0) maxMipLevel_ = static_cast<int>(std::bit_width(static_cast<std::uint32_t>(largest)));
    }
    return error == gl::kNoError;
}

// Crea la textura desde un PVR o un DDS en memoria. Sin contexto GL se da por buena sin hacer nada. El lector fija tamano, niveles,
// caras y formato; los cubos con mipmaps se quedan solo con el nivel 0 (con un aviso) y, si se piden, se omiten los primeros niveles
// (sin bajar del ultimo) dividiendo el tamano. Despues reserva un nombre, aplica filtro lineal, limita GL_TEXTURE_MAX_LEVEL a 3 y, en
// los PVR que no son potencia de dos, CLAMP. Sube cada cara y nivel: sin comprimir con glTexImage2D, comprimidos con
// glCompressedTexImage2D si el dispositivo los admite y, si no, solo los PVRTC se descomprimen por software a RGBA8; cualquier otro
// formato comprimido no soportado, o un nivel al que le faltan datos, da un mensaje y salta a la cara siguiente. Al final apunta los
// bytes subidos.
bool TextureGL::loadFromData(TextureDataFormat kind, const std::uint8_t* data, std::uint32_t size, int mipSkip) {
    if (s_.globals.contextKind == 0) return true;
    TextureReader reader;
    if (!reader.parse(s_.messages, static_cast<int>(kind), data, size)) return false;

    const std::uint32_t fileW = reader.width();
    const std::uint32_t fileH = reader.height();
    width_ = storageWidth_ = static_cast<int>(fileW);
    height_ = storageHeight_ = static_cast<int>(fileH);
    maxMipLevel_ = static_cast<int>(reader.mipCount()) - 1;
    format_ = reader.format();
    isCube_ = 1 < reader.faces();
    faces_ = isCube_ ? 6 : 1;
    target_ = isCube_ ? TextureTarget::CubeMap : TextureTarget::Texture2D;
    glTarget_ = isCube_ ? gl::kTextureCubeMap : gl::kTexture2D;

    const bool supported = s_.formats.isSupported(format_);
    const gl::Enum internalFormat = s_.formats.glInternalFormat(format_);
    const gl::Enum dataFormat = s_.formats.glDataFormat(format_);
    const gl::Enum dataType = s_.formats.glDataType(format_);
    const bool compressed = s_.formats.isCompressed(format_);

    if (isCube_ && 0 < maxMipLevel_) {
        if (s_.log != nullptr) {
            s_.log->printWarning(
                "Cubemap texture contains mip levels. These aren't properly supported on some devices/firmwares.\n");
        }
        maxMipLevel_ = 0;
    }
    mipSkip_ = 0;
    if (0 < mipSkip && 0 < maxMipLevel_) {
        const int skip = std::min(mipSkip, maxMipLevel_);
        width_ = storageWidth_ = std::max(storageWidth_ >> skip, 1);  // desplazamiento con signo y maximo con 1 (NEON en el original)
        height_ = storageHeight_ = std::max(storageHeight_ >> skip, 1);
        maxMipLevel_ -= skip;
        mipSkip_ = skip;
    }

    s_.gl.pixelStorei(gl::kUnpackAlignment, 1);
    glName_ = allocateName();
    isErrorTexture_ = false;
    s_.render.bindTexture(target_, glName_);
    setLinearFilter(true);         // ranura virtual +0x40
    setTextureMipmapMaxLevel(3);   // ranura virtual +0x38 (inferido por el orden de la vtable)
    if (static_cast<std::uint32_t>(reader.kind()) < 2 && !(isPowerOfTwo(fileW) && isPowerOfTwo(fileH))) setClamp();  // +0x58

    int totalBytes = 0;
    std::vector<std::uint8_t> decoded;  // buffer RGBA8 del respaldo PVRTC; se reserva una vez con el tamano del primer nivel
    for (int face = 0; face < faces_; ++face) {
        const gl::Enum target = isCube_ ? gl::kTextureCubeMapPositiveX + static_cast<gl::Enum>(face) : glTarget_;
        for (int level = 0; level <= maxMipLevel_; ++level) {
            const std::uint8_t* pixels = nullptr;
            std::uint32_t bytes = 0, w = 0, h = 0;
            if (!reader.mipData(static_cast<std::uint32_t>(face), static_cast<std::uint32_t>(level + mipSkip_), &pixels, &bytes, &w,
                                &h)) {
                s_.messages.error(kLoc627, formatText("Not enough data in texture for mip level %d!", level + mipSkip_));
                break;
            }
            const int iw = static_cast<int>(w), ih = static_cast<int>(h);
            if (!compressed) {
                s_.gl.texImage2D(target, level, internalFormat, iw, ih, 0, dataFormat, dataType, pixels);
                totalBytes += static_cast<int>(bytes);
            } else if (supported) {
                s_.gl.compressedTexImage2D(target, level, internalFormat, iw, ih, 0, bytes, pixels);
                totalBytes += static_cast<int>(bytes);
            } else if ((internalFormat & 0xfffffffcu) != kPvrtcFirst) {
                s_.messages.error(kLoc658, formatText("Compressed format %d not supported! Software decompression not implemented!",
                                                      static_cast<int>(format_)));
                break;
            } else {
                if (decoded.empty()) decoded.resize(static_cast<std::size_t>(w) * h * 4u);
                if (s_.pvrtc != nullptr) {
                    s_.pvrtc->decompress(pixels, (internalFormat & 0xfffffffdu) == kPvrtc2bpp, iw, ih, true, decoded.data());
                }
                s_.gl.texImage2D(target, level, gl::kRgba, iw, ih, 0, gl::kRgba, gl::kUnsignedByte, decoded.data());
                totalBytes += iw * ih * 4;
            }
        }
    }
    setDataBytes(totalBytes);
    return true;
}

// Crea una textura a partir de una imagen TGA en memoria: la decodifica, sube los pixeles como RGBA o RGB segun los canales y aplica
// filtro lineal (con CLAMP si los lados no son potencia de dos). Sin contexto GL se da por bueno sin hacer nada.
bool TextureGL::loadFromDataTga(const std::uint8_t* data, std::uint32_t size) {
    if (s_.globals.contextKind == 0) return true;  // sin contexto se da por bueno
    if (data == nullptr || size == 0 || s_.tga == nullptr) return false;

    std::uint8_t* pixels = nullptr;
    int w = 0;
    int h = 0;
    int channels = 0;
    if (!s_.tga->decode(data, size, &pixels, &w, &h, &channels)) return false;

    isCube_ = false;
    faces_ = 1;
    target_ = TextureTarget::Texture2D;
    glTarget_ = gl::kTexture2D;
    s_.gl.getError();
    s_.gl.pixelStorei(gl::kUnpackAlignment, 1);
    glName_ = allocateName();
    isErrorTexture_ = false;
    s_.render.bindTexture(target_, glName_);
    s_.gl.getError();
    setLinearFilter(true);
    maxMipLevel_ = 0;
    if (!isPowerOfTwo(static_cast<std::uint32_t>(w)) || !isPowerOfTwo(static_cast<std::uint32_t>(h))) setClamp();
    format_ = channels == 4 ? 1 : 2;  // inferido: 1 = RGBA, 2 = RGB
    const gl::Enum fmt = channels == 4 ? gl::kRgba : gl::kRgb;
    s_.gl.texImage2D(glTarget_, 0, fmt, w, h, 0, fmt, gl::kUnsignedByte, pixels);
    s_.render.checkErrors("mtTexture::loadFromTGA: setting mipmap data");
    delete[] pixels;
    s_.gl.getError();
    s_.gl.bindTexture(glTarget_, 0);
    s_.render.bindTexture(target_, 0);
    // Observado: el original NO guarda el ancho/alto en el objeto en este camino.
    return true;
}

// Convierte esta textura en la textura de error: un damero de 64x64 magenta y negro con cuadros de 8 pixeles. Se crea una sola vez y
// todas las texturas de error comparten el mismo nombre GL.
void TextureGL::makeCheckerboard() {
    if (s_.globals.contextKind == 0) return;
    maxMipLevel_ = 0;
    isCube_ = false;
    width_ = height_ = storageWidth_ = storageHeight_ = 64;
    target_ = TextureTarget::Texture2D;
    glTarget_ = gl::kTexture2D;

    if (s_.globals.errorTextureName == -1) {  // la textura de error se crea una sola vez y se comparte
        // RGBA4444 (0x8033): 0xF0FF = magenta opaco, 0x000F = negro opaco; cuadros de 8x8 pixeles.
        std::vector<std::uint16_t> pixels(64 * 64);
        for (int y = 0; y < 64; ++y) {
            const bool rowBlock = ((y >> 3) & 1) != 0;
            for (int x = 0; x < 64; ++x) {
                const bool first = ((x >> 3) & 1) == 0;
                const bool useMagenta = first ? rowBlock : !rowBlock;
                pixels[static_cast<std::size_t>(y) * 64 + static_cast<std::size_t>(x)] = useMagenta ? 0xF0FF : 0x000F;
            }
        }
        s_.gl.genTextures(1, &glName_);
        s_.render.bindTexture(target_, glName_);
        setLinearFilter(true);
        s_.gl.texImage2D(glTarget_, 0, gl::kRgba, 64, 64, 0, gl::kRgba, gl::kUnsignedShort4444, pixels.data());
        s_.globals.errorTextureName = static_cast<int>(glName_);
    } else {
        glName_ = static_cast<std::uint32_t>(s_.globals.errorTextureName);
    }
    isErrorTexture_ = true;
}

// Carga la textura de error si se pide (devuelve ese mismo valor).
bool TextureGL::loadError(bool useErrorTexture) {
    if (useErrorTexture) makeCheckerboard();  // el original llama a la ranura virtual +0x70
    return useErrorTexture;
}

}  // namespace rr3::render
