#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "ChatDemoStyle.hpp"
#include "ProjectChat.hpp"
#include <imguix/extensions/media/sfml_textures.hpp>
#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/System/Clock.hpp>
#include <SFML/Window/Event.hpp>
#include <iostream>

namespace {

    /// \brief Supply two disposable in-memory assets without opening any user document.
    /// \param store One private project.
    void seed(ImGuiX::Example::ProjectStore& store) {
        using namespace ImGuiX;
        const std::string text = u8"One resource can have several cards.\nОдин ресурс может иметь несколько карточек.\n";
        store.add("notes.txt", std::make_shared<const Media::Bytes>(text.begin(), text.end()));
        Widgets::ChatRgb pixels{640, 320, {}};
        pixels.pixels.reserve(std::size_t(pixels.width) * pixels.height * 3);
        for (int y = 0; y < pixels.height; ++y) {
            for (int x = 0; x < pixels.width; ++x) {
                const auto band = (x / 80 + y / 40) % 2;
                pixels.pixels.push_back(std::uint8_t(24 + (x * 70) / pixels.width));
                pixels.pixels.push_back(std::uint8_t(78 + (y * 100) / pixels.height));
                pixels.pixels.push_back(std::uint8_t(band ? 190 : 216));
            }
        }
        auto png = Widgets::EncodeChatPng(pixels, 1024 * 1024);
        if (!png) throw std::runtime_error("Cannot encode example image");
        store.add("tiles.png", std::make_shared<const Media::Bytes>(std::move(png->bytes)));
    }

    /// \brief Render a project opened once for this process.
    /// \param root Dedicated example directory, reused on subsequent launches.
    /// \return Exit status.
    int run(const std::filesystem::path& root) {
        using namespace ImGuiX;
        Example::ProjectStore store(root / "catalog");
        if (store.list().empty()) seed(store);
        Media::MediaOptions options;
        options.resource_root = root / "assets";
        options.temp_root = root / "temp";
        options.scope = "project-example";
        std::filesystem::create_directories(options.resource_root);
        Media::MediaCache cache(options);
        sf::RenderWindow window(sf::VideoMode({1100, 760}), "ImGuiX - Project attachments");
        window.setFramerateLimit(60);
        if (!ImGui::SFML::Init(window, false)) return 1;
        if (!Example::setupChatStyle()) {
            ImGui::SFML::Shutdown();
            return 2;
        }
        Media::SfmlTextures textures;
        Media::ImageViews views([&](const auto& file) { return textures.upload(file); },
                                [&](ImTextureID id) { textures.release(id); });
        void* owner = nullptr;
#if defined(_WIN32)
        owner = reinterpret_cast<void*>(window.getNativeHandle());
#endif
        Example::ProjectChat chat(store, cache, views, owner);
        bool russian = false;
        bool quit = false;
        sf::Clock delta;
        while (!quit) {
            while (const auto event = window.pollEvent()) {
                ImGui::SFML::ProcessEvent(window, *event);
                if (event->is<sf::Event::Closed>()) quit = true;
            }
            if (quit) break;
            ImGui::SFML::Update(window, delta.restart());
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            ImGui::Begin("##project", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
            if (ImGui::Button(russian ? "English" : u8"Русский")) russian = !russian;
            ImGui::SameLine();
            ImGui::TextWrapped("%s", russian ? u8"Вложения проекта" : "Project attachments");
            chat.draw(russian);
            ImGui::End();
            window.clear();
            ImGui::SFML::Render(window);
            views.afterRender();
            window.display();
        }
        views.clear();
        ImGui::SFML::Shutdown();
        return 0;
    }
} // namespace

int main(int argc, char** argv) {
    try {
        namespace fs = std::filesystem;
        return run(fs::absolute(argc > 1 ? fs::u8path(argv[1]) : fs::path("chat-attachments-project")));
    } catch (...) {
        std::cerr << "Cannot open the attachment demo. Check the project directory and its catalog.\n";
        return 3;
    }
}
