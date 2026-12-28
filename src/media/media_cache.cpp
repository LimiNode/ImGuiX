#include <imguix/core/media/media_cache.hpp>
#include <sha256.hpp>

#include <algorithm>
#include <climits>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <utility>

// Private implementation: never export stb symbols into an application's global namespace.
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace ImGuiX::Media {
namespace {
namespace fs = std::filesystem;
using Clock = fs::file_time_type::clock;

void check(bool ok, MediaError e = MediaError::Invalid) {
    if (!ok) throw e;
}

std::string hashOf(const std::string& str) {
    return hmac_hash::sha256(str);
}

std::string lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    return s;
}

bool isId(const std::string& id) {
    if (id.size() != 68 || id.find_first_not_of("0123456789abcdef") != 64) return false;
    const auto ext = id.substr(64);
    return ext == ".img" || ext == ".txt" || ext == ".log";
}

std::string suffix(const std::string& name) {
    const auto dot = name.find_last_of('.');
    check(dot != std::string::npos && dot > 0);
    const auto ext = lower(name.substr(dot));
    check(ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".txt" || ext == ".log");
    return ext;
}

bool isText(const std::string& ext) {
    return ext == ".txt" || ext == ".log";
}

bool utf8(const Bytes& data) {
    for (std::size_t i = 0; i < data.size();) {
        const unsigned b = data[i++];
        if (b == 0) return false;
        if (b < 128) continue;
        if (b < 0xc2 || b > 0xf4) return false;
        const unsigned n = b < 0xe0 ? 1 : (b < 0xf0 ? 2 : 3);
        unsigned cp = b & (0x7f >> (n + 1));
        for (unsigned j = 0; j < n; ++j) {
            if (i == data.size() || (data[i] & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (data[i++] & 63);
        }
        if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) ||
            cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}

bool inside(const fs::path& path, const fs::path& root) {
    return std::mismatch(root.begin(), root.end(), path.begin(), path.end()).first == root.end();
}

fs::path localPath(const fs::path& root, const std::string& reference) {
    check(!reference.empty() && reference.size() <= 4096 &&
          reference.find_first_of("\\:%?#") == std::string::npos &&
          reference.find('\0') == std::string::npos, MediaError::Denied);
    const auto path = fs::u8path(reference);
    check(!path.has_root_path(), MediaError::Denied);
    for (const auto& element : path) check(element != "..", MediaError::Denied);
    std::error_code ec;
    auto canonical = fs::canonical(root / path, ec);
    check(!ec, MediaError::Missing);
    check(inside(canonical, root) && fs::is_regular_file(canonical), MediaError::Denied);
    return canonical;
}

bool allowed(const std::string& url, const MediaOptions& policy) {
    if (url.size() > 8192 || url.compare(0, 8, "https://") != 0 ||
        url.find_first_of("\\#") != std::string::npos) return false;
    for (unsigned char c : url) if (c <= 32 || c >= 127) return false;
    const auto end = url.find_first_of("/?", 8);
    const auto host = lower(url.substr(8, end - 8));
    const auto colon = host.find(':');
    const auto hostname = host.substr(0, colon);
    if (hostname.empty() || hostname.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-")
            != std::string::npos) return false;
    if (colon != std::string::npos) {
        const auto port = host.substr(colon + 1);
        if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos ||
            std::stoul(port) == 0 || std::stoul(port) > 65535) return false;
    }
    return std::find(policy.https_hosts.begin(), policy.https_hosts.end(), host)
            != policy.https_hosts.end();
}

Bytes readFile(const fs::path& path, std::size_t limit) {
    const auto size = fs::file_size(path);
    check(size > 0 && size <= limit, MediaError::Limit);
    Bytes bytes(static_cast<std::size_t>(size));
    std::ifstream in(path, std::ios::binary);
    check(bool(in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size))),
          MediaError::Storage);
    return bytes;
}

// Only the worker admits new decodes. Expired references release their budget
// without keeping off-screen images alive or touching the render thread.
struct DecodedBudget {
    std::vector<std::weak_ptr<const MediaFile>> live;

