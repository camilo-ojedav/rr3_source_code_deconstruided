// rr3::core::Reader - lector binario seguro sobre un buffer en memoria.
//
// Reimplementacion independiente (no binariamente compatible) del lector
// observado en libRealRacing3.so. Se usa para leer los formatos binarios del juego (cadenas con prefijo de longitud, enteros little-endian).
// Direcciones de las funciones originales (Ghidra, base 0x100000):
//
//   Reader_Initialize        0x014756b8   Reader_ReadString       0x01475978
//   Reader_HasRemaining      0x014756d4   Reader_ReadBytes        0x01475b70
//   Reader_ReadBool          0x01475be8
//
// Diferencia deliberada con el original: el original puede avanzar el cursor
// aunque no haya bytes suficientes (0x01475b70). Esta version lanza
// std::out_of_range y deja el cursor intacto.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace rr3::core {

class Reader {
public:
    // Longitud maxima aceptada para cadenas con prefijo de longitud (0x800 en el original).
    static constexpr std::uint32_t kMaxStringLength = 2048;

    explicit Reader(std::span<const std::byte> data) noexcept : data_(data) {}

    std::size_t position() const noexcept { return pos_; }
    std::size_t remaining() const noexcept { return data_.size() - pos_; }
    bool hasRemaining() const noexcept { return pos_ < data_.size(); }

    // Devuelve una vista de `count` bytes y avanza el cursor.
    // Lanza std::out_of_range (cursor sin cambios) si no hay suficientes.
    std::span<const std::byte> readBytes(std::size_t count);

    std::uint8_t readU8();
    bool readBool() { return readU8() != 0; }

    // uint32 little-endian.
    std::uint32_t readU32();

    // Formato LengthPrefixedString: uint32_le longitud + bytes. Lanza
    // std::out_of_range si la longitud supera kMaxStringLength o el buffer;
    // el cursor se restaura al valor previo en cualquier fallo.
    std::string readString();

private:
    std::span<const std::byte> data_;
    std::size_t pos_ = 0;
};

}  // namespace rr3::core
