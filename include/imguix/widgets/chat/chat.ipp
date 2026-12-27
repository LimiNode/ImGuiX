#pragma once

namespace ImGuiX::Widgets {
namespace chat_detail {

/// \brief Draw a scalable paperclip without relying on icon fonts.
/// \param label Localized tooltip.
/// \return True when the attachment button was pressed.
inline bool attachButton(const char* label) {
    const float size = ImGui::GetFrameHeight();
    const bool is_clicked = ImGui::Button("##attach", ImVec2(size, size));
    ImGui::SetItemTooltip("%s", label);
    const auto min = ImGui::GetItemRectMin();
    const auto point = [min, size](float u, float v) {
        const float x = u - 0.5f;
        const float y = v - 0.5f;
        return ImVec2(min.x + size * (0.5f + 0.866f * x - 0.5f * y),
                      min.y + size * (0.5f + 0.5f * x + 0.866f * y));
    };
    auto* draw = ImGui::GetWindowDrawList();
    draw->PathLineTo(point(.69f, .29f));
    draw->PathLineTo(point(.69f, .63f));
    draw->PathBezierCubicCurveTo(point(.69f, .90f), point(.30f, .90f), point(.30f, .63f));
    draw->PathLineTo(point(.30f, .30f));
    draw->PathBezierCubicCurveTo(point(.30f, .11f), point(.56f, .11f), point(.56f, .30f));
    draw->PathLineTo(point(.56f, .62f));
    draw->PathBezierCubicCurveTo(point(.56f, .71f), point(.43f, .71f), point(.43f, .62f));
    draw->PathLineTo(point(.43f, .33f));
    draw->PathStroke(ImGui::GetColorU32(ImGuiCol_Text), 0, (std::max)(1.1f, size * .058f));
    return is_clicked;
}

/// \brief Intercept only paste requests made by the native multiline editor.
/// \note Native editing still handles selection, cursor, undo and platform shortcuts.
class PasteScope {
public:
    /// \brief Install a scoped handler, preserving the platform's clipboard user data.
    /// \param state Active conversation.
    /// \param hooks Platform adapters.
    /// \param config Limits for plain text and images.
    PasteScope(ChatState& state, const ChatHooks& hooks, const ChatConfig& config)
        : m_state(state), m_hooks(hooks), m_config(config), m_io(ImGui::GetPlatformIO()),
          m_read(m_io.Platform_GetClipboardTextFn), m_previous(s_current) {
        s_current = this;
        m_io.Platform_GetClipboardTextFn = dispatch;
    }

    ~PasteScope() {
        m_io.Platform_GetClipboardTextFn = m_read;
        s_current = m_previous;
    }

    PasteScope(const PasteScope&) = delete;
    PasteScope& operator=(const PasteScope&) = delete;

    std::optional<ChatFile> pending;

private:
    /// \brief Consume image and long text paste requests. Delegate short text to ImGui.
    /// \param ctx Current UI context.
    /// \return Clipboard text for native paste, or null when consumed.
    static const char* dispatch(ImGuiContext* ctx) {
        auto& self = *s_current;
        try {
            return self.read(ctx);
        } catch (...) {
            self.pending.reset();
            self.m_state.error = ChatError::Clipboard;
            return nullptr;
        }
    }

    /// \brief Interpret exactly one native clipboard request.
    /// \param ctx Context expected by the original clipboard handler.
    /// \return Native text pointer valid for ImGui's synchronous paste operation.
    const char* read(ImGuiContext* ctx) {
        if (m_hooks.clipboard_image) {
            pending = m_hooks.clipboard_image();
            if (pending) return nullptr;
        }
        const char* raw = m_read ? m_read(ctx) : nullptr;
        if (!raw || !*raw) return nullptr;
        const std::string_view text(raw);
        if (text.size() > m_config.max_text_bytes) {
            m_state.error = ChatError::TooLarge;
            return nullptr;
        }
        std::size_t count, lines;
        if (!measureText(text, count, lines)) {
            m_state.error = ChatError::InvalidFile;
            return nullptr;
        }
        const bool is_short = count <= m_config.inline_characters && lines <= m_config.inline_lines;
        if (m_state.paste == ChatPaste::Inline || (m_state.paste == ChatPaste::Auto && is_short)) {
            m_state.error = ChatError::None;
            return raw;
        }
        pending = ChatFile{ "paste.txt", { text.begin(), text.end() } };
        return nullptr;
    }

