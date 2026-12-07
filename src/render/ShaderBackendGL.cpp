// Pegamento entre ShaderManager y ShaderGL (ver include/rr3/render/ShaderBackendGL.hpp).
#include "rr3/render/ShaderBackendGL.hpp"

namespace rr3::render {

ShaderBackendGL::ShaderBackendGL(const ShaderServices& services, VolatileManager& volatileManager)
    : s_(services), volatileManager_(volatileManager) {}

void ShaderBackendGL::attach(ShaderManager& manager) { manager_ = &manager; }

// Fuentes del shader de error (las mismas para todos los shaders).
void ShaderBackendGL::errorSources(std::string& vertex, std::string& fragment) {
    vertex = s_.globals.errorVertexSource;
    fragment = s_.globals.errorFragmentSource;
}

// Crea las variaciones que falten. La primera vez crea el ShaderGL de la entrada (con los nombres de sus archivos y el gestor como
// VolatileHandler, como LoadShader con `this + 8`); antes de cada llamada copia las features que ParseFeatures dejo en la entrada (en el
// original son el mismo objeto).
void ShaderBackendGL::applyFeatureSets(ShaderEntry& shader, const std::vector<FeatureSet>& sets) {
    if (!manager_) return;
    auto& slot = shaders_[&shader];
    if (!slot) {
        slot = std::make_unique<ShaderGL>(s_, ShaderVariationServices{volatileManager_, *manager_}, manager_, shader.vertexName,
                                          shader.fragmentName);
    }
    slot->setFeatures(shader.allFeatures);
    slot->createVariations(sets);
}

// Borra las variaciones de una entrada (si tiene ShaderGL).
void ShaderBackendGL::clearVariations(ShaderEntry& shader) {
    if (ShaderGL* gl = shaderFor(shader)) gl->clearVariations();
}

// Claves de las variaciones de una entrada, en el orden del vector (lista vacia si no tiene ShaderGL).
std::vector<FeatureSet> ShaderBackendGL::variationKeys(const ShaderEntry& shader) {
    std::vector<FeatureSet> keys;
    if (const ShaderGL* gl = shaderFor(shader)) {
        for (std::size_t i = 0; i < gl->variationCount(); ++i) keys.push_back(gl->variation(i)->key());
    }
    return keys;
}

// Destruye el ShaderGL de una entrada que el gestor ya no usa.
void ShaderBackendGL::destroy(ShaderEntry& shader) { shaders_.erase(&shader); }

ShaderGL* ShaderBackendGL::shaderFor(const ShaderEntry& shader) const {
    const auto it = shaders_.find(&shader);
    return it == shaders_.end() ? nullptr : it->second.get();
}

}  // namespace rr3::render
