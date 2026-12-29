# Chat attachments backed by an application

[Русская версия](chat-attachments.ru.md) · [Chat and MediaCache](chat-media.md)

## Try a project

Use a private, writable directory for one instance of the example.

```powershell
cmake -S . -B build-mingw -G "MinGW Makefiles" `
  -DIMGUIX_USE_SFML_BACKEND=ON -DIMGUIX_ENABLE_MEDIA=ON `
  -DIMGUIX_BUILD_EXAMPLES=ON -DIMGUIX_BUILD_TESTS=ON
cmake --build build-mingw --target chat_attachment_demo imguix_media_checks
ctest --test-dir build-mingw -L "^imguix_media$" --no-tests=error --output-on-failure
.\build-mingw\examples\chat_attachment_demo.exe .\tmp\agent-work\my-chat-project
```

1. Right-click the sample note. Choose **Copy internal link**. Paste with
   Ctrl+V in the editor in **Auto** mode. A second card refers to the same bytes.
   Use **Inline** to insert the literal string.
2. Choose **Save to project** on either card. The link copied in step 1 stays
   valid. Remove a draft card with the cross. The other card still opens.
3. Restart with the same project directory. Paste the original link again.
   The example restores saved resources, including access decisions. Drafts,
   history and unsaved data are session-local.
4. **Copy contents** exports Unicode text. On Windows it can also publish PNG
   with transparency and a white-backed 24-bit DIB. The paperclip reads a file
   and Ctrl+V accepts screenshots on Windows. The example uses the platform
   text clipboard on other systems.
5. Opening a resource also offers **Revoke project access**. This persists for a
   saved resource and disables every occurrence of that resource in the demo.
   An independently authorized resource sharing the same bytes is unaffected.
   Use the generated samples for this test. The demo has no undo for revocation.

The demo writes only to its own project. A temporary link expires when its last
card disappears or the application exits. Copying it does not extend its lifetime.
The example does not send anything to a server.

### Windows checklist

Use disposable files and a dedicated desktop session for clipboard tests.
Both demos allow 12 cards and 32 MiB per draft. The widget default is four cards.

- **chat_media_demo** supports multi-selection and image thumbnails. Select
  five small files, then another seven, including Cyrillic names. Check that
  file 13 is refused, remove one and retry. Open files by name and images
  by thumbnail, close with Esc, send with Ctrl+Enter and repeat in history.
  Check both languages and Windows display scaling on the target monitors.
- **chat_attachment_demo** picks one file at a time and uses an IMG badge.
  Copy a link before saving, save to the project, paste the link twice and
  remove one card. Reopen the other, restart with the same directory and
  reuse the original link. Revoke access and check all occurrences. Copy
  Unicode text and an image to another app and verify both PNG and DIB.

## Connect a host

The C++17 headers `imguix/core/media/attachment_access.hpp` and
`imguix/widgets/chat/chat_state.hpp` work with Media disabled. Hosts choose their
own key type, representation of a versioned link, queue and data source.

| Value | Owner and lifetime |
| --- | --- |
| `ChatAttachment::id` | Host key for one card. Allocate a distinct key for each occurrence. |
| `AttachmentRef<Id>::id` | Application identifier for the exact resource version. Multiple cards may share it. |
| `AttachmentInfo` | Authorized name, media type, byte size, version, binding generation and persistence. |
| Internal link | Host serialization of scope, logical ID and version. Keep paths, access tokens and physical storage addresses out of it. |
| `AttachmentBytes` | Immutable lease. The last owner releases the buffer. A shared pointer may alias existing storage. |

Keep a card-to-ID map in the controller. On accepted submit transfer the draft
references to history. `RemoveChatAttachment` and `DiscardChatDraft` call
`ChatHooks::release` for each occurrence being removed. Release history entries
when the host discards them. `AttachChatReference` checks unique draft keys, plain
display names, draft quotas and known text/image size limits without calling
`store`. On failure the host retains the reference. The host verifies the type,
metadata and policy of every existing resource before binding a card.

Install `on_attachment_action` to receive a card key and action by value after
iteration. Left click selects Open. Right click shows the actions allowed by
`can_attachment_action`, including optional SaveAs and SaveToProject commands.
These hints control presentation only. Check the current conversation and
authority again at execution. Without the new handler, existing `open` behavior
is unchanged. During Auto paste, `paste_attachment_link` consumes a recognized
link, including a rejected one. Returning false uses normal text processing.
`queue_pasted_file` optionally takes ownership of a pasted file for asynchronous
intake. Recheck draft limits when the work completes.

### Migrating an existing store

Before enabling `on_attachment_action`, give **every occurrence** a fresh key,
including cards returned by `store`. Convert existing history and drafts as well.
Keep keys unique across live messages and outstanding operations. Reuse the
resource ID behind the keys. A content hash alone cannot identify a card.

