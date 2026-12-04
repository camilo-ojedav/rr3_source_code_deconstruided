// rr3::render::TextureGL - reconstruccion de mtTextureGL (src/mt3D/OpenGL/mtTextureGL.cpp del original, Real Racing 3 14.0.1).
//
// Fuente: pseudo-C de Ghidra de las funciones 0x1581ef4..0x1588d0c (direcciones con base de carga 0x100000) con nombres
// trasladados desde una version anterior (7.6.0). Todo es RECONSTRUCTED + TESTED (pruebas propias con un GL falso);
// NADA esta VERIFIED contra el binario en ejecucion.
//
// Que NO esta reconstruido: LoadFromData (PVR/DDS; depende del lector de texturas FUN_01399868), el cargador generico
// LoadTextureFromMemory, el caso especial de la pista "lemans" en load(), el panel ImGui de depuracion (FUN_01588990) y el
// registro en VolatileManager. Las direcciones son Ghidra con base 0x100000.
//
// Disposicion del objeto original (offsets, 14.0.1 ARM64; los marcados (i) son inferidos del uso):
//   +0x00 vtable            +0x2c/+0x30 ancho/alto de almacenamiento GL   +0x34/+0x38 ancho/alto pedidos (i)
//   +0x44 bytes de datos    +0x48 nivel de mip maximo (indice)            +0x4c mips omitidos al cargar
//   +0x50 formato           +0x54 es cubo                                 +0x58 numero de caras (1 o 6)
//   +0x5c filtro lineal     +0x5d repeat                                  +0x80 VolatileObject (+0x98 indice, < 0 = libre) (i)
//   +0x9c nombre GL         +0xa0 mtTextureTargets                        +0xa4 destino GL
//   +0xa8 es la textura de error
#pragma once

#include <cstdint>
#include <string>

#include "rr3/render/Backend.hpp"
#include "rr3/render/FramebufferGL.hpp"

namespace rr3::render {

struct TextureServices {
    IGlApi& gl;
    IRenderBackend& render;
    const RenderCaps& caps;
    const IFormatInfo& formats;
    ITgaDecoder* tga;  // puede ser nulo si no se usa loadFromDataTga
    IMessageSink& messages;
    TextureGlobals& globals;
};

enum class TextureFileKind { Pvr, Dds, Tga, Other };

// mtTextureGL::load (0x1587e30): el tipo se decide buscando la subcadena ".pvr"/".PVR", ".dds"/".DDS", ".tga"/".TGA" en el
// nombre (no solo al final) y en ese orden. Hace falta un nombre de al menos 4 caracteres.
TextureFileKind detectTextureFileKind(const std::string& name);

// Numero de mips que se omiten al cargar (iVar15 en load()): argumento del recurso si es >= 0, si no el valor global; el bit 0x80 de
// los indicadores globales (*PTR_DAT_020777a0) lo fuerza a 1. (El caso especial de "lemans" no esta reconstruido.)
int selectMipSkip(int resourceMipSkip, const TextureGlobals& globals, bool lowQualityFlag);

bool isPowerOfTwo(std::uint32_t v);          // FUN_01581eb8 (0x1581eb8): (v & (v-1)) == 0, de modo que 0 cuenta como potencia de dos
std::uint32_t roundUpToPowerOfTwo(std::uint32_t v);  // el redondeo de bits de createFromData (0x158837c)
int maxMipLevelIndex(int width, int height);         // bucle de createEmpty (0x15870dc): floor(log2(max)) para max >= 2, si no 0

class TextureGL : public IFramebufferTexture {
public:
    explicit TextureGL(const TextureServices& services);  // 0x15869a4 / 0x1581ef4 (mtTexture::mtTexture)
    ~TextureGL();                                          // 0x1588c40 / 0x1588b84
    TextureGL(const TextureGL&) = delete;
    TextureGL& operator=(const TextureGL&) = delete;

