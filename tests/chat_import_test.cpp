#include "../examples/chat_media/chat_controller.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

using namespace ImGuiX;
using namespace ImGuiX::Widgets;
using namespace ImGuiX::Media;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(std::to_string(__LINE__) + ": " #test); } while (false)

int main() {
    const auto root = fs::temp_directory_path() / ("ix-import-" + std::to_string(std::random_device{}()));
    REQUIRE(fs::create_directory(root));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    MediaOptions opts;
    opts.resource_root = root / "assets";
    opts.temp_root = root / "cache";
    opts.scope = "work";
    opts.max_decoded_bytes = 16;
    fs::create_directory(opts.resource_root);
    MediaCache cache(opts);
    ImageViews views([](const MediaFile&) { return ImTextureID(100); }, [](ImTextureID) {});
    Example::ChatController chat(cache, views, [](const auto&, const auto&) { return true; });
    const auto ui = std::this_thread::get_id();
    const auto text = root / fs::u8path(u8"Проверка.txt");
    std::ofstream(text) << "ok";
    std::ofstream(root / "bad.log", std::ios::binary).put('\0');
    std::ofstream(root / "big.txt") << "12345";
    chat.config.max_files = 4;
    chat.config.max_text_bytes = 4;
    chat.config.max_total_bytes = 3;
    chat.queueFiles({root / "unsupported.bin", text, root / "bad.log", root / "big.txt", text, text});
    REQUIRE(chat.batch.size() == 6 && chat.state.draft.attachments.size() == 4);
    REQUIRE(chat.batch.front().rejection == ChatError::InvalidFile);
    REQUIRE(chat.batch.back().rejection == ChatError::TooMany);
    REQUIRE(chat.items.at(chat.batch[1].key)->get().file);
    REQUIRE(chat.items.at(chat.batch[2].key)->get().error == MediaError::Invalid);
    REQUIRE(chat.items.at(chat.batch[3].key)->get().error == MediaError::Limit);
    REQUIRE(chat.items.at(chat.batch[4].key)->get().file);
    chat.hooks.open(chat.state.draft.attachments.back());
    REQUIRE(!chat.selected); // Completed worker result still awaits aggregate admission.
    chat.pollImports();
    REQUIRE(!chat.items.count(chat.batch[4].key));
    REQUIRE(!SubmitChatDraft(chat.state, chat.hooks));
    while (chat.state.draft.attachments.size() > 1) RemoveChatAttachment(chat.state, 1, chat.hooks);
    REQUIRE(!chat.attach({"second.txt", {'o', 'k'}}) && chat.state.error == ChatError::TotalSize);
    REQUIRE(SubmitChatDraft(chat.state, chat.hooks));
    REQUIRE(fs::exists(text));

    for (bool reset : {false, true}) {
        std::promise<void> blocked, resume;
        auto gate = resume.get_future().share();
        chat.queue("active.txt", [&, gate] {
            REQUIRE(std::this_thread::get_id() != ui);
            blocked.set_value();
            gate.wait_for(5s);
            return Bytes{'A'};
        });
        REQUIRE(blocked.get_future().wait_for(3s) == std::future_status::ready);
        const auto active = chat.items.at(chat.state.draft.attachments.front().id);
        chat.queue("queued.txt", []() -> Bytes { throw std::runtime_error("cancelled read executed"); });
        const auto queued = chat.items.at(chat.state.draft.attachments.back().id);
        REQUIRE(!chat.hooks.can_submit());
        if (reset) chat.resetConversation();
        else DiscardChatDraft(chat.state, chat.hooks);
        REQUIRE(chat.attach({"new.txt", {'B'}}));
        resume.set_value();
        REQUIRE(active->get().error == MediaError::Cancelled && queued->get().error == MediaError::Cancelled);
        REQUIRE(chat.items.size() == 1 && chat.items.begin()->second->get().file->bytes == Bytes{'B'});
        REQUIRE(SubmitChatDraft(chat.state, chat.hooks));
    }
    const auto image = [](std::uint8_t channel) {
        Bytes png;
        const Bytes pixels(12, channel);
        REQUIRE(stbi_write_png_to_func([](void* dest, void* data, int length) {
            auto& out = *static_cast<Bytes*>(dest);
            const auto* start = static_cast<std::uint8_t*>(data);
            out.insert(out.end(), start, start + length);
        }, &png, 2, 2, 3, pixels.data(), 6));
        return png;
    };
    const auto a = image(100), b = image(200);
    auto first = cache.stage("a.png", a)->get().file;
    REQUIRE(first && cache.stage("a.png", a)->get().file == first);
    REQUIRE(cache.stage("a.jpg", a)->get().error == MediaError::Invalid);
    REQUIRE(cache.stage("b.png", b)->get().error == MediaError::DecodedLimit);
    const auto id = first->id;
    first.reset();
    auto second = cache.stage("b.png", b)->get().file;
    REQUIRE(second && cache.reopen(id)->get().error == MediaError::DecodedLimit);
    second.reset();
    REQUIRE(cache.reopen(id)->get().file->bytes == a);

    // Dismiss a live selection by changing conversations, then reuse the same widget ID.
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {600, 450};
    io.IniFilename = nullptr;
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    const auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("scope");
        chat.draw("one");
        ImGui::End();
        ImGui::Render();
        views.afterRender();
    };
    chat.receive("old", cache.stage("old.txt", {'A'}));
    auto owner = chat.items.at("old")->get().file;
    auto weak = std::weak_ptr<const MediaFile>(owner);
    owner.reset();
    frame();
    REQUIRE(chat.items.empty() && weak.expired());
    chat.hooks.open({"old", "old.txt", 1});
    REQUIRE(chat.items.at("old")->get().file);
    frame();
    REQUIRE(chat.selected && chat.selected->bytes == Bytes{'A'});
    chat.resetConversation();
    frame();
    REQUIRE(!chat.selected && chat.items.empty());
    REQUIRE(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
    ImGui::DestroyContext();
    std::cout << "PASS  Batch errors, quotas, worker, cancellation, conversation switch, eviction and reopen\n";
}
