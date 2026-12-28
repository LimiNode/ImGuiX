#include <imguix/widgets/chat/chat.hpp>
#include <imgui_internal.h>

#include <iostream>
#include <stdexcept>
#include <utility>

using namespace ImGuiX::Widgets;
using Action = ChatAttachmentAction;

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(std::to_string(__LINE__) + ": " #test); } while (false)

int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {840, 620};
    io.IniFilename = nullptr;
    io.ConfigInputTrickleEventQueue = false;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    auto& platform = ImGui::GetPlatformIO();
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) { return "custom:scope-1/r3"; };
    ChatState state;
    ChatHooks hooks;
    const std::vector<ChatMessage> history{{"m1", "Author", {}, {{"old", "item.txt", 5}}}};
    std::vector<std::pair<std::string, Action>> events;
    ImVec2 original{}, repeated{};
    int legacy = 0, imports = 0;
    hooks.preview_box = [&](const ChatAttachment& card, float, float) {
        auto top = ImGui::GetCursorScreenPos();
        auto& point = card.id == "old" ? original : repeated;
        point = {top.x + 5, top.y + 5};
        return false;
    };
    hooks.open = [&](const auto&) { ++legacy; };
    hooks.store = [&](const auto&) { ++imports; return "unexpected"; };
    auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("host", nullptr, ImGuiWindowFlags_NoDecoration);
        DrawChat("example", state, history, hooks);
        ImGui::End();
        ImGui::Render();
    };
    auto click = [&](ImVec2 point, int button) {
        io.AddMousePosEvent(point.x, point.y);
        frame();
        io.AddMouseButtonEvent(button, true);
        frame();
        io.AddMouseButtonEvent(button, false);
        frame();
        frame();
        frame();
    };
    frame();
    frame();
    click(original, 0);
    REQUIRE(legacy == 1 && events.empty());

    bool allow_open = true;
    hooks.can_attachment_action = [&](const auto&, Action action) {
        return action == Action::Reattach || (allow_open && action == Action::Open);
    };
    hooks.on_attachment_action = [&](std::string key, Action action) {
        REQUIRE(std::string(ImGui::GetCurrentWindow()->Name) == "host");
        events.emplace_back(std::move(key), action);
        if (action == Action::Reattach) {
            REQUIRE(AttachChatReference(state, {"new", "copy.txt", 5}));
        }
    };
    click(original, 0);
    REQUIRE(legacy == 1 && events.size() == 1 && events.back().first == "old");
    REQUIRE(events.back().second == Action::Open);
    click(original, 1);
    auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    REQUIRE(popups.Size == 1 && popups[0].Window);
    auto* menu = popups[0].Window;
    // The host exposes only Open and Attach again. Click the last menu row.
    click({menu->Pos.x + menu->WindowPadding.x + 8, menu->DC.CursorPosPrevLine.y + 5}, 0);
    REQUIRE(popups.empty() && events.size() == 2 && events.back().second == Action::Reattach);
    REQUIRE(state.draft.attachments.size() == 1 && !imports);
    click(repeated, 0);
    REQUIRE(events.size() == 3 && events.back().first == "new");
    allow_open = false;
    click(repeated, 0);
    REQUIRE(events.size() == 3 && legacy == 1);

    int pasted = 0;
    hooks.paste_attachment_link = [&](std::string value) {
        REQUIRE(value == "custom:scope-1/r3");
        ++pasted;
        return true;
    };
    state.focus_editor = true;
    frame();
    frame();
    frame();
    const auto paste = [&] {
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_V, true);
        frame();
        io.AddKeyEvent(ImGuiKey_V, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
    };
    paste();
    REQUIRE(pasted == 1 && !imports && state.draft.text.empty());
    state.paste = ChatPaste::Inline;
    paste();
    REQUIRE(pasted == 1 && !imports && state.draft.text == "custom:scope-1/r3");
    state.paste = ChatPaste::Attachment;
    std::vector<ChatFile> pending;
    hooks.queue_pasted_file = [&](ChatFile item) { pending.push_back(std::move(item)); };
    paste();
    REQUIRE(pasted == 1 && !imports && pending.size() == 1 && pending.front().name == "paste.txt");
    REQUIRE(std::string(pending.front().bytes.begin(), pending.front().bytes.end()) == "custom:scope-1/r3");
    REQUIRE(state.draft.text == "custom:scope-1/r3");
    hooks.queue_pasted_file = [](ChatFile) { throw std::runtime_error("queue unavailable"); };
    paste();
    REQUIRE(!imports && state.error == ChatError::Storage);
    ImGui::DestroyContext();
    std::cout << "PASS  Legacy open, deferred menu action, capability check, link paste, inline override and deferred pasted file\n";
}
