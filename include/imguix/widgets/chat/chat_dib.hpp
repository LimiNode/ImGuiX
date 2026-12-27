#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_DIB_HPP
#define IMGUIX_WIDGETS_CHAT_DIB_HPP

#include "chat_state.hpp"

namespace ImGuiX::Widgets {

/// \brief Top-down RGB pixels for the host's PNG encoder.
struct ChatRgb {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
};

/// \brief Convert common packed Windows clipboard DIB screenshots to RGB.
/// \param data Locked CF_DIB or CF_DIBV5 payload, without a BMP file header.
/// \param size Number of accessible bytes.
/// \param max_pixels Upper bound on decoded area.
/// \return Top-down RGB rows, or null for unsupported, truncated or oversized data.
/// \note Prefer registered PNG for images with transparency.
inline std::optional<ChatRgb> DecodeChatDib(
        const std::uint8_t* data,
        std::size_t size,
        std::size_t max_pixels = 16 * 1024 * 1024
) {
    if (!data || size < 40) return {};
    const auto read16 = [data](std::size_t offset) -> std::uint32_t {
        return data[offset] | (std::uint32_t(data[offset + 1]) << 8);
    };
    const auto read32 = [read16](std::size_t offset) {
        return read16(offset) | (read16(offset + 2) << 16);
    };
    const auto header = read32(0);
    if ((header != 40 && header != 108 && header != 124) || header > size) return {};
    const auto width = read32(4);
    const auto raw_height = read32(8);
    const bool is_top_down = (raw_height & 0x80000000u) != 0;
    const auto height = is_top_down ? 0u - raw_height : raw_height;
    if (!width || !height || width > 16384 || height > 16384 || width > max_pixels / height) return {};
    const auto bits = read16(14);
    if (read16(12) != 1 || (bits != 24 && bits != 32)) return {};
    const auto compression = read32(16);
    if (read32(32) != 0 || (compression != 0 && compression != 3)) return {};
    if (header == 124 && (read32(112) || read32(116))) return {}; // Embedded or linked profile.

    std::size_t offset = header;
    if (compression == 3) {
        if (header == 40) offset += 12;
        if (bits != 32 || size < offset || read32(40) != 0x00ff0000 ||
            read32(44) != 0x0000ff00 || read32(48) != 0x000000ff) return {};
    }
    const std::size_t bytes = bits / 8;
    const std::size_t stride = ((width * bytes + 3) / 4) * 4;
    if (height > (size - offset) / stride) return {};

    ChatRgb result;
    result.width = static_cast<int>(width);
    result.height = static_cast<int>(height);
    result.pixels.resize(std::size_t(width) * height * 3);
    auto* out = result.pixels.data();
    for (std::uint32_t row = 0; row < height; ++row) {
        const auto src_row = is_top_down ? row : height - row - 1;
        const auto* src = data + offset + src_row * stride;
        for (std::uint32_t x = 0; x < width; ++x, src += bytes) {
            *out++ = src[2];
            *out++ = src[1];
            *out++ = src[0];
        }
    }
    return result;
}

} // namespace ImGuiX::Widgets

#endif
