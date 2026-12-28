#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_CURL_FETCH_HPP
#define IMGUIX_EXTENSIONS_MEDIA_CURL_FETCH_HPP
#include <imguix/core/media/media_cache.hpp>
#include <curl/curl.h>
#include <stdexcept>
#include <utility>

namespace ImGuiX::Media {
/// \brief Optional HTTPS transport. Call curl_global_init before starting any cache.
/// \param ca_bundle Optional trusted CA bundle for a private server or integration fixture.
/// \return A bounded fetch callback for MediaCache. Never pass raw unapproved URLs.
inline Fetch CurlFetch(std::string ca_bundle = {}) {
    return [ca = std::move(ca_bundle)](const std::string& url, std::size_t limit,
                                      const std::atomic_bool& stop) -> Bytes {
        struct Buffer {
            Bytes bytes;
            std::size_t limit;
            const std::atomic_bool& stop;
        } b{{}, limit, stop};
        using Session = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
        Session http(curl_easy_init(), curl_easy_cleanup);
        if (!http) throw std::runtime_error("Transport initialization failed");
        auto set = [&](CURLoption key, auto value) {
            if (curl_easy_setopt(http.get(), key, value) != CURLE_OK)
                throw std::runtime_error("Transport configuration failed");
        };
        set(CURLOPT_URL, url.c_str());
        set(CURLOPT_PROTOCOLS_STR, "https");
        set(CURLOPT_FOLLOWLOCATION, 0L);
        set(CURLOPT_SSL_VERIFYPEER, 1L);
        set(CURLOPT_SSL_VERIFYHOST, 2L);
        set(CURLOPT_NOSIGNAL, 1L);
        set(CURLOPT_CONNECTTIMEOUT_MS, 4000L);
        set(CURLOPT_TIMEOUT_MS, 15000L);
        set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(limit));
        if (!ca.empty()) set(CURLOPT_CAINFO, ca.c_str());
        set(CURLOPT_NOPROGRESS, 0L);
        set(CURLOPT_XFERINFODATA, &b);
        set(CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
            return static_cast<Buffer*>(data)->stop.load() ? 1 : 0;
        });
        set(CURLOPT_WRITEDATA, &b);
        set(CURLOPT_WRITEFUNCTION, +[](char* p, std::size_t size, std::size_t count,
                                      void* user) -> std::size_t {
            auto& out = *static_cast<Buffer*>(user);
            if (!size || out.stop || count > (out.limit - out.bytes.size()) / size) return 0;
            const auto n = size * count;
            try {
                out.bytes.insert(out.bytes.end(), p, p + n);
            } catch (...) { return 0; }
            return n;
        });
        long code = 0;
        if (curl_easy_perform(http.get()) != CURLE_OK ||
            curl_easy_getinfo(http.get(), CURLINFO_RESPONSE_CODE, &code) != CURLE_OK || code != 200)
            throw std::runtime_error("Image download failed");
        return std::move(b.bytes);
    };
}
} // namespace ImGuiX::Media
#endif
