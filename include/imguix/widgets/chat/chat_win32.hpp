#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_WIN32_HPP
#define IMGUIX_WIDGETS_CHAT_WIN32_HPP

#if defined(_WIN32)
#include "chat_files.hpp"
#include "chat_png.hpp"
#include <stdexcept>
#include <windows.h>
#include <cwchar>
#include <commdlg.h>

namespace ImGuiX::Widgets {

/// \brief Read registered PNG or CF_DIBV5 and CF_DIB screenshots on demand.
/// \param owner Native window handle for the clipboard.
/// \param config Attachment policies.
/// \return An image or null if the clipboard contains no supported image format.
/// \throws std::runtime_error On lock failure, malformed image, size or encoding error.
/// \note Invoke from ChatHooks::clipboard_image. The editor catches adapter errors.
inline std::optional<ChatFile> GetChatClipboardImageWin32(
        HWND owner,
        const ChatConfig& config = {}
) {
    const UINT png = RegisterClipboardFormatW(L"PNG");
    const auto supported = [png]() -> UINT {
        if (png && IsClipboardFormatAvailable(png)) return png;
        if (IsClipboardFormatAvailable(CF_DIBV5)) return CF_DIBV5;
        if (IsClipboardFormatAvailable(CF_DIB)) return CF_DIB;
        return 0;
    };
    if (!supported()) return {};
    std::optional<ChatRgb> rgb;
    {
        if (!OpenClipboard(owner)) throw std::runtime_error("Clipboard unavailable");
        struct ClipboardGuard {
            ~ClipboardGuard() { CloseClipboard(); }
        } guard;
        const auto format = supported();
        if (!format) return {};
        const auto block = static_cast<HGLOBAL>(GetClipboardData(format));
        if (!block) throw std::runtime_error("Clipboard image unavailable");
        const auto size = GlobalSize(block);
        if (!size) throw std::runtime_error("Empty clipboard image");
        const auto* data = static_cast<const std::uint8_t*>(GlobalLock(block));
        if (!data) throw std::runtime_error("Clipboard lock failed");
        struct LockGuard {
            HGLOBAL block;
            ~LockGuard() { GlobalUnlock(block); }
        } lock{ block };
        if (format == png) {
            auto file = CopyChatPng(data, size, config.max_image_bytes);
            if (!file) throw std::runtime_error("Invalid PNG or byte quota exceeded");
            return file;
        }
        rgb = DecodeChatDib(data, size);
    }
    if (!rgb) throw std::runtime_error("Unsupported DIB");
    auto file = EncodeChatPng(*rgb, config.max_image_bytes);
    if (!file) throw std::runtime_error("PNG encoding failed or exceeded quota");
    return file;
}

/// \brief Display a multi-file picker without changing the working directory.
/// \param owner Native window handle for modality.
/// \return Selected paths, or an empty vector on cancel.
/// \throws std::runtime_error On common dialog failure.
inline std::vector<std::filesystem::path> PickChatPathsWin32(HWND owner) {
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrFilter = L"PNG, JPEG, TXT, LOG\0*.png;*.jpg;*.jpeg;*.txt;*.log\0";
    dialog.Flags = OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&dialog)) {
        if (CommDlgExtendedError()) throw std::runtime_error("File picker failed");
        return {};
    }

    const std::wstring first_name(buffer.data());
    const std::filesystem::path first(first_name);
    const wchar_t* cursor = buffer.data() + first_name.size() + 1;
    if (!*cursor) return { first };
    const auto directory = first;
    std::vector<std::filesystem::path> result;
    while (*cursor) {
        result.push_back(directory / cursor);
        cursor += std::wcslen(cursor) + 1;
    }
    return result;
}

/// \brief Compatibility wrapper for hosts that only accept one path.
inline std::optional<std::filesystem::path> PickChatPathWin32(HWND owner) {
    auto paths = PickChatPathsWin32(owner);
    if (paths.empty()) return {};
    return paths.front();
}

} // namespace ImGuiX::Widgets
#endif
#endif
