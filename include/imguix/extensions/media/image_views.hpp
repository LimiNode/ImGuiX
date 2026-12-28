#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_IMAGE_VIEWS_HPP
#define IMGUIX_EXTENSIONS_MEDIA_IMAGE_VIEWS_HPP
#include <imguix/core/media/media_cache.hpp>
#include <imgui.h>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace ImGuiX::Media {
/// \brief One pool per render context. All methods and destruction run on its render thread.
class ImageViews {
public:
    using Upload = std::function<ImTextureID(const MediaFile&)>;
    using Release = std::function<void(ImTextureID)>;

    /// \brief Supply nonthrowing callbacks. Destroy the pool before shutting down the renderer.
    ImageViews(Upload upload, Release release, std::size_t capacity = 32)
        : m_upload(std::move(upload)), m_release(std::move(release)), m_capacity(capacity) {
        if (!m_upload || !m_release) throw std::invalid_argument("Texture callbacks required");
    }
    ImageViews(const ImageViews&) = delete;
    ImageViews& operator=(const ImageViews&) = delete;
    ~ImageViews() { clear(); }

    /// \brief Lookup or upload valid pixels at most once per live object in this renderer.
    ImTextureID texture(const File& file) {
        if (!file || file->rgba.empty()) return ImTextureID_Invalid;
        auto found = m_slots.find(file.get());
        if (found != m_slots.end()) {
            found->second.used = true;
            return found->second.texture;
        }
        if (m_slots.size() >= m_capacity) return ImTextureID_Invalid;
        const auto id = m_upload(*file);
        if (id != ImTextureID_Invalid) {
            try { m_slots.emplace(file.get(), Slot{file, id, true}); }
            catch (...) { m_release(id); throw; }
        }
        return id;
    }

    /// \brief Draw a bounded preview and return whether the user clicked it.
    bool thumbnail(const File& file, ImVec2 bounds = {196.0f, 104.0f}) {
        if (!file || !file->width || !file->height) return false;
        bounds.x = (std::min)(bounds.x, ImGui::GetContentRegionAvail().x);
        const float scale = (std::min)({1.0f, bounds.x / file->width, bounds.y / file->height});
        if (scale <= 0.0f) return false;
        const ImVec2 size{file->width * scale, file->height * scale};
        if (!ImGui::IsRectVisible(size)) {
            ImGui::Dummy(size);
            return false;
        }
        auto id = texture(file);
        if (id == ImTextureID_Invalid) return false;
        ImGui::Image(id, size);
        return ImGui::IsItemClicked();
    }

    /// \brief Call after all draw data for this context has been consumed by the backend.
    void afterRender() {
        for (auto iter = m_slots.begin(); iter != m_slots.end(); ) {
            if (iter->second.used) {
                iter->second.used = false;
                ++iter;
            } else {
                m_release(iter->second.texture);
                iter = m_slots.erase(iter);
            }
        }
    }

    /// \brief Reset before context loss. Only called when no draw data is pending.
    void clear() {
        for (const auto& pair : m_slots) m_release(pair.second.texture);
        m_slots.clear();
    }

private:
    struct Slot { File file; ImTextureID texture; bool used; };
    Upload m_upload;
    Release m_release;
    std::size_t m_capacity;
    std::unordered_map<const MediaFile*,Slot> m_slots;
};
} // namespace ImGuiX::Media
#endif
