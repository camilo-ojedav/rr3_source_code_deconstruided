// rr3::render::TextureReader - reconstruccion de mtTextureReader (src/mt3D/TextureReader/mtTextureReader.cpp, mtPVR.cpp y mtDDS.cpp del
// original). Real Racing 3 14.0.1 ARM64.
//
// Lee las cabeceras de los archivos de textura que acepta mtTextureGL::LoadFromData (PVR v3, PVR antiguo "v2" y DDS), traduce su formato
// de pixel al formato interno del motor (mtTextureFormat) y localiza los datos de cada cara y nivel de mipmap.
//
// Fuente: pseudo-C de Ghidra de FUN_01399868 (parse), FUN_01399b90 (datos de un nivel), FUN_013995a4 (formato PVR v3), FUN_01399440
// (formato PVR antiguo), FUN_01399190 (formato DDS), FUN_01399e7c (bytes de un nivel), FUN_0139a1e0 (tamano minimo PVRTC) y
// mtTextureReader::GetTotalByteSize (0x139a230). Direcciones con base de carga 0x100000. La tabla de formatos PVR v3 (DAT_0061892c, 51
// entradas) se copio del binario. Estado: RECONSTRUCTED + TESTED con cabeceras sinteticas; nada VERIFIED contra el binario en ejecucion.
//
// Disposicion del lector original (0x44 bytes en la pila de LoadFromData):
//   +0x00 tipo de datos (TextureDataFormat)   +0x08 cursor (inicio de los pixeles)   +0x10 fin de los datos
//   +0x18 cabecera PVR antigua   +0x20 cabecera PVR v3   +0x28 cabecera DDS (tras la palabra magica)
//   +0x30 ancho   +0x34 alto   +0x38 caras   +0x3c niveles de mipmap   +0x40 formato (0x36 = desconocido)
// Aqui el cursor y el fin se guardan como desplazamientos desde el inicio de los datos (el original usa punteros); asi un cursor que
// se sale de los datos (metadatos PVR que no caben) no es un puntero invalido.
#pragma once

#include <cstdint>

#include "rr3/render/Backend.hpp"

namespace rr3::render {

// Tipo de datos que recibe LoadFromData (argumento TextureDataFormat). Valores deducidos del uso en FUN_01399868: con 1 se acepta
// tanto PVR v3 como PVR antiguo (si no aparece la marca v3, el tipo pasa a 0); cualquier otro valor distinto de 0, 1 y 2 se da por
// bueno sin leer nada.
enum class TextureDataFormat : int { PvrLegacy = 0, Pvr = 1, Dds = 2 };

class TextureReader {
public:
    static constexpr std::uint32_t kUnknownFormat = 0x36;      // mtTextureFormat "desconocido"
    static constexpr std::uint32_t kPvr3Magic = 0x03525650;     // "PVR\3" leido como uint32 little-endian
    static constexpr std::uint32_t kPvr3MagicSwapped = 0x50565203;
    static constexpr std::uint32_t kDdsMagic = 0x20534444;      // "DDS "

    // FUN_01399868: prepara el lector sobre `data` y lee la cabecera del tipo indicado. Devuelve false (casi siempre tras un mensaje) si
    // los datos no sirven. Con datos nulos o tamano 0 devuelve false sin tocar el estado.
    bool parse(IMessageSink& messages, int kind, const std::uint8_t* data, std::uint32_t size);

    // FUN_01399b90: localiza los bytes de la cara `face` y el nivel `level`. Devuelve false si el nivel o la cara no existen o si los
    // datos se acaban antes. En los PVR v3 los datos van por niveles (todas las caras del nivel 0, luego las del 1...); en los PVR
    // antiguos y los DDS van por caras (todos los niveles de la cara 0, luego los de la 1...).
    bool mipData(std::uint32_t face, std::uint32_t level, const std::uint8_t** data, std::uint32_t* bytes, std::uint32_t* width,
                 std::uint32_t* height) const;

    // --- estado (solo lectura)
    int kind() const { return kind_; }                                // +0x00
    std::uint64_t dataOffset() const { return cursor_; }              // +0x08 (como desplazamiento)
    std::uint64_t endOffset() const { return end_; }                  // +0x10 (como desplazamiento)
    const std::uint8_t* legacyHeader() const { return legacyHeader_; }  // +0x18
    const std::uint8_t* pvrHeader() const { return pvrHeader_; }        // +0x20
    const std::uint8_t* ddsHeader() const { return ddsHeader_; }        // +0x28
    std::uint32_t width() const { return width_; }                    // +0x30
    std::uint32_t height() const { return height_; }                  // +0x34
    std::uint32_t faces() const { return faces_; }                    // +0x38
    std::uint32_t mipCount() const { return mipCount_; }              // +0x3c
    std::uint32_t format() const { return format_; }                  // +0x40

    // FUN_01399e7c: bytes de un nivel de `width` x `height` en el formato dado (0 si el formato no se conoce). Los PVRTC tienen un tamano
    // minimo de bloque (16x8 en 2 bpp, 8x8 en 4 bpp).
    static std::uint32_t mipByteSize(std::uint32_t format, std::uint32_t width, std::uint32_t height);
    // 0x139a230 (GetTotalByteSize): suma de `mips` niveles por cada una de `faces` caras. Observado: el ancho y el alto NO vuelven al
    // tamano inicial al pasar a la cara siguiente, asi que en los cubos las caras 1..5 suman niveles cada vez mas pequenos.
    static std::uint32_t totalByteSize(std::uint32_t format, std::uint32_t width, std::uint32_t height, std::uint32_t mips,
                                       std::uint32_t faces);
    // FUN_0139a1e0: aplica a un tamano el minimo de bloque PVRTC (16x8 en 2 bpp, 8x8 en 4 bpp); otros formatos no cambian.
    static void pvrtcMinimumSize(std::uint32_t format, std::uint32_t* width, std::uint32_t* height);

    // Traducciones de formato de pixel (devuelven kUnknownFormat tras un mensaje si no lo reconocen).
    static std::uint32_t pvrFormat(IMessageSink& messages, const std::uint8_t* header);        // FUN_013995a4 (cabecera PVR v3)
    static std::uint32_t pvrLegacyFormat(IMessageSink& messages, const std::uint8_t* header);  // FUN_01399440 (cabecera PVR antigua)
    static std::uint32_t ddsFormat(IMessageSink& messages, const std::uint8_t* header);        // FUN_01399190 (cabecera DDS, tras "DDS ")

private:
    bool parseLegacy(IMessageSink& messages);  // LAB_01399934: cabecera PVR antigua al principio de los datos

    int kind_ = 3;  // LoadFromData lo deja en 3 antes de llamar a parse (inferido: "ningun tipo")
    const std::uint8_t* data_ = nullptr;
    std::uint64_t cursor_ = 0;
    std::uint64_t end_ = 0;
    const std::uint8_t* legacyHeader_ = nullptr;
    const std::uint8_t* pvrHeader_ = nullptr;
    const std::uint8_t* ddsHeader_ = nullptr;
    std::uint32_t width_ = 0, height_ = 0, faces_ = 0, mipCount_ = 0;
    std::uint32_t format_ = kUnknownFormat;
};

}  // namespace rr3::render
