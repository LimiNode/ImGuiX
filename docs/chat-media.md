# Chat and media components

[Русская версия](chat-media.ru.md) · [Host storage, reusable links and attachment access](chat-attachments.md)

The optional chat/media layer is enabled with `IMGUIX_ENABLE_MEDIA=ON`. The
chat state and `DrawChat` widget are header-only and can be used without the
cache, Markdown, curl, a renderer, or a server. `MediaCache` is available as
the compiled `ImGuiX::media` target, including when `IMGUIX_HEADER_ONLY=ON`.
Link this target for a single decoder implementation across translation units.
It has the same name in the build tree and the installed SDK. This replaces
the experimental `IMGUIX_MEDIA_HEADER_ONLY` switch.

The build takes `IMGUIX_MEDIA_STB_DIR` (headers) and `IMGUIX_MEDIA_HMAC_DIR`
(sources) from the pinned dependencies by default. A parent project can point
these paths at its existing checkouts. The installed archive includes the SHA-256
implementation from hmac-cpp. Installable builds use its pinned `sha256.hpp` and
`sha256.cpp` even when a parent owns a private `hmac` target. Embedded builds with
`CMAKE_SKIP_INSTALL_RULES=ON` can link that target directly. Applications using the optional Win32
clipboard encoder supply `stb_image_write.h` separately and define
`STB_IMAGE_WRITE_IMPLEMENTATION` in one source file only.

The SFML 3 example uses `SfmlTextures` to own textures. For a desktop GL3
renderer, use the optional GL3 upload/release hooks with its own GL loader.
Call `ImageViews::afterRender()` after the renderer consumes draw commands and
`clear()` before destroying the active context. The example transfers attachment
references to message-specific keys when accepting drafts. A long-running
host should release old references and reopen files by their persistent IDs.

## Cache lifetime

Create one `MediaCache` per profile and storage scope. `resource_root` is an
absolute read-only directory containing packaged documents. `temp_root` is a
separate writable directory owned by the application. Keep each `Request`
alive while a preview or submission can use it. Poll `ready()` on the UI
thread, then call `get()` once it is ready. Destruction cancels pending work
and joins the worker.

```cpp
ImGuiX::Media::MediaOptions options;
options.resource_root = resources;
options.temp_root = profile_data / "temp";
options.scope = profile_id;
options.https_hosts = {"support.example.test"};
ImGuiX::Media::MediaCache cache(options, fetch);
auto request = cache.remote(url, "ticket/42/revision/3");
```

`resource(document, href)` resolves only inside the trusted resource root.
`remote(url, versioned_id)` accepts only an explicitly allowed HTTPS host and
uses the versioned identity for cache deduplication. `stage(name, bytes)` and
`reopen(id)` operate in the private temporary namespace. The cache validates
file signatures, UTF-8, image dimensions, byte limits, and path boundaries.
Persistent files are retained for the configured TTL. A live `File` keeps its
contents available until the last handle is released. `setRetention(0)` makes
new entries transient and `sweep()` performs an explicit cleanup pass.

## Chat state

`ChatState` belongs to one conversation. The controller owns history, storage
references, retries, and acknowledgements. `ChatHooks::submit` must copy the
draft and retain accepted attachment references before returning `true`.
Returning `false` or throwing leaves the draft unchanged. The widget never
creates a local echo or performs network I/O.

```cpp
ImGuiX::Widgets::ChatState state;
ImGuiX::Widgets::ChatHooks hooks = /* controller callbacks */;
std::vector<ImGuiX::Widgets::ChatMessage> history;
ImGuiX::Widgets::DrawChat("support", state, history, hooks);
```

The Windows adapter and curl transport are optional examples. They require a
host-owned implementation and must keep slow file, clipboard, network, and
image conversion work outside the render frame. `MarkdownImages` has a
per-document resolver. It does not open arbitrary URLs or read the temporary
cache for ordinary relative links.

## Interactive example

With the SFML backend and media support enabled, the repository builds an
interactive host for the widget as `chat_media_demo`.

```powershell
cmake -S . -B build-mingw -G "MinGW Makefiles" `
  -DIMGUIX_USE_SFML_BACKEND=ON `
  -DIMGUIX_ENABLE_MEDIA=ON `
  -DIMGUIX_BUILD_EXAMPLES=ON `
  -DIMGUIX_BUILD_TESTS=ON
cmake --build build-mingw --target chat_media_demo --parallel 8
```

