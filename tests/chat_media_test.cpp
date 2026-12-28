#include <imguix/widgets/chat/chat.hpp>

#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace ImGuiX::Widgets;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at " << __LINE__ << " - " << #condition << '\n'; \
    std::abort(); \
} } while (false)

namespace {

void checkDraft() {
    ChatState state;
    ChatConfig config;
    config.max_files = 2;
    config.max_text_bytes = 8;
    ChatHooks hooks;
    int acquired = 0;
    int released = 0;
    hooks.store = [&](const ChatFile&) { return std::to_string(++acquired); };
    hooks.release = [&](const ChatAttachment&) { ++released; };
    for (const ChatFile& file : std::vector<ChatFile>{
        { "../test.txt", {'x'} }, { "bad\\file.log", {'x'} }, { "empty.txt", {} },
        { "fake.jpg", {'a'} }, { "fake.PNG", {'a'} }, { "a.psd", {'x'} },
        { "nul.txt", {0} }, { "a.txt", {0xc0, 0x80} }, { "a.log", {0xed, 0xa0, 0x80} },
        { "a.txt", {0xf4, 0x90, 0x80, 0x80} }, { "a.txt", {0xf0, 0x80, 0x80, 0x80} },
        { "a.txt", {0xe2, 0x98} }, { "a.txt", {0xff} }
    }) {
        CHECK(!AttachChatFile(state, file, hooks, config));
        CHECK(state.error == ChatError::InvalidFile);
    }
    CHECK(!AttachChatFile(state, { "a.log", std::vector<std::uint8_t>(9, 't') }, hooks, config));
    CHECK(state.error == ChatError::TooLarge);
    CHECK(acquired == 0);
    CHECK(AttachChatFile(state, { "a.TXT", {0xf0, 0x9f, 0x98, 0x80} }, hooks, config));
    CHECK(AttachChatFile(state, { "x.log", {'z'} }, hooks, config));
    CHECK(!AttachChatFile(state, { "a.log", {'z'} }, hooks, config));
    CHECK(state.error == ChatError::TooMany);
    CHECK(acquired == 2);
    RemoveChatAttachment(state, 1, hooks);
    CHECK(released == 1 && state.draft.attachments.front().id == "1");
    hooks.submit = [](const ChatDraft&) -> bool { throw std::runtime_error("unavailable"); };
    CHECK(!SubmitChatDraft(state, hooks));
    CHECK(state.error == ChatError::Rejected);
    CHECK(state.draft.attachments.size() == 1);
    DiscardChatDraft(state, hooks);
    CHECK(released == acquired && state.draft.attachments.empty());
    hooks.store = [](const ChatFile&) { return std::string(); };
    CHECK(!AttachChatFile(state, { "a.txt", {'x'} }, hooks));
    CHECK(state.error == ChatError::Storage);
}

struct Fixture {
    std::string clipboard;
    int reads = 0;
    int image_reads = 0;
    int previews = 0;
    int accepts = 0;
    int releases = 0;
    int picks = 0;
    ImVec2 attach_position;
    bool has_image = false;
    bool is_online = false;
    std::vector<ChatFile> stored;
    std::vector<ChatDraft> sent;
    ChatState first, second;
    ChatHooks hooks;
    ChatConfig config;
    std::vector<ChatMessage> messages;

    static const char* readText(ImGuiContext*) {
        auto& self = *static_cast<Fixture*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
        ++self.reads;
        return self.clipboard.c_str();
    }

    Fixture() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(960, 600);
        unsigned char* pixels;
        int width, height;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        auto& platform = ImGui::GetPlatformIO();
        platform.Platform_ClipboardUserData = this;
        platform.Platform_GetClipboardTextFn = readText;
        hooks.pick_files = [&] { ++picks; };
        hooks.clipboard_image = [&]() -> std::optional<ChatFile> {
            ++image_reads;
            if (!has_image) return {};
            // Signature fixture, no real decoder or texture backend needed in these UI tests.
            return ChatFile{ "clip.png", {137, 80, 78, 71, 13, 10, 26, 10, 1} };
        };
        hooks.store = [&](const ChatFile& file) {
            stored.push_back(file);
            return std::to_string(stored.size());
        };
        hooks.release = [&](const ChatAttachment&) { ++releases; };
        hooks.preview = [&](const ChatAttachment&) { ++previews; };
        hooks.submit = [&](const ChatDraft& draft) {
            ++accepts;
            if (!is_online) return false;
            sent.push_back(draft);
            return true;
        };
        config.inline_characters = 4;
        config.inline_lines = 2;
        first.draft.text = "before";
        second.draft.text = "other";
    }

