#include "../examples/chat_media/chat_controller.hpp"

#include <imgui.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>

using namespace ImGuiX;
using namespace ImGuiX::Widgets;
using namespace ImGuiX::Media;

#define CHECK(value) do { if (!(value)) { \
    std::cerr << "check failed at " << __LINE__ << ": " #value << '\n'; \
    std::abort(); \
} } while (false)

int main() {
    const auto root = std::filesystem::temp_directory_path() /
        ("imguix-chat-frame-" + std::to_string(std::random_device{}()));
    std::error_code ec;
    CHECK(std::filesystem::create_directory(root));
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(dir, error); }
    } cleanup{root};
    std::filesystem::create_directories(root / "resources", ec);
    CHECK(!ec);

    MediaOptions options;
    options.resource_root = root / "resources";
    options.temp_root = root / "temp";
    options.scope = "frame-test";
    MediaCache cache(options);
    ImageViews views([](const MediaFile&) { return ImTextureID_Invalid; }, [](ImTextureID) {});

    Example::ChatController chat(cache, views,
        [](const ChatDraft& draft, const std::vector<File>& files) {
            return !draft.text.empty() && files.size() == 1;
        });
    chat.attach({"note.txt", {'o', 'k'}});
    chat.history.push_back({"m1", "Test", "A rendered message", {}});

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = {640.0f, 480.0f};
    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    ImGui::NewFrame();
    ImGui::Begin("chat-frame");
    chat.draw("support");
    ImGui::End();
    ImGui::Render();
    CHECK(ImGui::GetDrawData() != nullptr);
    ImGui::DestroyContext();

    std::cout << "Chat frame rendered successfully\n";
}
