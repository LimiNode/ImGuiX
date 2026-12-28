#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_MARKDOWN_IMAGES_HPP
#define IMGUIX_EXTENSIONS_MEDIA_MARKDOWN_IMAGES_HPP
#include "image_views.hpp"
#include <imgui_md.h>
#include <functional>
#include <string>
#include <unordered_map>

namespace ImGuiX::Media {
/// \brief Renderer bound to one document. The controller resolves links according to document trust.
class MarkdownImages : public imgui_md {
public:
    using Resolve = std::function<Request(const std::string&)>;
    /// \brief The default empty resolver denies all images. Bind one per page or chat message.
    MarkdownImages(ImageViews& views, Resolve resolve, std::size_t max_links = 12)
        : m_views(views), m_resolve(std::move(resolve)), m_limit(max_links) {}

    /// \brief Call when the language or document has changed, or on explicit retry.
    void reset() { m_requests.clear(); }

protected:
    bool get_image(image_info& info) const override {
        auto it = m_requests.find(m_img_src);
        if (it == m_requests.end()) {
            if (!m_resolve || m_img_src.size() > 8192 || m_requests.size() >= m_limit) return false;
            it = m_requests.emplace(m_img_src, m_resolve(m_img_src)).first;
        }
        const auto& request = it->second;
        if (!request || !request->ready()) {
            ImGui::TextDisabled("%s", request ? "..." : "[x]");
            return false;
        }
        const auto file = request->get().file;
        if (file && file->width > 0 && file->height > 0) {
            // Mirror imgui_md::SPAN_IMG sizing before touching the texture pool.
            const auto& style = ImGui::GetStyle();
            const float available = ImGui::GetContentRegionAvail().x;
            const float width = (std::min)(file->width * style.FontScaleMain, available);
            if (width <= 0.0f) return false;
            const float height = width * (float(file->height) / float(file->width));
            const float border = 2.0f * style.ImageBorderSize;
            const ImVec2 bounds{width + border, height + border};
            if (!ImGui::IsRectVisible(bounds)) {
                ImGui::Dummy(bounds);
                return false;
            }
        }
        const auto texture = m_views.texture(file);
        if (texture == ImTextureID_Invalid) {
            ImGui::TextDisabled("[x]");
            return false;
        }
        info.texture_id = texture;
        info.size = {float(file->width), float(file->height)};
        info.uv0 = {0, 0};
        info.uv1 = {1, 1};
        return true;
    }
    void open_url() const override {} // No implicit browser action from an untrusted message.

private:
    ImageViews& m_views;
    Resolve m_resolve;
    std::size_t m_limit;
    mutable std::unordered_map<std::string,Request> m_requests;
};
} // namespace ImGuiX::Media
#endif
