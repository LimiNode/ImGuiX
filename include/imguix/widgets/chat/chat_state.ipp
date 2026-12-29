#pragma once

#include <algorithm>
#include <string_view>
#include <utility>

namespace ImGuiX::Widgets {
namespace chat_detail {

/// \brief Validate UTF-8 scalar values and count displayed lines and Unicode scalars.
/// \param text UTF-8 payload.
/// \param characters Output scalar count.
/// \param lines Output line count.
/// \return False for embedded NUL or malformed UTF-8.
inline bool measureText(std::string_view text, std::size_t& characters, std::size_t& lines) {
    characters = 0;
    lines = 1;
    for (std::size_t i = 0; i < text.size(); ++characters) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first == 0) return false;
        if (first == '\n' || (first == '\r' && (i == text.size() || text[i] != '\n'))) ++lines;
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return false;

        const unsigned int extra = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (text.size() - i < extra) return false;
        unsigned int value = first & (0x3fu >> extra);
        for (unsigned int j = 0; j < extra; ++j) {
            const auto part = static_cast<unsigned char>(text[i++]);
            if ((part & 0xc0) != 0x80) return false;
            value = (value << 6) | (part & 0x3f);
        }
        if ((extra == 2 && value < 0x800) || (extra == 3 && value < 0x10000) ||
            (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) return false;
    }
    return true;
}

/// \brief Check a display basename independently of any application-specific extension.
/// \param name Proposed name.
/// \return True for plain, bounded UTF-8 without a path or control characters.
inline bool validName(std::string_view name) {
    std::size_t characters, lines;
    return !name.empty() && name.size() <= 255 && name.find_first_of("/\\:") == name.npos &&
        measureText(name, characters, lines) &&
        std::none_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32 || ch == 127; });
}

/// \brief Classify names for size limits and signature checks.
/// \param name UTF-8 basename.
/// \return Lowercase ASCII extension including the leading period, or empty.
inline std::string extension(std::string_view name) {
    if (!validName(name)) return {};
    const auto pos = name.rfind('.');
    if (pos == 0 || pos == name.npos) return {};
    std::string ext(name.substr(pos));
    for (char& c : ext) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return ext;
}

/// \brief Check names, limits, text encoding and image signatures before storage.
/// \param file Candidate attachment.
/// \param config Size policies.
/// \return First detected error.
/// \note Storage must still decode images under pixel limits before display.
inline ChatError validate(const ChatFile& file, const ChatConfig& config) {
    const auto ext = extension(file.name);
    const auto& data = file.bytes;
    if (data.empty()) return ChatError::InvalidFile;
    if (ext == ".txt" || ext == ".log") {
        if (data.size() > config.max_text_bytes) return ChatError::TooLarge;
        std::size_t characters, lines;
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        return measureText(text, characters, lines) ? ChatError::None : ChatError::InvalidFile;
    }
    if (data.size() > config.max_image_bytes) return ChatError::TooLarge;
    constexpr std::uint8_t png[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (ext == ".png" && data.size() > sizeof(png) &&
        std::equal(png, png + sizeof(png), data.begin())) return ChatError::None;
    if ((ext == ".jpg" || ext == ".jpeg") && data.size() > 3 &&
        data[0] == 0xff && data[1] == 0xd8 && data[2] == 0xff) return ChatError::None;
    return ChatError::InvalidFile;
}

/// \brief Test whether there is anything to send.
/// \param draft Current editable message.
/// \return True for any visible text or at least one attachment.
inline bool hasContent(const ChatDraft& draft) {
    return !draft.attachments.empty() || draft.text.find_first_not_of(" \t\r\n") != std::string::npos;
}

/// \brief Test an addition against the aggregate draft quota without unsigned wraparound.
/// \param draft Current attachments.
/// \param bytes Additional payload size.
/// \param config Draft byte budget.
/// \return True when the combined payload fits.
inline bool fitsDraft(const ChatDraft& draft, std::size_t bytes, const ChatConfig& config) {
    auto remaining = config.max_total_bytes;
    for (const auto& item : draft.attachments) {
        if (item.byte_count > remaining) return false;
        remaining -= item.byte_count;
    }
    return bytes <= remaining;
}

/// \brief Check the current draft. Only the host can also check history and pending actions.
/// \param draft Active draft.
/// \param key Host-provided occurrence key.
/// \return True if the draft already holds this key.
inline bool hasCard(const ChatDraft& draft, const std::string& key) {
    return std::any_of(draft.attachments.begin(), draft.attachments.end(),
        [&](const auto& card) { return card.id == key; });
}

} // namespace chat_detail

