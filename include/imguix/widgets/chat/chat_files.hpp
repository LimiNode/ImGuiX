#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_FILES_HPP
#define IMGUIX_WIDGETS_CHAT_FILES_HPP

#include "chat_state.hpp"
#include <filesystem>
#include <fstream>

namespace ImGuiX::Widgets {

/// \brief Read a user-selected file with a diagnostic suitable for batch imports.
/// \param path Trusted user selection from a file picker.
/// \param config Attachment policies.
/// \param error Receives Storage, TooLarge, InvalidFile or None.
/// \return Valid candidate, or null on rejection or I/O error.
/// \note Run outside the render loop for slow storage. Treat network references separately.
inline std::optional<ChatFile> ReadChatFile(
        const std::filesystem::path& path,
        const ChatConfig& config,
        ChatError& error
) {
    error = ChatError::Storage;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return {};
    error = ChatError::InvalidFile;
    ChatFile candidate;
    candidate.name = path.filename().u8string();
    const auto ext = chat_detail::extension(candidate.name);
    const bool is_text = ext == ".txt" || ext == ".log";
    if (!is_text && ext != ".png" && ext != ".jpg" && ext != ".jpeg") return {};
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) { error = ChatError::Storage; return {}; }
    if (!size) return {};
    if (size > (is_text ? config.max_text_bytes : config.max_image_bytes)) {
        error = ChatError::TooLarge;
        return {};
    }
    error = ChatError::Storage;
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    candidate.bytes.resize(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(candidate.bytes.data()), std::streamsize(size))) return {};
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) return {};
    error = chat_detail::validate(candidate, config);
    if (error != ChatError::None) return {};
    return candidate;
}

/// \brief Read a selected file on a worker, without retaining diagnostic detail.
/// \param path Trusted local selection.
/// \param config Attachment policies.
/// \return Validated payload or null on error.
inline std::optional<ChatFile> ReadChatFile(
        const std::filesystem::path& path,
        const ChatConfig& config = {}
) {
    ChatError error;
    return ReadChatFile(path, config, error);
}

} // namespace ImGuiX::Widgets
#endif
