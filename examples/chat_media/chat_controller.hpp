#pragma once
#ifndef IMGUIX_EXAMPLE_CHAT_CONTROLLER_HPP
#define IMGUIX_EXAMPLE_CHAT_CONTROLLER_HPP

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include "AttachmentPreview.hpp"
#include <imguix/widgets/chat/chat.hpp>
#include <imguix/widgets/chat/chat_files.hpp>

namespace ImGuiX::Example {

    /// \brief Single-conversation controller. Only the render thread mutates cards and previews.
    class ChatController {
    public:
        using Accept = std::function<bool(const Widgets::ChatDraft&, const std::vector<Media::File>&)>;
        using Read = std::function<Media::Bytes()>;

        /// \brief One result for every selection, including those refused before queuing.
        struct Import {
            std::string name;
            std::string key;
            Widgets::ChatError rejection = Widgets::ChatError::None;
        };

        Widgets::ChatState state;
        Widgets::ChatConfig config;
        Widgets::ChatHooks hooks;
        std::vector<Widgets::ChatMessage> history;
        std::unordered_map<std::string, Media::Request> items;
        std::vector<Import> batch;
        Accept accept;
        Media::File selected;
        bool russian = false;

        /// \brief Wire UI actions to the host's outbox and temporary cache.
        /// \param cache Outlives this controller, using nonzero retention for history reopen.
        /// \param views Render-context texture owner.
        /// \param outbox Copies the draft and keeps the file handles until completion.
        ChatController(Media::MediaCache& cache, Media::ImageViews& views, Accept outbox)
            : accept(std::move(outbox)), m_cache(cache), m_views(views) {
            hooks.store = [this](const Widgets::ChatFile& file) {
                auto job = m_cache.stage(file.name, file.bytes);
                if (job->ready() && !job->get().file) return std::string();
                const auto key = nextKey();
                items.emplace(key, std::move(job));
                return key;
            };
            hooks.release = [this](const auto& a) { release(a.id); };
            hooks.open = [this](const auto& a) {
                m_open = a;
                m_open_now = true;
                m_preview.reset();
                ensureVisible(a.id);
                selected = find(a.id);
            };
            hooks.preview_box = [this](const auto& a, float width, float height) {
                ensureVisible(a.id);
                const auto file = find(a.id);
                if (!file || file->rgba.empty() || !file->width || !file->height) return false;
                const auto scale = (std::min)({1.f, width / file->width, height / file->height});
                const auto p = ImGui::GetCursorScreenPos();
                ImGui::SetCursorScreenPos({p.x + (width - scale * file->width) * .5f,
                                           p.y + (height - scale * file->height) * .5f});
                m_views.thumbnail(file, {width, height});
                return true;
            };
            hooks.attachment_status = [this](const auto& a) -> const char* {
                if (pending(a.id)) return russian ? u8"Проверка..." : "Checking...";
                if (!find(a.id)) return russian ? u8"Ошибка · открыть" : "Error · open";
                return nullptr;
            };
            hooks.can_submit = [this] {
                pollImports();
                for (const auto& a : state.draft.attachments) {
                    if (!find(a.id)) return false;
                }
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
                for (const auto& a : draft.attachments) release(a.id);
                batch.clear();
                return true;
            };
        }

        ChatController(const ChatController&) = delete;
        ChatController& operator=(const ChatController&) = delete;
        ~ChatController() { cancelImports(); }

        /// \brief Stop accepting completions for this conversation. Never reuse its draft keys.
        void resetConversation() {
            cancelImports();
            state = {};
            history.clear();
            items.clear();
            batch.clear();
            m_imports.clear();
            m_history_ids.clear();
            m_visible.clear();
            dismiss();
        }

        /// \brief Attach a small payload already owned by the UI.
        /// \param file Validated by the widget before storage.
        /// \return True when the draft acquired a reference.
        bool attach(const Widgets::ChatFile& file) {
            return Widgets::AttachChatFile(state, file, hooks, config);
        }

        /// \brief Queue selected paths without consulting the filesystem on the render thread.
        /// \param paths Trusted selections returned by the host file picker.
        void queueFiles(const std::vector<std::filesystem::path>& paths) {
            if (paths.empty()) return;
            batch.clear();
            for (const auto& path : paths) {
                queue(path.filename().u8string(), [path, limits = config] {
                    Widgets::ChatError error;
                    auto file = Widgets::ReadChatFile(path, limits, error);
                    if (file) return std::move(file->bytes);
                    if (error == Widgets::ChatError::TooLarge) throw Media::MediaError::Limit;
                    if (error == Widgets::ChatError::Storage) throw Media::MediaError::Missing;
                    throw Media::MediaError::Invalid;
                });
            }
        }

