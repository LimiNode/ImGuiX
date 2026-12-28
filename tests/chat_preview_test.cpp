#include "../examples/chat_media/chat_controller.hpp"

#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <unordered_map>

#include <imgui_internal.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

using namespace ImGuiX;
using namespace ImGuiX::Widgets;
using namespace ImGuiX::Media;
namespace fs = std::filesystem;

#define REQUIRE(test) do { if (!(test)) throw std::runtime_error(std::to_string(__LINE__) + ": " #test); } while (false)

namespace {

    /// \brief Generate real PNG and JPEG files or long, selectable UTF-8 text.
    /// \param ext Lowercase extension.
    /// \return Encoded payload.
    Bytes content(const std::string& ext) {
        Bytes data;
        if (ext == "txt" || ext == "log") {
            const std::string line = u8"Строка текста 123\n";
            for (int i = 0; i < 512; ++i) data.insert(data.end(), line.begin(), line.end());
            return data;
        }
        const Bytes rgb(640 * 360 * 3, 110);
        auto write = [](void* dest, void* bytes, int length) {
            auto& out = *static_cast<Bytes*>(dest);
            auto* ptr = static_cast<std::uint8_t*>(bytes);
            out.insert(out.end(), ptr, ptr + length);
        };
        if (ext == "jpg") REQUIRE(stbi_write_jpg_to_func(write, &data, 640, 360, 3, rgb.data(), 87));
        else REQUIRE(stbi_write_png_to_func(write, &data, 640, 360, 3, rgb.data(), 3 * 640));
        return data;
    }

    /// \brief Drive the actual editor and sample only draw commands belonging to its popup.
    struct Scene {
        ImageViews views{[](const MediaFile&) { return ImTextureID(100); }, [](ImTextureID) {}};
        Example::ChatController chat;
        ImGuiIO& io = ImGui::GetIO();
        std::unordered_map<std::string, ImVec2> positions;
        bool by_name = false;
        int clicks = 0;

        /// \brief Track coordinates from the real card layout, independent of style or language.
        /// \param cache Temporary storage.
        explicit Scene(MediaCache& cache)
            : chat(cache, views, [this](const ChatDraft& draft, const std::vector<File>&) {
                ChatMessage msg{"msg-" + std::to_string(chat.history.size()), "You", draft.text, {}};
                for (auto card : draft.attachments) {
                    const auto key = msg.id + "-" + card.id;
                    chat.receive(key, chat.items.at(card.id));
                    card.id = key;
                    msg.attachments.push_back(card);
                }
                chat.history.push_back(std::move(msg));
                return true;
            }) {
            const auto open = chat.hooks.open;
            const auto preview = chat.hooks.preview_box;
            chat.hooks.preview_box = [this, preview](const ChatAttachment& card, float width, float height) {
                const auto p = ImGui::GetCursorScreenPos();
                positions[card.name] = {p.x + (by_name ? width + 25.f : width * .5f), p.y + height * .5f};
                return preview(card, width, height);
            };
            chat.hooks.open = [this, open](const ChatAttachment& card) { ++clicks; open(card); };
        }

