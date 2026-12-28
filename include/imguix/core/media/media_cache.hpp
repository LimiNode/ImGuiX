#pragma once
#ifndef IMGUIX_CORE_MEDIA_CACHE_HPP
#define IMGUIX_CORE_MEDIA_CACHE_HPP

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace ImGuiX::Media {

using Bytes = std::vector<std::uint8_t>;
using Seconds = std::chrono::seconds;

/// \brief One instance owns one private temporary namespace. Configure before starting.
struct MediaOptions {
    std::filesystem::path resource_root;
    std::filesystem::path temp_root;
    std::string scope;
    std::vector<std::string> https_hosts;
    Seconds retention = std::chrono::hours(24 * 30);
    std::size_t max_image_bytes = 8 * 1024 * 1024;
    std::size_t max_text_bytes = 512 * 1024;
    std::size_t max_pixels = 12 * 1024 * 1024;
    unsigned max_side = 8192;
    std::size_t max_pending = 12;
    /// Sum of live, decoded RGBA payloads. Encoder scratch and GPU memory are separate.
    std::size_t max_decoded_bytes = 256 * 1024 * 1024;
};

/// \brief Worker callback for approved URLs. The transport must enforce size while reading.
using Fetch = std::function<Bytes(const std::string&, std::size_t, const std::atomic_bool&)>;

enum class MediaError { None, Denied, Invalid, Limit, Missing, Storage, Transport, Busy, Cancelled, DecodedLimit };
enum class MediaKind { Png, Jpeg, Text, Log };

/// \brief Immutable, scoped object. Keep a handle while previewing or sending.
struct MediaFile {
    std::string id;
    MediaKind kind = MediaKind::Text;
    Bytes bytes;
    Bytes rgba;
    int width = 0;
    int height = 0;
};

using File = std::shared_ptr<const MediaFile>;

struct Result {
    MediaError error = MediaError::None;
    File file;
    std::size_t removed = 0;
};

/// \brief Poll ready() on the UI thread. Call get() only when ready.
class Ticket {
public:
    bool ready() const {
        return m_future.wait_for(Seconds::zero()) == std::future_status::ready;
    }
    Result get() const { return m_future.get(); }

private:
    friend class MediaCache;
    explicit Ticket(std::shared_future<Result> future) : m_future(std::move(future)) {}
    std::shared_future<Result> m_future;
};
using Request = std::shared_ptr<const Ticket>;

/// \brief Scoped cache with one bounded worker and no dependency on Dear ImGui.
/// \note Construction may perform I/O. Destruction cancels pending requests and joins the worker.
class MediaCache {
public:
    explicit MediaCache(MediaOptions options, Fetch fetch = {});
    ~MediaCache();
    MediaCache(const MediaCache&) = delete;
    MediaCache& operator=(const MediaCache&) = delete;

    /// \brief Only for packaged Markdown. Pass the actual fallback document path, relative to resource_root.
    Request resource(std::string document, std::string href);
    /// \brief Only explicit host-approved HTTPS links. Versioned immutable IDs can survive signed URL rotation.
    Request remote(std::string url, std::string versioned_id = {});
    /// \brief Attach a clipboard or file payload. The display name never becomes a path.
    Request stage(std::string display_name, Bytes bytes);
    /// \brief Prepare a local payload on the same bounded worker as stage().
    /// \param display_name UTF-8 basename used only to validate the payload type.
    /// \param read Own the source until completion. Throw MediaError for a specific failure.
    /// \param cancelled Optional per-import flag, checked between preparation and storage steps.
    /// \return A unique request. A cancelled operation may have already populated the cache.
    /// \note Never capture a UI object by reference. A running read must return before shutdown.
    Request stageFrom(
            std::string display_name,
            std::function<Bytes()> read,
            std::shared_ptr<const std::atomic_bool> cancelled = {}
    );
    /// \brief Reopen a temporary object from this scope by its opaque ID.
    Request reopen(std::string id);
    /// \brief Change maximum idle time. Zero disables persistence and expires unpinned entries on sweep.
    void setRetention(Seconds duration);
    /// \brief Visit managed temporary files only. Live file handles pin their contents.
    Request sweep();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ImGuiX::Media

#endif

