// Clave de ofuscacion de los archivos de shader (.vsh/.fsh/.xsh) de Real Racing 3 14.0.1.
//
// Origen: cadena apuntada por PTR_PTR_020766e0 (Ghidra; vaddr ELF 0x1f766e0). Ese puntero se resuelve por una reubicacion RELATIVE hacia una
// variable global en 0x1f88cb8, que a su vez apunta a esta cadena (rodata 0x3c48a4, 64 caracteres hexadecimales ASCII, se usa tal cual como
// bytes, NO como un numero). La usa mtShader::ScrambleData (0x12c5364), que descifra, y mtShader::DeScrambleData (0x12c5228), que cifra
// (los nombres estan al reves en Ghidra).
//
// Verificacion: con esta clave, decodeShaderFile descifra y descomprime los 64 archivos de `.depot/Shaders` de una instalacion real y el
// tamano declarado coincide con el obtenido en todos (comprobado con un script aparte). Es una ofuscacion XOR ciclica, no un
// secreto criptografico: el mismo valor va en cada copia del juego.
#pragma once

#include <string_view>

namespace rr3::render {

inline constexpr std::string_view kShaderScrambleKey = "B91BBEDDCE710201C5F1FF672AA71CF0399B43E6F6A62761DDBD0A7C8FBE71F2";

}  // namespace rr3::render
