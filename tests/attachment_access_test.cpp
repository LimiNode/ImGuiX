#include <imguix/core/media/attachment_access.hpp>
#include <imguix/widgets/chat/chat_state.hpp>
#include "../examples/chat_media/AttachmentWorker.hpp"

#include <iostream>
#include <stdexcept>
#include <thread>

using namespace ImGuiX;
using namespace ImGuiX::Media;
using namespace ImGuiX::Widgets;
using namespace std::chrono_literals;
using Error = AttachmentError;
using Purpose = AttachmentPurpose;

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(std::to_string(__LINE__) + ": " #test); } while (false)

namespace {
    // Consumers can use their own type without a default constructor, hash or comparison operators.
    struct Key {
        explicit Key(int number) : value(number) {}
        const int value;
    };

    /// \brief Await completion only in the test harness.
    /// \param request Source operation to poll.
    /// \return First final result.
    AttachmentResult<Key> waitFor(const AttachmentRequest<Key>& request) {
        const auto until = std::chrono::steady_clock::now() + 4s;
        for (;;) {
            auto result = request.poll();
            if (result.error != Error::Pending) return result;
            REQUIRE(std::chrono::steady_clock::now() < until);
            std::this_thread::sleep_for(1ms);
        }
    }

    /// \brief Simulate a remote or database range reader, including delayed completions.
    void checkAccess() {
        const auto ui = std::this_thread::get_id();
        constexpr std::uint64_t total = 16ull * 1024 * 1024 * 1024;
        std::atomic_int reads{0};
        std::atomic_bool granted{true};
        std::atomic_uint generation{1};
        std::promise<void> entered, resume;
        const auto gate = resume.get_future().share();
        AttachmentAccess<Key> source;
        source.describe = [&](const Key& key, Purpose purpose, const auto&) {
            REQUIRE(std::this_thread::get_id() != ui);
            if (key.value == 1) throw Error::Expired;
            if (key.value == 2) throw std::runtime_error("offline");
            if (key.value != 42) throw Error::Missing;
            if (!granted || purpose == Purpose::AgentInput) throw Error::Denied;
            return AttachmentInfo{"export.bin", "application/octet-stream", total, "r7", generation.load(), true};
        };
        source.validate = [&](const auto& ref, Purpose purpose) {
            if (!granted || purpose == Purpose::AgentInput) return Error::Denied;
            return ref.info.generation == generation ? Error::None : Error::Stale;
        };
        source.read = [&](const auto& ref, Purpose purpose, AttachmentRange range, const auto& stop) {
            REQUIRE(std::this_thread::get_id() != ui && ref.id.value == 42);
            ++reads;
            if (purpose == Purpose::Clipboard) {
                entered.set_value();
                REQUIRE(gate.wait_for(4s) == std::future_status::ready);
                REQUIRE(stop.load());
            }
            const auto count = purpose == Purpose::SaveAs ? 1 : range.length;
            return std::make_shared<const std::vector<std::uint8_t>>(count, std::uint8_t(range.offset));
        };
        source.make_link = [](const auto&, const auto&) { return "private+blob://my-scope/42?r=7"; };
        source.resolve_link = [](const std::string& value, const auto&) {
            if (value != "private+blob://my-scope/42?r=7") throw Error::Denied;
            return Key(42);
        };
        Example::AttachmentWorker worker;
        AttachmentReader<Key> reader(source, worker.dispatch(), 16, 64);
        const Key key(42);
        REQUIRE(waitFor(reader.describe(key, Purpose::Preview)).resource->info.size == total);
        auto link = waitFor(reader.makeLink(key));
        REQUIRE(link.error == Error::None && !link.bytes);
        auto resolved = waitFor(reader.resolveLink(link.link));
        REQUIRE(resolved.resource->id.value == 42 && resolved.resource->info.version == "r7" && !resolved.bytes);
        REQUIRE(waitFor(reader.resolveLink("file:///private.txt")).error == Error::Denied);
        REQUIRE(waitFor(reader.resolveLink(std::string(65, 'x'))).error == Error::Limit);
        REQUIRE(waitFor(reader.read(key, Purpose::Reattach, {0, 1})).error == Error::Denied);
        REQUIRE(waitFor(reader.read(key, Purpose::CopyLink, {0, 1})).error == Error::Denied);
        REQUIRE(waitFor(reader.read(key, Purpose::AgentInput, {0, 1})).error == Error::Denied);
        REQUIRE(waitFor(reader.read(Key(1), Purpose::Preview)).error == Error::Expired);
        REQUIRE(waitFor(reader.read(Key(2), Purpose::Preview)).error == Error::Unavailable);
        REQUIRE(waitFor(reader.read(Key(3), Purpose::Preview)).error == Error::Missing);
        REQUIRE(waitFor(reader.read(key, Purpose::Preview)).error == Error::Limit);
        REQUIRE(waitFor(reader.read(key, Purpose::Preview, {total + 1, 1})).error == Error::Invalid);
        REQUIRE(reads == 0);

        auto first = reader.read(key, Purpose::Preview, {total - 3, 10});
        auto slice = waitFor(first);
        REQUIRE(slice.bytes && slice.bytes->size() == 3 && slice.bytes->front() == 253);
        REQUIRE(waitFor(reader.read(key, Purpose::SaveAs, {1, 9})).error == Error::Invalid);
        ++generation;
        REQUIRE(first.poll().error == Error::Stale && !first.poll().bytes && !first.poll().resource);
        REQUIRE(slice.bytes->size() == 3); // Previously issued lease remains valid.
        const auto export_job = reader.read(key, Purpose::Clipboard, {0, 16});
        REQUIRE(entered.get_future().wait_for(3s) == std::future_status::ready);
        REQUIRE(export_job.poll().error == Error::Pending);
        auto queued = reader.read(key, Purpose::Preview, {0, 8});
        queued.cancel();
        export_job.cancel();
        resume.set_value();
        worker.submit([] {}).get();
        REQUIRE(queued.poll().error == Error::Cancelled && export_job.poll().error == Error::Cancelled);
        REQUIRE(!export_job.poll().bytes && reads == 3);

        const auto late = reader.read(key, Purpose::Preview, {0, 4});
        worker.submit([] {}).get();
        granted = false;
        auto denied = late.poll();
        REQUIRE(denied.error == Error::Denied && !denied.bytes && !denied.resource);
        AttachmentReader<Key> full(source, [](auto) { return false; });
        REQUIRE(full.read(key, Purpose::Preview).poll().error == Error::Busy);
    }

    /// \brief Exercise value enumeration, host ownership, draft policy and shared-resource removal.
    void checkReferences() {
        ChatState state;
        ChatHooks hooks;
        ChatConfig config;
        config.max_total_bytes = 12;
        int imported = 0, released = 0;
        hooks.store = [&](const ChatFile&) { ++imported; return "unexpected"; };
        hooks.release = [&](const ChatAttachment& item) { REQUIRE(item.id == "one"); ++released; };
        REQUIRE(AttachChatReference(state, {"one", "first.txt", 6}, config));
        REQUIRE(!AttachChatReference(state, {"one", "second.txt", 6}, config));
        REQUIRE(AttachChatReference(state, {"two", "second.txt", 6}, config));
        REQUIRE(!AttachChatReference(state, {"three", "third.txt", 1}, config));
        REQUIRE(state.error == ChatError::TotalSize);
        const auto draft = ListChatAttachments(state.draft);
        const ChatMessage message{"m1", "author", "body", draft};
        RemoveChatAttachment(state, 0, hooks);
        REQUIRE(!imported && released == 1 && state.draft.attachments.front().id == "two");
        REQUIRE(draft.size() == 2 && ListChatAttachments(message).front().id == "one");
        REQUIRE(AttachChatReference(state, {"blob###shared", "blob", 6}, config));
        REQUIRE(!AttachChatReference(state, {"third", "sub/file", 0}, config));
        REQUIRE(state.error == ChatError::InvalidFile);
        REQUIRE(!AttachChatFile(state, {"blob", {'x'}}, hooks, config));
        REQUIRE(state.error == ChatError::InvalidFile && !imported);
    }

    /// \brief Legacy resource keys can repeat until deferred actions need a unique card identity.
    void checkStoreMigration() {
        ChatState state;
        ChatHooks hooks;
        const ChatFile file{"note.txt", {'X'}};
        int released = 0;
        hooks.store = [](const ChatFile&) { return "shared"; };
        hooks.release = [&](const ChatAttachment& item) { REQUIRE(item.id == "shared"); ++released; };
        hooks.open = [](const ChatAttachment&) {};
        REQUIRE(AttachChatFile(state, file, hooks));
        REQUIRE(AttachChatFile(state, file, hooks));
        DiscardChatDraft(state, hooks);
        REQUIRE(released == 2);

        hooks.on_attachment_action = [](std::string, ChatAttachmentAction) {};
        REQUIRE(AttachChatFile(state, file, hooks));
        REQUIRE(!AttachChatFile(state, file, hooks));
        REQUIRE(state.error == ChatError::Storage);
        REQUIRE(!AttachChatReference(state, {"shared", "other.txt", 1}));
        REQUIRE(state.draft.attachments.size() == 1 && released == 2);
        REQUIRE(state.draft.attachments.front().name == "note.txt");
        RemoveChatAttachment(state, 0, hooks);
        REQUIRE(released == 3);

        REQUIRE(AttachChatReference(state, {"shared", "original.txt", 1}));
        REQUIRE(!AttachChatFile(state, file, hooks));
        REQUIRE(state.error == ChatError::Storage && released == 3);
        hooks.store = [](const ChatFile&) { return "another-card"; };
        REQUIRE(AttachChatFile(state, file, hooks));
        REQUIRE(state.error == ChatError::None);
        RemoveChatAttachment(state, 0, hooks);
        REQUIRE(released == 4 && state.draft.attachments.size() == 1);
        REQUIRE(state.draft.attachments.front().id == "another-card");
    }
} // namespace

int main() {
    checkAccess();
    checkReferences();
    checkStoreMigration();
    std::cout << "PASS  Custom ID and links, metadata, 16 GiB range source, limits, cancellation, stale and revoked results\n";
}
