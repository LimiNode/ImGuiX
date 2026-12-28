#include "../examples/chat_media/chat_controller.hpp"
#ifdef IMGUIX_ENABLE_IMGUI_MD
#include "../examples/chat_media/message_images.hpp"
#include <imguix/extensions/media/markdown_images.hpp>
#endif
#include <sha256.hpp>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <cassert>
#include <fstream>
#include <iostream>
#include <thread>
#include <random>
#include <utility>
#include <chrono>
#include <cstdlib>

namespace fs = std::filesystem;
using namespace ImGuiX;
using namespace ImGuiX::Media;
using namespace std::chrono_literals;
#define CHECK(v) do { if (!(v)) { std::cerr << "check failed at " << __LINE__ << ": " #v "\n"; std::abort(); } } while(false)

struct Fixture {
    fs::path root;
    MediaOptions p;
    Bytes png, jpg;
    Fixture() {
        root = fs::temp_directory_path() / ("imguix-test-" + std::to_string(std::random_device{}()));
        CHECK(fs::create_directory(root));
        p.resource_root = root / "resources";
        p.temp_root = root / "temp";
        p.scope = "sample-profile";
        p.https_hosts = {"cdn.example.test"};
        fs::create_directories(p.resource_root / "i18n/en");
        fs::create_directories(p.resource_root / "i18n/ru");
        constexpr unsigned char rgb[] = {0, 0, 255, 0, 255, 0, 255, 0, 0, 128, 128, 128};
        const auto append = [](void* dest, void* data, int length) {
            auto& out = *static_cast<Bytes*>(dest);
            auto* start = static_cast<std::uint8_t*>(data);
            out.insert(out.end(), start, start + length);
        };
        CHECK(stbi_write_png_to_func(append, &png, 2, 2, 3, rgb, 6));
        CHECK(stbi_write_jpg_to_func(append, &jpg, 2, 2, 3, rgb, 90));
        write(p.resource_root/"i18n/en/test.png", png);
        write(p.resource_root/"i18n/en/Page.md", {'t'});
        write(root/"outside.png", png);
    }
    static void write(const fs::path& path, const Bytes& bytes) {
        std::ofstream out(path, std::ios::binary);
        CHECK(out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())));
    }
    fs::path locate(const std::string& id) {
        for (const auto& entry : fs::recursive_directory_iterator(p.temp_root))
            if (entry.path().filename() == id) return entry.path();
        throw std::runtime_error("test fixture missing");
    }
    ~Fixture() { std::error_code ec; fs::remove_all(root, ec); }
};

