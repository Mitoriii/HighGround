// The game's interface typeface for the port's overlays (see gamefont.h).
//
// interfc\fonts\font_small_white.stx: an STX texture (header: "STX", ..., width at +0xC, height at +0x10, format 0x52
// at +0x3C; the pixels last), 256 x 256 DXT5: white glyphs with their dark edge. font_small_white.txt: the sheet's
// size, then "<cell width> <line height>", "<space> <kerning>", then a line a character: the character and its box
// (x0 y0 x1 y1, x1 its last column) in the sheet. The game puts the boxes side by side.

#include "debug/gamefont.h"

#include <windows.h>
#include <d3d9.h>

#include <cstring>
#include <sstream>
#include <vector>

#include "core/log.h"
#include "game/resources.h"
#include "imgui.h"

namespace swrots::debug {

namespace {

constexpr const char* kSheet = "interfc\\fonts\\font_small_white.stx";
constexpr const char* kBoxes = "interfc\\fonts\\font_small_white.txt";

struct Glyph {
    float x0, y0, x1, y1; // in the sheet, pixels
    bool present = false;
};

IDirect3DDevice9* g_Device = nullptr;
IDirect3DTexture9* g_Texture = nullptr;
std::vector<uint8_t> g_Sheet; // the file, kept: the game's restarts make the device again, the PAKs not there yet
float g_SheetW = 0, g_SheetH = 0;
Glyph g_Glyphs[256];
ULONGLONG g_TriedAt = 0;

// The two files, read once.
bool ReadFont()
{
    if (!g_Sheet.empty())
        return true;
    std::vector<uint8_t> sheet, boxes;
    if (!game::ReadDiscResource(kSheet, sheet) || !game::ReadDiscResource(kBoxes, boxes) || sheet.size() < 0x40 ||
        std::memcmp(sheet.data(), "STX", 3) != 0)
        return false;
    std::istringstream text(std::string(boxes.begin(), boxes.end()));
    std::string line;
    for (int number = 1; std::getline(text, line); ++number) {
        if (number <= 3 || line.size() < 3)
            continue;
        Glyph g;
        std::istringstream(line.substr(1)) >> g.x0 >> g.y0 >> g.x1 >> g.y1;
        g.x1 += 1;
        g.present = g.x1 > g.x0;
        g_Glyphs[static_cast<unsigned char>(line[0])] = g;
    }
    g_Sheet = std::move(sheet);
    return true;
}

bool Load()
{
    if (g_Texture)
        return true;
    const ULONGLONG now = GetTickCount64();
    if (!g_Device || (g_TriedAt && now - g_TriedAt < 1000))
        return false;
    g_TriedAt = now;
    if (!ReadFont())
        return false;
    const std::vector<uint8_t>& sheet = g_Sheet;
    uint32_t w = 0, h = 0;
    std::memcpy(&w, sheet.data() + 0xC, 4);
    std::memcpy(&h, sheet.data() + 0x10, 4);
    const uint8_t format = sheet[0x3C]; // 0x52: DXT5 (docs/modding/file-formats.md)
    const size_t bytes = size_t(w) * h; // DXT5: 16 bytes a 4 x 4 block
    if (format != 0x52 || w == 0 || h == 0 || w % 4 || h % 4 || bytes > sheet.size()) {
        LOG_WARN("Game font: unexpected sheet (%ux%u, format %u)", w, h, format);
        return false;
    }
    // The device takes no managed textures (D3D9Ex): the sheet is filled in system memory, then copied to the
    // card (the default pool; released and made again with the device).
    IDirect3DTexture9* staging = nullptr;
    IDirect3DTexture9* texture = nullptr;
    HRESULT hr = g_Device->CreateTexture(w, h, 1, 0, D3DFMT_DXT5, D3DPOOL_SYSTEMMEM, &staging, nullptr);
    if (SUCCEEDED(hr))
        hr = g_Device->CreateTexture(w, h, 1, 0, D3DFMT_DXT5, D3DPOOL_DEFAULT, &texture, nullptr);
    D3DLOCKED_RECT lr;
    if (SUCCEEDED(hr))
        hr = staging->LockRect(0, &lr, nullptr, 0);
    if (FAILED(hr)) {
        LOG_WARN("Game font: the sheet's texture could not be made (0x%08lX)", hr);
        if (staging)
            staging->Release();
        if (texture)
            texture->Release();
        return false;
    }
    const uint8_t* pixels = sheet.data() + sheet.size() - bytes;
    const size_t rowBytes = size_t(w) / 4 * 16;
    for (uint32_t row = 0; row < h / 4; ++row)
        std::memcpy(static_cast<uint8_t*>(lr.pBits) + size_t(row) * lr.Pitch, pixels + row * rowBytes, rowBytes);
    staging->UnlockRect(0);
    hr = g_Device->UpdateTexture(staging, texture);
    staging->Release();
    if (FAILED(hr)) {
        LOG_WARN("Game font: the sheet could not be copied to the card (0x%08lX)", hr);
        texture->Release();
        return false;
    }
    g_Texture = texture;
    g_SheetW = float(w);
    g_SheetH = float(h);
    LOG_INFO("Game font: %s loaded (%ux%u)", kSheet, w, h);
    return true;
}

// A text's (UTF-8) characters as the sheets have them: Latin-1, capitals only (an accented small letter's capital is
// 0x20 before it, as the plain ones'); '?' for a character outside it.
std::string SheetText(const std::string& text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned c = static_cast<unsigned char>(text[i]);
        if (c >= 0x80) {
            const unsigned next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
            const bool latin = (c == 0xC2 || c == 0xC3) && (next & 0xC0) == 0x80;
            while (i + 1 < text.size() && (static_cast<unsigned char>(text[i + 1]) & 0xC0) == 0x80)
                ++i;
            c = latin ? (c & 3) << 6 | (next & 0x3F) : '?';
        }
        if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7))
            c -= 0x20;
        out += char(c);
    }
    return out;
}

