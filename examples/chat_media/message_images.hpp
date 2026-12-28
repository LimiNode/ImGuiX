#pragma once
#ifndef IMGUIX_EXAMPLE_MESSAGE_IMAGES_HPP
#define IMGUIX_EXAMPLE_MESSAGE_IMAGES_HPP

#include <imguix/extensions/media/markdown_images.hpp>
#include <imguix/widgets/chat/chat.hpp>

namespace ImGuiX::Example {
/// \brief One allowlist for one message and its exact revision. Build it from verified host metadata.
using MessageImages = std::unordered_map<std::string, Media::Request>;

/// \brief Only match explicit attachment references. No path, URL or global cache lookup.
inline Media::MarkdownImages::Resolve AttachmentResolver(MessageImages entries) {
    return [entries = std::move(entries)](const std::string& ref) -> Media::Request {
        if (ref.size() <= 11 || ref.compare(0, 11, "attachment:") != 0) return {};
        const auto key = ref.substr(11);
        if (key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")
                != std::string::npos) return {};
        const auto it = entries.find(key);
        return (it == entries.end()) ? Media::Request{} : it->second;
    };
}

/// \brief Owner for one AI response. Recreate on message revision or scope change.
class MessageBody {
public:
    MessageBody(Media::ImageViews& views, MessageImages attachments)
        : m_markdown(views, AttachmentResolver(std::move(attachments))) {}

    /// \brief Draw from the controller's optional render_text hook.
    void draw(const Widgets::ChatMessage& msg) {
        const auto* start = msg.text.data();
        m_markdown.print(start, start + msg.text.size());
    }

private:
    Media::MarkdownImages m_markdown;
};
} // namespace ImGuiX::Example
#endif
