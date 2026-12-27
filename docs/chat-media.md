# Chat and media components

The optional chat/media layer is enabled with `IMGUIX_ENABLE_MEDIA=ON`. The
chat state and `DrawChat` widget are header-only and can be used without the
cache, Markdown, curl, a renderer, or a server. `MediaCache` is available as
the compiled `ImGuiX::media` target. A header-only consumer may define
`IMGUIX_MEDIA_HEADER_ONLY` and include the public media header instead.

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

## Verification

The repository tests `chat_dib_test`, `chat_media_test`, `media_cache_test`,
and `media_origin_test` when media is enabled. The ordinary test set remains
available with `IMGUIX_ENABLE_MEDIA=OFF`. Windows clipboard/file-dialog and
GPU-context behavior still require native application qualification.


## Interactive example

With the SFML backend and media support enabled, the repository builds an
interactive host for the widget as `chat_media_demo`.

```powershell
cmake -S . -B build-mingw -G "MinGW Makefiles" `
  -DIMGUIX_USE_SFML_BACKEND=ON `
  -DIMGUIX_ENABLE_MEDIA=ON `
  -DIMGUIX_BUILD_EXAMPLES=ON
cmake --build build-mingw --target chat_media_demo --parallel 8
```

On Windows the example connects the chat hooks to the native clipboard and file
picker. `Ctrl+V` imports text or an image from the clipboard. The file picker
accepts PNG, JPEG, TXT, and LOG files and supports selecting several files in
one operation. The header button switches the sample UI between English and
Russian.
