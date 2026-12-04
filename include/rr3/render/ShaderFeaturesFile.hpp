// Formato de los archivos "feats/<dispositivo>.feats" de mtShaderManager::ReloadShaderFeatures (0x12caea0 y 0x12cb004, 14.0.1).
//
// Contenido: RC4 estandar (S-box inicial = identidad, comprobado en rodata) con una clave de 8 bytes (0xcfe743e8b1b335a5 como entero de
// 64 bits, en memoria little endian) descartando los primeros 133 bytes del flujo; el resultado es XML:
//   <ShaderFeatures><Device name="X"><Key>NOMBRE</Key><Value>true|false</Value> ... </Device></ShaderFeatures>
// El original lee el XML con pugixml; aqui hay un lector minimo que solo entiende lo necesario (elementos, atributos, texto, comentarios,
// declaracion <?xml?>). No decodifica entidades (&amp; etc.): los archivos reales no las usan.
// Comprobado con los archivos de .depot/feats de una instalacion real (todos descifran y tienen 190 claves).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rr3::render {

inline constexpr std::uint8_t kFeaturesRc4Key[8] = {0xa5, 0x35, 0xb3, 0xb1, 0xe8, 0x43, 0xe7, 0xcf};
inline constexpr std::size_t kFeaturesRc4Drop = 133;  // 0x85: bytes del flujo que se descartan

// RC4 con descarte inicial. Es simetrica: cifra y descifra.
std::vector<std::uint8_t> cryptFeaturesFile(const std::vector<std::uint8_t>& data);

struct FeaturesDevice {
    std::string name;                                 // atributo "name" de <Device>
    std::vector<std::pair<bool, std::string>> items;  // (esKey, texto) de los hijos <Key> (true) y <Value> (false) en orden; otros se ignoran
};

struct FeaturesParseResult {
    std::optional<FeaturesDevice> device;  // siempre presente si el XML esta bien formado (nombre vacio si falta <Device>)
    std::string error;                     // descripcion si esta mal formado (el original usa la de pugixml; aqui es propia)
    bool wellFormed = false;
};

FeaturesParseResult parseFeaturesXml(const std::string& xml);

}  // namespace rr3::render
