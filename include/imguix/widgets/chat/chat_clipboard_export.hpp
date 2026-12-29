#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_CLIPBOARD_EXPORT_HPP
#define IMGUIX_WIDGETS_CHAT_CLIPBOARD_EXPORT_HPP

#include "chat_png.hpp"
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#include <climits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#endif

namespace ImGuiX::Widgets {

/// \brief Portable payload for clipboard adapters. PNG keeps alpha, CF_DIB uses white matting.
struct ChatImageExport {
    std::vector<std::uint8_t> png;
    std::vector<std::uint8_t> dib;
};

/// \brief Encode validated top-down RGBA on a worker before acquiring the clipboard.
/// \param width Image width.
/// \param height Image height.
/// \param rgba Four bytes per pixel, unpremultiplied.
/// \param max_bytes Combined PNG and DIB byte limit.
/// \return Both formats, or null on malformed input, encoding failure or quota overflow.
inline std::optional<ChatImageExport> EncodeChatClipboardImage(
        int width, int height, const std::vector<std::uint8_t>& rgba,
        std::size_t max_bytes = 96 * 1024 * 1024
) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
            std::size_t(width) * height > 12 * 1024 * 1024 ||
            rgba.size() != std::size_t(width) * height * 4) return {};
    const auto stride = (std::size_t(width) * 3 + 3) & ~std::size_t(3);
    const auto size = 40 + stride * height;
    if (size >= max_bytes) return {};
    ChatImageExport result;
    result.dib.resize(size);
    const auto word = [&](std::size_t offset, std::uint32_t value) {
        for (int i = 0; i < 4; ++i) result.dib[offset + i] = std::uint8_t(value >> (i * 8));
    };
    word(0, 40);
    word(4, width);
    word(8, height);
    word(12, 1u | (24u << 16)); // One plane, BGR24, bottom-up, DWORD row alignment.
    word(20, static_cast<std::uint32_t>(size - 40));
    const auto* src = rgba.data();
    for (int y = height - 1; y >= 0; --y) {
        auto* dst = result.dib.data() + 40 + y * stride;
        for (int x = 0; x < width; ++x, src += 4) {
            for (int c = 2; c >= 0; --c)
                *dst++ = std::uint8_t((src[c] * src[3] + 255 * (255 - src[3]) + 127) / 255);
        }
    }
    struct Sink {
        std::vector<std::uint8_t>& bytes;
        std::size_t limit;
        bool failed = false;
    } sink{result.png, max_bytes - size};
    const auto write = [](void* context, void* data, int length) {
        auto& out = *static_cast<Sink*>(context);
        if (out.failed || !data || length <= 0 || std::size_t(length) > out.limit - out.bytes.size()) {
            out.failed = true;
            return;
        }
        try {
            const auto offset = out.bytes.size();
            out.bytes.resize(offset + std::size_t(length));
            std::memcpy(out.bytes.data() + offset, data, std::size_t(length));
        } catch (...) { out.failed = true; }
    };
    if (!stbi_write_png_to_func(write, &sink, width, height, 4, rgba.data(), width * 4) ||
            sink.failed || result.png.empty()) return {};
    return result;
}

#if defined(_WIN32)
/// \brief Prepare movable clipboard handles on a worker, then publish once on the window thread.
class ChatClipboardExportWin32 {
public:
    /// \brief Prepare CF_UNICODETEXT for text content or an internal link.
    /// \param utf8 Nonempty UTF-8 without embedded NUL.
    /// \return An unpublished payload. Destruction frees untransferred handles.
    static ChatClipboardExportWin32 text(std::string_view utf8) {
        if (utf8.empty() || utf8.size() > INT_MAX || utf8.find('\0') != utf8.npos)
            throw std::invalid_argument("Invalid clipboard text");
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                               static_cast<int>(utf8.size()), nullptr, 0);
        if (length <= 0) throw std::invalid_argument("Invalid UTF-8");
        std::wstring wide(std::size_t(length), L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                static_cast<int>(utf8.size()), wide.data(), length) != length)
            throw std::runtime_error("Clipboard conversion failed");
        return {CF_UNICODETEXT, block(wide.c_str(), (wide.size() + 1) * sizeof(wchar_t)), {}};
    }

    /// \brief Prepare registered PNG and compatible CF_DIB.
    /// \param image Worker-encoded payload.
    /// \return Unpublished image handles.
    static ChatClipboardExportWin32 image(const ChatImageExport& image) {
        const auto format = RegisterClipboardFormatW(L"PNG");
        if (!format || image.png.empty() || image.dib.empty()) throw std::invalid_argument("Invalid image");
        return {format, block(image.png.data(), image.png.size()), block(image.dib.data(), image.dib.size())};
    }

    /// \brief Publish only after a fresh host permission check.
    /// \param owner Live application window. Never pass a null owner.
    /// \return True when every requested format was transferred to Windows.
    bool publish(HWND owner) {
        if (!owner || !m_primary || !OpenClipboard(owner)) return false;
        struct Guard { ~Guard() { CloseClipboard(); } } guard;
        if (!EmptyClipboard() || !SetClipboardData(m_format, m_primary.get())) return false;
        m_primary.release();
        if (m_dib) {
            if (!SetClipboardData(CF_DIB, m_dib.get())) return false;
            m_dib.release();
        }
        return true;
    }

private:
    struct Release {
        void operator()(HGLOBAL handle) const { GlobalFree(handle); }
    };
    using Handle = std::unique_ptr<std::remove_pointer_t<HGLOBAL>, Release>;

    ChatClipboardExportWin32(UINT format, Handle primary, Handle dib)
        : m_format(format), m_primary(std::move(primary)), m_dib(std::move(dib)) {}

    /// \brief Copy bytes into an unlocked, movable Windows allocation.
    /// \param source Validated text or image data.
    /// \param length Size in bytes.
    /// \return Owned handle until SetClipboardData succeeds.
    static Handle block(const void* source, std::size_t length) {
        Handle handle(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, length));
        if (!handle) throw std::bad_alloc();
        void* destination = GlobalLock(handle.get());
        if (!destination) throw std::runtime_error("Could not lock clipboard memory");
        std::memcpy(destination, source, length);
        GlobalUnlock(handle.get());
        return handle;
    }

    UINT m_format;
    Handle m_primary, m_dib;
};
#endif

} // namespace ImGuiX::Widgets
#endif
