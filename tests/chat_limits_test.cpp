#include <imguix/widgets/chat/chat.hpp>
#include <iostream>

using namespace ImGuiX::Widgets;

/// \brief Exercise a capacity policy with the actual attach button and user input.
int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1100, 760};
    io.IniFilename = nullptr;
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    ChatState state;
    ChatConfig config;
    ChatHooks hooks;
    std::size_t next = 0, picks = 0;
    hooks.store = [&](const ChatFile&) { return std::to_string(++next); };
    hooks.pick_files = [&] { ++picks; };
    const ChatFile file{"example.txt", {'X'}};
    ImVec2 pos;
    auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##demo", nullptr, ImGuiWindowFlags_NoDecoration);
        pos.x = ImGui::GetCursorScreenPos().x + ImGui::GetFrameHeight() * .5f;
        DrawChat("support", state, {}, hooks, config);
        pos.y = ImGui::GetItemRectMin().y + ImGui::GetFrameHeight() * .5f;
        ImGui::End();
        ImGui::Render();
    };
    auto button = [&] {
        frame();
        frame();
        io.AddMousePosEvent(pos.x, pos.y);
        frame();
        const auto n = picks;
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        return picks > n;
    };
    if (config.max_files != 4) return 1;
    for (int i = 0; i < 4; i++) if (!AttachChatFile(state, file, hooks, config)) return 2;
    if (button()) return 3;
    config.max_files = 12;
    if (!button()) return 4;
    for (int i = 4; i < 12; i++) if (!AttachChatFile(state, file, hooks, config)) return 5;
    if (button()) return 6;
    if (AttachChatFile(state, file, hooks, config) || state.error != ChatError::TooMany) return 7;
    RemoveChatAttachment(state, 0, hooks);
    if (!button()) return 8;
    ImGui::DestroyContext();
    std::cout << "PASS  Picker inactive at 4/4, active at 4/12, inactive at 12/12, item 13 rejected, active after removal\n";
}