    // --- estado (solo lectura)
    std::uint32_t glName() const override { return glName_; }                  // getTextureID (0x1588d04)
    gl::Enum glTarget() const { return glTarget_; }                   // +0xa4
    TextureTarget target() const { return target_; }                  // +0xa0
    int width() const { return width_; }                              // +0x34
    int height() const { return height_; }                            // +0x38
    int storageWidth() const override { return storageWidth_; }                // +0x2c
    int storageHeight() const override { return storageHeight_; }              // +0x30
    int maxMipLevel() const { return maxMipLevel_; }                  // +0x48
    std::uint32_t format() const override { return format_; }                  // +0x50
    bool isCube() const override { return isCube_; }                           // +0x54
    int faces() const { return faces_; }                              // +0x58
    bool linearFilter() const { return linearFilter_; }               // +0x5c
    bool repeat() const { return repeat_; }                           // +0x5d
    bool isErrorTexture() const { return isErrorTexture_; }           // +0xa8
    int dataBytes() const { return dataBytes_; }                      // +0x44
    void setVolatileIndex(int index) { volatileIndex_ = index; }      // +0x98 (el registro en VolatileManager no esta reconstruido)

    static constexpr std::uint32_t kUnknownFormat = 0x36;  // updateFromData lo rechaza; LoadFromData lo usa como valor inicial (inferido)

    // 0x1586fe8 (mtTextureGL::Initialise): adopta un nombre GL ya existente.
    void adopt(int width, int height, int storageWidth, int storageHeight, std::uint32_t glName, int maxMipLevel);
    // 0x15882ec / 0x158704c (unload / Finalise, cuerpos identicos): libera la textura GL si procede y pone a cero los contadores.
    void unload();

    // --- parametros de muestreo (los cuatro llaman a bindTexture antes de tocar GL)
    void setTextureMipmapMaxLevel(int level);    // 0x1586bcc
    void setLinearFilter(bool useMipmaps);       // 0x1586c50 (SetTextureSettingsLinearFilter); al final llama a setRepeat()
    void setNearestFilter();                     // 0x1586dcc (SetTextureSettingsNearestFilter); al final llama a setRepeat()
    void setRepeat();                            // 0x1586e6c: REPEAT solo si el almacenamiento es potencia de dos; si no, CLAMP_TO_EDGE
    void setClamp();                             // 0x1586f58
    bool setAsCurrent();                         // 0x1588d0c

    // --- creacion y carga
    bool createEmpty(int width, int height, std::uint32_t format, bool cube, int mipLevels);  // 0x15870dc; mipLevels < 0 = automatico
    bool createFromData(int width, int height, std::uint32_t internalFormat, std::uint32_t dataFormat, const void* data,
                        std::uint32_t dataSize);                                               // 0x158837c
    bool updateFromData(std::uint32_t format, const void* data, std::uint32_t size, int level);  // 0x1588790
    bool generateMipmaps();                                                                     // 0x15874ac
    bool loadFromDataTga(const std::uint8_t* data, std::uint32_t size);                          // 0x1587bbc
    void makeCheckerboard();                                                                    // 0x1587544: damero 64x64 magenta/negro
    bool loadError(bool useErrorTexture);                                                       // 0x15882b8

private:
    std::uint32_t allocateName();                          // custom_glGenTextures(32) + reparto (0x158837c y otros)
    void setDataBytes(int bytes);                          // FUN_015820c8 (0x15820c8)
    void releaseGlName();                                  // cuerpo comun de unload() y del destructor

    TextureServices s_;
    std::uint32_t glName_ = 0;                             // +0x9c
    TextureTarget target_ = TextureTarget::Texture2D;      // +0xa0
    gl::Enum glTarget_ = gl::kTexture2D;                   // +0xa4
    bool isErrorTexture_ = false;                          // +0xa8
    int storageWidth_ = 100, storageHeight_ = 100;         // +0x2c, +0x30 (mtTexture::mtTexture: 0x64)
    int width_ = 100, height_ = 100;                       // +0x34, +0x38
    int dataBytes_ = 0;                                    // +0x44
    int maxMipLevel_ = 0;                                  // +0x48
    int mipSkip_ = 0;                                      // +0x4c
    std::uint32_t format_ = 0;                             // +0x50
    bool isCube_ = false;                                  // +0x54
    int faces_ = 0;                                        // +0x58
    bool linearFilter_ = true;                             // +0x5c (mtTexture::mtTexture: 0x0101 en +0x5c)
    bool repeat_ = true;                                   // +0x5d
    int volatileIndex_ = INT32_MIN;                        // +0x98 (0x80000000 al construir, FUN_01629f48)
};

}  // namespace rr3::render
