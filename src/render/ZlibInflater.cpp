#include "rr3/render/ZlibInflater.hpp"

#include <zlib.h>

namespace rr3::render {

// Descomprime un flujo zlib con la funcion estandar uncompress(). `destLen` entra con el tamano del buffer de salida y sale con los
// bytes realmente escritos.
int ZlibInflater::uncompress(std::uint8_t* dest, std::uint32_t* destLen, const std::uint8_t* src, std::uint32_t srcLen) {
    uLongf out = *destLen;
    const int rc = ::uncompress(dest, &out, src, srcLen);
    *destLen = static_cast<std::uint32_t>(out);
    return rc;  // Z_OK 0, Z_DATA_ERROR -3, Z_MEM_ERROR -4, Z_BUF_ERROR -5: los codigos que espera decodeShaderFile
}

}  // namespace rr3::render