        /// \brief Reserve a removable pending card before any worker results arrive.
        /// \param name Display basename. No application path is shown in messages.
        /// \param read Own the source, without references to UI or clipboard handles.
        void queue(std::string name, Read read) {
            state.error = Widgets::ChatError::None;
            batch.push_back({std::move(name), {}});
            auto& report = batch.back();
            if (state.draft.attachments.size() >= config.max_files) {
                report.rejection = Widgets::ChatError::TooMany;
                return;
            }
            const auto ext = Widgets::chat_detail::extension(report.name);
            if (ext != ".txt" && ext != ".log" && ext != ".png" && ext != ".jpeg" && ext != ".jpg") {
                report.rejection = Widgets::ChatError::InvalidFile;
                return;
            }
            report.key = nextKey();
            state.draft.attachments.push_back({report.key, report.name, 0});
            m_imports[report.key].read = std::move(read);
            retry(state.draft.attachments.back());
        }

        /// \brief Commit completed imports in draft order. Check aggregate size before admission.
        void pollImports() {
            for (auto& card : state.draft.attachments) {
                auto it = m_imports.find(card.id);
                if (it == m_imports.end() || it->second.finished) continue;
                if (!items.at(card.id)->ready()) continue;
                auto& job = it->second;
                job.finished = true;
                auto file = find(card.id);
                if (!file) continue;
                if (!Widgets::chat_detail::fitsDraft(state.draft, file->bytes.size(), config)) {
                    job.over_budget = true;
                    items.erase(card.id);
                    continue;
                }
                card.byte_count = file->bytes.size();
                job.read = {}; // Drop raw screenshot bytes and file paths once verified.
            }
        }

        /// \brief Register a distinct history card for a temporary cache object.
        /// \param key Locally assigned card ID, separate from the content's cache key.
        /// \param request Live handle until first display or eviction.
        void receive(std::string key, Media::Request request) {
            if (key.empty() || key.rfind("draft-", 0) == 0 || !request || m_history_ids.count(key) ||
                    !items.emplace(key, request).second)
                throw std::invalid_argument("Invalid incoming key");
            m_history_ids.emplace(std::move(key), std::string{});
        }

        /// \brief Render under a unique window ID, retaining pending clicks across frames.
        /// \param id Conversation scope. Reset the controller before replacing its contents.
        /// \param title Localized preview caption.
        void draw(const char* id, const char* title = "Attachment") {
            pollImports();
            m_visible.clear();
            ImGui::PushID(id);
            if (!batch.empty()) drawReport();
            Widgets::DrawChat("chat", state, history, hooks, config);
            drawPreview(title);
            ImGui::PopID();
            evictHidden();
        }

    private:
        struct Source {
            Read read;
            std::shared_ptr<std::atomic_bool> cancelled;
            bool finished = false;
            bool over_budget = false;
        };

        /// \brief Generate a new unshared key even for identical content.
        /// \return Draft card ID.
        std::string nextKey() { return "draft-" + std::to_string(++m_seq); }

        /// \brief Signal all outstanding preparations without waiting on the UI thread.
        void cancelImports() {
            for (auto& pair : m_imports) if (pair.second.cancelled) *pair.second.cancelled = true;
        }

        /// \brief Forget one draft card and ignore work already in progress.
        /// \param key Card to release.
        void release(const std::string& key) {
            const auto job = m_imports.find(key);
            if (job != m_imports.end()) {
                if (job->second.cancelled) *job->second.cancelled = true;
                m_imports.erase(job);
            }
            if (m_open.id == key) dismiss();
            items.erase(key);
        }

        /// \brief Check completion without blocking a frame.
        /// \param key Card ID.
        /// \return True if waiting for the worker.
        bool pending(const std::string& key) const {
            // The worker may finish in the middle of a frame. Wait for the render
            // thread to admit the result against the aggregate draft quota first.
            auto job = m_imports.find(key);
            if (job != m_imports.end()) return !job->second.finished;
            auto it = items.find(key);
            return it != items.end() && !it->second->ready();
        }

        /// \brief Read a ready result.
        /// \param key Card ID.
        /// \return Empty on a pending, missing or rejected entry.
        Media::File find(const std::string& key) const {
            auto it = items.find(key);
            return (it == items.end() || pending(key)) ? nullptr : it->second->get().file;
        }

        /// \brief Retry the original draft source or reopen an immutable history object.
        /// \param card Card selected by the user.
        void retry(const Widgets::ChatAttachment& card) {
            auto source = m_imports.find(card.id);
            if (source != m_imports.end() && source->second.read) {
                auto& job = source->second;
                job.finished = job.over_budget = false;
                job.cancelled = std::make_shared<std::atomic_bool>(false);
                items[card.id] = m_cache.stageFrom(card.name, job.read, job.cancelled);
            } else if (auto it = m_history_ids.find(card.id); it != m_history_ids.end() && !it->second.empty()) {
                items[card.id] = m_cache.reopen(it->second);
            }
        }

        /// \brief Load only cards actually painted in this frame, including the open preview.
        /// \param key Card ID.
        void ensureVisible(const std::string& key) {
            m_visible.insert(key);
            if (items.count(key)) return;
            auto id = m_history_ids.find(key);
            if (id != m_history_ids.end() && !id->second.empty()) items[key] = m_cache.reopen(id->second);
        }

