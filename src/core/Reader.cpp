#include "rr3/core/Reader.hpp"

#include <stdexcept>

namespace rr3::core {

std::span<const std::byte> Reader::readBytes(std::size_t count) {
    if (count > remaining()) {
        throw std::out_of_range("rr3::core::Reader::readBytes: not enough data");
    }
    auto view = data_.subspan(pos_, count);
    pos_ += count;
    return view;
}

std::uint8_t Reader::readU8() {
    return static_cast<std::uint8_t>(readBytes(1)[0]);
}

std::uint32_t Reader::readU32() {
    const auto b = readBytes(4);
    return static_cast<std::uint32_t>(b[0]) |
           (static_cast<std::uint32_t>(b[1]) << 8) |
           (static_cast<std::uint32_t>(b[2]) << 16) |
           (static_cast<std::uint32_t>(b[3]) << 24);
}

std::string Reader::readString() {
    const std::size_t start = pos_;
    try {
        const std::uint32_t length = readU32();
        if (length > kMaxStringLength) {
            throw std::out_of_range("rr3::core::Reader::readString: length exceeds limit");
        }
        const auto bytes = readBytes(length);
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    } catch (...) {
        pos_ = start;
        throw;
    }
}

}  // namespace rr3::core
