#pragma once
#ifndef IMGUIX_EXAMPLE_PROJECT_CHAT_HPP
#define IMGUIX_EXAMPLE_PROJECT_CHAT_HPP

#include <algorithm>
#include "AttachmentPreview.hpp"
#include "AttachmentWorker.hpp"
#include "ProjectStore.hpp"
#include "ChatDemoLabels.hpp"
#include <imguix/widgets/chat/chat.hpp>
#include <imguix/widgets/chat/chat_clipboard_export.hpp>
#include <imguix/widgets/chat/chat_files.hpp>
#include <imguix/widgets/chat/chat_win32.hpp>

namespace ImGuiX::Example {

    /// \brief One window, one project, one outstanding user command. Workers never capture this UI.
    class ProjectChat {
        using Action = Widgets::ChatAttachmentAction;
        using Purpose = Media::AttachmentPurpose;
        using Error = Media::AttachmentError;
        using Ref = ProjectStore::Ref;
        using Reader = Media::AttachmentReader<AssetId>;
        using Card = Widgets::ChatAttachment;

        struct Output {
            std::optional<Ref> resource;
            Media::File preview;
#if defined(_WIN32)
            std::optional<Widgets::ChatClipboardExportWin32> clipboard;
#else
            std::string text;
#endif
        };

    public:
        /// \brief Bind an already opened store, transient decoder and renderer.
        /// \param store Project owner, outliving the UI and its queue.
        /// \param cache Temporary media worker, outliving this controller.
        /// \param views Render-context texture owner.
        /// \param window Native owner for Windows clipboard and file dialogs.
        ProjectChat(ProjectStore& store, Media::MediaCache& cache, Media::ImageViews& views, void* window)
            : m_store(store), m_cache(cache), m_views(views), m_window(window),
              m_access(store.access()), m_reader(m_access, m_worker.dispatch()) {
            Widgets::ChatMessage start{"assets", "Project", {}, {}};
            for (const auto& ref : store.list()) start.attachments.push_back(bind(ref));
            m_history.push_back(std::move(start));
            m_config.max_files = 12;
            m_config.max_total_bytes = 32 * 1024 * 1024;
            m_state.focus_editor = true;
            m_hooks.on_attachment_action = [this](std::string key, Action action) { begin(key, action); };
            m_hooks.can_attachment_action = [this](const auto& key, Action action) {
                if (action == Action::SaveAs || !authorized(key, purpose(action))) return false;
                const auto& info = m_cards.at(key).info;
#if !defined(_WIN32)
                if (action == Action::CopyContent && info.media_type != "text/plain") return false;
#endif
                return action != Action::SaveToProject || !info.persistent;
            };
            m_hooks.attachment_status = [this](const auto& card) {
                if (!authorized(card.id, Purpose::Preview)) return tr("Revoked", u8"Доступ отозван");
                return m_cards.at(card.id).info.persistent ? tr("Saved", u8"В проекте")
                                                         : tr("Temporary", u8"Временно");
            };
            m_hooks.paste_attachment_link = [this](std::string link) {
                if (link.rfind("ix-project:", 0) != 0) return false;
                if (available()) schedule({}, Action::Reattach, m_reader.resolveLink(std::move(link)));
                return true; // Never fall back to inserting an invalid project link as text.
            };
            m_hooks.queue_pasted_file = [this](Widgets::ChatFile file) {
                if (!available()) return;
                import([file = std::move(file)]() mutable {
                    return std::optional<Widgets::ChatFile>(std::move(file));
                });
            };
            m_hooks.release = [this](const auto& card) {
                if (card.id == m_active) {
                    // A save can have published by now. Other cards need its new generation.
                    if (m_action == Action::SaveToProject) m_active.clear();
                    else cancel();
                }
                release(card.id);
            };
            m_hooks.can_submit = [this] {
                if (m_job.valid()) return false;
                for (const auto& card : m_state.draft.attachments)
                    if (!authorized(card.id, Purpose::Reattach)) return false;
                return true;
            };
            m_hooks.submit = [this](const auto& draft) {
                m_history.push_back({"m-" + std::to_string(m_history.size()), tr("You", u8"Вы"),
                                     draft.text, draft.attachments});
                return true; // Transfer the existing keys. No payload was read.
            };
#if defined(_WIN32)
            m_hooks.pick_files = [this] {
                if (!available()) return;
                const auto path = Widgets::PickChatPathWin32(static_cast<HWND>(m_window));
                if (!path) return;
                import([path = *path, limits = m_config] { return Widgets::ReadChatFile(path, limits); });
            };
            m_hooks.queue_clipboard_image = [this] {
                auto raw = Widgets::CopyChatClipboardWin32(static_cast<HWND>(m_window), 65 * 1024 * 1024);
                if (!raw) return false;
                if (available()) import([image = std::move(*raw), limit = m_config.max_image_bytes] {
                    return Widgets::ConvertChatClipboardWin32(image, limit);
                });
                return true;
            };
#endif
        }

