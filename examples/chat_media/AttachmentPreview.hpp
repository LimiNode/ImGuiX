#pragma once
#ifndef IMGUIX_EXAMPLE_ATTACHMENT_PREVIEW_HPP
#define IMGUIX_EXAMPLE_ATTACHMENT_PREVIEW_HPP

#include <algorithm>
#include <cmath>
#include <string>

#include <imguix/extensions/media/image_views.hpp>

namespace ImGuiX::Example {

    /// \brief Own the per-opening interaction state separately from the cache and the card ID.
    class AttachmentPreview {
    public:
        /// \brief Reset selection, scrolling and zoom when a different card is opened.
        void reset() {
            m_fit = true;
            m_pan = {};
            m_text.clear();
            ++m_opening;
        }

        /// \brief Start a centered non-modal preview, including its initial loading frame.
        /// \param title Localized caption. Independent of the popup ID.
        /// \param name Untrusted basename, rendered literally.
        /// \param open_now True on the initiating click only.
        /// \param russian Use Russian control labels.
        /// \return True when the caller must draw content and call EndPopup().
        bool begin(const char* title, const std::string& name, bool open_now, bool russian) {
            constexpr const char* id = "##attachment-preview";
            if (open_now) ImGui::OpenPopup(id);
            if (!ImGui::IsPopupOpen(id)) return false;

            // Break the auto-fit cycle: the first image needs a nonzero canvas before it can draw.
            const auto* viewport = ImGui::GetMainViewport();
            const auto area = viewport->WorkSize;
            const float em = ImGui::GetFontSize();
            const auto extent = [em](float available, float preferred) {
                return (std::max)(1.f, (std::min)(available - em, (std::max)(preferred * em, available * .75f)));
            };
            ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Always, {.5f, .5f});
            ImGui::SetNextWindowBgAlpha(1.f);
            ImGui::SetNextWindowSize({extent(area.x, 28.f), extent(area.y, 16.f)});
            if (!ImGui::BeginPopup(id, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) return false;

            const bool close = ImGui::Button("X##close") || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            ImGui::SetItemTooltip("%s", russian ? u8"Закрыть (Esc)" : "Close (Esc)");
            if (close) {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return false;
            }
            adjacent(ImGui::CalcTextSize(title).x);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(title);
            adjacent(ImGui::CalcTextSize(name.c_str()).x);
            ImGui::TextDisabled("%s", name.c_str());
            ImGui::SetItemTooltip("%s", name.c_str());
            ImGui::Separator();
            return true;
        }

        /// \brief Draw selection-enabled UTF-8 text or a clipped image with zoom and drag.
        /// \param file Validated, immutable cache result.
        /// \param views Render-context texture owner.
        /// \param russian Use Russian controls.
        /// \param allow_copy Enable the built-in text editor and its clipboard shortcuts.
        void content(const Media::File& file, Media::ImageViews& views, bool russian, bool allow_copy = true) {
            if (file->rgba.empty() && !allow_copy) {
                // A scoped host may require a separate authorization check for clipboard export.
                if (ImGui::BeginChild("##read-only", {}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar)) {
                    const auto* begin = reinterpret_cast<const char*>(file->bytes.data());
                    ImGui::TextUnformatted(begin, begin + file->bytes.size());
                }
                ImGui::EndChild();
                return;
            }
            if (file->rgba.empty()) {
                if (m_text.empty()) m_text.assign(reinterpret_cast<const char*>(file->bytes.data()), file->bytes.size());
                if (ImGui::Button(russian ? u8"Скопировать всё" : "Copy all"))
                    ImGui::SetClipboardText(m_text.c_str());
                // Each opening gets fresh cursor, selection and scroll state, even for equal-length text.
                ImGui::PushID(m_opening);
                ImGui::InputTextMultiline("##text", m_text.data(), m_text.size() + 1,
                        ImGui::GetContentRegionAvail(), ImGuiInputTextFlags_ReadOnly);
                ImGui::PopID();
                return;
            }

            const auto texture = views.texture(file);
            if (texture == ImTextureID_Invalid) {
                ImGui::TextWrapped("%s", russian ? u8"Текстура недоступна. Повторяем загрузку..."
                                                : "Texture unavailable. Retrying...");
                return;
            }
            const auto fit = russian ? u8"Вписать" : "Fit";
            if (ImGui::Button(fit)) {
                m_fit = true;
                m_pan = {};
            }
            if (nextButton("1:1")) {
                m_fit = false;
                m_zoom = 1.f;
                m_pan = {};
            }
            const bool smaller = nextButton("-");
            const bool larger = nextButton("+");
            if (ImGui::GetContentRegionAvail().x > ImGui::GetFontSize() * 22.f) {
                adjacent(ImGui::GetFontSize() * 12.f);
                ImGui::TextDisabled("%d x %d", file->width, file->height);
            }
            const auto top = ImGui::GetCursorScreenPos();
            const auto size = ImGui::GetContentRegionAvail();
            if (size.x <= 0 || size.y <= 0) return;
            if (m_fit) m_zoom = (std::min)(size.x / file->width, size.y / file->height);
            ImGui::InvisibleButton("##canvas", size);
            const bool hovered = ImGui::IsItemHovered();
            const auto& io = ImGui::GetIO();
            const float step = larger ? 1.f : smaller ? -1.f : hovered ? io.MouseWheel : 0.f;
            const ImVec2 center{top.x + size.x * .5f, top.y + size.y * .5f};
            if (step != 0.f) {
                // Keep the content under the pointer stationary for wheel zoom.
                const float next = std::clamp(m_zoom * std::pow(1.25f, step), .01f, 64.f);
                const auto anchor = hovered ? io.MousePos : center;
                const float k = next / m_zoom;
                m_pan.x = (anchor.x - center.x) * (1.f - k) + m_pan.x * k;
                m_pan.y = (anchor.y - center.y) * (1.f - k) + m_pan.y * k;
                m_zoom = next;
                m_fit = false;
            }
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                m_pan.x += io.MouseDelta.x;
                m_pan.y += io.MouseDelta.y;
            }
            const ImVec2 half{.5f * file->width * m_zoom, .5f * file->height * m_zoom};
            const float dx = (std::max)(0.f, half.x - size.x * .5f);
            const float dy = (std::max)(0.f, half.y - size.y * .5f);
            m_pan.x = std::clamp(m_pan.x, -dx, dx);
            m_pan.y = std::clamp(m_pan.y, -dy, dy);
            if (hovered && (dx || dy)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);

            auto* draw = ImGui::GetWindowDrawList();
            draw->PushClipRect(top, {top.x + size.x, top.y + size.y}, true);
            draw->AddImage(texture, {center.x + m_pan.x - half.x, center.y + m_pan.y - half.y},
                           {center.x + m_pan.x + half.x, center.y + m_pan.y + half.y});
            draw->PopClipRect();
        }

    private:
        /// \brief Place the next control on the current line only when it fits.
        /// \param width Next item's required width.
        static void adjacent(float width) {
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right)
                ImGui::SameLine();
        }

        /// \brief Draw an adjacent toolbar action.
        /// \param label Button text.
        /// \return True on activation.
        static bool nextButton(const char* label) {
            adjacent(ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.f);
            return ImGui::Button(label);
        }

        ImVec2 m_pan{};
        float m_zoom = 1.f;
        bool m_fit = true;
        int m_opening = 0;
        std::string m_text;
    };

} // namespace ImGuiX::Example
#endif