inline bool AttachChatFile(
        ChatState& state,
        const ChatFile& file,
        const ChatHooks& hooks,
        const ChatConfig& config
) {
    auto& list = state.draft.attachments;
    if (list.size() >= config.max_files) {
        state.error = ChatError::TooMany;
        return false;
    }
    state.error = chat_detail::validate(file, config);
    if (state.error != ChatError::None) return false;
    if (!chat_detail::fitsDraft(state.draft, file.bytes.size(), config)) {
        state.error = ChatError::TotalSize;
        return false;
    }
    ChatAttachment item{ {}, file.name, file.bytes.size() };
    list.reserve(list.size() + 1);
    state.error = ChatError::Storage;
    if (!hooks.store) return false;
    try {
        item.id = hooks.store(file);
    } catch (...) {
        return false;
    }
    // A colliding key cannot identify a new acquisition. Releasing it might erase the first card.
    // Legacy hosts without actions may still reference-count repeated resource IDs.
    if (item.id.empty() || (hooks.on_attachment_action && chat_detail::hasCard(state.draft, item.id)))
        return false;
    list.push_back(std::move(item));
    state.error = ChatError::None;
    return true;
}

inline bool AttachChatReference(ChatState& state, ChatAttachment item, const ChatConfig& config) {
    auto& list = state.draft.attachments;
    const auto ext = chat_detail::extension(item.name);
    const bool text = ext == ".txt" || ext == ".log";
    const bool image = ext == ".png" || ext == ".jpg" || ext == ".jpeg";
    if (list.size() >= config.max_files) state.error = ChatError::TooMany;
    else if (item.id.empty() || !chat_detail::validName(item.name) || chat_detail::hasCard(state.draft, item.id))
        state.error = ChatError::InvalidFile;
    else if ((text && item.byte_count > config.max_text_bytes) ||
             (image && item.byte_count > config.max_image_bytes)) state.error = ChatError::TooLarge;
    else if (!chat_detail::fitsDraft(state.draft, item.byte_count, config)) state.error = ChatError::TotalSize;
    else {
        list.push_back(std::move(item));
        state.error = ChatError::None;
        return true;
    }
    return false;
}

inline void RemoveChatAttachment(ChatState& state, std::size_t index, const ChatHooks& hooks) {
    auto& list = state.draft.attachments;
    if (index >= list.size()) return;
    if (hooks.release) hooks.release(list[index]);
    list.erase(list.begin() + static_cast<std::ptrdiff_t>(index));
    state.error = ChatError::None;
}

inline void DiscardChatDraft(ChatState& state, const ChatHooks& hooks) {
    auto& list = state.draft.attachments;
    while (!list.empty()) RemoveChatAttachment(state, list.size() - 1, hooks);
    state.draft.text.clear();
    state.error = ChatError::None;
}

inline bool SubmitChatDraft(ChatState& state, const ChatHooks& hooks) {
    if (!chat_detail::hasContent(state.draft)) return false;
    state.error = ChatError::Rejected;
    try {
        if ((hooks.can_submit && !hooks.can_submit()) || !hooks.submit || !hooks.submit(state.draft))
            return false;
    } catch (...) {
        return false;
    }
    state.draft = {};
    state.error = ChatError::None;
    return true;
}

} // namespace ImGuiX::Widgets
