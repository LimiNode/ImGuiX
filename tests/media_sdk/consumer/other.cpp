#include <imguix/core/i18n.hpp>
#include <imguix/core/media/media_cache.hpp>

bool other(ImGuiX::Media::MediaCache& cache, const std::string& id) {
    ImGuiX::I18N::PluralRules plural;
    const auto file = cache.reopen(id)->get().file;
    return file && file->bytes == ImGuiX::Media::Bytes{'o','k'} && plural.category("en", 1) == "one";
}