    void require(std::size_t bytes, std::size_t available) {
        live.erase(std::remove_if(live.begin(), live.end(), [](const auto& file) {
            return file.expired();
        }), live.end());
        for (const auto& weak : live) {
            if (const auto file = weak.lock()) {
                check(file->rgba.size() <= available, MediaError::DecodedLimit);
                available -= file->rgba.size();
            }
        }
        check(bytes <= available, MediaError::DecodedLimit);
    }
};

std::shared_ptr<MediaFile> decodeData(std::string id, const std::string& ext, const Bytes& bytes,
                                      const MediaOptions& p, DecodedBudget& budget) {
    check(!bytes.empty());
    auto file = std::make_shared<MediaFile>();
    file->id = std::move(id);
    if (isText(ext)) {
        check(bytes.size() <= p.max_text_bytes, MediaError::Limit);
        check(utf8(bytes));
        file->kind = ext == ".log" ? MediaKind::Log : MediaKind::Text;
    } else {
        check(bytes.size() <= p.max_image_bytes && bytes.size() <= INT_MAX, MediaError::Limit);
        static constexpr std::uint8_t png[] = {137,80,78,71,13,10,26,10};
        const bool is_png = bytes.size() >= sizeof(png) &&
                            std::equal(std::begin(png), std::end(png), bytes.begin());
        const bool is_jpeg = bytes.size() >= 3 && bytes[0]==255 && bytes[1]==216 && bytes[2]==255;
        check((is_png && (ext == ".png" || ext == ".img")) ||
              (is_jpeg && (ext == ".jpg" || ext == ".jpeg" || ext == ".img")));
        const int length = static_cast<int>(bytes.size());
        int w = 0, h = 0, n = 0;
        check(stbi_info_from_memory(bytes.data(), length, &w, &h, &n) != 0);
        const auto fits = [&] {
            return w > 0 && h > 0 && unsigned(w) <= p.max_side && unsigned(h) <= p.max_side &&
                   std::size_t(w) <= p.max_pixels / std::size_t(h);
        };
        check(fits(), MediaError::Limit);
        check(std::size_t(w) <= p.max_decoded_bytes / 4 / std::size_t(h), MediaError::DecodedLimit);
        const auto size = std::size_t(w) * h * 4;
        budget.require(size, p.max_decoded_bytes);
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(bytes.data(), length, &w, &h, &n, 4), &stbi_image_free);
        check(bool(pixels) && fits() && std::size_t(w) <= size / 4 / std::size_t(h));
        file->rgba.assign(pixels.get(), pixels.get() + std::size_t(w) * h * 4);
        file->kind = is_png ? MediaKind::Png : MediaKind::Jpeg;
        file->width = w;
        file->height = h;
        budget.live.emplace_back(file);
    }
    return file;
}

File decode(std::string id, const std::string& ext, Bytes bytes, const MediaOptions& p, DecodedBudget& budget) {
    auto file = decodeData(std::move(id), ext, bytes, p, budget);
    file->bytes = std::move(bytes);
    return file;
}
} // namespace

struct MediaCache::Impl {
    struct Job {
        std::string key;
        std::function<Result()> run;
        std::promise<Result> promise;
    };
    MediaOptions policy;
    Fetch fetch;
    std::atomic<Seconds::rep> ttl;
    std::atomic_bool stopping{false};
    fs::path images, texts;
    std::mutex guard;
    std::condition_variable changed;
    std::deque<Job> jobs;
    std::unordered_map<std::string,std::weak_ptr<const Ticket>> flights;
    // Accessed only by the worker.
    DecodedBudget budget;
    std::unordered_map<std::string,std::weak_ptr<const MediaFile>> live;
    std::thread worker;

