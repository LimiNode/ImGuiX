#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_STATE_HPP
#define IMGUIX_WIDGETS_CHAT_STATE_HPP

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace ImGuiX::Widgets {

/// \brief Candidate payload before storage. Names must be plain UTF-8 filenames.
struct ChatFile {
    std::string name;
    std::vector<std::uint8_t> bytes;
};

/// \brief Host-owned object identified by an opaque, nonempty ID.
struct ChatAttachment {
    std::string id;
    std::string name;
    std::size_t byte_count = 0;
};

/// \brief Editable message and the storage references held by its author.
struct ChatDraft {
    std::string text;
    std::vector<ChatAttachment> attachments;
};

/// \brief History item supplied by a controller, with a stable unique ID.
struct ChatMessage {
    std::string id;
    std::string author;
    std::string text;
    std::vector<ChatAttachment> attachments;
};

/// \brief Explicit override for pasting plain text into this conversation.
enum class ChatPaste { Auto, Inline, Attachment };

/// \brief Draft operation errors, independent of presentation language.
enum class ChatError { None, InvalidFile, TooLarge, TooMany, Storage, Rejected, Clipboard, Picker, TotalSize };

/// \brief All visible controls can be localized without linking a resource manager.
struct ChatLabels {
    const char* attach = "Attach";
    const char* remove = "Remove";
    const char* send = "Send";
    const char* paste = "Paste";
    const char* modes[3] = { "Auto", "Inline", "TXT file" };
    const char* errors[9] = {
        "", "Unsupported file or invalid UTF-8", "File too large", "Too many attachments",
        "Cannot store attachment", "Message was not accepted", "Cannot read clipboard",
        "Cannot open file picker", "Combined attachment size exceeded"
    };
};

/// \brief Per-consumer policies. Auto paste attaches when either threshold is exceeded.
struct ChatConfig {
    std::size_t max_files = 4;
    std::size_t max_image_bytes = 8 * 1024 * 1024;
    std::size_t max_text_bytes = 512 * 1024;
    std::size_t inline_characters = 1024;
    std::size_t inline_lines = 12;
    ChatLabels labels;
    std::size_t max_total_bytes = (std::numeric_limits<std::size_t>::max)();
};

/// \brief Cached vertical extent for one host-certified, stable message layout.
struct ChatExtent {
    std::string id;
    std::size_t revision = 0;
    float height = 0;
};

/// \brief State belongs to one conversation. Release or transfer references before disposal.
struct ChatState {
    ChatDraft draft;
    ChatPaste paste = ChatPaste::Auto;
    ChatError error = ChatError::None;
    bool focus_editor = false;
    std::string last_message_id;
    std::vector<ChatExtent> extents;
    float layout_width = 0;
    float layout_font = 0;
    float layout_spacing = 0;
};

/// \brief Synchronous UI hooks. Send and storage callbacks must copy any required inputs.
struct ChatHooks {
    std::function<std::string(const ChatFile&)> store;
    std::function<void(const ChatAttachment&)> release;
    std::function<void(const ChatAttachment&)> preview;
    std::function<void(const ChatAttachment&)> open;
    std::function<void()> pick_files;
    std::function<std::optional<ChatFile>()> clipboard_image;
    std::function<bool(const ChatDraft&)> submit;
    std::function<void(const ChatMessage&)> render_text;
    /// Optional bounded thumbnail. Return false to show the built-in type badge.
    std::function<bool(const ChatAttachment&, float, float)> preview_box;
    /// Return true when the host consumed a clipboard image for deferred processing.
    std::function<bool()> queue_clipboard_image;
    /// Optional host validation (e.g. pending or failed imports). Applies to Ctrl+Enter too.
    std::function<bool()> can_submit;
    /// Optional second line on a card, replacing the byte count while verification is pending.
    std::function<const char*(const ChatAttachment&)> attachment_status;
    /// Optional opt-in to clipping. Return null while layout can change, or a revision
    /// covering text, attachment list, image sizes, locale and custom rendering policy.
    std::function<std::optional<std::size_t>(const ChatMessage&)> layout_revision;
};

/// \brief Validate and acquire one draft attachment.
/// \param state Conversation being edited.
/// \param file Candidate file including bytes.
/// \param hooks Storage and ownership callbacks.
/// \param config Attachment policies.
/// \return True when a reference was acquired.
inline bool AttachChatFile(
        ChatState& state,
        const ChatFile& file,
        const ChatHooks& hooks,
        const ChatConfig& config = {}
);

/// \brief Release a single draft reference.
/// \param state Conversation being edited.
/// \param index Zero-based attachment index.
/// \param hooks Ownership callbacks.
inline void RemoveChatAttachment(ChatState& state, std::size_t index, const ChatHooks& hooks);

/// \brief Drop this draft and release all its storage references.
/// \param state Conversation being discarded.
/// \param hooks Ownership callbacks.
inline void DiscardChatDraft(ChatState& state, const ChatHooks& hooks);

/// \brief Offer a copyable draft to its host. No history item is fabricated.
/// \param state Conversation being edited.
/// \param hooks Host callbacks.
/// \return True on host acceptance and transfer of all draft references.
inline bool SubmitChatDraft(ChatState& state, const ChatHooks& hooks);

} // namespace ImGuiX::Widgets

#include "chat_state.ipp"
#endif
