#include <imguix/core/i18n.hpp>
#include <imguix/core/media/attachment_access.hpp>
#include <imguix/widgets/chat/chat_state.hpp>
#include <imguix/core/media/media_cache.hpp>

bool other(ImGuiX::Media::MediaCache& cache, const ImGuiX::Widgets::ChatMessage& message,
           const ImGuiX::Media::AttachmentReader<int>& reader) {
    ImGuiX::I18N::PluralRules plural;
    const auto cards = ImGuiX::Widgets::ListChatAttachments(message);
    if (cards.size() != 1 || reader.read(1, ImGuiX::Media::AttachmentPurpose::Preview).poll().error !=
            ImGuiX::Media::AttachmentError::Busy) return false;
    const auto file = cache.reopen(cards.front().id)->get().file;
    return file && file->bytes == ImGuiX::Media::Bytes{'o','k'} && plural.category("en", 1) == "one";
}
