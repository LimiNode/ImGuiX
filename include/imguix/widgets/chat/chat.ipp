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
        if (m_hooks.queue_clipboard_image && m_hooks.queue_clipboard_image()) return nullptr;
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
        if (m_state.paste == ChatPaste::Auto && m_hooks.paste_attachment_link &&
                m_hooks.paste_attachment_link(std::string(text))) return nullptr;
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
struct InputContext {
    std::string* text;
    bool send{false};
};

inline int resizeDraft(ImGuiInputTextCallbackData* data) {
    auto* context = static_cast<InputContext*>(data->UserData);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        context->text->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = context->text->data();
        data->BufSize = static_cast<int>(context->text->capacity() + 1);
    }
    return 0;
}

/// \brief Responsive tile layout in font units.
struct FileGrid {
    float gap;
    float height;
    float width;
    int columns;
    int rows;
};

inline FileGrid fileGrid(float available, std::size_t count) {
    const auto em = ImGui::GetFontSize();
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const int columns = (std::max)(1, int((available + gap) / (13.5f * em + gap)));
    const float width = (std::max)(1.f, (std::min)(18.0f * em, (available + gap) / columns - gap));
    return {gap, 4.20f * em, width, columns,
            static_cast<int>((count + std::size_t(columns) - 1) / std::size_t(columns))};
}

/// \brief Preserve the extension when shortening a well-formed UTF-8 name.
inline std::string compactName(const std::string& value, float width) {
    if (ImGui::CalcTextSize(value.c_str()).x <= width) return value;
    auto dot = value.find_last_of('.');
    std::string suffix = dot != std::string::npos && value.size() - dot <= 6 ? value.substr(dot) : "";
    const auto head = value.substr(0, (std::min)(std::size_t(255), value.size()-suffix.size()));
    const auto ending = "..." + suffix;
    const float room = width - ImGui::CalcTextSize(ending.c_str()).x;
    if (room <= 0) return "...";
    std::size_t end = 0;
    while (end < head.size()) {
        auto next = end+1;
        while (next < head.size() && (static_cast<unsigned char>(head[next]) & 0xc0) == 0x80) ++next;
        if (ImGui::CalcTextSize(head.data(), head.data()+next).x > room) break;
        end = next;
    }
    return head.substr(0, end) + ending;
}

/// \brief Delay callbacks that can create cards until no vector references remain live.
struct CardActions {
    const ChatHooks& hooks;
    const ChatLabels& labels;
    std::optional<std::pair<std::string, ChatAttachmentAction>> command;