        /// \brief Keep only persistent keys for completed, off-screen history cards.
        void evictHidden() {
            for (auto it = items.begin(); it != items.end();) {
                auto id = m_history_ids.find(it->first);
                if (id != m_history_ids.end() && it->second->ready()) {
                    if (auto file = it->second->get().file) id->second = file->id;
                    if (!id->second.empty() && !m_visible.count(it->first)) {
                        it = items.erase(it);
                        continue;
                    }
                }
                ++it;
            }
        }

        /// \brief Translate a completed failure without printing source paths or content.
        /// \param key Failed card ID.
        /// \return Localized diagnostic.
        const char* failure(const std::string& key) const {
            using Error = Media::MediaError;
            auto job = m_imports.find(key);
            if (job != m_imports.end() && job->second.over_budget)
                return config.labels.errors[static_cast<int>(Widgets::ChatError::TotalSize)];
            auto it = items.find(key);
            const auto error = it == items.end() || !it->second->ready() ? Error::Missing : it->second->get().error;
            switch (error) {
                case Error::Denied: return russian ? u8"Доступ запрещён" : "Access denied";
                case Error::Invalid: return russian ? u8"Повреждён файл или неверный UTF-8" : "Invalid file or UTF-8";
                case Error::Limit: return russian ? u8"Превышен размер файла или изображения" : "File or image too large";
                case Error::Missing: return russian ? u8"Файл недоступен или истёк срок хранения" : "File missing or expired";
                case Error::Busy: return russian ? u8"Очередь заполнена" : "Queue full";
                case Error::Cancelled: return russian ? u8"Отменено" : "Cancelled";
                case Error::DecodedLimit: return russian ? u8"Лимит памяти изображений" : "Decoded image budget exceeded";
                case Error::Transport: return russian ? u8"Ошибка сети" : "Network error";
                default: return russian ? u8"Ошибка хранилища" : "Storage error";
            }
        }

        /// \brief Show every rejection in a bounded area, even if the draft is full.
        void drawReport() {
            std::size_t done = 0, waiting = 0;
            for (const auto& row : batch) {
                if (pending(row.key)) ++waiting;
                else if (find(row.key)) ++done;
            }
            if (waiting) {
                ImGui::TextDisabled(russian ? u8"Добавлено %zu из %zu. Проверяем ещё %zu" :
                                            "Added %zu of %zu. Checking %zu more", done, batch.size(), waiting);
            } else {
                ImGui::TextDisabled(russian ? u8"Добавлено %zu из %zu" : "Added %zu of %zu", done, batch.size());
            }
            if (done + waiting == batch.size()) return;
            const float rows = float((std::min)(std::size_t(3), batch.size() - done - waiting));
            if (ImGui::BeginChild("##reports", {0.f, rows * ImGui::GetTextLineHeightWithSpacing()})) {
                for (const auto& row : batch) {
                    if (pending(row.key) || find(row.key)) continue;
                    auto reason = row.rejection != Widgets::ChatError::None ?
                        config.labels.errors[static_cast<int>(row.rejection)] :
                        !m_imports.count(row.key) ? (russian ? u8"Удалено" : "Removed") : failure(row.key);
                    ImGui::TextWrapped("%s - %s", row.name.c_str(), reason);
                }
            }
            ImGui::EndChild();
        }

        /// \brief Clear opening intent on close, cancellation and conversation switches.
        void dismiss() {
            m_open_now = false;
            m_open = {};
            selected.reset();
            m_preview.reset();
        }

        /// \brief Resolve the clicked card every frame rather than losing an early click.
        /// \param title Localized popup title.
        void drawPreview(const char* title) {
            if (m_open.id.empty()) {
                // A reset may drop the selected card between frames. Pop the old
                // popup too, otherwise it continues to intercept the next click.
                if (ImGui::BeginPopup("##attachment-preview")) {
                    ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                return;
            }
            if (!m_preview.begin(title, m_open.name, m_open_now, russian)) {
                dismiss();
                return;
            }
            m_open_now = false;
            ensureVisible(m_open.id);
            selected = find(m_open.id);
            if (selected) {
                m_preview.content(selected, m_views, russian);
            } else if (pending(m_open.id)) {
                ImGui::TextUnformatted(russian ? u8"Загрузка..." : "Loading...");
            } else {
                ImGui::TextWrapped("%s", failure(m_open.id));
                const auto job = m_imports.find(m_open.id);
                const auto history = m_history_ids.find(m_open.id);
                if ((job != m_imports.end() && job->second.read) ||
                        (history != m_history_ids.end() && !history->second.empty())) {
                    if (ImGui::Button(russian ? u8"Повторить" : "Retry")) retry(m_open);
                }
            }
            ImGui::EndPopup();
        }

        Media::MediaCache& m_cache;
        Media::ImageViews& m_views;
        std::unordered_map<std::string, Source> m_imports;
        std::unordered_map<std::string, std::string> m_history_ids;
        std::unordered_set<std::string> m_visible;
        AttachmentPreview m_preview;
        Widgets::ChatAttachment m_open;
        bool m_open_now = false;
        std::size_t m_seq = 0;
    };

} // namespace ImGuiX::Example
#endif