        ~ProjectChat() { cancel(); }

        /// \brief Render the example and deliver completed, still-authorized results.
        /// \param russian Use Russian UI labels.
        void draw(bool russian) {
            m_russian = russian;
            localize();
            poll();
            flushReleased();
            ImGui::TextWrapped("%s", tr(
                "Right-click a card to copy, attach again or save. Only saved resources survive restart.",
                u8"Правая кнопка мыши открывает меню. После перезапуска останутся только сохранённые ресурсы."));
            ImGui::TextWrapped("%s", tr("Paste an internal link with Ctrl+V in Auto mode. Local example, no uploads.",
                                         u8"Вставьте ссылку через Ctrl+V в режиме «Авто». Демо работает локально."));
            if (m_job.valid()) ImGui::TextDisabled("%s", tr("Working... Please wait.", u8"Обработка… Подождите."));
            else if (!m_status.empty()) ImGui::TextWrapped("%s", m_status.c_str());
            ImGui::Separator();
            Widgets::DrawChat("project", m_state, m_history, m_hooks, m_config);
            drawPreview();
        }

    private:
        /// \brief Choose the active locale.
        /// \param en English text.
        /// \param ru Russian text.
        /// \return Selected string literal.
        const char* tr(const char* en, const char* ru) const { return m_russian ? ru : en; }

        /// \brief Update only borrowed strings with static lifetime.
        void localize() {
            m_history.front().author = tr("Project", u8"Проект");
            m_config.labels = chatLabels(m_russian);
        }

        /// \brief Map a visible command to the specific authorization it requires.
        /// \param action Chosen menu item.
        /// \return Intended host operation.
        static Purpose purpose(Action action) {
            switch (action) {
                case Action::Open: return Purpose::Preview;
                case Action::CopyContent: return Purpose::Clipboard;
                case Action::CopyLink: return Purpose::CopyLink;
                case Action::Reattach: return Purpose::Reattach;
                case Action::SaveToProject: return Purpose::SaveToProject;
                default: return Purpose::SaveAs;
            }
        }

        /// \brief Recheck a card without an I/O call.
        /// \param key Local occurrence.
        /// \param use Requested operation.
        /// \return True when the current snapshot can be used.
        bool authorized(const std::string& key, Purpose use) const {
            auto it = m_cards.find(key);
            return it != m_cards.end() && m_access.validate(it->second, use) == Error::None;
        }

        /// \brief Allocate one independent occurrence for a reusable resource.
        /// \param ref Verified metadata.
        /// \return Chat card to display.
        Card bind(const Ref& ref) {
            const auto key = "card-" + std::to_string(++m_seq);
            m_cards.emplace(key, ref);
            return {key, ref.info.name, static_cast<std::size_t>(ref.info.size)};
        }

        /// \brief Release a single card. Never destroy a shared or saved resource.
        /// \param key Local occurrence.
        void release(const std::string& key) {
            const auto it = m_cards.find(key);
            if (it == m_cards.end()) return;
            auto id = it->second.id;
            const auto saved = it->second.info.persistent;
            m_cards.erase(it);
            if (!saved) m_released.push_back(std::move(id));
            flushReleased();
        }

        /// \brief A pasted link may be acquiring another card for the resource being removed.
        void flushReleased() {
            if (m_job.valid()) return;
            for (const auto& id : m_released) {
                const auto used = std::any_of(m_cards.begin(), m_cards.end(), [&](const auto& pair) {
                    return pair.second.id.token == id.token;
                });
                if (!used) m_worker.submit([&store = m_store, id] { store.releaseTemporary(id); });
            }
            m_released.clear();
        }