// A character's box, the space's for one the font does not have.
const Glyph& GlyphOf(char c)
{
    const Glyph& g = g_Glyphs[static_cast<unsigned char>(c)];
    return g.present ? g : g_Glyphs[static_cast<unsigned char>(' ')];
}

} // namespace

float GameFontWidth(float height, float stretch, const std::string& text)
{
    if (!Load())
        return 0;
    float width = 0;
    for (char c : SheetText(text)) {
        const Glyph& g = GlyphOf(c);
        width += g.x1 - g.x0;
    }
    return width * height / kGameFontLine * stretch;
}

bool GameFontText(ImDrawList* draw, const ImVec2& at, float height, float stretch, unsigned colour,
    const std::string& text)
{
    if (!Load())
        return false;
    const float sy = height / kGameFontLine, sx = sy * stretch;
    const ImTextureID id = reinterpret_cast<ImTextureID>(g_Texture);
    float x = at.x;
    for (char c : SheetText(text)) {
        const Glyph& g = GlyphOf(c);
        const float w = (g.x1 - g.x0) * sx;
        if (c != ' ')
            draw->AddImage(id, ImVec2(x, at.y), ImVec2(x + w, at.y + (g.y1 - g.y0) * sy),
                ImVec2(g.x0 / g_SheetW, g.y0 / g_SheetH), ImVec2(g.x1 / g_SheetW, g.y1 / g_SheetH), colour);
        x += w;
    }
    return true;
}

void GameFontDeviceCreated(IDirect3DDevice9* device)
{
    g_Device = device;
    g_TriedAt = 0;
}

void GameFontDeviceReleasing()
{
    if (g_Texture)
        g_Texture->Release();
    g_Texture = nullptr;
    g_Device = nullptr;
}

} // namespace swrots::debug
