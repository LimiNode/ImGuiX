#pragma once
#ifndef IMGUIX_EXAMPLE_CHAT_CONTROLLER_HPP
#define IMGUIX_EXAMPLE_CHAT_CONTROLLER_HPP
#include <imguix/extensions/media/image_views.hpp>
#include <imguix/widgets/chat/chat.hpp>

namespace ImGuiX::Example {
/// \brief Controller for one conversation. No server, worker or platform dependencies in DrawChat.
struct ChatController {
    using Accept = std::function<bool(const Widgets::ChatDraft&, const std::vector<Media::File>&)>;
    Widgets::ChatState state;
    Widgets::ChatConfig config;
    Widgets::ChatHooks hooks;
    std::vector<Widgets::ChatMessage> history;
    std::unordered_map<std::string,Media::Request> items;
    Accept accept;
    Media::File selected;

    /// \brief Supply an outbox that copies the draft and keeps the file handles until completion.
    ChatController(Media::MediaCache& cache, Media::ImageViews& views, Accept outbox)
        : accept(std::move(outbox)), m_views(&views) {
        hooks.store = [this, &cache](const Widgets::ChatFile& file) {
            auto job = cache.stage(file.name, file.bytes);
            if (job->ready() && !job->get().file) return std::string();
            const auto key = "draft-" + std::to_string(++m_seq);
            items.emplace(key, std::move(job));
            return key;
        };
        hooks.release = [this](const auto& a) { items.erase(a.id); };
        hooks.open = [this](const auto& a) { selected = find(a.id); };
        hooks.preview_box = [this, &views](const auto& a, float width, float height) {
            const auto iter = items.find(a.id);
            if (iter == items.end()) return false;
            if (!iter->second->ready()) { ImGui::TextDisabled("..."); return true; }
            const auto file = iter->second->get().file;
            if (!file) { ImGui::TextDisabled("[x]"); return true; }
            if (file->rgba.empty() || !file->width || !file->height) return false;
            const auto scale = (std::min)({1.f, width/file->width, height/file->height});
            auto p = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({p.x+(width-scale*file->width)*0.5f, p.y+(height-scale*file->height)*0.5f});
            views.thumbnail(file, {width, height});
            return true;
        };
        hooks.submit = [this](const Widgets::ChatDraft& draft) {
            std::vector<Media::File> files;
            for (const auto& a : draft.attachments) {
                auto file = find(a.id);
                if (!file) return false;
                files.push_back(std::move(file));
            }
            if (!accept || !accept(draft, files)) return false;
            for (const auto& a : draft.attachments) items.erase(a.id);
            return true;
        };
    }

    ChatController(const ChatController&) = delete;
    ChatController& operator=(const ChatController&) = delete;

    /// \brief Call on the render thread with the selected file bytes, after host I/O.
    bool attach(const Widgets::ChatFile& file) {
        return Widgets::AttachChatFile(state, file, hooks, config);
    }

    /// \brief Store incoming metadata under a locally assigned unique key in this conversation.
    void receive(std::string key, Media::Request request) {
        if (key.rfind("draft-", 0) == 0 || !request || !items.emplace(key, request).second)
            throw std::invalid_argument("Invalid incoming key");
    }

    /// \brief Render under a unique window ID. The host can localize buttons and the popup title.
    void draw(const char* id, const char* title = "Attachment") {
        ImGui::PushID(id);
        Widgets::DrawChat("chat", state, history, hooks, config);
        if (selected && !m_was_open) ImGui::OpenPopup(title);
        if (ImGui::BeginPopup(title)) {
            if (selected && !selected->rgba.empty()) {
                const auto display = ImGui::GetIO().DisplaySize;
                m_views->thumbnail(selected, {display.x * 0.75f, display.y * 0.75f});
            } else if (selected) {
                const auto* begin = reinterpret_cast<const char*>(selected->bytes.data());
                ImGui::BeginChild("text", {400, 260}, 0, ImGuiWindowFlags_HorizontalScrollbar);
                ImGui::TextUnformatted(begin, begin + selected->bytes.size());
                ImGui::EndChild();
            }
            ImGui::EndPopup();
            m_was_open = true;
        } else {
            selected.reset();
            m_was_open = false;
        }
        ImGui::PopID();
    }

private:
    Media::File find(const std::string& id) const {
        auto it = items.find(id);
        return (it == items.end() || !it->second->ready()) ? nullptr : it->second->get().file;
    }
    Media::ImageViews* m_views;
    bool m_was_open = false;
    std::size_t m_seq = 0;
};
} // namespace ImGuiX::Example
#endif
