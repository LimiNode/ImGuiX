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

/// \brief Independent copy of a registered PNG or packed DIB. No OS handles survive.
struct ChatClipboardImage {
    bool is_png;
    std::vector<std::uint8_t> data;
};

/// \brief Snapshot an image during the UI paste callback without conversion or file I/O.
/// \param owner Native window handle for the clipboard.
/// \param max_bytes Maximum raw allocation to copy, including DIB headers and padding.
/// \return Owned bytes or null when the editor should try plain text instead.
/// \throws std::runtime_error On lock failure.
/// \throws std::length_error When the clipboard image exceeds the raw byte quota.
inline std::optional<ChatClipboardImage> CopyChatClipboardWin32(HWND owner, std::size_t max_bytes) {
    const UINT png = RegisterClipboardFormatW(L"PNG");
    const auto supported = [png]() -> UINT {
        if (png && IsClipboardFormatAvailable(png)) return png;
        if (IsClipboardFormatAvailable(CF_DIBV5)) return CF_DIBV5;
        if (IsClipboardFormatAvailable(CF_DIB)) return CF_DIB;
        return 0;
    };
    if (!supported()) return {};
    if (!OpenClipboard(owner)) throw std::runtime_error("Clipboard unavailable");
    struct ClipboardGuard {
        ~ClipboardGuard() { CloseClipboard(); }
    } guard;
    const auto format = supported();
    if (!format) return {};
    const auto block = static_cast<HGLOBAL>(GetClipboardData(format));
    if (!block) throw std::runtime_error("Clipboard image unavailable");
    const auto size = GlobalSize(block);
    if (!size) throw std::runtime_error("Invalid clipboard image size");
    if (size > max_bytes) throw std::length_error("Clipboard image over quota");
    const auto* data = static_cast<const std::uint8_t*>(GlobalLock(block));
    if (!data) throw std::runtime_error("Clipboard lock failed");
    struct LockGuard {
        HGLOBAL block;
        ~LockGuard() { GlobalUnlock(block); }
    } lock{block};
    return ChatClipboardImage{format == png, {data, data + size}};
}

/// \brief Convert a snapshot outside the clipboard lock, preferably on a worker.
/// \param image Owned raw clipboard bytes.
/// \param max_bytes Encoded PNG size limit.
/// \return A valid candidate, or null on malformed input or quota failure.
inline std::optional<ChatFile> ConvertChatClipboardWin32(const ChatClipboardImage& image, std::size_t max_bytes) {
    if (image.is_png) return CopyChatPng(image.data.data(), image.data.size(), max_bytes);
    auto rgb = DecodeChatDib(image.data.data(), image.data.size());
    return rgb ? EncodeChatPng(*rgb, max_bytes) : std::nullopt;
}

/// \brief Synchronous compatibility helper. Prefer CopyChatClipboardWin32 for interactive editors.
/// \param owner Native window handle for the clipboard.
/// \param config Attachment policies.
/// \return An image or null if the clipboard contains no supported image format.
/// \throws std::runtime_error On lock failure, malformed image, size or encoding error.
inline std::optional<ChatFile> GetChatClipboardImageWin32(HWND owner, const ChatConfig& config = {}) {
    auto image = CopyChatClipboardWin32(owner, (std::max)(config.max_image_bytes, std::size_t(65) * 1024 * 1024));
    if (!image) return {};
    auto file = ConvertChatClipboardWin32(*image, config.max_image_bytes);
    if (!file) throw std::runtime_error("Invalid clipboard image or byte quota exceeded");
    return file;
}

/// \brief Display a multi-file picker without changing the working directory.
/// \param owner Native window handle for modality.
/// \param multiple Permit selecting several paths.
/// \return Selected paths, or an empty vector on cancel.
/// \throws std::runtime_error On common dialog failure.
inline std::vector<std::filesystem::path> PickChatPathsWithOptionsWin32(HWND owner, bool multiple) {
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrFilter = L"PNG, JPEG, TXT, LOG\0*.png;*.jpg;*.jpeg;*.txt;*.log\0";
    dialog.Flags = (multiple ? OFN_ALLOWMULTISELECT : 0) | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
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

/// \brief Display the standard multi-file picker.
/// \param owner Native window handle for modality.
/// \return All selected paths or an empty list on cancellation.
inline std::vector<std::filesystem::path> PickChatPathsWin32(HWND owner) {
    return PickChatPathsWithOptionsWin32(owner, true);
}

/// \brief Compatibility wrapper for hosts that only accept one path.
inline std::optional<std::filesystem::path> PickChatPathWin32(HWND owner) {
    auto paths = PickChatPathsWithOptionsWin32(owner, false);
    if (paths.empty()) return {};
    return paths.front();
}

} // namespace ImGuiX::Widgets
#endif
#endif
