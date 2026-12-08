#include <ancient/ancient.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>

extern "C" int amiga_unpack_rnc1(const std::uint8_t* input, std::size_t packed_size,
                                std::uint8_t* output, std::size_t raw_size) noexcept {
    if (!input || packed_size < 18 || std::memcmp(input, "RNC\x01", 4) != 0 ||
        !output || raw_size == 0) {
        return 0;
    }
    try {
        ancient::Decompressor decoder(input, packed_size, true, true);
        if (decoder.getPackedSize() != packed_size || decoder.getRawSize() != raw_size) {
            return 0;
        }
        const auto bytes = decoder.decompress(true);
        if (bytes.size() != raw_size) {
            return 0;
        }
        std::memcpy(output, bytes.data(), raw_size);
        return 1;
    } catch (const ancient::Error&) {
        return 0;
    } catch (const std::bad_alloc&) {
        return 0;
    }
}