    explicit Impl(MediaOptions options, Fetch downloader)
        : policy(std::move(options)), fetch(std::move(downloader)), ttl(policy.retention.count()) {
        if (policy.scope.empty() || !policy.resource_root.is_absolute() ||
            !policy.temp_root.is_absolute() || ttl < 0 || !policy.max_pending ||
            policy.max_image_bytes > INT_MAX || policy.max_text_bytes > INT_MAX)
            throw std::invalid_argument("Invalid media configuration");
        policy.resource_root = fs::canonical(policy.resource_root);
        policy.temp_root = fs::weakly_canonical(policy.temp_root);
        if (!fs::is_directory(policy.resource_root) || inside(policy.temp_root, policy.resource_root)
            || inside(policy.resource_root, policy.temp_root))
            throw std::invalid_argument("Choose separate media roots");
        const auto leaf = hashOf("imguix.scope.v1/" + policy.scope);
        images = policy.temp_root / "image" / "imguix-v1" / leaf;
        texts = policy.temp_root / "text" / "imguix-v1" / leaf;
        worker = std::thread([this] { loop(); });
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> lock(guard);
            stopping = true;
        }
        changed.notify_one();
        worker.join();
    }

    Request post(std::function<Result()> func, std::string key = {}) {
        std::lock_guard<std::mutex> lock(guard);
        if (!key.empty()) {
            auto pos = flights.find(key);
            if (pos != flights.end()) if (auto q = pos->second.lock()) return q;
        }
        if (jobs.size() >= policy.max_pending)
            return Ticket::completed({MediaError::Busy, {}, 0});
        Job j{std::move(key), std::move(func), {}};
        Request request(new Ticket(j.promise.get_future().share()));
        if (!j.key.empty()) flights[j.key] = request;
        jobs.push_back(std::move(j));
        changed.notify_one();
        return request;
    }

    void loop() {
        using Steady = std::chrono::steady_clock;
        auto next_cleanup = Steady::now();
        while (true) {
            if (!stopping && Steady::now() >= next_cleanup) {
                try { cleanup(); }
                catch (...) { /* Explicit sweep() reports any persistent storage errors. */ }
                next_cleanup = Steady::now() + std::chrono::hours(24);
            }
            Job job;
            {
                std::unique_lock<std::mutex> lock(guard);
                if (!changed.wait_until(lock, next_cleanup, [this] { return stopping || !jobs.empty(); }))
                    continue;
                if (jobs.empty()) return;
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            Result result;
            try {
                check(!stopping, MediaError::Cancelled);
                result = job.run();
            } catch (MediaError error) { result.error = error; }
              catch (const std::bad_alloc&) { result.error = MediaError::Limit; }
              catch (...) { result.error = MediaError::Storage; }
            {
                std::lock_guard<std::mutex> lock(guard);
                if (!job.key.empty()) flights.erase(job.key);
            }
            job.promise.set_value(std::move(result));
        }
    }

    fs::path pathFor(const std::string& id) const {
        check(isId(id), MediaError::Denied);
        const auto& base = id.substr(64) == ".img" ? images : texts;
        check(fs::weakly_canonical(base) == base, MediaError::Denied);
        const auto path = base / id;
        const auto status = fs::symlink_status(path);
        check(!fs::exists(status) || fs::is_regular_file(status), MediaError::Denied);
        return path;
    }

    bool expired(const fs::path& path) const {
        const auto seconds = ttl.load();
        if (seconds == 0) return true;
        const auto t = fs::last_write_time(path);
        const auto now = Clock::now();
        return t < now && std::chrono::duration_cast<Seconds>(now - t).count() >= seconds;
    }

    void remember(File file) {
        auto& weak = live[file->id];
        weak = file;
        if (live.size() > 256) {
            for (auto it = live.begin(); it != live.end(); )
                it = it->second.expired() ? live.erase(it) : std::next(it);
        }
    }

    File current(const std::string& id) const {
        auto it = live.find(id);
        return it == live.end() ? File{} : it->second.lock();
    }

    File load(const std::string& id) {
        const auto path = pathFor(id);
        if (auto pinned = current(id)) {
            if (ttl > 0 && fs::exists(path)) fs::last_write_time(path, Clock::now());
            return pinned;
        }
        if (!fs::exists(path)) return {};
        if (expired(path)) {
            fs::remove(path);
            return {};
        }
        const auto ext = id.substr(64);
        try {
            auto bytes = readFile(path, isText(ext) ? policy.max_text_bytes : policy.max_image_bytes);
            auto decoded = decode(id, ext, std::move(bytes), policy, budget);
            fs::last_write_time(path, Clock::now());
            remember(decoded);
            return decoded;
        } catch (MediaError error) {
            if (error != MediaError::Invalid && error != MediaError::Limit) throw;
            fs::remove(path);
            return {};
        }
    }

    void persist(const File& file) {
        if (ttl > 0) {
            const auto path = pathFor(file->id);
            fs::create_directories(path.parent_path());
            const auto part = fs::path(path).concat(".part");
            const auto st = fs::symlink_status(part);
            check(!fs::exists(st) || fs::is_regular_file(st), MediaError::Denied);
            if (fs::exists(st)) fs::remove(part);
            try {
                std::ofstream out(part, std::ios::binary);
                out.exceptions(std::ios::badbit | std::ios::failbit);
                out.write(reinterpret_cast<const char*>(file->bytes.data()),
                          std::streamsize(file->bytes.size()));
                out.close();
                fs::rename(part, path);
            } catch (...) {
                std::error_code ec;
                fs::remove(part, ec);
                throw;
            }
        }
        remember(file);
    }

    Result cleanup() {
        Result result;
        for (const auto& dir : {images, texts}) {
            if (!fs::exists(dir)) continue;
            check(fs::canonical(dir) == dir, MediaError::Denied);
            for (const auto& entry : fs::directory_iterator(dir)) {
                check(!stopping, MediaError::Cancelled);
                if (!fs::is_regular_file(entry.symlink_status())) continue;
                auto id = entry.path().filename().u8string();
                const bool partial = id.size() == 73 && id.substr(68) == ".part";
                if (partial) id.resize(68);
                if (!isId(id) || (dir == images) != (id.substr(64) == ".img")) continue;
                if (partial || (!current(id) && expired(entry.path()))) {
                    if (fs::remove(entry.path())) ++result.removed;
                }
            }
        }
        return result;
    }
};

