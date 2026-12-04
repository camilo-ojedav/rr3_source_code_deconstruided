// Adaptador real de IInflater sobre zlib (FUN_016c0b18 del original es zlib uncompress). Es opcional: solo se compila si CMake encuentra zlib.
#pragma once

#include "rr3/render/ShaderManager.hpp"

namespace rr3::render {

class ZlibInflater : public IInflater {
public:
    int uncompress(std::uint8_t* dest, std::uint32_t* destLen, const std::uint8_t* src, std::uint32_t srcLen) override;
};

}  // namespace rr3::render
