#include "../examples/chat_media/ProjectStore.hpp"
#include "../examples/chat_media/AttachmentWorker.hpp"
#include <imguix/core/media/media_cache.hpp>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <imguix/widgets/chat/chat_clipboard_export.hpp>

#include <iostream>
#include <stdexcept>
#include <thread>

using namespace ImGuiX;
using namespace ImGuiX::Example;
using namespace ImGuiX::Media;
using namespace ImGuiX::Widgets;
using namespace std::chrono_literals;
using Error = AttachmentError;
using Purpose = AttachmentPurpose;
namespace fs = std::filesystem;
using Reader = AttachmentReader<AssetId>;
#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(std::to_string(__LINE__) + ": " #test); } while (false)

namespace {
    /// \brief Await completion in the fixture, preserving the public nonblocking API.
    /// \param request Scheduled operation.
    /// \return Its final result.
    AttachmentResult<AssetId> finish(const Reader::Request& request) {
        const auto until = std::chrono::steady_clock::now() + 4s;
        for (;;) {
            auto result = request.poll();
            if (result.error != Error::Pending) return result;
            REQUIRE(std::chrono::steady_clock::now() < until);
            std::this_thread::sleep_for(1ms);
        }
    }

    /// \brief Count immutable objects to detect unintended duplicate materialization.
    /// \param root Isolated directory.
    /// \return Regular file count.
    int files(const fs::path& root) {
        int count = 0;
        if (fs::exists(root))
            for (const auto& entry : fs::recursive_directory_iterator(root)) count += entry.is_regular_file();
        return count;
    }

    /// \brief Verify a failed transfer cannot replace the original binding.
    /// \param root Dedicated fixture directory.
    void checkRollback(const fs::path& root) {
        ProjectStore project(root);
        AttachmentWorker worker;
        Reader reader(project.access(), worker.dispatch());
        auto original = std::make_shared<const Bytes>(Bytes{'s', 'a', 'f', 'e'});
        const auto key = project.add("test.log", original);
        auto ref = *finish(reader.describe(key, Purpose::SaveToProject)).resource;
        const auto object = root / "objects" / hmac_hash::sha256("safe");
        std::ofstream(object, std::ios::binary) << "bad!";
        bool failed = false;
        try { project.save(ref); } catch (Error error) { failed = error == Error::Invalid; }
        REQUIRE(failed);
        auto retained = finish(reader.read(key, Purpose::Preview));
        REQUIRE(retained.bytes == original && !retained.resource->info.persistent);
        REQUIRE(retained.resource->info.generation == ref.info.generation);
        // Force publication failure after the destination object has been verified.
        fs::remove(object);
        fs::rename(root / "index", root / "backup");
        REQUIRE(fs::create_directory(root / "index"));
        failed = false;
        try { project.save(ref); } catch (const fs::filesystem_error&) { failed = true; }
        REQUIRE(failed && fs::is_regular_file(object));
        REQUIRE(finish(reader.read(key, Purpose::Preview)).bytes == original);
        REQUIRE(fs::remove(root / "index"));
        fs::rename(root / "backup", root / "index");
        project.save(ref);
        project.releaseTemporary(key);
        REQUIRE(finish(reader.describe(key, Purpose::Preview)).resource->info.persistent);
        const auto temporary = project.add("volatile.txt", original);
        auto link = finish(reader.makeLink(temporary));
        project.releaseTemporary(temporary);
        REQUIRE(finish(reader.resolveLink(link.link)).error == Error::Missing);
    }

