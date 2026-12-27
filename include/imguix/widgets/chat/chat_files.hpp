#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_FILES_HPP
#define IMGUIX_WIDGETS_CHAT_FILES_HPP

#include "chat_state.hpp"
#include <filesystem>
#include <fstream>

namespace ImGuiX::Widgets {

/// \brief Read a single user-selected local file with limits applied before allocation.
/// \param path Trusted user selection from a file picker.
/// \param config Attachment policies.
/// \return Valid candidate, or null on rejection or I/O error.
/// \note Run outside the render loop for slow storage. Treat network references separately.
inline std::optional<ChatFile> ReadChatFile(
        const std::filesystem::path& path,
        const ChatConfig& config = {}
) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return {};
    ChatFile candidate;
    candidate.name = path.filename().u8string();
    const auto ext = chat_detail::extension(candidate.name);
    const bool is_text = ext == ".txt" || ext == ".log";
    if (!is_text && ext != ".png" && ext != ".jpg" && ext != ".jpeg") return {};
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || !size || size > (is_text ? config.max_text_bytes : config.max_image_bytes)) return {};
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    candidate.bytes.resize(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(candidate.bytes.data()), std::streamsize(size))) return {};
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) return {};
    if (chat_detail::validate(candidate, config) != ChatError::None) return {};
    return candidate;
}

} // namespace ImGuiX::Widgets
#endif
