#pragma once
#ifndef IMGUIX_EXTENSIONS_MEDIA_OPENGL3_TEXTURES_HPP
#define IMGUIX_EXTENSIONS_MEDIA_OPENGL3_TEXTURES_HPP
// Include the application's desktop OpenGL 3 loader first.
#include "image_views.hpp"

namespace ImGuiX::Media {
/// \brief Upload RGBA8 pixels in the current context and restore the caller's unpack state.
inline ImTextureID UploadImageGL3(const MediaFile& file) noexcept {
    if (file.width < 1 || file.height < 1 ||
        std::size_t(file.width) > file.rgba.size() / 4 / std::size_t(file.height))
        return ImTextureID_Invalid;
    GLint max_side = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_side);
    if (file.width > max_side || file.height > max_side) return ImTextureID_Invalid;
    GLint previous = 0, alignment = 0, stride = 0, row = 0, column = 0, buffer = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &stride);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &row);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &column);
    GLuint id = 0;
    glGenTextures(1, &id);
    if (!id) return ImTextureID_Invalid;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, file.width, file.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, file.rgba.data());
    GLint uploaded = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &uploaded);
    glBindTexture(GL_TEXTURE_2D, GLuint(previous));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(buffer));
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, row);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, column);
    if (uploaded != file.width) {
        glDeleteTextures(1, &id);
        return ImTextureID_Invalid;
    }
    return (ImTextureID)(intptr_t)id;
}

/// \brief Invoke only after the backend consumed all draw commands referencing this ID.
inline void ReleaseImageGL3(ImTextureID texture) noexcept {
    const GLuint id = (GLuint)(intptr_t)texture;
    glDeleteTextures(1, &id);
}
} // namespace ImGuiX::Media
#endif
