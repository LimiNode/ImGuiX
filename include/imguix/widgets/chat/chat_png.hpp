#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_PNG_HPP
#define IMGUIX_WIDGETS_CHAT_PNG_HPP

#include "chat_dib.hpp"
#include <stb_image_write.h>

namespace ImGuiX::Widgets {

/// \brief Copy exactly through PNG IEND, omitting unused clipboard allocation bytes.
/// \param data Clipboard memory.
/// \param size Allocation size.
/// \param max_bytes Maximum allowed PNG size.
/// \return PNG bytes or null for a malformed chunk layout or size limit failure.
/// \note CRC and pixel validation remain the decoder's responsibility.
inline std::optional<ChatFile> CopyChatPng(
        const std::uint8_t* data,
        std::size_t size,
        std::size_t max_bytes
) {
    constexpr std::uint8_t signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    const auto limit = (std::min)(size, max_bytes);
    if (!data || limit < 8 || !std::equal(signature, signature + 8, data)) return {};
    std::size_t pos = 8;
    while (limit - pos >= 12) {
        const auto* chunk = data + pos;
        const std::size_t length = (std::size_t(chunk[0]) << 24) | (std::size_t(chunk[1]) << 16) |
            (std::size_t(chunk[2]) << 8) | chunk[3];
        if (length > limit - pos - 12) return {};
        const std::string_view type(reinterpret_cast<const char*>(chunk + 4), 4);
        if (pos == 8 && (type != "IHDR" || length != 13)) return {};
        pos += length + 12;
        if (type == "IEND" && !length) return ChatFile{ "clipboard.png", {data, data + pos} };
    }
    return {};
}

/// \brief Encode a converted screenshot with the optional stb_image_write adapter.
/// \param image Top-down packed RGB pixels.
/// \param max_bytes Maximum allowed PNG size.
/// \return PNG candidate or null if dimensions, encoding or byte quota fail.
/// \note Define STB_IMAGE_WRITE_IMPLEMENTATION once in a dedicated source file.
inline std::optional<ChatFile> EncodeChatPng(const ChatRgb& image, std::size_t max_bytes) {
    if (image.width <= 0 || image.height <= 0 || image.width > 16384 || image.height > 16384 ||
        std::size_t(image.width) * image.height > 16 * 1024 * 1024 ||
        image.pixels.size() != std::size_t(image.width) * image.height * 3) return {};

    struct Sink {
        ChatFile file;
        std::size_t limit;
        bool has_failed = false;
    } sink{ { "clipboard.png", {} }, max_bytes };
    const auto write = [](void* context, void* data, int length) {
        auto& dst = *static_cast<Sink*>(context);
        auto& bytes = dst.file.bytes;
        if (dst.has_failed || length < 0 || std::size_t(length) > dst.limit - bytes.size()) {
            dst.has_failed = true;
            return;
        }
        try {
            const auto* start = static_cast<std::uint8_t*>(data);
            bytes.insert(bytes.end(), start, start + length);
        } catch (...) {
            dst.has_failed = true;
        }
    };
    const int success = stbi_write_png_to_func(
            write, &sink, image.width, image.height, 3, image.pixels.data(), image.width * 3
    );
    if (!success || sink.has_failed || sink.file.bytes.empty()) return {};
    return std::move(sink.file);
}

} // namespace ImGuiX::Widgets
#endif