        /// \brief Draw at least one full frame with the same popup ID across language changes.
        /// \param count Number of frames.
        void frame(int count = 1) {
            while (count-- > 0) {
                ImGui::NewFrame();
                for (const ImWchar c : {0x0420, 0x0443, 0x0441, 0x0424, 0x044F})
                    REQUIRE(ImGui::GetFontBaked()->FindGlyphNoFallback(c));
                ImGui::SetNextWindowPos({0, 0});
                ImGui::SetNextWindowSize(io.DisplaySize);
                ImGui::Begin("##demo", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
                ImGui::TextUnformatted(u8"Русский");
                ImGui::Separator();
                chat.draw("support", chat.russian ? u8"Просмотр" : "Attachment");
                ImGui::End();
                ImGui::Render();
                views.afterRender();
            }
        }

        /// \brief Deliver real pointer motion and separate mouse down/up events.
        /// \param p Position in display coordinates.
        void click(ImVec2 p) {
            io.AddMousePosEvent(p.x, p.y);
            frame();
            io.AddMouseButtonEvent(0, true);
            frame();
            io.AddMouseButtonEvent(0, false);
            frame(4);
        }

        /// \brief Inspect the popup window after rendering.
        /// \return Active popup or null.
        ImGuiWindow* popup() const {
            auto& stack = ImGui::GetCurrentContext()->OpenPopupStack;
            return stack.empty() ? nullptr : stack[0].Window;
        }

        /// \brief Open a visible card with exactly one click.
        /// \param name UTF-8 filename.
        void open(const std::string& name) {
            frame(4);
            const auto before = clicks;
            click(positions.at(name));
            REQUIRE(clicks == before + 1);
            REQUIRE(popup() && !popup()->Hidden && popup()->Size.x > 200 && popup()->Size.y > 100);
        }

        /// \brief Require an actual image command or nonempty selectable text geometry.
        /// \param image Expected content type.
        void checkContent(bool image) {
            auto* win = popup();
            REQUIRE(win && chat.selected);
            int images = 0;
            int vertices = 0;
            for (const auto* list : ImGui::GetDrawData()->CmdLists) {
                if (list != win->DrawList && std::string(list->_OwnerName).find(win->Name) != 0) continue;
                if (list != win->DrawList) vertices += list->VtxBuffer.Size;
                for (const auto& cmd : list->CmdBuffer)
                    if (cmd.ElemCount && cmd.GetTexID() == ImTextureID(100)) ++images;
            }
            REQUIRE(image ? images > 0 : (images == 0 && vertices > 100));
        }

        /// \brief Close and ensure a late frame cannot reopen the popup.
        /// \param escape Use the keyboard instead of the visible close button.
        void close(bool escape) {
            if (escape) {
                io.AddKeyEvent(ImGuiKey_Escape, true);
                frame();
                io.AddKeyEvent(ImGuiKey_Escape, false);
            } else {
                REQUIRE(popup());
                const auto p = popup()->Pos;
                click({p.x + ImGui::GetStyle().WindowPadding.x + 5.f,
                       p.y + ImGui::GetStyle().WindowPadding.y + 5.f});
            }
            frame(5);
            REQUIRE(!popup() && !chat.selected);
        }

        /// \brief Stage one known-good attachment, waiting only in the test fixture.
        /// \param name Display name.
        /// \param data Encoded payload.
        void add(const std::string& name, const Bytes& data) {
            REQUIRE(chat.attach({name, data}));
            REQUIRE(chat.items.at(chat.state.draft.attachments.back().id)->get().file);
        }
    };

    /// \brief Locate the image quad independently of the clipping rectangle.
    /// \param scene Rendered image preview.
    /// \return Left and right image coordinates before clipping.
    ImVec2 horizontalBounds(const Scene& scene) {
        const auto* list = scene.popup()->DrawList;
        for (const auto& cmd : list->CmdBuffer) {
            if (!cmd.ElemCount || cmd.GetTexID() != ImTextureID(100)) continue;
            const auto corner = [&](int index) {
                return list->VtxBuffer[cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset + index]].pos.x;
            };
            return {corner(0), corner(1)};
        }
        throw std::runtime_error("Missing image quad");
    }

    /// \brief Verify that zoom and panning change the actual draw geometry.
    /// \param scene Open image preview.
    void checkNavigation(Scene& scene) {
        auto& io = scene.io;
        const auto initial = horizontalBounds(scene);
        const auto center = scene.popup()->Rect().GetCenter();
        io.AddMousePosEvent(center.x, center.y);
        scene.frame(2);
        io.AddMouseWheelEvent(0, 3.f);
        scene.frame(3);
        const auto zoomed = horizontalBounds(scene);
        REQUIRE(zoomed.y - zoomed.x > (initial.y - initial.x) * 1.5f);
        io.AddMouseButtonEvent(0, true);
        scene.frame();
        io.AddMousePosEvent(center.x + 30.f, center.y);
        scene.frame();
        io.AddMouseButtonEvent(0, false);
        scene.frame(2);
        const auto moved = horizontalBounds(scene);
        REQUIRE(moved.x - zoomed.x > 29.f && moved.x - zoomed.x < 31.f);
    }

