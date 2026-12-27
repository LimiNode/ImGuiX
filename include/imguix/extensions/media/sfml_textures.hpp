#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_SFML_TEXTURES_HPP
#define IMGUIX_EXTENSIONS_MEDIA_SFML_TEXTURES_HPP

#include "image_views.hpp"
#include <SFML/Graphics/Texture.hpp>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace ImGuiX::Media {

/// \brief Own SFML 3 textures for a single ImGui-SFML render context.
/// \note Keep this adapter alive until ImageViews has released every texture.
class SfmlTextures {
public:
    /// \brief Upload pixels decoded by the cache, preserving ImGui-SFML's ID convention.
    /// \param file Validated, tightly packed RGBA8 data.
    /// \return Backend texture ID, or ImTextureID_Invalid on allocation failure.
    ImTextureID upload(const MediaFile& file) noexcept {
        if (file.width < 1 || file.height < 1 ||
            std::size_t(file.width) > file.rgba.size() / 4 / std::size_t(file.height))
            return ImTextureID_Invalid;
        try {
            auto texture = std::make_unique<sf::Texture>();
            if (!texture->resize({static_cast<unsigned>(file.width), static_cast<unsigned>(file.height)}))
                return ImTextureID_Invalid;
            texture->update(file.rgba.data());
            texture->setSmooth(true);
            const auto native = texture->getNativeHandle();
            ImTextureID id{};
            static_assert(sizeof(native) <= sizeof(id), "Texture handle must fit in ImTextureID");
            std::memcpy(&id, &native, sizeof(native));
            if (id == ImTextureID_Invalid || !m_owned.emplace(id, std::move(texture)).second)
                return ImTextureID_Invalid;
            return id;
        } catch (...) { return ImTextureID_Invalid; }
    }

    /// \brief Release the resource after drawing, with the SFML context still active.
    /// \param id ID returned by upload().
    void release(ImTextureID id) { m_owned.erase(id); }

private:
    std::unordered_map<ImTextureID,std::unique_ptr<sf::Texture>> m_owned;
};
} // namespace ImGuiX::Media
#endif