    ChatState& m_state;
    const ChatHooks& m_hooks;
    const ChatConfig& m_config;
    ImGuiPlatformIO& m_io;
    const char* (*m_read)(ImGuiContext*);
    PasteScope* m_previous;
    inline static thread_local PasteScope* s_current = nullptr;
};

/// \brief Handle native editor requests to resize the UTF-8 draft buffer.
/// \param data ImGui callback data for a std::string.
/// \return Zero on success.
inline int resizeDraft(ImGuiInputTextCallbackData* data) {
    auto& buffer = *static_cast<std::string*>(data->UserData);
    buffer.resize(static_cast<std::size_t>(data->BufTextLen));
    data->Buf = buffer.data();
    return 0;
}

/// \brief Display an attachment without interpreting user filenames as ImGui labels.
/// \param item Opaque storage reference.
/// \param hooks Preview and open callbacks.
inline void drawAttachment(const ChatAttachment& item, const ChatHooks& hooks) {
    if (hooks.preview) hooks.preview(item);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(item.name.c_str());
    ImGui::PopTextWrapPos();
    if (hooks.open && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) hooks.open(item);
    }
}

/// \brief Render chronological history. Do not steal scroll when reading older messages.
/// \param state Per-conversation scroll tracking.
/// \param messages Controller history.
/// \param hooks Attachment callbacks.
inline void drawHistory(
        ChatState& state,
        const std::vector<ChatMessage>& messages,
        const ChatHooks& hooks
) {
    const bool is_at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
    for (const auto& message : messages) {
        ImGui::PushID(message.id.c_str());
        ImGui::TextDisabled("%s", message.author.c_str());
        if (!message.text.empty() && hooks.render_text) {
            hooks.render_text(message);
        } else if (!message.text.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(message.text.c_str());
            ImGui::PopTextWrapPos();
        }
        int index = 0;
        for (const auto& item : message.attachments) {
            ImGui::PushID(index++);
            drawAttachment(item, hooks);
            ImGui::PopID();
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    const std::string latest = messages.empty() ? std::string() : messages.back().id;
    if (state.last_message_id != latest && is_at_bottom) ImGui::SetScrollHereY(1.0f);
    state.last_message_id = latest;
}

/// \brief Draw editable attachment list and defer removal until iteration completes.
/// \param state Conversation being edited.
/// \param hooks Attachment callbacks.
/// \param labels Localized labels.
inline void drawFiles(ChatState& state, const ChatHooks& hooks, const ChatLabels& labels) {
    std::optional<std::size_t> removed;
    auto& draft = state.draft;
    for (std::size_t i = 0; i < draft.attachments.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton(labels.remove)) removed = i;
        ImGui::SameLine();
        ImGui::TextDisabled("%zu B", draft.attachments[i].byte_count);
        drawAttachment(draft.attachments[i], hooks);
        ImGui::Separator();
        ImGui::PopID();
    }
    if (removed) RemoveChatAttachment(state, *removed, hooks);
}

} // namespace chat_detail

inline void DrawChat(
        const char* id,
        ChatState& state,
        const std::vector<ChatMessage>& messages,
        const ChatHooks& hooks,
        const ChatConfig& config
) {
    ImGui::PushID(id);
    const auto& labels = config.labels;
    const float row = ImGui::GetFrameHeightWithSpacing();
    const float edit_height = row * 2.5f;
    const float files_height = state.draft.attachments.empty() ? 0.0f : row * 3.5f;
    const float error_height = state.error == ChatError::None ? 0.0f : row;
    const float height = ImGui::GetContentRegionAvail().y - edit_height - files_height - error_height
        - row - ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("history", ImVec2(0, (std::max)(row, height)))) {
        chat_detail::drawHistory(state, messages, hooks);
    }
    ImGui::EndChild();
    if (files_height > 0) {
        if (ImGui::BeginChild("files", ImVec2(0, files_height - ImGui::GetStyle().ItemSpacing.y))) {
            chat_detail::drawFiles(state, hooks, labels);
        }
        ImGui::EndChild();
    }
    if (state.error != ChatError::None) {
        ImGui::TextUnformatted(labels.errors[static_cast<int>(state.error)]);
    }

    bool is_send = false;
    std::optional<ChatFile> pending;
    if (state.focus_editor) {
        ImGui::SetKeyboardFocusHere();
        state.focus_editor = false;
    }
    {
        chat_detail::PasteScope scope(state, hooks, config);
        auto& text = state.draft.text;
        is_send = ImGui::InputTextMultiline(
                "##message", text.data(), text.capacity() + 1, ImVec2(-1, edit_height),
                ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_EnterReturnsTrue,
                chat_detail::resizeDraft, &text
        );
        pending = std::move(scope.pending);
    }
    if (pending) AttachChatFile(state, *pending, hooks, config);

    ImGui::BeginDisabled(!hooks.pick_files || state.draft.attachments.size() >= config.max_files);
    if (chat_detail::attachButton(labels.attach)) {
        try {
            hooks.pick_files();
        } catch (...) {
            state.error = ChatError::Picker;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!hooks.submit || !chat_detail::hasContent(state.draft));
    if (ImGui::Button(labels.send)) is_send = true;
    ImGui::EndDisabled();
    if (ImGui::GetContentRegionAvail().x - ImGui::GetItemRectSize().x > row * 7) ImGui::SameLine();
    ImGui::SetNextItemWidth(row * 4.5f);
    int mode = static_cast<int>(state.paste);
    if (ImGui::Combo(labels.paste, &mode, labels.modes, 3)) state.paste = static_cast<ChatPaste>(mode);
    if (is_send && hooks.submit && SubmitChatDraft(state, hooks)) state.focus_editor = true;
    ImGui::PopID();
}

} // namespace ImGuiX::Widgets