        /// \brief Bound the demo to a single pending user action.
        /// \return True if the next action can be accepted.
        bool available() {
            if (m_job.valid()) {
                m_state.error = Widgets::ChatError::Storage;
                return false;
            }
            m_state.error = Widgets::ChatError::None;
            m_status.clear();
            return true;
        }

        /// \brief Queue file reading or image encoding, followed by bounded validation.
        /// \tparam Read Nullary source of a ChatFile.
        /// \param read Own the selected path or raw clipboard snapshot.
        template<class Read>
        void import(Read read) {
            m_action = Action::Reattach;
            m_active.clear();
            m_job = m_worker.submit([read = std::move(read), &store = m_store, &cache = m_cache]() mutable {
                auto file = read();
                if (!file) throw Error::Invalid;
                auto bytes = std::make_shared<const Media::Bytes>(std::move(file->bytes));
                if (!cache.preview(file->name, bytes)->get().file) throw Error::Invalid;
                const auto id = store.add(file->name, bytes);
                Output result;
                result.resource = Ref{id, store.access().describe(id, Purpose::Reattach, std::atomic_bool{false})};
                return result;
            });
        }

        /// \brief Route only an explicit user command through the reader.
        /// \param key Local card occurrence.
        /// \param action Requested operation.
        void begin(const std::string& key, Action action) {
            const auto use = purpose(action);
            if (!available() || !authorized(key, use)) return;
            auto id = m_cards.at(key).id;
            if (action == Action::Open) {
                m_preview.reset();
                m_open_now = true;
            }
            if (action == Action::CopyLink) schedule(key, action, m_reader.makeLink(id));
            else if (action == Action::Open || action == Action::CopyContent)
                schedule(key, action, m_reader.read(id, use));
            else schedule(key, action, m_reader.describe(id, use));
        }

        /// \brief Continue in FIFO order after the reader task, never waiting on the UI.
        /// \param key Source card, empty for an external link.
        /// \param action Authorized command.
        /// \param request Reader operation already queued on this worker.
        void schedule(std::string key, Action action, Reader::Request request) {
            m_active = std::move(key);
            m_action = action;
            m_request = request;
            m_job = m_worker.submit([request, action, &store = m_store, &cache = m_cache] {
                const auto data = request.poll();
                if (data.error != Error::None) throw data.error;
                Output result;
                result.resource = data.resource;
                const auto& ref = *data.resource;
                if (action == Action::SaveToProject) {
                    store.save(ref);
                    result.resource->info = store.access().describe(
                        ref.id, Purpose::SaveToProject, std::atomic_bool{false});
                } else if (action == Action::Open) {
                    result.preview = cache.preview(ref.info.name, data.bytes)->get().file;
                    if (!result.preview) throw Error::Invalid;
                } else if (action == Action::CopyLink || action == Action::CopyContent) {
                    if (action == Action::CopyContent && ref.info.media_type != "text/plain") {
#if defined(_WIN32)
                        auto image = cache.preview(ref.info.name, data.bytes)->get().file;
                        if (!image) throw Error::Invalid;
                        auto formats = Widgets::EncodeChatClipboardImage(image->width, image->height, image->rgba);
                        if (!formats) throw Error::Limit;
                        result.clipboard = Widgets::ChatClipboardExportWin32::image(*formats);
#else
                        throw Error::Unavailable;
#endif
                    } else {
                        const auto text = action == Action::CopyLink ? data.link :
                            std::string(data.bytes->begin(), data.bytes->end());
#if defined(_WIN32)
                        result.clipboard = Widgets::ChatClipboardExportWin32::text(text);
#else
                        result.text = text;
#endif
                    }
                }
                return result;
            });
        }