    /// \brief Drive selection and copying without touching the workstation clipboard.
    /// \param scene Open UTF-8 preview.
    void checkCopy(Scene& scene) {
        auto& platform = ImGui::GetPlatformIO();
        const auto previous = platform.Platform_SetClipboardTextFn;
        const auto data = platform.Platform_ClipboardUserData;
        std::string copied;
        platform.Platform_ClipboardUserData = &copied;
        platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
            *static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData) = text;
        };
        scene.click(scene.popup()->Rect().GetCenter());
        for (const auto key : {ImGuiKey_A, ImGuiKey_C}) {
            scene.io.AddKeyEvent(ImGuiMod_Ctrl, true);
            scene.io.AddKeyEvent(key, true);
            scene.frame();
            scene.io.AddKeyEvent(key, false);
            scene.io.AddKeyEvent(ImGuiMod_Ctrl, false);
            scene.frame();
        }
        platform.Platform_SetClipboardTextFn = previous;
        platform.Platform_ClipboardUserData = data;
        REQUIRE(Bytes(copied.begin(), copied.end()) == scene.chat.selected->bytes);
    }

    /// \brief Exercise pending open, close before completion, failure and retry.
    /// \param scene Rendered fixture.
    void checkPending(Scene& scene) {
        auto& chat = scene.chat;
        for (bool cancel : {false, true}) {
            chat.resetConversation();
            std::promise<void> release;
            auto gate = release.get_future().share();
            chat.queue("blocked.txt", [gate] {
                gate.wait();
                return content("txt");
            });
            auto request = chat.items.begin()->second;
            scene.open("blocked.txt");
            REQUIRE(!chat.selected);
            if (cancel) scene.close(true);
            release.set_value();
            REQUIRE(request->get().file);
            scene.frame(3);
            if (cancel) REQUIRE(!scene.popup() && !chat.selected);
            else {
                scene.checkContent(false);
                scene.close(false);
            }
        }
        chat.resetConversation();
        int reads = 0;
        chat.queue("retry.txt", [&reads] {
            if (!reads++) throw MediaError::Missing;
            return content("txt");
        });
        REQUIRE(chat.items.begin()->second->get().error == MediaError::Missing);
        scene.open("retry.txt");
        REQUIRE(!chat.selected && !chat.hooks.can_submit());
        auto* win = scene.popup();
        // Locate the retry control relative to the final content line.
        scene.click({win->Pos.x + win->WindowPadding.x + 6.f, win->DC.CursorPosPrevLine.y + 5.f});
        REQUIRE(chat.items.begin()->second->get().file);
        scene.frame(4);
        scene.checkContent(false);
        scene.close(true);
        REQUIRE(reads == 2);
    }

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("ix-preview-" + std::to_string(std::random_device{}()));
    REQUIRE(fs::create_directory(root));
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    MediaOptions opts;
    opts.resource_root = root / "assets";
    opts.temp_root = root / "cache";
    opts.scope = "history";
    fs::create_directory(opts.resource_root);
    MediaCache cache(opts);
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1100, 760};
    io.IniFilename = nullptr;
    io.ConfigInputTrickleEventQueue = false;
    REQUIRE(io.Fonts->AddFontFromFileTTF(IMGUIX_TEST_FONT, 17.f, nullptr, io.Fonts->GetGlyphRangesCyrillic()));
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    io.Fonts->SetTexID(ImTextureID(20));
    {
        Scene scene(cache);
        auto& chat = scene.chat;
        for (const std::string ext : {"txt", "png", "jpg", "log"}) {
            const auto data = content(ext);
            const auto name = u8"Файл 429." + ext;
            for (const bool history : {false, true}) {
                chat.resetConversation();
                scene.add(name, data);
                if (history) REQUIRE(SubmitChatDraft(chat.state, chat.hooks));
                for (const bool by_name : {false, true}) {
                    scene.by_name = by_name;
                    scene.open(name);
                    chat.russian = !chat.russian;
                    scene.frame(3);
                    scene.checkContent(ext == "png" || ext == "jpg");
                    std::cout << ext << (history ? " history " : " draft ") << (by_name ? "name" : "preview")
                              << " popup=" << scene.popup()->Size.x << 'x' << scene.popup()->Size.y << '\n';
                    scene.close(by_name);
                }
            }
        }
        REQUIRE(scene.clicks == 16);
        chat.resetConversation();
        const auto png = content("png");
        for (int i = 0; i < 4; ++i) scene.add(std::to_string(i) + ".png", png);
        REQUIRE(SubmitChatDraft(chat.state, chat.hooks));
        scene.add(u8"Файл 429.txt", content("txt"));
        scene.add("next.png", png);
        scene.add("second.jpg", content("jpg"));
        REQUIRE(SubmitChatDraft(chat.state, chat.hooks));
        scene.open("1.png");
        scene.checkContent(true);
        checkNavigation(scene);
        scene.close(true);
        scene.open(u8"Файл 429.txt");
        scene.checkContent(false);
        checkCopy(scene);
        scene.close(false);
        checkPending(scene);
    }
    ImGui::DestroyContext();
    std::cout << "PASS  16 clicks, Cyrillic, zoom/pan, text copy, mixed history, pending, cancellation, retry, Escape and X\n";
}
