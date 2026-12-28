#include "../examples/chat_media/chat_controller.hpp"
#include "../examples/chat_media/message_images.hpp"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <filesystem>
#include <iostream>
#include <random>
#include <unordered_set>

namespace fs = std::filesystem;
using namespace ImGuiX;
using namespace ImGuiX::Widgets;
using namespace ImGuiX::Media;

int measure(std::size_t capacity, std::unordered_set<int>& drawn) {
    constexpr int count = 40;
    const auto root = fs::temp_directory_path() / ("ix259-markdown-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    MediaOptions opts;
    opts.resource_root = root / "assets";
    opts.temp_root = root / "cache";
    opts.scope = "history";
    fs::create_directory(opts.resource_root);
    MediaCache cache(opts);
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {470, 450};
    io.IniFilename = nullptr;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    io.Fonts->SetTexID(ImTextureID(20));
    int uploads = 0, releases = 0, visible = 0, calls = 0;
    bool saw_last = false;
    float scroll = 0, limit = 0;
    {
        ImageViews views([&](const MediaFile& file) {
            ++uploads;
            return ImTextureID(100 + file.rgba[0]);
        }, [&](ImTextureID) { ++releases; }, capacity);
        Example::ChatController chat(cache, views, {});
        std::vector<std::unique_ptr<Example::MessageBody>> bodies;
        for (int i = 0; i < count; ++i) {
            Bytes png, rgb(16 * 16 * 3, static_cast<std::uint8_t>(i));
            if (!stbi_write_png_to_func([](void* dest, void* data, int length) {
                auto& out = *static_cast<Bytes*>(dest);
                auto* ptr = static_cast<std::uint8_t*>(data);
                out.insert(out.end(), ptr, ptr + length);
            }, &png, 16, 16, 3, rgb.data(), 16 * 3)) return 2;
            auto file = cache.stage("test.png", std::move(png));
            if (!file->get().file) return 3;
            bodies.emplace_back(std::make_unique<Example::MessageBody>(views, Example::MessageImages{{"img",file}}));
            chat.history.push_back({std::to_string(i), "Support", "![preview](attachment:img)", {}});
        }
        if (capacity == 32) {
            // Fixed messages with fully loaded images have stable heights.
            chat.hooks.layout_revision = [](const ChatMessage&) { return std::size_t{1}; };
        }
        chat.hooks.render_text = [&](const ChatMessage& msg) {
            ++calls;
            bodies.at(std::stoi(msg.id))->draw(msg);
            if (msg.id == "0" || msg.id == "39") {
                scroll = ImGui::GetScrollY();
                limit = ImGui::GetScrollMaxY();
                ImGui::SetScrollY(limit);
            }
        };
        for (int frame = 0; frame < 10; ++frame) {
            calls = 0;
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0,0});
            ImGui::SetNextWindowSize(io.DisplaySize);
            ImGui::Begin("History");
            chat.draw("review");
            ImGui::End();
            ImGui::Render();
            drawn.clear();
            for (const auto* list : ImGui::GetDrawData()->CmdLists) {
                for (const auto& cmd : list->CmdBuffer) {
                    const auto tex = static_cast<int>(cmd.GetTexID());
                    if (cmd.ElemCount && tex >= 100 && tex < 100 + count) drawn.insert(tex);
                }
            }
            visible = static_cast<int>(drawn.size());
            saw_last = drawn.count(100 + count - 1) != 0;
            views.afterRender();
        }
        std::cout << "capacity=" << capacity << " calls_in_last_frame=" << calls
                  << " scroll=" << scroll << "/" << limit << " uploads=" << uploads
                  << " releases=" << releases << " drawn=" << visible << " last_image=" << saw_last << '\n';
    }
    ImGui::DestroyContext();
    if (limit < 100 || scroll < limit - 1 || (capacity == 32 && calls >= count / 2)) return 4;
    return saw_last ? 0 : 5;
}

int main() {
    std::unordered_set<int> small, control;
    if (measure(32, small) || measure(64, control)) return 1;
    if (control.empty() || small != control) {
        std::cerr << "Different visible images with 32 and 64 texture slots\n";
        return 2;
    }
}
