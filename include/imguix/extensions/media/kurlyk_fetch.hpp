#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_KURLYK_FETCH_HPP
#define IMGUIX_EXTENSIONS_MEDIA_KURLYK_FETCH_HPP

#include <imguix/core/media/media_cache.hpp>
#include <kurlyk.hpp>
#include <chrono>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace ImGuiX::Media {

/// \brief Create an optional HTTPS image fetcher for a running Kurlyk 1.2.1 processor.
/// \param ca_bundle Trusted CA bundle for a private server. Empty uses system roots.
/// \param direct Disable proxies for an explicitly direct connection.
/// \return A bounded fetch callback for the MediaCache worker.
/// \note The host initializes Kurlyk, keeps it processing (including in manual mode)
///       and destroys all caches before deinit(). This callback never owns global shutdown.
inline Fetch KurlykFetch(std::string ca_bundle = {}, bool direct = false) {
    return [ca = std::move(ca_bundle), direct](const std::string& url, std::size_t limit,
                                              const std::atomic_bool& stop) -> Bytes {
        using namespace std::chrono;
        auto& worker = kurlyk::core::NetworkWorker::get_instance();
        if (stop || !limit || worker.is_stopping() || worker.is_worker_thread() ||
                url.compare(0, 8, "https://") != 0)
            throw std::runtime_error("No admissible media request");
        // MediaCache validates the exact host before invoking this callback.
        // Keep the full URL intact, including the original query.
        kurlyk::HttpClient client(url);
        if (!ca.empty()) client.set_ca_file(ca);
        if (direct) client.set_direct_connection(true);
        client.set_follow_location(false);
        client.set_retry_attempts(1, 0);
        client.set_connect_timeout(4);
        client.set_timeout(15);
        client.set_max_response_body_bytes(limit);
        const auto deadline = steady_clock::now() + seconds(16);
        auto future = client.get("", {}, {});
        while (future.wait_for(milliseconds(10)) != std::future_status::ready) {
            if (stop || worker.is_stopping() || steady_clock::now() >= deadline) {
                // HttpClient destruction cancels only this request group.
                throw std::runtime_error("Media request stopped");
            }
        }
        auto response = future.get();
        if (!response || !response->ready || stop) throw std::runtime_error("No final media response");
        if (response->error_code) throw std::system_error(response->error_code);
        if (response->status_code != 200 || response->content.size() > limit)
            throw std::runtime_error("Unexpected media response");
        return {response->content.begin(), response->content.end()};
    };
}

} // namespace ImGuiX::Media
#endif
