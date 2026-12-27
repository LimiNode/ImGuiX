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
#include <SFML/Window/Event.hpp>

#include <filesystem>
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
        result.attach = u8"\u041f\u0440\u0438\u043a\u0440\u0435\u043f\u0438\u0442\u044c \u0444\u0430\u0439\u043b";
        result.remove = u8"\u0423\u0434\u0430\u043b\u0438\u0442\u044c";
        result.send = u8"\u041e\u0442\u043f\u0440\u0430\u0432\u0438\u0442\u044c";
        result.paste = u8"\u0412\u0441\u0442\u0430\u0432\u043a\u0430";
        result.modes[0] = u8"\u0410\u0432\u0442\u043e";
        result.modes[1] = u8"\u0422\u0435\u043a\u0441\u0442 \u0432 \u0441\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u0435";
        result.modes[2] = u8"TXT-\u0444\u0430\u0439\u043b";
        result.errors[1] = u8"\u041d\u0435\u043f\u043e\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u0435\u043c\u044b\u0439 \u0444\u0430\u0439\u043b \u0438\u043b\u0438 \u043d\u0435\u0432\u0435\u0440\u043d\u044b\u0439 UTF-8";
        result.errors[2] = u8"\u0424\u0430\u0439\u043b \u0441\u043b\u0438\u0448\u043a\u043e\u043c \u0431\u043e\u043b\u044c\u0448\u043e\u0439";
        result.errors[3] = u8"\u0421\u043b\u0438\u0448\u043a\u043e\u043c \u043c\u043d\u043e\u0433\u043e \u0432\u043b\u043e\u0436\u0435\u043d\u0438\u0439";
        result.errors[4] = u8"\u041d\u0435 \u0443\u0434\u0430\u043b\u043e\u0441\u044c \u0441\u043e\u0445\u0440\u0430\u043d\u0438\u0442\u044c \u0432\u043b\u043e\u0436\u0435\u043d\u0438\u0435";
        result.errors[5] = u8"\u0421\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u0435 \u043e\u0442\u043a\u043b\u043e\u043d\u0435\u043d\u043e";
        result.errors[6] = u8"\u041d\u0435 \u0443\u0434\u0430\u043b\u043e\u0441\u044c \u043f\u0440\u043e\u0447\u0438\u0442\u0430\u0442\u044c \u0431\u0443\u0444\u0435\u0440 \u043e\u0431\u043c\u0435\u043d\u0430";
        result.errors[7] = u8"\u041d\u0435 \u0443\u0434\u0430\u043b\u043e\u0441\u044c \u043e\u0442\u043a\u0440\u044b\u0442\u044c \u0432\u044b\u0431\u043e\u0440 \u0444\u0430\u0439\u043b\u0430";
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

    const auto path = ImGuiX::Utils::resolveExecPath("data/resources/fonts/NotoSans-Regular.ttf");
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path)) ||
        !ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 17.0f) ||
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
    MediaCache cache(options);
    SfmlTextures textures;
    ImageViews views([&](const MediaFile& f) { return textures.upload(f); },
                     [&](ImTextureID id) { textures.release(id); });

    bool russian = false;
    Example::ChatController chat(cache, views,
        [&](const ChatDraft& draft, const std::vector<File>& files) {
            ChatMessage sent{
                "local-" + std::to_string(chat.history.size() + 1),
                russian ? u8"\u0412\u044b" : "You", draft.text, {}};
            for (std::size_t i = 0; i < files.size(); ++i) {
                const auto ref = sent.id + "-" + std::to_string(i);
                chat.receive(ref, chat.items.at(draft.attachments[i].id));
                sent.attachments.push_back({ref, attachmentName(draft, i), files[i]->bytes.size()});
            }
            chat.history.push_back(std::move(sent));
            chat.history.push_back({
                "reply-" + std::to_string(chat.history.size() + 1),
                russian ? u8"\u041f\u043e\u0434\u0434\u0435\u0440\u0436\u043a\u0430" : "Support",
                russian ? u8"\u0421\u043f\u0430\u0441\u0438\u0431\u043e. \u041b\u043e\u043a\u0430\u043b\u044c\u043d\u044b\u0439 demo \u043f\u0440\u0438\u043d\u044f\u043b \u0441\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u0435. \u0417\u0434\u0435\u0441\u044c \u043c\u043e\u0436\u043d\u043e \u043f\u043e\u0434\u043a\u043b\u044e\u0447\u0438\u0442\u044c \u0442\u0440\u0430\u043d\u0441\u043f\u043e\u0440\u0442 Engine/API."
                       : "Thanks. This local demo accepted the message. Replace this callback with your Engine/API transport.",
                {}});
            return true;
        });

    chat.config.labels = labels(russian);