    ~Fixture() { ImGui::DestroyContext(); }

    void frame() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("host");
        ImGui::BeginChild("a", ImVec2(460, 0));
        attach_position.x = ImGui::GetCursorScreenPos().x + ImGui::GetFrameHeight() * .5f;
        DrawChat("one", first, messages, hooks, config);
        attach_position.y = ImGui::GetItemRectMin().y + ImGui::GetFrameHeight() * .5f;
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("b", ImVec2(460, 0));
        DrawChat("two", second, messages, hooks, config);
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();
        CHECK(ImGui::GetPlatformIO().Platform_GetClipboardTextFn == readText);
        CHECK(ImGui::GetPlatformIO().Platform_ClipboardUserData == this);
    }

    void clickAttach() {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(attach_position.x, attach_position.y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
    }

    void key(ImGuiKey key, bool is_ctrl = false) {
        auto& io = ImGui::GetIO();
        if (is_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(key, true);
        frame();
        io.AddKeyEvent(key, false);
        if (is_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
    }
};

void checkEditor() {
    Fixture ui;
    ui.frame();
    ui.frame();
    ui.key(ImGuiKey_V, true);
    CHECK(ui.reads == 0 && ui.image_reads == 0);
    ui.clickAttach();
    CHECK(ui.picks == 1);

    ui.first.focus_editor = true;
    ui.frame();
    ui.frame();
    ui.frame();
    ui.key(ImGuiKey_A, true);
    ui.clipboard = "ab";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.first.draft.text == "ab");
    CHECK(ui.second.draft.text == "other");
    CHECK(ui.reads == 1 && ui.image_reads == 1);
    ui.key(ImGuiKey_LeftArrow);
    ui.clipboard = u8"ЖЩ";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.first.draft.text == u8"aЖЩb");
    ui.key(ImGuiKey_Z, true);
    CHECK(ui.first.draft.text == "ab");

    ui.key(ImGuiKey_A, true);
    ui.clipboard = "abcde";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.first.draft.text == "ab");
    CHECK(ui.stored.size() == 1 && ui.stored[0].name == "paste.txt");
    CHECK(ui.stored[0].bytes.size() == 5 && ui.previews > 0);
    ui.clipboard = "x\ny\n";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.stored.size() == 2);
    ui.has_image = true;
    int deferred = 0;
    ui.hooks.queue_clipboard_image = [&] { ++deferred; return true; };
    ui.key(ImGuiKey_V, true);
    CHECK(deferred == 1 && ui.reads == 4 && ui.image_reads == 4 && ui.stored.size() == 2);
    ui.hooks.queue_clipboard_image = {};
    ui.key(ImGuiKey_V, true);
    CHECK(ui.stored.size() == 3 && ui.stored.back().name == "clip.png");
    CHECK(ui.reads == 4 && ui.image_reads == 5);
    ui.has_image = false;
    ui.first.paste = ChatPaste::Inline;
    ui.clipboard = "a rather long selection replacing text";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.first.draft.text == ui.clipboard);
    CHECK(ui.first.draft.attachments.size() == 3);
    ui.first.paste = ChatPaste::Attachment;
    ui.clipboard = "1";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.stored.size() == 4);
    ui.key(ImGuiKey_V, true);
    CHECK(ui.stored.size() == 4 && ui.first.error == ChatError::TooMany);
    ui.key(ImGuiKey_Enter, true);
    CHECK(ui.accepts == 1 && ui.first.error == ChatError::Rejected);
    CHECK(ui.sent.empty() && ui.first.draft.attachments.size() == 4);
    ui.first.focus_editor = true;
    ui.frame();
    ui.frame();
    ui.frame();
    ui.is_online = true;
    ui.key(ImGuiKey_Enter, true);
    CHECK(ui.accepts == 2 && ui.sent.size() == 1 && ui.sent.front().attachments.size() == 4);
    CHECK(ui.first.draft.text.empty() && ui.first.draft.attachments.empty() && ui.releases == 0);

    ui.messages.push_back({ "message-1", "Support", "Hi", { ui.sent.front().attachments.front() } });
    ui.previews = 0;
    ui.second.focus_editor = true;
    ui.frame();
    ui.frame();
    ui.frame();
    CHECK(ui.previews >= 2);
    ui.key(ImGuiKey_A, true);
    ui.clipboard = "new";
    ui.key(ImGuiKey_V, true);
    CHECK(ui.second.draft.text == "new");
    CHECK(ui.first.draft.text.empty() && ui.first.draft.attachments.empty());
}

} // namespace

int main() {
    checkDraft();
    checkEditor();
    std::cout << "Chat draft and headless ImGui tests passed\n";
}