    /// \brief Process the invisible button covering the name and thumbnail.
    /// \param card Active card.
    /// \param clicked Left-button activation.
    /// \return Whether opening and showing previews is enabled.
    bool handle(const ChatAttachment& card, bool clicked) {
        if (!hooks.on_attachment_action) {
            if (clicked && hooks.open) hooks.open(card);
            return true;
        }
        using Action = ChatAttachmentAction;
        const auto available = [&](Action action) {
            return !hooks.can_attachment_action || hooks.can_attachment_action(card.id, action);
        };
        const bool open = available(Action::Open);
        if (clicked && open) command.emplace(card.id, Action::Open);
        if (ImGui::BeginPopupContextItem("##attachment-actions")) {
            bool any = false;
            for (const auto action : {Action::Open, Action::CopyContent, Action::CopyLink,
                                      Action::Reattach, Action::SaveAs, Action::SaveToProject}) {
                if (!available(action)) continue;
                any = true;
                if (ImGui::MenuItem(labels.attachment_actions[static_cast<int>(action)]))
                    command.emplace(card.id, action);
            }
            if (!any) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        return open;
    }
};

/// \brief Draw a bounded preview, literal filename, size, and optional remove control.
inline bool drawFile(const ChatAttachment& item, CardActions& actions,
                     const FileGrid& layout, const char* remove) {
    const auto& hooks = actions.hooks;
    const auto p = ImGui::GetCursorScreenPos();
    const auto em = ImGui::GetFontSize();
    const float pad = em * 0.55f;
    const float x2 = p.x + layout.width, y2 = p.y + layout.height;
    const float corner = remove ? (std::min)(1.65f*em, layout.width*0.25f) : 0.f;
    const bool show_preview = layout.width > 8.0f*em;
    const float box = show_preview ? 3.80f * em : 0.f;
    const ImVec2 top{p.x+pad, p.y+pad};
    const ImVec2 bounds{box, layout.height - 2*pad};
    auto* list = ImGui::GetWindowDrawList();
    const bool clicked = ImGui::InvisibleButton("##open", {layout.width-corner, layout.height});
    const bool hover = ImGui::IsItemHovered();
    const bool may_open = actions.handle(item, clicked);
    if (hover) {
        ImGui::SetTooltip("%s", item.name.c_str());
        if (may_open && (hooks.open || hooks.on_attachment_action))
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    list->AddRectFilled(p,{x2,y2}, ImGui::GetColorU32(hover ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg),em*.44f);
    list->AddRect(p,{x2,y2}, ImGui::GetColorU32(ImGuiCol_Border),em*.44f);
    const auto ext = extension(item.name);
    const bool text = ext == ".txt" || ext == ".log";
    if (show_preview) {
        ImGui::PushClipRect(top, {top.x+box,top.y+bounds.y}, true);
        ImGui::SetCursorScreenPos(top);
        bool has_preview = false;
        if (may_open && hooks.preview_box) has_preview = hooks.preview_box(item, box, bounds.y);
        else if (may_open && hooks.preview) { hooks.preview(item); has_preview = !text; }
        if (!has_preview) {
            const bool image = ext == ".png" || ext == ".jpg" || ext == ".jpeg";
            const char* tag = text ? (ext == ".log" ? "LOG" : "TXT") : (image ? "IMG" : "FILE");
            const auto label = ImGui::CalcTextSize(tag);
            list->AddRectFilled(top, {top.x+box, top.y+bounds.y},
                                ImGui::GetColorU32(ImGuiCol_Header), em*.28f);
            list->AddText({top.x+(box-label.x)*.5f, top.y+(bounds.y-label.y)*.5f},
                          ImGui::GetColorU32(ImGuiCol_Text), tag);
        }
        ImGui::PopClipRect();
    }
    const float left = top.x+box+(box ? pad : 0.f);
    const float right = x2-corner-pad*.65f;
    if (right > left) {
        list->PushClipRect({left,p.y},{right,y2},true);
        const auto label = compactName(item.name, right-left);
        list->AddText({left,p.y+em*.83f},ImGui::GetColorU32(ImGuiCol_Text),label.c_str());
        char bytes[40];
        if (item.byte_count >= 1048576) std::snprintf(bytes,sizeof(bytes),"%.1f MiB",item.byte_count/1048576.0);
        else if (item.byte_count >= 1024) std::snprintf(bytes,sizeof(bytes),"%.1f KiB",item.byte_count/1024.0);
        else std::snprintf(bytes,sizeof(bytes),"%zu B",item.byte_count);
        const char* status = hooks.attachment_status ? hooks.attachment_status(item) : nullptr;
        list->AddText({left,p.y+em*2.28f}, ImGui::GetColorU32(ImGuiCol_TextDisabled), status ? status : bytes);
        list->PopClipRect();
    }
    bool erase = false;
    if (remove) {
        ImGui::SetCursorScreenPos({x2-corner,p.y});
        erase = ImGui::InvisibleButton("##remove", {corner,corner});
        ImGui::SetItemTooltip("%s",remove);
        const auto ink = ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        const float k=corner*.17f, x=x2-corner*.5f, y=p.y+corner*.5f;
        list->AddLine({x-k,y-k},{x+k,y+k},ink,1.5f);
        list->AddLine({x-k,y+k},{x+k,y-k},ink,1.5f);
    }
    return erase;
}

/// \brief Return the item to remove after the loop. Each row fills left to right.
inline std::optional<std::size_t> drawGrid(const std::vector<ChatAttachment>& items,
                                             CardActions& actions, const char* remove = nullptr) {
    if (items.empty()) return {};
    std::optional<std::size_t> erased;
    const auto grid = fileGrid(ImGui::GetContentRegionAvail().x,items.size());
    const auto base = ImGui::GetCursorScreenPos();
    const float step = grid.height + ImGui::GetStyle().ItemSpacing.y;
    for (std::size_t i = 0; i < items.size(); ++i) {
        ImGui::SetCursorScreenPos({base.x + (i % grid.columns) * (grid.width + grid.gap),
                                   base.y + (i / grid.columns) * step});
        // An open context menu must follow its card when a neighboring card is removed.
        // Hash arbitrary bytes first so ImGui never interprets '###' as a label separator.
        if (actions.hooks.on_attachment_action)
            ImGui::PushID(static_cast<int>(std::hash<std::string>{}(items[i].id)));
        else ImGui::PushID(static_cast<int>(i));
        if (ImGui::IsRectVisible({grid.width,grid.height})) {
            if (drawFile(items[i], actions, grid, remove)) erased = i;
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(base);
    ImGui::Dummy({1.0f, grid.rows * step - ImGui::GetStyle().ItemSpacing.y});
    return erased;
}

/// \brief Right-aligned action with a scalable paper plane. Collapse text on narrow windows.
inline bool sendButton(const char* label, float width, bool show_label) {
    const float h = ImGui::GetFrameHeight();
    const bool pressed = ImGui::Button("##submit", {width,h});
    const auto p = ImGui::GetItemRectMin();
    auto* dl = ImGui::GetWindowDrawList();
    const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
    const float em = ImGui::GetFontSize();
    if (show_label) dl->AddText({p.x+em*.8f,p.y+(h-em)*.5f},ink,label);
    const float cx = p.x+width-(show_label ? 1.24f*em : width*.5f);
    const float cy = p.y+h*.50f;
    const auto v = [=](float x,float y) { return ImVec2(cx+x*em,cy+y*em); };
    dl->AddTriangleFilled(v(-.53f,-.46f),v(.56f,0),v(-.35f,-.055f),ink);
    dl->AddTriangleFilled(v(-.35f,.055f),v(.56f,0),v(-.53f,.46f),ink);
    ImGui::SetItemTooltip("%s  (Ctrl+Enter)",label);
    return pressed;
}

/// \brief Render chronological history. Do not steal scroll when reading older messages.
/// \param state Per-conversation scroll tracking.
/// \param messages Controller history.
/// \param actions Deferred attachment callbacks.
inline void drawHistory(
        ChatState& state,
        const std::vector<ChatMessage>& messages,
        CardActions& actions
) {
    const auto& hooks = actions.hooks;
    const bool is_at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
    const auto width = ImGui::GetContentRegionAvail().x;
    const auto em = ImGui::GetFontSize();
    const auto spacing = ImGui::GetStyle().ItemSpacing.y;
    if (!hooks.layout_revision || state.layout_width != width || state.layout_font != em ||
            state.layout_spacing != spacing) {
        state.extents.clear();
        state.layout_width = width;
        state.layout_font = em;
        state.layout_spacing = spacing;
    }
    if (hooks.layout_revision) state.extents.resize(messages.size());
    for (std::size_t i = 0; i < messages.size(); ++i) {
        const auto& message = messages[i];
        const auto revision = hooks.layout_revision ? hooks.layout_revision(message) : std::nullopt;
        auto* extent = hooks.layout_revision ? &state.extents[i] : nullptr;
        const auto top = ImGui::GetCursorScreenPos().y;
        // Variable-height Markdown cannot use a uniform list clipper. Reuse measured
        // geometry only when the host can certify that the message has not changed.
        if (revision && extent && extent->height > spacing && extent->id == message.id &&
                extent->revision == *revision && !ImGui::IsRectVisible({width, extent->height})) {
            ImGui::Dummy({1.f, extent->height - spacing});
            continue;
        }
        ImGui::PushID(message.id.c_str());
        ImGui::TextDisabled("%s", message.author.c_str());
        if (!message.text.empty() && hooks.render_text) {
            hooks.render_text(message);
        } else if (!message.text.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(message.text.c_str());
            ImGui::PopTextWrapPos();
        }
        drawGrid(message.attachments, actions);
        ImGui::Separator();
        ImGui::PopID();
        if (extent) {
            if (revision) *extent = {message.id, *revision, ImGui::GetCursorScreenPos().y - top};
            else extent->height = 0;
        }
    }
    const std::string latest = messages.empty() ? std::string() : messages.back().id;
    if (state.last_message_id != latest && is_at_bottom) ImGui::SetScrollHereY(1.0f);
    state.last_message_id = latest;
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
    chat_detail::CardActions actions{hooks, labels, {}};
    const float row = ImGui::GetFrameHeightWithSpacing();
    const float edit_height = row * 2.5f;
    const auto& style = ImGui::GetStyle();
    const float full_width = ImGui::GetContentRegionAvail().x;
    const auto grid = chat_detail::fileGrid(full_width,state.draft.attachments.size());
    const int max_rows = ImGui::GetContentRegionAvail().y >= 22.f*ImGui::GetFontSize() ? 2 : 1;
    const float files_height = (std::min)(grid.rows, max_rows) * (grid.height + style.ItemSpacing.y);
    const float error_height = state.error == ChatError::None ? 0.0f : row;
    const float height = ImGui::GetContentRegionAvail().y - edit_height - files_height - error_height
        - row - ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("history", ImVec2(0, (std::max)(row, height)))) {
        chat_detail::drawHistory(state, messages, actions);
    }
    ImGui::EndChild();
    if (files_height > 0) {
        if (ImGui::BeginChild("files", ImVec2(0, files_height - ImGui::GetStyle().ItemSpacing.y))) {
            if (const auto erase = chat_detail::drawGrid(state.draft.attachments, actions, labels.remove))
                RemoveChatAttachment(state,*erase,hooks);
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
        chat_detail::InputContext input{&text};
        is_send = ImGui::InputTextMultiline(
                "##message", text.data(), text.capacity() + 1, ImVec2(-1, edit_height),
                ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackCharFilter |
                    ImGuiInputTextFlags_EnterReturnsTrue,
                chat_detail::resizeDraft, &input
        );
        const bool ctrl_enter = ImGui::IsItemActive() && ImGui::GetIO().KeyCtrl &&
            ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        is_send = is_send || input.send || ctrl_enter;
        if (is_send && !ImGui::GetIO().KeyCtrl) {
            text.push_back('\n');
            is_send = false;
        }
        pending = std::move(scope.pending);
    }
    if (pending && hooks.queue_pasted_file) {
        try {
            hooks.queue_pasted_file(std::move(*pending));
        } catch (...) {
            state.error = ChatError::Storage;
        }
    } else if (pending) {
        AttachChatFile(state, *pending, hooks, config);
    }

    ImGui::BeginDisabled(!hooks.pick_files || state.draft.attachments.size() >= config.max_files);
    if (chat_detail::attachButton(labels.attach)) {
        try {
            hooks.pick_files();
        } catch (...) {
            state.error = ChatError::Picker;
        }
    }
    ImGui::EndDisabled();
    const float right = ImGui::GetItemRectMin().x+full_width;
    const float em = ImGui::GetFontSize();
    const float gap = style.ItemSpacing.x;
    const float h = ImGui::GetFrameHeight();
    const float wide = ImGui::CalcTextSize(labels.send).x + em*3.2f;
    const bool show_name = full_width >= h+2*gap+wide+5.25f*em;
    const float send_width = show_name ? wide : h;
    float room = full_width-h-send_width-2*gap;
    if (room >= h) {
        ImGui::SameLine();
        const float description = ImGui::CalcTextSize(labels.paste).x+gap;
        if (room >= description+7.f*em) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(labels.paste);
            ImGui::SameLine();
            room -= description;
        }
        int mode = static_cast<int>(state.paste);
        ImGui::SetNextItemWidth((std::min)(room,9.0f*em));
        if (ImGui::Combo("##paste",&mode,labels.modes,3)) state.paste = static_cast<ChatPaste>(mode);
        ImGui::SetItemTooltip("%s",labels.paste);
    }
    ImGui::SameLine();
    ImGui::SetCursorScreenPos({(std::max)(ImGui::GetCursorScreenPos().x, right-send_width), ImGui::GetCursorScreenPos().y});
    const bool can_send = hooks.submit && chat_detail::hasContent(state.draft) &&
                          (!hooks.can_submit || hooks.can_submit());
    ImGui::BeginDisabled(!can_send);
    if (chat_detail::sendButton(labels.send,send_width,show_name)) is_send=true;
    ImGui::EndDisabled();
    if (is_send && can_send && SubmitChatDraft(state, hooks)) state.focus_editor = true;
    ImGui::PopID();
    if (actions.command)
        hooks.on_attachment_action(std::move(actions.command->first), actions.command->second);
}

} // namespace ImGuiX::Widgets