#if defined(_WIN32)
    const HWND owner = reinterpret_cast<HWND>(window.getNativeHandle());
    chat.hooks.clipboard_image = [&]() { return GetChatClipboardImageWin32(owner, chat.config); };
    chat.hooks.pick_files = [&]() {
        const auto paths = PickChatPathsWin32(owner);
        for (const auto& path : paths) {
            const auto file = ReadChatFile(path, chat.config);
            if (!file || !chat.attach(*file)) throw std::runtime_error("Unsupported or invalid selected file");
            if (chat.state.draft.attachments.size() >= chat.config.max_files) break;
        }
    };
#else
    chat.hooks.pick_files = []() { throw std::runtime_error("File picker demo is implemented for Windows"); };
    chat.hooks.clipboard_image = []() -> std::optional<ChatFile> { return {}; };
#endif

    chat.history.push_back({"welcome", "Support", "Welcome. Try typing, pressing Ctrl+V with text or an image in the clipboard, selecting a file, and sending the message.", {}});
    chat.history.push_back({"tips", "Support", "PNG, JPEG, TXT and LOG files are accepted. Images pasted from the Windows clipboard are converted to PNG and previewed in the chat.", {}});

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
            chat.config.labels = labels(russian);
            chat.history[0].author = russian ? u8"\u041f\u043e\u0434\u0434\u0435\u0440\u0436\u043a\u0430" : "Support";
            chat.history[0].text = russian ? u8"\u0414\u043e\u0431\u0440\u043e \u043f\u043e\u0436\u0430\u043b\u043e\u0432\u0430\u0442\u044c. \u0412\u0432\u0435\u0434\u0438\u0442\u0435 \u0442\u0435\u043a\u0441\u0442, \u043d\u0430\u0436\u043c\u0438\u0442\u0435 Ctrl+V \u0441 \u0442\u0435\u043a\u0441\u0442\u043e\u043c \u0438\u043b\u0438 \u043a\u0430\u0440\u0442\u0438\u043d\u043a\u043e\u0439 \u0432 \u0431\u0443\u0444\u0435\u0440\u0435, \u0432\u044b\u0431\u0435\u0440\u0438\u0442\u0435 \u0444\u0430\u0439\u043b \u0438 \u043e\u0442\u043f\u0440\u0430\u0432\u044c\u0442\u0435 \u0441\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u0435." : "Welcome. Try typing, pressing Ctrl+V with text or an image in the clipboard, selecting a file, and sending the message.";
            chat.history[1].author = russian ? u8"\u041f\u043e\u0434\u0434\u0435\u0440\u0436\u043a\u0430" : "Support";
            chat.history[1].text = russian ? u8"\u041f\u043e\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u044e\u0442\u0441\u044f PNG, JPEG, TXT \u0438 LOG. \u041a\u0430\u0440\u0442\u0438\u043d\u043a\u0430 \u0438\u0437 \u0431\u0443\u0444\u0435\u0440\u0430 Windows \u043f\u0440\u0435\u043e\u0431\u0440\u0430\u0437\u0443\u0435\u0442\u0441\u044f \u0432 PNG \u0438 \u043f\u043e\u043a\u0430\u0437\u044b\u0432\u0430\u0435\u0442\u0441\u044f \u0432 \u043f\u0435\u0440\u0435\u043f\u0438\u0441\u043a\u0435." : "PNG, JPEG, TXT and LOG files are accepted. Images pasted from the Windows clipboard are converted to PNG and previewed in the chat.";
        }
#if !defined(_WIN32)
        ImGui::TextDisabled("%s", russian ? u8"Выбор файлов и вставка изображений в этом демо доступны в Windows."
            : "This demo connects image paste and the file picker on Windows.");
#endif
        ImGui::Separator();
        chat.draw("support-chat", russian ? u8"\u041f\u0440\u0435\u0434\u043f\u0440\u043e\u0441\u043c\u043e\u0442\u0440 \u0432\u043b\u043e\u0436\u0435\u043d\u0438\u044f" : "Attachment preview");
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
