#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <imguix/widgets/chat/chat_png.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <imguix/widgets/chat/chat_files.hpp>

#include <cstdlib>
#include <iostream>

using namespace ImGuiX::Widgets;

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at " << __LINE__ << " - " << #condition << '\n'; \
    std::abort(); \
} } while (false)

namespace {

void write32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int i = 0; i < 4; ++i) bytes[offset + i] = std::uint8_t(value >> (i * 8));
}

void checkDib() {
    // One column, two 24-bit rows. Red is above blue, with 4-byte alignment.
    std::vector<std::uint8_t> bytes(48, 0);
    write32(bytes, 0, 40);
    write32(bytes, 4, 1);
    write32(bytes, 8, 2);
    bytes[12] = 1;
    bytes[14] = 24;
    bytes[40] = 255;
    bytes[46] = 255;
    const auto rgb = DecodeChatDib(bytes.data(), bytes.size());
    CHECK(rgb && rgb->width == 1 && rgb->height == 2);
    CHECK(rgb->pixels == std::vector<std::uint8_t>({255,0,0,0,0,255}));
    CHECK(!DecodeChatDib(bytes.data(), bytes.size(), 1));
    for (std::size_t n = 0; n < bytes.size(); ++n) CHECK(!DecodeChatDib(bytes.data(), n));
    CHECK(!EncodeChatPng(*rgb, 8));
    auto png = EncodeChatPng(*rgb, 1024);
    CHECK(png && png->name == "clipboard.png");
    auto padded = png->bytes;
    padded.resize(padded.size() + 8, 0x55);
    const auto copied = CopyChatPng(padded.data(), padded.size(), png->bytes.size());
    CHECK(copied && copied->bytes == png->bytes);
    CHECK(!CopyChatPng(padded.data(), padded.size(), png->bytes.size() - 1));
    padded[8] = 0xff;
    CHECK(!CopyChatPng(padded.data(), padded.size(), padded.size()));
    int width, height, channels;
    auto* pixels = stbi_load_from_memory(
            png->bytes.data(), static_cast<int>(png->bytes.size()), &width, &height, &channels, 3
    );
    CHECK(pixels && width == 1 && height == 2 && channels == 3);
    CHECK(std::equal(rgb->pixels.begin(), rgb->pixels.end(), pixels));
    stbi_image_free(pixels);

    // Top-down 32-bit V5 with standard RGB masks and ignored alpha.
    bytes.assign(132, 0);
    write32(bytes, 0, 124);
    write32(bytes, 4, 2);
    write32(bytes, 8, 0xffffffffu);
    bytes[12] = 1;
    bytes[14] = 32;
    write32(bytes, 16, 3);
    write32(bytes, 40, 0x00ff0000);
    write32(bytes, 44, 0x0000ff00);
    write32(bytes, 48, 0x000000ff);
    write32(bytes, 124, 0x00336699);
    write32(bytes, 128, 0xff119900);
    const auto v5 = DecodeChatDib(bytes.data(), bytes.size());
    CHECK(v5 && v5->width == 2 && v5->height == 1);
    CHECK(v5->pixels == std::vector<std::uint8_t>({0x33,0x66,0x99,0x11,0x99,0}));
    for (std::size_t n = 0; n < bytes.size(); ++n) CHECK(!DecodeChatDib(bytes.data(), n));
    write32(bytes, 112, 5);
    CHECK(!DecodeChatDib(bytes.data(), bytes.size()));
    write32(bytes, 112, 0);
    write32(bytes, 40, 0x01000000);
    CHECK(!DecodeChatDib(bytes.data(), bytes.size()));
    write32(bytes, 16, 0);
    write32(bytes, 8, 0x80000000u);
    CHECK(!DecodeChatDib(bytes.data(), bytes.size()));
    write32(bytes, 8, 1);
    write32(bytes, 4, 0xffffffffu);
    CHECK(!DecodeChatDib(bytes.data(), bytes.size()));
}

} // namespace

int main() {
    checkDib();
    std::cout << "DIB, DIBV5 and PNG roundtrip tests passed\n";
}
