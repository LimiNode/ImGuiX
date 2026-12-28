#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "chat_controller.hpp"
#include <imguix/widgets/chat/chat_files.hpp>
#include <imguix/widgets/chat/chat_win32.hpp>
#include <imguix/extensions/media/sfml_textures.hpp>
#include <imguix/utils/path_utils.hpp>
#include <random>
#include <imgui-SFML.h>
#include <imgui.h>
#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/System/Clock.hpp>
#include <SFML/System/String.hpp>
#include <SFML/Window/Event.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ImGuiX;
using namespace ImGuiX::Widgets;
using namespace ImGuiX::Media;

namespace {

ChatLabels labels(bool russian) {
    ChatLabels result;
    if (russian) {
        result.attach = u8"Прикрепить файл";
        result.remove = u8"Удалить";
        result.send = u8"Отправить";
        result.paste = u8"Вставка";
        result.modes[0] = u8"Авто";
        result.modes[1] = u8"Текст в сообщение";
        result.modes[2] = u8"TXT-файл";
        result.errors[1] = u8"Неподдерживаемый файл или неверный UTF-8";
        result.errors[2] = u8"Файл слишком большой";
        result.errors[3] = u8"Слишком много вложений";
        result.errors[4] = u8"Не удалось сохранить вложение";
        result.errors[5] = u8"Сообщение отклонено";
        result.errors[6] = u8"Не удалось прочитать буфер обмена";
        result.errors[7] = u8"Не удалось открыть выбор файла";
        result.errors[8] = u8"Превышен общий размер вложений";
    }
    return result;
}

std::string attachmentName(const ChatDraft& draft, std::size_t index) {
    return index < draft.attachments.size() ? draft.attachments[index].name : "attachment";
}

} // namespace

int main() {
    sf::RenderWindow window(sf::VideoMode({1100, 760}), "ImGuiX Chat Media Preview");
    window.setFramerateLimit(60);
    if (!ImGui::SFML::Init(window, false)) {
        std::cerr << "ImGui::SFML::Init failed\n";
        return 1;
    }

    // Keep demo styling local to this standalone ImGui context.
    ImGui::GetIO().IniFilename = nullptr;
    auto& style = ImGui::GetStyle();
    style.FrameRounding = 5.f;
    style.PopupRounding = 8.f;
    style.WindowPadding = {16.f, 14.f};
    style.FramePadding = {9.f, 6.f};
    style.ItemSpacing = {9.f, 7.f};
    style.Colors[ImGuiCol_WindowBg] = ImVec4(.065f, .083f, .115f, 1.f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(.09f, .115f, .155f, 1.f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(.125f, .167f, .228f, 1.f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(.65f, .72f, .82f, 1.f);
    style.Colors[ImGuiCol_Button] = ImVec4(.14f, .32f, .55f, 1.f);
    const auto path = ImGuiX::Utils::resolveExecPath("data/resources/fonts/NotoSans-Regular.ttf");
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path)) ||
        !ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 17.0f, nullptr, ImGui::GetIO().Fonts->GetGlyphRangesCyrillic()) ||
        !ImGui::SFML::UpdateFontTexture()) {
        std::cerr << "Could not load the demo's Cyrillic font\n";
        ImGui::SFML::Shutdown();
        return 2;
    }
    const auto root = std::filesystem::temp_directory_path() /
        ("imguix-chat-demo-" + std::to_string(std::random_device{}()));
    if (!std::filesystem::create_directory(root)) {
        ImGui::SFML::Shutdown();
        return 3;
    }
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
    } cleanup{root};
    std::filesystem::create_directories(root / "resources");

    MediaOptions options;
    options.resource_root = root / "resources";
    options.temp_root = root / "temp";
    options.scope = "chat-demo";
    options.max_pending = 16;
    options.max_decoded_bytes = 160 * 1024 * 1024;
    MediaCache cache(options);
    SfmlTextures textures;
    ImageViews views([&](const MediaFile& f) { return textures.upload(f); },
                     [&](ImTextureID id) { textures.release(id); });

    bool russian = false;
    Example::ChatController chat(cache, views,
        [&](const ChatDraft& draft, const std::vector<File>& files) {
            ChatMessage sent{
                "local-" + std::to_string(chat.history.size() + 1),
                russian ? u8"Вы" : "You", draft.text, {}};
            for (std::size_t i = 0; i < files.size(); ++i) {
                const auto ref = sent.id + "-" + std::to_string(i);
                chat.receive(ref, chat.items.at(draft.attachments[i].id));
                sent.attachments.push_back({ref, attachmentName(draft, i), files[i]->bytes.size()});
            }
            chat.history.push_back(std::move(sent));
            chat.history.push_back({
                "reply-" + std::to_string(chat.history.size() + 1),
                russian ? u8"Поддержка" : "Support",
                russian ? u8"Спасибо. Сообщение принято в локальном демо. Файлы остались на этом компьютере."
                       : "Message received in the local demo. Your files stayed on this computer.",
                {}});
            return true;
        });

    // Text and attachment geometry are immutable here, except on language changes.
    chat.hooks.layout_revision = [&](const ChatMessage&) { return std::size_t(russian); };
    chat.config.max_files = 12;
    chat.config.max_total_bytes = 32 * 1024 * 1024;
    chat.state.focus_editor = true;
