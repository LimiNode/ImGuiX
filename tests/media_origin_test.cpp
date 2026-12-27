#include <algorithm>
#include <cassert>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <nlohmann/json.hpp>
#include <fmt/format.h>
#include <imguix/core/i18n/PluralRules.hpp>
#include <imguix/core/i18n/LangStore.hpp>
#ifndef IMGUIX_HEADER_ONLY
#  include <imguix/core/i18n/PluralRules.ipp>
#  include <imguix/core/i18n/LangStore.ipp>
#endif
#include <imguix/core/media/media_cache.hpp>
namespace fs = std::filesystem;
int main() {
    auto root = fs::temp_directory_path() / ("imguix-lang-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(root)) return 1;
    struct Remove { fs::path dir; ~Remove() { std::error_code ec; fs::remove_all(dir, ec); } } remove{root};
    const auto base = root / "resources/i18n";
    fs::create_directories(base / "en");
    fs::create_directories(base / "ru");
    std::ofstream(base / "en/Guide.md") << "![illustration](test.png)";
    std::ofstream(base / "en/Other.md") << "English";
    std::ofstream(base / "ru/Other.md") << "Russian";
    ImGuiX::I18N::LangStore store(base.u8string(), "en");
    store.set_language("ru");
    auto info = store.doc_with_origin("Guide");
    if (info.text != store.doc("Guide") || info.relative_path != "en/Guide.md") return 2;
    if (store.doc_with_origin("Other").relative_path != "ru/Other.md") return 3;
    if (!store.doc_with_origin("Missing").relative_path.empty()) return 4;
    store.set_language("en");
    if (store.doc_with_origin("Other").relative_path != "en/Other.md") return 5;
    std::cout << "PASS  LangStore language change, document origin, missing page and fallback\n";
}
