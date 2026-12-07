// rr3::render::ShaderBackendGL - implementacion de IShaderBackend con ShaderGL.
//
// En el original no hay una clase aparte: mtShaderManager::LoadShader crea el shader con mtFactory::newShader (0x1576dec; en GL un
// mtShaderGL de 0x118 bytes) pasandole su propio VolatileHandler (`this + 8`) y despues llama a sus metodos virtuales. Aqui ShaderManager
// guarda la parte comun (ShaderEntry) y este backend crea un ShaderGL por entrada la primera vez que se le piden variaciones. Es pegamento:
// no reconstruye ninguna funcion por si mismo. Estado: TESTED con un GL falso; nada VERIFIED.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "rr3/render/ShaderGL.hpp"
#include "rr3/render/ShaderManager.hpp"

namespace rr3::render {

class ShaderBackendGL : public IShaderBackend {
public:
    ShaderBackendGL(const ShaderServices& services, VolatileManager& volatileManager);

    // Enlaza el gestor de shaders, que se construye despues (recibe este backend): es la fuente de archivos y features de las variaciones y
    // el VolatileHandler con el que se registran los shaders. Sin enlazar, applyFeatureSets no hace nada.
    void attach(ShaderManager& manager);

    void errorSources(std::string& vertex, std::string& fragment) override;                     // mtShaderGL::GetErrorShader
    void applyFeatureSets(ShaderEntry& shader, const std::vector<FeatureSet>& sets) override;  // CreateVariations
    void clearVariations(ShaderEntry& shader) override;                                         // FUN_012c377c
    std::vector<FeatureSet> variationKeys(const ShaderEntry& shader) override;
    void destroy(ShaderEntry& shader) override;                                                 // destructor con delete (slot +0x18)

    ShaderGL* shaderFor(const ShaderEntry& shader) const;  // nullptr si todavia no se crearon variaciones para esa entrada
    std::size_t shaderCount() const { return shaders_.size(); }

private:
    ShaderServices s_;
    VolatileManager& volatileManager_;
    ShaderManager* manager_ = nullptr;
    std::map<const ShaderEntry*, std::unique_ptr<ShaderGL>> shaders_;
};

}  // namespace rr3::render