MediaCache::MediaCache(MediaOptions p, Fetch fetch)
    : m_impl(std::make_unique<Impl>(std::move(p), std::move(fetch))) {}
MediaCache::~MediaCache() = default;

void MediaCache::setRetention(Seconds duration) {
    if (duration < Seconds::zero()) throw std::invalid_argument("Negative media retention");
    m_impl->ttl.store(duration.count());
}

Request MediaCache::resource(std::string document, std::string href) {
    auto* impl = m_impl.get();
    if (document.size() > 4096 || href.size() > 4096)
        return Ticket::completed({MediaError::Limit, {}, 0});
    auto key = "resource:" + document + '\0' + href;
    return impl->post([impl, doc = std::move(document), href = std::move(href)] {
        const auto& p = impl->policy;
        const auto source = localPath(p.resource_root, doc);
        check(lower(source.extension().string()) == ".md", MediaError::Denied);
        const auto rel = fs::u8path(href);
        check(!rel.has_root_path(), MediaError::Denied);
        const auto path = localPath(p.resource_root,
                (source.parent_path().lexically_relative(p.resource_root) / rel).generic_u8string());
        auto ext = suffix(href);
        check(!isText(ext));
        auto file = decode("resource:" + hashOf(path.generic_u8string()), ext,
                           readFile(path, p.max_image_bytes), p, impl->budget);
        return Result{MediaError::None, file, 0};
    }, std::move(key));
}

Request MediaCache::remote(std::string url, std::string versioned_id) {
    auto* impl = m_impl.get();
    if (!allowed(url, impl->policy) || versioned_id.size() > 1024)
        return Ticket::completed({MediaError::Denied, {}, 0});
    const auto identity = versioned_id.empty() ? "url/" + url : "object/" + versioned_id;
    const auto id = hashOf("remote/" + identity) + ".img";
    return impl->post([impl, id, url = std::move(url)] {
        if (auto hit = impl->load(id)) return Result{MediaError::None, hit, 0};
        check(bool(impl->fetch), MediaError::Transport);
        Bytes bytes;
        try {
            bytes = impl->fetch(url, impl->policy.max_image_bytes, impl->stopping);
        } catch (...) {
            throw impl->stopping ? MediaError::Cancelled : MediaError::Transport;
        }
        check(!impl->stopping, MediaError::Cancelled);
        auto file = decode(id, ".img", std::move(bytes), impl->policy, impl->budget);
        impl->persist(file);
        return Result{MediaError::None, file, 0};
    }, id);
}