```cpp
// Both cards refer to the same resource version. Keep this map in the host.
std::map<std::string, ResourceId> cards;
cards.emplace("card-17", resource_id);
cards.emplace("card-18", resource_id);
hooks.release = [&](const ChatAttachment& card) { cards.erase(card.id); };
```

The host reserves a fresh key before acquiring a reference and never overwrites
an existing binding. Both entry points can only check the current draft.
In action mode `AttachChatFile` rejects a repeated key from `store` with
`ChatError::Storage`. It cannot tell which acquisition to release, so it leaves
the first card intact and skips `release`. The host must prevent or roll back
any extra acquisition. Without the action hook, legacy stores can keep returning
reference-counted resource IDs. `AttachChatReference` always rejects duplicates.

## Read originals outside the widget

Bind `AttachmentAccess<Id>` to one trusted principal, project and purpose policy.
Implement `describe` and `validate`, then opt into `read`, `make_link` and
`resolve_link` as needed. Keep `validate` fast, thread-safe and free of I/O. It
runs on the worker and on every successful delivery to the consumer. Check
membership and access at the source, including metadata and cache hits.
Resolve links only in a permitted namespace. A link conveys no authority.

```cpp
// The application supplies Key, selection, the session's card map, a restricted
// adapter and the worker dispatcher. Keep requests across frames.
using namespace ImGuiX;
Media::AttachmentReader<Key> reader(agent_access, dispatch);
std::vector<Media::AttachmentRequest<Key>> pending;
for (const auto& card : Widgets::ListChatAttachments(message)) {
    if (!selected.count(card.id)) continue;
    const auto it = card_keys.find(card.id);
    if (it != card_keys.end())
        pending.push_back(reader.read(it->second, Media::AttachmentPurpose::AgentInput));
}
// In a later update, poll each request and consume each terminal result once.
for (auto it = pending.begin(); it != pending.end();) {
    auto result = it->poll();
    if (result.error == Media::AttachmentError::Pending) { ++it; continue; }
    if (result.error == Media::AttachmentError::None && still_selected(result.resource->id))
        consume(result.resource->info, result.bytes);
    it = pending.erase(it);
}
```

`ListChatAttachments` takes a snapshot of a message or draft without fetching
data. An application can authorize a different subset for preview, clipboard
and external processing. An LLM-generated link or text alone must never trigger
an upload. Keep provider-specific upload IDs and consent in the application.
[ProjectStore](../examples/chat_media/ProjectStore.hpp) demonstrates a separate
AgentInput-only policy restricted by an explicit allowlist.

- Use a bounded executor that runs accepted tasks exactly once off the UI. Return
  false on overload. The caller owns the queue. Callback state must outlive
  outstanding tasks and requests. Cancel on conversation changes, reject late
  results and drain workers before releasing dependencies.
- For memory, return shared bytes. For a file, database or remote object, read
  the normalized range on a worker and release the stream or transaction before
  delivery. Check cancellation during I/O and apply host timeouts. The default
  maximum is 8 MiB per read and 4096 bytes per link, both configurable. Request
  a bounded slice with `reader.read(key, purpose, {offset, length})`. Reads stop
  at EOF. A short response is invalid. Link and reattach operations never read
  contents.
- `poll()` distinguishes Pending, Cancelled, Missing, Expired, Denied, Limit,
  Busy, Unavailable, Invalid, Stale and success (None). Throw an
  `AttachmentError` on the worker to preserve the reason. Other failures map to
  Unavailable. Cancellation suppresses future delivery to all request copies.
  Neither revocation nor cancellation can recall bytes already delivered to a
  consumer or copied to the OS. Drop leases and previews when no longer needed.

## Storage and previews

[ProjectChat](../examples/chat_media/ProjectChat.hpp) uses a single FIFO worker
and a separate MediaCache decoder. The project keeps new data in memory. Saving
verifies the immutable object in the project directory, publishes a replacement
index by rename and increments the binding generation. Old readers can finish
with retained data. Stale completions fail validation. An edit requires a new
resource version. Deduplication is scoped to the project. Removing a card never
deletes a user's source file.

This single-writer example assumes a trusted directory. It does not implement
power-loss durability, cross-process locking or garbage collection of orphaned
objects. For a database or remote store, use a transaction or conditional publish
against the observed generation, a retry-safe transfer and cleanup after the last
reader releases the old object. A failed transfer must leave the old binding usable.

For standard temporary storage keep `MediaOptions::temp_root`, `scope`,
`retention`, decoding limits and `MediaCache::stage` / `reopen`. An alias such as
`Media::AttachmentBytes(file, &file->bytes)` pins a staged original.
`MediaCache::preview(name, bytes)` decodes a bounded buffer asynchronously without
another file. Image results hold RGBA only. `Media::Ticket::completed(result)`
adapts an already decoded result for Markdown. Check the current message's grants
before displaying a cached image and release stale requests and GPU views.
The optional clipboard encoder needs `stb_image_write.h` with its implementation
defined once. Prepare native handles on a worker, then publish on the window
thread after revalidation. Windows may accept only some requested formats.
