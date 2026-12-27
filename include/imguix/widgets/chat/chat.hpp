#pragma once
#ifndef IMGUIX_WIDGETS_CHAT_HPP
#define IMGUIX_WIDGETS_CHAT_HPP

#include "chat_state.hpp"
#include <imgui.h>

namespace ImGuiX::Widgets {

/// \brief Draw a chat in the remaining region of the current ImGui window.
/// \param id Stable ID unique in this window or current ID scope.
/// \param state Mutable draft belonging to this conversation.
/// \param messages Host history, ordered oldest to newest.
/// \param hooks Host callbacks. Render and release callbacks must not throw.
/// \param config Policies and localized labels.
/// \thread_safety Call on the same thread that draws the ImGui frame.
inline void DrawChat(
        const char* id,
        ChatState& state,
        const std::vector<ChatMessage>& messages,
        const ChatHooks& hooks,
        const ChatConfig& config = {}
);

} // namespace ImGuiX::Widgets

#include "chat.ipp"
#endif