void testCache(Fixture& f) {
    CHECK(f.p.retention == 24h*30);
    CHECK(hmac_hash::sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::atomic_int downloads{0};
    std::promise<void> release;
    auto gate = release.get_future().share();
    auto fetch = [&](const std::string&, std::size_t, const std::atomic_bool&) {
        ++downloads;
        gate.wait();
        return f.png;
    };
    const std::string url = "https://cdn.example.test/screenshot?token=fixture-only";
    std::string remote_id, text_id;
    {
        MediaCache cache(f.p, fetch);
        for (auto bad : {"http://cdn.example.test/a","https://cdn.example.test@unknown.test/a",
                         "file:///test.png","https://cdn.example.test.bad.test/a", "https://other.invalid/a"})
            CHECK(cache.remote(bad)->get().error == MediaError::Denied);
        CHECK(downloads == 0);
        auto a = cache.remote(url, "screenshot/1");
        auto b = cache.remote(url, "screenshot/1");
        CHECK(!a->ready() && a == b);
        release.set_value();
        auto first = a->get();
        CHECK(first.file && first.file->width == 2 && first.file->rgba.size() == 16);
        remote_id = first.file->id;
        CHECK(remote_id.size() == 68 && f.locate(remote_id).extension() == ".img");
        CHECK(cache.remote(url + "2", "screenshot/1")->get().file == first.file);
        CHECK(downloads == 1);
        CHECK(cache.remote(url + "2", "screenshot/2")->get().file->id != remote_id);
        CHECK(downloads == 2);
        CHECK(cache.stage("secret_name.png", f.png)->get().file->kind == MediaKind::Png);
        CHECK(cache.stage("photo.JPEG", f.jpg)->get().file->kind == MediaKind::Jpeg);
        CHECK(cache.stage("photo.jpg", f.jpg)->get().file->width == 2);
        CHECK(!cache.stage("photo.jpg", f.png)->get().file);
        CHECK(!cache.stage("photo.psd", f.png)->get().file);
        CHECK(!cache.stage("invalid.png", {137,80,78,71,13,10,26,10})->get().file);
        CHECK(!cache.stage("failed.txt", {0xC0,0x80})->get().file);
        CHECK(!cache.stage("nul.log", {'a',0,'b'})->get().file);
        CHECK(!cache.stage("../test.log", {'a'})->get().file);
        CHECK(cache.stage("sample.log", {'a','b'})->get().file->kind == MediaKind::Log);
        text_id = cache.stage("paste.txt", {'a','b'})->get().file->id;
        CHECK(text_id == cache.stage("another.txt", {'a','b'})->get().file->id);
        CHECK(text_id != cache.stage("paste.txt", {'c'})->get().file->id);
        for (const auto& e : fs::recursive_directory_iterator(f.p.temp_root)) {
            const auto path = e.path().string();
            CHECK(path.find("secret_name") == std::string::npos && path.find("fixture-only") == std::string::npos);
            CHECK(e.path().extension() != ".part");
        }
        CHECK(cache.reopen("../outside.png")->get().error == MediaError::Denied);
    }
    {
        MediaCache again(f.p, fetch);
        CHECK(again.remote(url, "screenshot/1")->get().file->bytes == f.png && downloads == 2);
        auto pin = again.reopen(text_id)->get().file;
        CHECK(pin && pin->bytes.size() == 2);
        auto path = f.locate(text_id);
        auto old = fs::file_time_type::clock::now() - 24h*31;
        fs::last_write_time(path, old);
        auto unrelated = path.parent_path() / "operator-note.txt";
        Fixture::write(unrelated, {'a'});
        fs::last_write_time(unrelated, old);
        CHECK(again.sweep()->get().removed == 0 && fs::exists(path));
        pin.reset();
        CHECK(again.sweep()->get().removed == 1 && !fs::exists(path) && fs::exists(unrelated));
        CHECK(again.reopen(text_id)->get().error == MediaError::Missing);
        Fixture::write(f.locate(remote_id), {0});
        CHECK(again.remote(url, "screenshot/1")->get().file->width == 2 && downloads == 3);
        auto other = f.p;
        other.scope = "other-profile";
        MediaCache isolated(other);
        CHECK(!isolated.reopen(remote_id)->get().file);
        again.setRetention(0s);
        CHECK(again.sweep()->get().removed >= 1);
        CHECK(fs::exists(unrelated) && fs::exists(f.p.resource_root / "i18n/en/test.png"));
        auto transient = again.stage("clipboard.png", f.png)->get().file;
        CHECK(transient && again.reopen(transient->id)->get().file == transient);
        auto key = transient->id;
        transient.reset();
        CHECK(!again.reopen(key)->get().file);
        bool negative = false;
        try { again.setRetention(-1s); } catch (const std::invalid_argument&) { negative = true; }
        CHECK(negative);
    }
    std::cout << "PASS  HTTPS policy, deduplication, disk reopen, format validation, SHA-256, profiles, TTL, pinning\n";
}

void testResources(Fixture& f) {
    MediaCache cache(f.p);
    const auto doc = "i18n/en/Page.md";
    CHECK(cache.resource(doc,"test.png")->get().file->bytes == f.png);
    CHECK(!cache.resource("i18n/ru/Page.md","test.png")->get().file);
    for (auto bad : {"../test.png","/test.png","C:/test.png","file:///test.png",
                     "https://cdn.example.test/test.png","../../../outside.png","%2e%2e/outside.png"})
        CHECK(!cache.resource(doc,bad)->get().file);
    std::error_code ec;
    fs::create_symlink(f.root/"outside.png", f.p.resource_root/"i18n/en/link.png", ec);
    if (!ec) CHECK(cache.resource(doc,"link.png")->get().error == MediaError::Denied);
    else std::cout << "SKIP  filesystem symlink creation unavailable\n";
    auto limits = f.p;
    limits.scope = "smaller";
    limits.max_pixels = 3;
    limits.max_text_bytes = 1;
    MediaCache tiny(limits);
    CHECK(tiny.resource(doc,"test.png")->get().error == MediaError::Limit);
    CHECK(tiny.stage("file.txt", {'x','y'})->get().error == MediaError::Limit);
    auto invalid = f.p;
    invalid.temp_root = f.p.resource_root/"temp";
    bool refused = false;
    try { MediaCache bad(invalid); } catch (const std::invalid_argument&) { refused = true; }
    CHECK(refused);
    std::cout << "PASS  permanent assets, document origin, sandbox, dimensions, text bounds\n";
}

void testShutdown(Fixture& f) {
    MediaOptions config = f.p;
    config.max_pending = 1;
    std::promise<void> start;
    Request running, queued;
    {
        MediaCache cache(config, [&](const std::string&, std::size_t, const std::atomic_bool& stop) {
            start.set_value();
            while (!stop.load()) std::this_thread::sleep_for(1ms);
            return Bytes{};
        });
        running = cache.remote("https://cdn.example.test/running");
        start.get_future().wait();
        queued = cache.stage("p.txt", {'a'});
        CHECK(cache.stage("q.txt", {'b'})->get().error == MediaError::Busy);
    }
    CHECK(running->get().error == MediaError::Cancelled && queued->get().error == MediaError::Cancelled);
    std::cout << "PASS  queue backpressure, shutdown and cancellation\n";
}

#ifdef IMGUIX_ENABLE_IMGUI_MD
void testRender(Fixture& f) {
    MediaCache cache(f.p);
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {960, 600};
    io.IniFilename = nullptr;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    io.Fonts->SetTexID(ImTextureID(20));
    int uploads = 0, releases = 0;
    const auto ui = std::this_thread::get_id();
    {
        ImageViews views([&](const MediaFile& file) {
            CHECK(std::this_thread::get_id() == ui && file.rgba.size() == 16);
            return ImTextureID(40 + ++uploads);
        }, [&](ImTextureID id) {
            CHECK(std::this_thread::get_id() == ui && (id == 41 || id == 42));
            ++releases;
        });
        auto local = cache.resource("i18n/en/Page.md", "test.png");
        CHECK(local->get().file);
        int resolutions = 0;
        MarkdownImages page(views, [&](const std::string& ref) {
            CHECK(ref == "test.png");
            ++resolutions;
            return local;
        });
        bool accepted = false;
        int sends = 0;
        std::vector<File> outbox;
        Example::ChatController chat(cache, views, [&](const auto& draft, const std::vector<File>& files) {
            CHECK(draft.text == "hello" && files.size() == 2);
            ++sends;
            if (accepted) outbox = files;
            return accepted;
        });
        CHECK(chat.attach({"screenshot.png", f.png}) && chat.attach({"paste.txt", {'x'}}));
        for (const auto& it : chat.items) CHECK(it.second->get().file);
        chat.state.draft.text = "hello";
        const auto screenshot = chat.items.at(chat.state.draft.attachments.front().id);
        auto resolve = Example::AttachmentResolver({{"shot", screenshot}});
        CHECK(resolve("attachment:shot") == screenshot);
        CHECK(!resolve("test.png") && !resolve("attachment:other") && !resolve("attachment:../shot"));
        CHECK(!resolve("https://cdn.example.test/image") && !resolve("file:///notes"));
        Example::MessageBody body(views, {{"shot", screenshot}});
        int bodies = 0;
        chat.history = {{"test","Assistant","![preview](attachment:shot)",{}}};
        chat.hooks.render_text = [&](const Widgets::ChatMessage& msg) { ++bodies; body.draw(msg); };
        const std::string md = "[![image](test.png)](https://example.test/outer)";
        for (int frame = 0; frame < 3; ++frame) {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({460, 560});
            ImGui::Begin("Document");
            CHECK(page.print(md.data(), md.data()+md.size()) == 0);
            ImGui::End();
            ImGui::SetNextWindowPos({470, 0});
            ImGui::SetNextWindowSize({470, 560});
            ImGui::Begin("Support");
            chat.draw("one");
            ImGui::End();
            ImGui::Render();
            bool saw_page = false, saw_chat = false;
            for (const auto* list : ImGui::GetDrawData()->CmdLists) {
                for (const auto& cmd : list->CmdBuffer) {
                    if (cmd.ElemCount && cmd.GetTexID() == 41) saw_page = true;
                    if (cmd.ElemCount && cmd.GetTexID() == 42) saw_chat = true;
                }
            }
            if (frame == 2) CHECK(saw_page && saw_chat);
            views.afterRender();
        }
        CHECK(uploads == 2 && resolutions == 1 && releases == 0 && bodies == 3);
        CHECK(!Widgets::SubmitChatDraft(chat.state, chat.hooks));
        CHECK(chat.state.draft.attachments.size() == 2 && chat.items.size() == 2);
        accepted = true;
        CHECK(Widgets::SubmitChatDraft(chat.state, chat.hooks));
        CHECK(chat.state.draft.attachments.empty() && chat.items.empty());
        CHECK(outbox.size() == 2 && outbox[0]->bytes == f.png && sends == 2);
        views.clear();
        CHECK(releases == 2);
    }
    ImGui::DestroyContext();
    std::cout << "PASS  Dear ImGui draw commands, Markdown inside link, scoped attachment, upload/release, chat outbox and retry\n";
}

#endif

int main() {
    Fixture f;
    testCache(f);
    testResources(f);
    testShutdown(f);
#ifdef IMGUIX_ENABLE_IMGUI_MD
    testRender(f);
#endif
}