    /// \brief Reuse a single resource in two cards, then migrate while a reader still owns a lease.
    /// \param root Dedicated project directory.
    /// \param cache Temporary storage.
    /// \return Links for the independently reopened host.
    std::pair<std::string, std::string> transfer(const fs::path& root, MediaCache& cache) {
        ProjectStore project(root);
        AttachmentWorker worker;
        Reader reader(project.access(), worker.dispatch());
        auto staged = cache.stage("note.txt", {'o', 'k'})->get().file;
        REQUIRE(staged);
        auto lease = AttachmentBytes(staged, &staged->bytes);
        const auto id = project.add("note.txt", lease);
        const auto other = project.add("other.txt", lease);
        auto copied = finish(reader.makeLink(id));
        REQUIRE(!copied.bytes && !copied.resource->info.persistent);
        const auto pasted = finish(reader.resolveLink(copied.link));
        REQUIRE(pasted.resource->id.token == id.token && !pasted.bytes);
        ChatState state;
        ChatHooks hooks;
        std::map<std::string, AssetId> cards{{"a", id}, {"b", pasted.resource->id}};
        hooks.release = [&](const auto& card) { cards.erase(card.id); };
        REQUIRE(AttachChatReference(state, {"a", "note.txt", 2}));
        REQUIRE(AttachChatReference(state, {"b", "alias.log", 2}));
        RemoveChatAttachment(state, 0, hooks);
        const auto snapshot = ListChatAttachments(state.draft);
        REQUIRE(snapshot.size() == 1 && cards.size() == 1 && cards.count("b"));
        const auto active = reader.read(cards.at(snapshot.front().id), Purpose::Preview);
        auto opened = finish(active);
        REQUIRE(opened.bytes == lease && files(root / "objects") == 0);

        worker.submit([&] { project.save(*copied.resource); }).get();
        auto moved = finish(reader.resolveLink(copied.link));
        REQUIRE(moved.resource->info.persistent && moved.resource->info.generation > copied.resource->info.generation);
        REQUIRE(finish(reader.makeLink(id)).link == copied.link);
        REQUIRE(active.poll().error == Error::Stale && !active.poll().bytes);
        REQUIRE(opened.bytes == lease && *opened.bytes == Bytes({'o', 'k'}));
        bool stale = false;
        try { project.save(*copied.resource); } catch (Error error) { stale = error == Error::Stale; }
        REQUIRE(stale);
        const auto duplicate = finish(reader.makeLink(other));
        project.save(*duplicate.resource);
        REQUIRE(copied.link != duplicate.link && files(root / "objects") == 1);

        std::weak_ptr<const MediaFile> old = staged;
        staged.reset();
        lease.reset();
        REQUIRE(!old.expired());
        opened.bytes.reset();
        // The outstanding request retains its immutable result until the caller discards it.
        REQUIRE(!old.expired());
        REQUIRE(*finish(reader.read(id, Purpose::Preview)).bytes == Bytes({'o', 'k'}));
        return {copied.link, duplicate.link};
    }

    /// \brief Reopen after disposing the cache and enforce separate grants for shared bytes.
    /// \param root Private project directory.
    /// \param links Links from the temporary and persisted phases.
    void checkRestart(const fs::path& root, const std::pair<std::string, std::string>& links) {
        ProjectStore store(root);
        ProjectStore neighbor(root.parent_path() / "other-project");
        AttachmentWorker worker;
        Reader reader(store.access(), worker.dispatch());
        Reader other(neighbor.access(), worker.dispatch());
        auto resolved = finish(reader.resolveLink(links.first));
        REQUIRE(resolved.resource && resolved.resource->info.persistent);
        const auto id = resolved.resource->id;
        REQUIRE(finish(other.resolveLink(links.first)).error == Error::Missing);
        REQUIRE(finish(reader.resolveLink(links.first + "1")).error == Error::Missing);
        REQUIRE(finish(reader.read({id.token, 2}, Purpose::Preview)).error == Error::Stale);
        REQUIRE(finish(reader.read(id, Purpose::AgentInput)).error == Error::Denied);
        const auto second = finish(reader.resolveLink(links.second)).resource->id;
        Reader agent(store.access([&](const auto& selected) { return selected.token == id.token; }), worker.dispatch());
        REQUIRE(*finish(agent.read(id, Purpose::AgentInput)).bytes == Bytes({'o', 'k'}));
        REQUIRE(finish(agent.read(second, Purpose::AgentInput)).error == Error::Denied);
        REQUIRE(finish(agent.read(id, Purpose::Preview)).error == Error::Denied);
        REQUIRE(finish(agent.read(second, Purpose::Clipboard)).error == Error::Denied);
        REQUIRE(finish(agent.makeLink(id)).error == Error::Denied);
        REQUIRE(finish(agent.resolveLink(links.first)).error == Error::Denied);

        auto cached = reader.read(id, Purpose::Preview);
        REQUIRE(*finish(cached).bytes == Bytes({'o', 'k'}));
        std::promise<void> started, release;
        auto gate = release.get_future().share();
        auto access = store.access();
        const auto read = access.read;
        access.read = [&](const auto& ref, auto purpose, auto range, const auto& stop) {
            auto data = read(ref, purpose, range, stop);
            started.set_value();
            REQUIRE(gate.wait_for(4s) == std::future_status::ready);
            return data;
        };
        auto pending = Reader(access, worker.dispatch()).read(id, Purpose::Clipboard);
        REQUIRE(started.get_future().wait_for(3s) == std::future_status::ready);
        store.revoke(id);
        release.set_value();
        REQUIRE(finish(pending).error == Error::Denied && !pending.poll().bytes);
        REQUIRE(cached.poll().error == Error::Denied && !cached.poll().bytes);
        REQUIRE(finish(reader.resolveLink(links.first)).error == Error::Denied);
        REQUIRE(finish(reader.makeLink(id)).error == Error::Denied);
        REQUIRE(finish(agent.read(id, Purpose::AgentInput)).error == Error::Denied);
        REQUIRE(*finish(reader.read(second, Purpose::Preview)).bytes == Bytes({'o', 'k'}));
        REQUIRE(files(root / "objects") == 1);
    }

