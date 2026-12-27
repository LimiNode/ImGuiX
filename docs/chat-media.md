# Chat and media components

The optional chat/media layer is enabled with `IMGUIX_ENABLE_MEDIA=ON`. The
chat state and `DrawChat` widget are header-only and can be used without the
cache, Markdown, curl, a renderer, or a server. `MediaCache` is available as
the compiled `ImGuiX::media` target, including when `IMGUIX_HEADER_ONLY=ON`.
Link this target for a single decoder implementation across translation units.
It has the same name in the build tree and the installed SDK. This replaces
the experimental `IMGUIX_MEDIA_HEADER_ONLY` switch.

The build takes `IMGUIX_MEDIA_STB_DIR` (headers) and `IMGUIX_MEDIA_HMAC_DIR`
(sources) from the pinned dependencies by default. A parent project can point
these paths at its existing checkouts. Applications using the optional Win32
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

## Verification

The media profile includes `chat_dib_test`, `chat_media_test`, `chat_frame_test`,
and `media_origin_test`. The current `media_cache_test` also requires Markdown. The ordinary test set remains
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


Attachments wrap in rows. The draft scrolls after one or two rows depending
on window height. Use `ChatHooks::preview_box` for bounded previews. Return
false to show a file badge. `Ctrl+Enter` sends with the default ImGui keyboard
configuration, and `Enter` inserts a newline. Send is at the right edge.
