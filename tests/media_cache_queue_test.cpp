#include <imguix/core/media/media_cache.hpp>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <filesystem>
#include <future>
#include <iostream>
#include <random>
#include <string>

using namespace ImGuiX::Media;
namespace fs = std::filesystem;

int main() {
    const auto root = fs::temp_directory_path() / ("ix259-q-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    MediaOptions opts;
    opts.resource_root = root / "assets";
    opts.temp_root = root / "cache";
    opts.scope = "queue-test";
    opts.https_hosts = {"cdn.example.test"};
    fs::create_directory(opts.resource_root);
    Bytes png;
    const unsigned char rgb[] = {50, 90, 130};
    if (!stbi_write_png_to_func([](void* dest, void* data, int length) {
        auto& out = *static_cast<Bytes*>(dest);
        auto* start = static_cast<std::uint8_t*>(data);
        out.insert(out.end(), start, start + length);
    }, &png, 1, 1, 3, rgb, 3)) return 2;

    const std::string url = "https://cdn.example.test/file";
    const std::string gate = "https://cdn.example.test/gate";
    std::string id;
    {
        MediaCache seed(opts, [&](const auto&, auto, const auto&) { return png; });
        const auto file = seed.remote(url, "revision-2")->get().file;
        if (!file) return 3;
        id = file->id;
    }
    // Simulate a disk miss after an earlier session. Only this test owns the directory.
    fs::remove_all(opts.temp_root);
    std::promise<void> entered, resume;
    auto ready = resume.get_future();
    std::atomic_int loads{0};
    MediaCache cache(opts, [&](const auto& source, auto, const auto&) {
        if (source == gate) {
            entered.set_value();
            ready.wait();
        } else {
            ++loads;
        }
        return png;
    });
    const auto barrier = cache.remote(gate);
    if (entered.get_future().wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        resume.set_value();
        return 4;
    }
    const auto local = cache.reopen(id);
    const auto online = cache.remote(url, "revision-2");
    const auto duplicate = cache.remote(url, "revision-2");
    resume.set_value();
    if (!barrier->get().file) return 5;
    const auto a = local->get(), b = online->get(), c = duplicate->get();
    const auto label = [](const Result& r) {
        return r.file ? "OK" : (r.error == MediaError::Missing ? "Missing" : "other");
    };
    std::cout << "reopen=" << label(a) << " remote=" << label(b)
              << " fetch_calls=" << loads << " local_eq_remote=" << (local == online)
              << " duplicate_remote_grouped=" << (online == duplicate) << '\n';
    return !(a.error == MediaError::Missing && b.file && b.file->id == id &&
             b.file->bytes == png && c.file == b.file && loads == 1);
}