    /// \brief Decode separately from the original without writing a redundant cache object.
    /// \param cache Live temporary cache.
    /// \param root Cache directory for file-count verification.
    void checkPreview(MediaCache& cache, const fs::path& root) {
        const auto before = files(root);
        auto png = EncodeChatPng({1, 1, {12, 34, 56}}, 4096);
        REQUIRE(png);
        const auto data = std::make_shared<const Bytes>(std::move(png->bytes));
        auto image = cache.preview("preview.png", data)->get();
        REQUIRE(image.file && image.file->rgba == Bytes({12, 34, 56, 255}));
        REQUIRE(image.file->id.empty() && image.file->bytes.empty());
        auto markdown = Ticket::completed(image);
        REQUIRE(markdown->ready() && markdown->get().file == image.file);
        REQUIRE(cache.preview("preview.jpg", data)->get().error == MediaError::Invalid);
        REQUIRE(cache.preview("preview.png", data, std::make_shared<std::atomic_bool>(true))->get().error ==
                MediaError::Cancelled);
        REQUIRE(cache.preview("x.log", std::make_shared<const Bytes>(Bytes{'a'}))->get().file->bytes == Bytes{'a'});
        const Bytes pixels{10, 20, 30, 255, 40, 50, 60, 0};
        auto exported = EncodeChatClipboardImage(1, 2, pixels);
        REQUIRE(exported && exported->dib.size() == 48);
        auto dib = DecodeChatDib(exported->dib.data(), exported->dib.size());
        REQUIRE(dib && dib->pixels == Bytes({10, 20, 30, 255, 255, 255}));
        auto original = std::make_shared<const Bytes>(exported->png);
        REQUIRE(cache.preview("clip.png", original)->get().file->rgba == pixels);
        REQUIRE(!EncodeChatClipboardImage(1, 2, pixels, 50));
        REQUIRE(!EncodeChatClipboardImage(2, 2, pixels));
#if defined(_WIN32)
        // Allocate real native handles without acquiring or changing the user's clipboard.
        auto handles = ChatClipboardExportWin32::image(*exported);
        auto text = ChatClipboardExportWin32::text(u8"Проверка ссылки");
        REQUIRE(!handles.publish(nullptr) && !text.publish(nullptr));
        bool rejected = false;
        try { ChatClipboardExportWin32::text(std::string("x\0y", 3)); }
        catch (const std::invalid_argument&) { rejected = true; }
        REQUIRE(rejected);
#endif
        REQUIRE(files(root) == before);
    }
} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("ix-project-" + std::to_string(std::random_device{}()));
    REQUIRE(fs::create_directory(root));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    const auto project = root / "project";
    checkRollback(root / "failure");
    std::pair<std::string, std::string> links;
    {
        MediaOptions options;
        options.resource_root = root / "resources";
        options.temp_root = root / "temp";
        options.scope = "isolated";
        fs::create_directory(options.resource_root);
        MediaCache cache(options);
        checkPreview(cache, options.temp_root);
        links = transfer(project, cache);
        // Only this disposable fixture owns the namespace.
        cache.setRetention(Seconds(0));
        REQUIRE(cache.sweep()->get().removed == 1 && files(options.temp_root) == 0);
    }
    checkRestart(project, links);
    ProjectStore restored(project);
    Example::AttachmentWorker worker;
    Reader reader(restored.access(), worker.dispatch());
    REQUIRE(finish(reader.resolveLink(links.first)).error == Error::Denied);
    REQUIRE(finish(reader.resolveLink(links.second)).resource);
    std::cout << "PASS  Project transfer, rollback, stable link after restart, shared object, active lease, revocation\n";
}
