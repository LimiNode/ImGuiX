#include <imguix/core/i18n.hpp>
#include <imguix/core/media/media_cache.hpp>
#include <fstream>
#include <iostream>
#include <random>

bool other(ImGuiX::Media::MediaCache& cache, const std::string& id);

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("ix-installed-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    fs::create_directories(root / "assets/en");
    std::ofstream(root / "assets/en/Test.md") << "OK";
    ImGuiX::I18N::LangStore lang((root / "assets").string(), "en");
    if (lang.doc_with_origin("Test").relative_path != "en/Test.md" || lang.doc("Test") != "OK") return 2;
    ImGuiX::Media::MediaOptions options;
    options.resource_root = root / "assets";
    options.temp_root = root / "cache";
    options.scope = "review";
    ImGuiX::Media::MediaCache cache(options);
    const auto file = cache.stage("a.txt", {'o','k'})->get().file;
    if (!file || !other(cache, file->id)) return 3;
    std::cout << "PASS  Installed SDK, two translation units, LangStore, PluralRules, stage and reopen\n";
}
