#pragma once
#ifndef IMGUIX_EXAMPLE_CHAT_DEMO_STYLE_HPP
#define IMGUIX_EXAMPLE_CHAT_DEMO_STYLE_HPP

#include <filesystem>
#include <imguix/utils/path_utils.hpp>
#include <imgui-SFML.h>
#include <imgui.h>

namespace ImGuiX::Example {

/// \brief Configure the standalone SFML context and upload the bundled Cyrillic font.
/// \return False when font data or the renderer is unavailable.
inline bool setupChatStyle() {
    // Keep demo styling local to this standalone ImGui context.
    ImGui::GetIO().IniFilename = nullptr;
    auto& style = ImGui::GetStyle();
    style.FrameRounding = 5.f;
    style.PopupRounding = 8.f;
    style.WindowPadding = {16.f, 14.f};
    style.FramePadding = {9.f, 6.f};
    style.ItemSpacing = {9.f, 7.f};
    style.Colors[ImGuiCol_WindowBg] = ImVec4(.065f, .083f, .115f, 1.f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(.09f, .115f, .155f, 1.f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(.125f, .167f, .228f, 1.f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(.65f, .72f, .82f, 1.f);
    style.Colors[ImGuiCol_Button] = ImVec4(.14f, .32f, .55f, 1.f);
    const auto path = ImGuiX::Utils::resolveExecPath("data/resources/fonts/NotoSans-Regular.ttf");
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path)) ||
        !ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 17.0f, nullptr, ImGui::GetIO().Fonts->GetGlyphRangesCyrillic()) ||
        !ImGui::SFML::UpdateFontTexture()) {
        return false;
    }
    return true;
}

} // namespace ImGuiX::Example
#endif
