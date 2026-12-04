// rr3::core::hashCString32 - hash de cadenas de 32 bits observado en el motor.
//
// Origen: la funcion HashCString32 de libRealRacing3.so (direccion 0x00e34ea0 en Ghidra, 120 bytes; las direcciones de Ghidra llevan
// la base de carga 0x100000). Se usa para convertir nombres (pistas, coches, propiedades) en identificadores numericos. Pseudocodigo:
//
//   n = strlen(s); h = (int)s[0];              // char con signo (ARM64 Android: char firmado en Ghidra)
//   if (n == 0) return h << 7;                 // h == 0 (terminador), asi que devuelve 0
//   h = h * 0x7a12180 ^ h;
//   for (i = 1; i < n; ++i) h = h * 0xf4243 ^ (int)s[i];
//   return h ^ n;
//
// Aritmetica uint32 con wraparound. Los bytes >= 0x80 se extienden con signo.
// Estado: RECONSTRUCTED + TESTED contra vectores derivados del pseudocodigo;
// NO verificado contra el binario en ejecucion.
#pragma once

#include <cstdint>
#include <string_view>

namespace rr3::core {

// Calcula el hash de 32 bits de una cadena (vacia = 0). Los caracteres >= 0x80 se tratan como negativos (char con signo).
constexpr std::uint32_t hashCString32(std::string_view s) noexcept {
    if (s.empty()) {
        return 0;  // el original calcula (uint)'\0' << 7 == 0
    }
    auto sext = [](char c) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<signed char>(c))); };
    std::uint32_t h = sext(s[0]);
    h = h * 0x7a12180u ^ h;
    for (std::size_t i = 1; i < s.size(); ++i) {
        h = h * 0xf4243u ^ sext(s[i]);
    }
    return h ^ static_cast<std::uint32_t>(s.size());
}

}  // namespace rr3::core