Request MediaCache::stage(std::string name, Bytes bytes) {
    const auto& policy = m_impl->policy;
    if (bytes.size() > (std::max)(policy.max_image_bytes, policy.max_text_bytes))
        return Ticket::completed({MediaError::Limit, {}, 0});
    return stageFrom(std::move(name), [bytes = std::move(bytes)]() mutable { return std::move(bytes); });
}

Request MediaCache::stageFrom(
        std::string name,
        std::function<Bytes()> read,
        std::shared_ptr<const std::atomic_bool> cancelled
) {
    auto* impl = m_impl.get();
    if (!read || name.empty() || name.size() > 255 || name.find_first_of("\\/:") != std::string::npos ||
        name.find('\0') != std::string::npos)
        return Ticket::completed({MediaError::Denied, {}, 0});
    return impl->post([impl, name = std::move(name), read = std::move(read), cancelled = std::move(cancelled)] {
        const auto check_active = [&] {
            check(!impl->stopping && (!cancelled || !cancelled->load()), MediaError::Cancelled);
        };
        check_active();
        const auto ext = suffix(name);
        const auto tag = isText(ext) ? ext : ".img";
        auto bytes = read();
        check_active();
        check(!bytes.empty());
        const auto& p = impl->policy;
        check(bytes.size() <= (isText(ext) ? p.max_text_bytes : p.max_image_bytes), MediaError::Limit);
        const auto id = hashOf("stage/" + tag + "/" +
                std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size())) + tag;
        // An identical live image needs no additional RGBA reservation. Still validate
        // the new card's declared format, including on hits shared by .jpg and .png.
        if (auto hit = impl->load(id)) {
            check(hit->bytes == bytes && (isText(ext) || ((ext == ".png") == (hit->kind == MediaKind::Png))));
            check_active();
            return Result{MediaError::None, hit, 0};
        }
        auto file = decode(id, ext, std::move(bytes), p, impl->budget);
        check_active();
        impl->persist(file);
        return Result{MediaError::None, file, 0};
    });
}

Request MediaCache::preview(
        std::string name,
        std::shared_ptr<const Bytes> bytes,
        std::shared_ptr<const std::atomic_bool> cancelled
) {
    auto* impl = m_impl.get();
    if (!bytes || name.empty() || name.size() > 255 || name.find_first_of("\\/:") != std::string::npos ||
            name.find('\0') != std::string::npos)
        return Ticket::completed({MediaError::Invalid, {}, 0});
    if (bytes->size() > (std::max)(impl->policy.max_image_bytes, impl->policy.max_text_bytes))
        return Ticket::completed({MediaError::Limit, {}, 0});
    return impl->post([impl, name = std::move(name), bytes = std::move(bytes), cancelled = std::move(cancelled)] {
        check(!cancelled || !cancelled->load(), MediaError::Cancelled);
        const auto ext = suffix(name);
        auto file = decodeData({}, ext, *bytes, impl->policy, impl->budget);
        if (isText(ext)) file->bytes = *bytes;
        check(!impl->stopping && (!cancelled || !cancelled->load()), MediaError::Cancelled);
        return Result{MediaError::None, file, 0};
    });
}

Request MediaCache::reopen(std::string id) {
    auto* impl = m_impl.get();
    if (!isId(id)) return Ticket::completed({MediaError::Denied, {}, 0});
    return impl->post([impl, id] {
        auto file = impl->load(id);
        check(bool(file), MediaError::Missing);
        return Result{MediaError::None, file, 0};
    }, "reopen:" + id);
}

Request MediaCache::sweep() {
    auto* impl = m_impl.get();
    return impl->post([impl] { return impl->cleanup(); }, "sweep");
}

} // namespace ImGuiX::Media
