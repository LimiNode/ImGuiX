#include <imguix/extensions/media/kurlyk_fetch.hpp>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace ImGuiX::Media;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("check failed at line " + std::to_string(__LINE__)); } while (false)

/// \brief Test an isolated HTTPS origin on the local machine.
int main(int argc, char** argv) {
    if (argc != 4) return 2;
    const auto port = std::stoi(argv[1]);
    if (port < 1 || port > 65535) return 2;
    const auto root = fs::absolute(argv[2]);
    const auto host = "127.0.0.1:" + std::to_string(port);
    const auto url = "https://" + host;
    MediaOptions p;
    p.resource_root = root / "assets";
    fs::create_directories(p.resource_root);
    p.temp_root = root / "media";
    p.scope = "chat";
    p.https_hosts = {host};
    p.max_image_bytes = 1024;
    int status = 0;
    const bool manual = std::string(argv[3]) == "manual";
    kurlyk::init(!manual);
    std::atomic_bool pumping{true};
    std::thread pump;
    if (manual) {
        pump = std::thread([&] {
            while (pumping) {
                kurlyk::process();
                std::this_thread::sleep_for(2ms);
            }
        });
    }
    try {
        const auto fetch = KurlykFetch((root / "cert.pem").string(), true);
        // Reject accidental synchronous use in a network callback before it could deadlock.
        auto promise = std::make_shared<std::promise<bool>>();
        auto rejected = promise->get_future();
        kurlyk::core::NetworkWorker::get_instance().add_task([promise, fetch, url] {
            std::atomic_bool stop{false};
            try {
                fetch(url + "/invalid-thread", 1024, stop);
                promise->set_value(false);
            } catch (const std::runtime_error&) {
                promise->set_value(true);
            }
        });
        CHECK(rejected.wait_for(4s) == std::future_status::ready && rejected.get());
        {
            MediaCache cache(p, fetch);
            auto first = cache.remote(url + "/image?v=1", "shot-1")->get();
            CHECK(first.file && first.file->width == 1 && first.file->height == 1);
            CHECK(cache.remote(url + "/unused", "shot-1")->get().file == first.file);
            CHECK(cache.remote("https://example.test/denied", "shot-1")->get().error == MediaError::Denied);
            CHECK(cache.remote(url + "/redirect")->get().error == MediaError::Transport);
            CHECK(cache.remote(url + "/failure")->get().error == MediaError::Transport);
            CHECK(cache.remote(url + "/oversize")->get().error == MediaError::Transport);
            CHECK(cache.remote(url + "/text")->get().error == MediaError::Invalid);
            std::cout << "PASS  HTTPS PNG, versioned cache hit, denied host, redirect, 503, size and invalid image\n";
        }
        {
            MediaCache offline(p);
            CHECK(offline.remote(url + "/unused", "shot-1")->get().file);
        }
        {
            MediaCache untrusted(p, KurlykFetch({}, true));
            CHECK(untrusted.remote(url + "/untrusted")->get().error == MediaError::Transport);
        }
        std::atomic_bool stop{false};
        bool has_size_error = false;
        try { (void)fetch(url + "/oversize", p.max_image_bytes, stop); }
        catch (const std::system_error& e) {
            has_size_error = e.code() == kurlyk::utils::make_error_code(kurlyk::utils::ClientError::ResponseTooLarge);
        }
        CHECK(has_size_error);
        std::cout << "PASS  Disk hit without transport, private CA required, native ResponseTooLarge\n";
        {
            auto cache = std::make_unique<MediaCache>(p, fetch);
            const auto running = cache->remote(url + "/slow");
            const auto until = std::chrono::steady_clock::now() + 4s;
            while (!fs::exists(root / "started") && std::chrono::steady_clock::now() < until)
                std::this_thread::sleep_for(5ms);
            CHECK(fs::exists(root / "started"));
            const auto queued = cache->remote(url + "/queued");
            const auto t = std::chrono::steady_clock::now();
            cache.reset();
            const auto dt = std::chrono::steady_clock::now() - t;
            CHECK(running->get().error == MediaError::Cancelled);
            CHECK(queued->get().error == MediaError::Cancelled);
            CHECK(dt < 2s);
            std::cout << "PASS  Active and queued cancellation, elapsed_ms="
                      << std::chrono::duration_cast<std::chrono::milliseconds>(dt).count() << '\n';
        }
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; status = 1; }
    pumping = false;
    if (pump.joinable()) pump.join();
    kurlyk::deinit();
    if (status) return status;
    const auto t = std::chrono::steady_clock::now();
    MediaCache stopped(p, KurlykFetch((root / "cert.pem").string(), true));
    CHECK(stopped.remote(url + "/stopped")->get().error == MediaError::Transport);
    CHECK(std::chrono::steady_clock::now() - t < 2s);
    std::cout << "PASS  Network thread and stopped runtime rejected, mode=" << argv[3] << '\n';
    return 0;
}