        /// \brief Deliver one result only while its card, generation and permissions remain valid.
        void poll() {
            if (!m_job.valid() || m_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            m_request = {};
            try {
                auto result = m_job.get();
                if (!result.resource) {
                    m_status = tr("Access revoked", u8"Доступ отозван");
                    return;
                }
                const auto& ref = *result.resource;
                if (!m_active.empty() && !m_cards.count(m_active)) return;
                const auto status = m_access.validate(ref, purpose(m_action));
                if (status != Error::None) throw status;
                if (m_action == Action::Open) {
                    m_file = std::move(result.preview);
                } else if (m_action == Action::Reattach) {
                    auto card = bind(ref);
                    if (!Widgets::AttachChatReference(m_state, card, m_config)) release(card.id);
                } else if (m_action == Action::SaveToProject) {
                    for (auto& pair : m_cards)
                        if (pair.second.id.token == ref.id.token) pair.second = ref;
                    m_status = tr("Saved. Existing links still work.", u8"Сохранено. Старые ссылки работают.");
                } else {
#if defined(_WIN32)
                    if (!result.clipboard || !result.clipboard->publish(static_cast<HWND>(m_window)))
                        throw Error::Unavailable;
#else
                    ImGui::SetClipboardText(result.text.c_str());
#endif
                    m_status = m_action == Action::CopyContent ? tr("Contents copied", u8"Содержимое скопировано") :
                        ref.info.persistent ? tr("Project link copied", u8"Ссылка на ресурс проекта скопирована") :
                        tr("Temporary link copied. Save before exit.", u8"Ссылка временная. Сохраните ресурс до выхода.");
                }
            } catch (Error error) {
                m_status = error == Error::Denied ? tr("Access denied", u8"Доступ запрещён") :
                    error == Error::Missing ? tr("Unknown project link", u8"Ссылка не найдена в этом проекте") :
                    error == Error::Invalid ? tr("Invalid content", u8"Повреждённые данные") :
                    tr("Could not complete the request", u8"Не удалось выполнить запрос");
            } catch (...) {
                m_status = tr("Project storage error", u8"Ошибка хранилища проекта");
            }
        }

        /// \brief Suppress results on close, removal or disposal of this conversation.
        void cancel() {
            m_request.cancel();
            m_request = {};
            m_job = {};
            m_active.clear();
            m_file.reset();
            m_open_now = false;
        }

        /// \brief Recheck live previews and separate access revocation from removing a card.
        void drawPreview() {
            if (m_action != Action::Open || m_active.empty()) return;
            if (!m_preview.begin(tr("Preview", u8"Просмотр"), m_cards.at(m_active).info.name, m_open_now, m_russian)) {
                cancel();
                return;
            }
            m_open_now = false;
            if (!authorized(m_active, Purpose::Preview)) {
                m_file.reset();
                ImGui::TextUnformatted(tr("Access denied", u8"Доступ запрещён"));
            } else if (m_job.valid()) {
                ImGui::TextUnformatted(tr("Loading...", u8"Загрузка..."));
            } else if (!m_file) {
                ImGui::TextWrapped("%s", m_status.c_str());
                if (ImGui::Button(tr("Retry", u8"Повторить"))) begin(m_active, Action::Open);
            } else if (ImGui::Button(tr("Revoke project access", u8"Отозвать доступ к ресурсу"))) {
                auto id = m_cards.at(m_active).id;
                ImGui::CloseCurrentPopup();
                cancel();
                m_job = m_worker.submit([&store = m_store, id] { store.revoke(id); return Output{}; });
            } else {
                m_preview.content(m_file, m_views, m_russian, false);
            }
            ImGui::EndPopup();
        }

        ProjectStore& m_store;
        Media::MediaCache& m_cache;
        Media::ImageViews& m_views;
        void* m_window;
        Media::AttachmentAccess<AssetId> m_access;
        AttachmentWorker m_worker;
        Reader m_reader;
        Widgets::ChatState m_state;
        Widgets::ChatConfig m_config;
        Widgets::ChatHooks m_hooks;
        std::vector<Widgets::ChatMessage> m_history;
        std::map<std::string, Ref> m_cards;
        std::vector<AssetId> m_released;
        std::size_t m_seq = 0;
        bool m_russian = false;
        Reader::Request m_request;
        std::future<Output> m_job;
        std::string m_active, m_status;
        Action m_action = Action::Open;
        AttachmentPreview m_preview;
        Media::File m_file;
        bool m_open_now = false;
    };

} // namespace ImGuiX::Example
#endif
