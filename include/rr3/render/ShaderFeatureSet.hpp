// rr3::render::FeatureSet - conjunto de features de shader (mtShaderFeatureSet del original, RR3 14.0.1).
//
// Lo usan mtShaderManager (features declaradas y soportadas), mtShader (features del shader) y mtShaderGL (clave de cada variacion).
// Estado: RECONSTRUCTED + TESTED; nada VERIFIED contra el binario en ejecucion.
#pragma once

#include <array>
#include <cstdint>

namespace rr3::render {

// 0x24 bytes: un entero de cabecera (+0) y 8 palabras de bits (+4); la feature `id` es el bit id%32 de la palabra id/32 (id 0xff = "desconocida",
// tambien se marca). Lo escribe ShaderFeaturesFromStringList y lo combina LoadShader.
struct FeatureSet {
    std::uint32_t header = 0;
    std::array<std::uint32_t, 8> words{};
    bool operator==(const FeatureSet&) const = default;
};
inline constexpr std::uint32_t kUnknownFeatureId = 0xff;

// Orden del std::map<mtShaderFeatureSet, unsigned> de cada shader (busqueda en 0x13890e0): compara las 8 palabras, de la primera a la
// ultima y sin signo; la cabecera NO cuenta, asi que dos claves que solo difieren en la cabecera son la misma variacion.
struct FeatureWordsLess {
    bool operator()(const FeatureSet& a, const FeatureSet& b) const { return a.words < b.words; }
};

// Indica si el conjunto tiene marcada la feature `id` (fuera de rango: no).
inline bool hasFeature(const FeatureSet& set, std::uint32_t id) {
    return id / 32 < set.words.size() && ((set.words[id / 32] >> (id & 31)) & 1u) != 0;
}

}  // namespace rr3::render