On Windows the example connects the chat hooks to the native clipboard and file
picker. `Ctrl+V` imports text or an image from the clipboard. The file picker
accepts PNG, JPEG, TXT, and LOG files and supports selecting several files in
one operation. The header button switches the sample UI between English and
Russian. The local reply is simulated. The example uses a unique temporary
root that is removed on exit. Only attach data safe for a local preview.

Attachments wrap in rows. The draft scrolls after one or two rows depending
on window height. Use `ChatHooks::preview_box` for bounded previews. Return
false to show a file badge. `Ctrl+Enter` sends with the default ImGui keyboard
configuration, and `Enter` inserts a newline. Send is at the right edge.

Click the name or thumbnail in the draft or history. Use Fit, 1:1, the wheel or
the zoom buttons and drag to pan. TXT and LOG previews provide selection,
scrolling and Copy all for UTF-8. Escape, X or clicking outside closes the popup.
A click while loading opens the same popup immediately. Retry reuses a failed
draft source or a history key. Remove an invalid card to submit the rest.

| Policy | Widget or cache default | Example |
|---|---|---|
| Cards per draft | 4 | 12 |
| Image and text limits | 8 MiB and 512 KiB | same |
| Combined original bytes | Unlimited | 32 MiB |
| Queued cache jobs | 12 | 16 |
| Live decoded RGBA | 256 MiB | 160 MiB |
| Raw clipboard snapshots | Host policy | 65 MiB each, 96 MiB total |

Each file selected gets a result. The editor takes an independent Windows
clipboard snapshot and hands off file reads, DIB conversion, encoding and
validation through `stageFrom`. Use `queue_clipboard_image` to consume a deferred
paste. Returning false passes control to the legacy callback and text editor.
Setting `can_submit` gates both the button and keyboard. `attachment_status`
can substitute a localized status for the byte count. Pending cards consume a
slot immediately. The controller checks total bytes before showing or sending
completed results. It drops late completions after removal or a conversation
change. Workers must bound their own I/O and avoid references to UI objects.

`max_decoded_bytes` bounds live RGBA payloads, excluding codec scratch space,
original bytes and GPU textures. The example releases hidden history handles
and reopens visible ones by key. Hosts can opt into variable-height clipping
with `layout_revision`. Change the revision when content, font, style, locale
or attachment geometry changes. Return `std::nullopt` while layout is unstable.
The widget invalidates on width, font size and vertical spacing changes.

## Verification

```powershell
cmake --build build-mingw --target imguix_media_checks
ctest --test-dir build-mingw -L '^imguix_media$' --no-tests=error --output-on-failure
```

[CI](../.github/workflows/ci-media.yml) checks the exact
[test manifest](../tests/media_sdk/manifest.py) in header-only and compiled
profiles. Media OFF exercises the widget and i18n in both Markdown modes.
Media ON adds storage, DIB, worker, click and frame tests. Only Markdown ON
with Media ON adds history image comparison. The SDK check installs and
relocates the package before linking and running a two-source application.
It also tests a parent with and without a private hmac target. The CI demo
step verifies the executable and font. Native dialogs, clipboard integration
and graphics still require desktop checks.

## Optional Kurlyk transport

Include `<imguix/extensions/media/kurlyk_fetch.hpp>` in the host that supplies
Kurlyk 1.2.1 with HTTP support and its libcurl dependencies. Provide consistent
Kurlyk definitions across translation units, including `KURLYK_AUTO_INIT=0`
for explicit lifecycle management. The core library has no Kurlyk dependency.

```cpp
kurlyk::init(true);
{
    ImGuiX::Media::MediaCache cache(options, ImGuiX::Media::KurlykFetch());
    auto image = cache.remote(approved_url, immutable_version);
    // Keep the cache alive while the UI polls the request.
}
kurlyk::deinit();
```

The cache validates HTTPS origins before the callback runs on its worker.
The adapter preserves the query, verifies TLS, disables redirects, allows one
attempt and limits bytes during transfer. Supply a trusted CA bundle for a
private origin. Direct connections are opt-in. Timeouts are 4 seconds for
connection and 15 for transfer with a 16-second wait deadline. Destruction
cancels the dedicated request group. Cancellation acknowledgement requires
a responsive processor. In manual mode use `kurlyk::init(false)` and keep a
separate pump calling `kurlyk::process()`. Keep it alive until all caches are
destroyed. The adapter rejects calls from network callbacks and after shutdown.

[Loopback tests](../tests/kurlyk/) run both modes in separate processes with
an ephemeral certificate. The adapter only downloads images. The host owns
chat transport, uploads, authentication and delivery status.