#if defined(_WIN32)
    const HWND owner = reinterpret_cast<HWND>(window.getNativeHandle());
    std::vector<std::weak_ptr<const ChatClipboardImage>> snapshots;
    chat.hooks.queue_clipboard_image = [&]() {
        // Count raw DIBs separately from encoded files and decoded textures. Removed
        // cards may still be owned by a running encoder, failed ones by Retry.
        snapshots.erase(std::remove_if(snapshots.begin(), snapshots.end(),
            [](const auto& ref) { return ref.expired(); }), snapshots.end());
        std::size_t remaining = 96 * 1024 * 1024;
        for (const auto& ref : snapshots)
            if (auto held = ref.lock()) remaining -= held->data.size();
        const bool full = chat.state.draft.attachments.size() >= chat.config.max_files;
        std::optional<ChatClipboardImage> raw;
        try {
            raw = CopyChatClipboardWin32(owner, full ? 0 : (std::min)(remaining, std::size_t(65) * 1024 * 1024));
        } catch (const std::length_error&) {
            chat.state.error = full ? ChatError::TooMany : ChatError::TooLarge;
            return true;
        }
        if (!raw) return false;
        chat.batch.clear();
        // Keep a single immutable snapshot across worker dispatch and an explicit retry.
        auto image = std::make_shared<const ChatClipboardImage>(std::move(*raw));
        snapshots.emplace_back(image);
        chat.queue("clipboard.png", [image, limit = chat.config.max_image_bytes] {
            auto file = ConvertChatClipboardWin32(*image, limit);
            if (!file) throw MediaError::Invalid;
            return std::move(file->bytes);
        });
        return true;
    };
    chat.hooks.pick_files = [&]() { chat.queueFiles(PickChatPathsWin32(owner)); };
#else
    // The disabled paperclip indicates that this demo has no native picker on other platforms.
#endif

    const auto localize = [&] {
        chat.russian = russian;
        window.setTitle(russian ? sf::String(L"ImGuiX - Чат с поддержкой") : sf::String("ImGuiX Chat Media Preview"));
        chat.config.labels = labels(russian);
        chat.history[0].author = chat.history[1].author = russian ? u8"Поддержка" : "Support";
        chat.history[0].text = russian ?
            u8"Вставьте текст или снимок через Ctrl+V либо выберите файлы скрепкой. Поддерживаются PNG, JPEG, TXT и LOG." :
            "Paste text or a screenshot with Ctrl+V, or use the paperclip to attach PNG, JPEG, TXT and LOG files.";
        chat.history[1].text = russian ?
            u8"Нажмите на вложение для просмотра. Enter добавляет строку, Ctrl+Enter отправляет сообщение." :
            "Click an attachment to preview it. Press Enter for a new line or Ctrl+Enter to send.";
    };
    chat.history = {{"welcome", {}, {}, {}}, {"tips", {}, {}, {}}};
    localize();

    sf::Clock delta;
    bool quit = false;
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            ImGui::SFML::ProcessEvent(window, *event);
            if (event->is<sf::Event::Closed>()) quit = true;
        }
        if (quit) break;
        ImGui::SFML::Update(window, delta.restart());
        ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
        ImGui::Begin("##chat-demo", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        const float header_right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        const char* language = russian ? "English" : u8"Русский";
        const float button = ImGui::CalcTextSize(language).x + ImGui::GetStyle().FramePadding.x * 2.f;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(russian ? u8"Чат с поддержкой" : "Support chat");
        if (ImGui::GetContentRegionAvail().x > ImGui::GetItemRectSize().x + button + ImGui::GetStyle().ItemSpacing.x) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(header_right-button);
        }
        if (ImGui::Button(language)) {
            russian = !russian;
            localize();
        }
#if !defined(_WIN32)
        ImGui::TextDisabled("%s", russian ? u8"Выбор файлов и вставка изображений в этом демо доступны в Windows."
            : "This demo connects image paste and the file picker on Windows.");
#endif
        ImGui::TextDisabled(russian ? u8"Вложения %zu / %zu   |   До %zu МиБ на сообщение"
                                   : "Attachments %zu / %zu   |   Up to %zu MiB per message",
                            chat.state.draft.attachments.size(), chat.config.max_files,
                            chat.config.max_total_bytes / 1024 / 1024);
        ImGui::TextWrapped("%s", russian ?
            u8"Локальное демо. Уберите из снимков и журналов пароли, токены и личные данные." :
            "Local demo. Remove passwords, tokens and personal details from screenshots and logs.");
        ImGui::Separator();
        chat.draw("support-chat", russian ? u8"Предпросмотр вложения" : "Attachment preview");
        ImGui::End();
        window.clear();
        ImGui::SFML::Render(window);
        views.afterRender();
        window.display();
    }

    views.clear();
    ImGui::SFML::Shutdown();
    window.close();
    return 0;
}
