#include "launcher/launcher.h"

#include <windows.h>
#include <d3d9.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "core/install.h"
#include "core/joinlink.h"
#include "core/log.h"
#include "imgui.h"
#include "launcher/hilt_png.h"
#include "launcher/json.h"
#include "launcher/lang.h"
#include "launcher/net.h"
#include "launcher/ui.h"
#include "version.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace swrots::launcher {

Ui g_Ui;

namespace {

IDirect3D9* g_D3D = nullptr;
D3DPRESENT_PARAMETERS g_Present = {};
UINT g_ResizeWidth = 0, g_ResizeHeight = 0;
bool g_DeviceLost = false;

// --- Widgets ------------------------------------------------------------------------------------------------

bool ColouredButton(const char* label, const ImVec2& size, ImU32 base, ImU32 hovered, ImU32 active, ImU32 text)
{
    ImGui::PushStyleColor(ImGuiCol_Button, base);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
    ImGui::PushStyleColor(ImGuiCol_Text, text);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

} // namespace

bool StartedByRecompLauncher()
{
    wchar_t value[8] = {};
    return GetEnvironmentVariableW(L"RECOMPLAUNCHER", value, DWORD(std::size(value))) != 0 && wcscmp(value, L"1") == 0;
}

bool AccentButton(const char* label, const ImVec2& size)
{
    return ColouredButton(label, size, IM_COL32(34, 112, 214, 255), IM_COL32(58, 150, 255, 255),
        IM_COL32(26, 92, 180, 255), IM_COL32(255, 255, 255, 255));
}

bool DangerButton(const char* label, const ImVec2& size)
{
    return ColouredButton(label, size, IM_COL32(150, 44, 52, 255), IM_COL32(196, 60, 68, 255), IM_COL32(120, 34, 42, 255),
        IM_COL32(255, 255, 255, 255));
}

bool BeginPanel(const char* id, const ImVec2& size, const ImVec2& padding, ImGuiChildFlags flags, ImGuiWindowFlags window)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    const bool open = ImGui::BeginChild(id, size, flags | ImGuiChildFlags_AlwaysUseWindowPadding, window);
    ImGui::PopStyleVar();
    return open;
}

bool CancelPressed()
{
    return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
}

void MutedText(const char* text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, colour::kMuted);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void PageTitle(const char* title, const char* subtitle)
{
    ImGui::PushFont(g_Ui.title);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (subtitle)
        MutedText(subtitle);
    ImGui::Dummy(ImVec2(0, S(6)));
}

void SectionTitle(const char* title)
{
    ImGui::Dummy(ImVec2(0, S(8)));
    ImGui::PushFont(g_Ui.bold);
    ImGui::PushStyleColor(ImGuiCol_Text, colour::kAccent);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, S(2)));
}

void Badge(const char* text, ImU32 tint)
{
    ImGui::PushFont(g_Ui.caption);
    const ImVec2 size = ImGui::CalcTextSize(text), pad(S(7), S(2));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(at, ImVec2(at.x + size.x + pad.x * 2, at.y + size.y + pad.y * 2), (tint & 0x00FFFFFF) | 0x30000000, S(9));
    draw->AddRect(at, ImVec2(at.x + size.x + pad.x * 2, at.y + size.y + pad.y * 2), (tint & 0x00FFFFFF) | 0xA0000000, S(9));
    draw->AddText(ImVec2(at.x + pad.x, at.y + pad.y), tint, text);
    ImGui::Dummy(ImVec2(size.x + pad.x * 2, size.y + pad.y * 2));
    ImGui::PopFont();
}

namespace {

// The hilt's picture, decoded and scaled to the size it is drawn at (again when the window's scale changes).
IDirect3DTexture9* g_Hilt = nullptr;
int g_HiltWidth = 0, g_HiltHeight = 0;
bool g_HiltFailed = false;
constexpr float kHiltShape = 560.0f / 120.0f; // the picture's width for its height
constexpr float kHiltAxis = 0.59f;            // where the emitter's centre is, down the picture
constexpr float kHiltMouth = 0.93f;           // where the blade comes out, along the picture

IDirect3DTexture9* HiltTexture(int width, int height)
{
    if (g_Hilt && g_HiltWidth == width && g_HiltHeight == height)
        return g_Hilt;
    if (g_HiltFailed || width < 1 || height < 1)
        return g_Hilt;
    const bool initialised = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    IWICImagingFactory* wic = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IDirect3DTexture9* texture = nullptr;
    std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 4);
    // Converted to premultiplied colours before scaling, so the transparent surroundings do not bleed into the
    // edge; divided again below, as the pictures are drawn with plain alpha.
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(kHiltPng), DWORD(sizeof(kHiltPng)))) &&
        SUCCEEDED(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
            WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(converter, UINT(width), UINT(height), WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(scaler->CopyPixels(nullptr, UINT(width) * 4, UINT(pixels.size()), pixels.data())) &&
        SUCCEEDED(g_Ui.device->CreateTexture(UINT(width), UINT(height), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture,
            nullptr))) {
        D3DLOCKED_RECT locked = {};
        if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, 0))) {
            for (int y = 0; y < height; ++y) {
                const uint8_t* from = pixels.data() + size_t(y) * size_t(width) * 4;
                uint8_t* to = static_cast<uint8_t*>(locked.pBits) + size_t(y) * size_t(locked.Pitch);
                for (int x = 0; x < width; ++x, from += 4, to += 4) {
                    const unsigned alpha = from[3];
                    for (int c = 0; c < 3; ++c)
                        to[c] = alpha ? uint8_t(std::min(255u, (from[c] * 255u + alpha / 2) / alpha)) : 0;
                    to[3] = uint8_t(alpha);
                }
            }
            texture->UnlockRect(0);
        } else {
            texture->Release();
            texture = nullptr;
        }
    }
    for (IUnknown* object : { static_cast<IUnknown*>(scaler), static_cast<IUnknown*>(converter),
             static_cast<IUnknown*>(frame), static_cast<IUnknown*>(decoder), static_cast<IUnknown*>(stream),
             static_cast<IUnknown*>(wic) })
        if (object)
            object->Release();
    if (initialised)
        CoUninitialize();
    if (!texture) {
        LOG_WARN("The hilt's picture could not be prepared; a plain one is drawn.");
        g_HiltFailed = true;
        return g_Hilt;
    }
    if (g_Hilt)
        g_Hilt->Release();
    g_Hilt = texture;
    g_HiltWidth = width;
    g_HiltHeight = height;
    return g_Hilt;
}

} // namespace

void SaberBarClose()
{
    if (g_Hilt)
        g_Hilt->Release();
    g_Hilt = nullptr;
    g_HiltWidth = g_HiltHeight = 0;
}

void SaberBar(float fraction, const ImVec2& size)
{
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const float middle = std::floor(at.y + size.y * 0.5f);
    const float hiltHeight = std::floor(size.y * 0.71f), hiltWidth = std::floor(hiltHeight * kHiltShape);
    const float hiltTop = std::floor(middle - hiltHeight * kHiltAxis);
    const float bladeHalf = size.y * 0.095f;
    const float start = at.x + hiltWidth * kHiltMouth, end = at.x + size.x - size.y * 0.5f;

    // Where the blade will reach.
    draw->AddRectFilled(ImVec2(start, middle - bladeHalf), ImVec2(end, middle + bladeHalf), IM_COL32(255, 255, 255, 16), bladeHalf);

    const float length = (end - start) * fraction;
    if (length > 1.0f) {
        // A white blade in a blue glow: wider and fainter layers around it, with a slight flicker.
        const float time = float(ImGui::GetTime());
        const float flicker = 0.94f + 0.06f * std::sin(time * 31.0f) * std::sin(time * 7.3f);
        const float tip = start + length;
        constexpr int kLayers = 12;
        for (int layer = kLayers; layer >= 1; --layer) {
            const float part = float(layer) / float(kLayers);
            const float reach = bladeHalf + size.y * 0.38f * part * part * flicker;
            const int alpha = int(8.0f + 40.0f * (1.0f - part));
            draw->AddRectFilled(ImVec2(start - bladeHalf, middle - reach), ImVec2(tip + (reach - bladeHalf) * 0.8f, middle + reach),
                IM_COL32(30, 120, 255, alpha), reach);
        }
        draw->AddRectFilled(ImVec2(start - bladeHalf, middle - bladeHalf), ImVec2(tip, middle + bladeHalf),
            IM_COL32(255, 255, 255, 255), bladeHalf);
    }

    // The hilt, over the blade's start.
    if (IDirect3DTexture9* hilt = HiltTexture(int(hiltWidth), int(hiltHeight)))
        draw->AddImage(ImTextureID(intptr_t(hilt)), ImVec2(at.x, hiltTop), ImVec2(at.x + hiltWidth, hiltTop + hiltHeight));
    else
        draw->AddRectFilled(ImVec2(at.x, middle - size.y * 0.2f), ImVec2(at.x + hiltWidth * 0.95f, middle + size.y * 0.2f),
            IM_COL32(168, 174, 186, 255), S(3));
}

void LogBox(const char* id, const std::vector<std::wstring>& lines, const ImVec2& size)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(5, 7, 12, 255));
    if (ImGui::BeginChild(id, size, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        ImGui::PushFont(g_Ui.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, colour::kMuted);
        ImGuiListClipper clipper;
        clipper.Begin(int(lines.size()));
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                ImGui::TextUnformatted(Utf8(lines[size_t(i)]).c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        // Follows the end unless the player scrolled up.
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - S(30))
            ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

namespace {

// --- Look ---------------------------------------------------------------------------------------------------

void ApplyStyle()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 8.0f;
    style.GrabRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.TabRounding = 6.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(18, 16);
    style.FramePadding = ImVec2(12, 7);
    style.ItemSpacing = ImVec2(10, 9);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.CellPadding = ImVec2(8, 6);
    style.ScrollbarSize = 14.0f;
    style.SeparatorTextBorderSize = 1.0f;
    ImVec4* c = style.Colors;
    auto rgb = [](int r, int g, int b, int a = 255) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); };
    c[ImGuiCol_Text] = rgb(228, 234, 246);
    c[ImGuiCol_TextDisabled] = rgb(112, 124, 150);
    c[ImGuiCol_WindowBg] = rgb(9, 12, 20);
    c[ImGuiCol_ChildBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = rgb(16, 22, 36, 250);
    c[ImGuiCol_Border] = rgb(38, 50, 76);
    c[ImGuiCol_FrameBg] = rgb(24, 33, 54);
    c[ImGuiCol_FrameBgHovered] = rgb(34, 47, 78);
    c[ImGuiCol_FrameBgActive] = rgb(40, 58, 98);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = rgb(16, 22, 36);
    c[ImGuiCol_ScrollbarBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = rgb(44, 58, 90);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(58, 76, 118);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(58, 150, 255);
    c[ImGuiCol_CheckMark] = rgb(110, 184, 255);
    c[ImGuiCol_SliderGrab] = rgb(58, 150, 255);
    c[ImGuiCol_SliderGrabActive] = rgb(120, 190, 255);
    c[ImGuiCol_Button] = rgb(30, 41, 68);
    c[ImGuiCol_ButtonHovered] = rgb(44, 62, 104);
    c[ImGuiCol_ButtonActive] = rgb(34, 112, 214);
    c[ImGuiCol_Header] = rgb(30, 41, 68);
    c[ImGuiCol_HeaderHovered] = rgb(44, 62, 104);
    c[ImGuiCol_HeaderActive] = rgb(34, 112, 214);
    c[ImGuiCol_Separator] = rgb(38, 50, 76);
    c[ImGuiCol_Tab] = rgb(19, 26, 42);
    c[ImGuiCol_TabHovered] = rgb(44, 62, 104);
    c[ImGuiCol_TabSelected] = rgb(34, 86, 160);
    c[ImGuiCol_TabSelectedOverline] = rgb(58, 150, 255);
    c[ImGuiCol_TableHeaderBg] = rgb(19, 26, 42);
    c[ImGuiCol_TableBorderLight] = c[ImGuiCol_TableBorderStrong] = rgb(30, 40, 62);
    c[ImGuiCol_TableRowBgAlt] = rgb(255, 255, 255, 6);
    c[ImGuiCol_TextSelectedBg] = rgb(58, 150, 255, 90);
    c[ImGuiCol_NavCursor] = rgb(120, 190, 255);
    c[ImGuiCol_ModalWindowDimBg] = rgb(0, 0, 0, 150);
    style.ScaleAllSizes(g_Ui.scale);
}

// Windows' own interface font (Segoe UI); the built-in one where it is missing.
void LoadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    std::wstring folder;
    PWSTR fonts = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &fonts))) {
        folder = fonts;
        CoTaskMemFree(fonts);
    }
    auto find = [&](std::initializer_list<const wchar_t*> names) {
        for (const wchar_t* name : names) {
            const std::wstring path = folder + L"\\" + name;
            if (!folder.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                return Utf8(path);
        }
        return std::string();
    };
    const std::string regular = find({ L"segoeui.ttf", L"arial.ttf", L"tahoma.ttf" });
    const std::string bold = find({ L"seguisb.ttf", L"segoeuib.ttf", L"arialbd.ttf", L"tahomabd.ttf" });
    // Latin with its accents, and the punctuation mod descriptions use.
    static const ImWchar kRanges[] = { 0x0020, 0x00FF, 0x0100, 0x017F, 0x2010, 0x2027, 0x2030, 0x203A, 0x20AC, 0x20AC, 0 };
    auto load = [&](const std::string& file, float size) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 2;
        if (!file.empty())
            if (ImFont* font = io.Fonts->AddFontFromFileTTF(file.c_str(), std::floor(size * g_Ui.scale), &config, kRanges))
                return font;
        ImFontConfig fallback;
        fallback.SizePixels = std::max(13.0f, std::floor(size * g_Ui.scale * 0.8f));
        return io.Fonts->AddFontDefault(&fallback);
    };
    g_Ui.regular = load(regular, 17.0f);
    g_Ui.bold = load(bold.empty() ? regular : bold, 17.0f);
    g_Ui.title = load(bold.empty() ? regular : bold, 30.0f);
    g_Ui.caption = load(regular, 14.0f);
    io.FontDefault = g_Ui.regular;
}

// --- Updates ------------------------------------------------------------------------------------------------

// The latest release on GitHub, asked for by the "Check for update" button.
const wchar_t* const kLatestRelease = L"https://api.github.com/repos/Mitoriii/HighGround/releases/latest";
const wchar_t* const kReleasesPage = L"https://github.com/Mitoriii/HighGround/releases/latest";

enum class Update { NotAsked, Asking, Same, Newer, Other, None, Failed };
std::atomic<Update> g_Update = Update::NotAsked;
std::string g_LatestTag; // written by the worker before g_Update leaves Asking
std::thread g_UpdateWorker;
Transfer g_UpdateTransfer;

// "v1.2.3" or "1.2-4-gabcdef" as numbers; false for a build without a release tag (a bare commit).
bool VersionNumbers(const char* text, int numbers[3])
{
    if (*text == 'v' || *text == 'V')
        ++text;
    numbers[0] = numbers[1] = numbers[2] = 0;
    int count = 0;
    while (count < 3 && *text >= '0' && *text <= '9') {
        char* end = nullptr;
        numbers[count++] = int(std::strtol(text, &end, 10));
        text = end;
        if (count < 3 && *text == '.' && text[1] >= '0' && text[1] <= '9')
            ++text;
        else
            break;
    }
    return count >= 2 && (*text == 0 || *text == '-' || *text == '+');
}

void AskForUpdate()
{
    if (g_UpdateWorker.joinable())
        g_UpdateWorker.join();
    g_Update = Update::Asking;
    g_UpdateTransfer.cancel = false;
    g_UpdateTransfer.status = 0;
    g_UpdateWorker = std::thread([] {
        std::vector<uint8_t> body;
        std::wstring error;
        Update result = Update::Failed;
        std::string tag;
        if (Download(kLatestRelease, body, 1 << 20, &g_UpdateTransfer, error)) {
            Json json;
            std::string problem;
            if (ParseJson(std::string(body.begin(), body.end()), json, problem))
                tag = json.Text("tag_name");
            // Only what a tag is made of is shown.
            const bool plain = !tag.empty() && tag.size() <= 40 &&
                tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_+") == std::string::npos;
            int latest[3] = {}, mine[3] = {};
            if (!plain)
                tag.clear();
            else if (!VersionNumbers(tag.c_str(), latest) || !VersionNumbers(SWROTS_VERSION, mine))
                result = Update::Other;
            else
                result = std::lexicographical_compare(mine, mine + 3, latest, latest + 3) ? Update::Newer : Update::Same;
        } else if (g_UpdateTransfer.status == 404) {
            result = Update::None; // the project has no release yet
        }
        LOG_INFO("Update check: this is %s, the latest release is %s", SWROTS_VERSION, tag.empty() ? "unknown" : tag.c_str());
        g_LatestTag = tag;
        g_Update = result;
    });
}

void UpdatesClose()
{
    g_UpdateTransfer.cancel = true;
    if (g_UpdateWorker.joinable())
        g_UpdateWorker.join();
}

// Under the version, at the foot of the sidebar: the button, then what it found.
void UpdateLine()
{
    if (StartedByRecompLauncher()) {
        MutedText(T("RecompLauncher keeps this up to date."));
        return;
    }
    const Update state = g_Update;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(10), S(4)));
    ImGui::BeginDisabled(state == Update::Asking);
    if (state == Update::Newer || state == Update::Other) {
        if (AccentButton(Tf("Get {0}", { g_LatestTag }).c_str()))
            ShellExecuteW(g_Ui.window, L"open", kReleasesPage, nullptr, nullptr, SW_SHOWNORMAL);
    } else if (ImGui::Button(T("Check for update"))) {
        AskForUpdate();
    }
    ImGui::EndDisabled();
    ImGui::PopStyleVar();
    switch (state) {
    case Update::Asking: MutedText(T("Checking...")); break;
    case Update::Same: ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour::kGood), "%s", T("You have the latest version.")); break;
    case Update::Newer: ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour::kAccent), "%s", T("An update is available.")); break;
    case Update::Other: MutedText(T("The latest release.")); break;
    case Update::None: MutedText(T("No release published yet.")); break;
    case Update::Failed: ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour::kBad), "%s", T("Could not check. Try again later.")); break;
    default: ImGui::TextUnformatted(""); break;
    }
}

// --- The frame ----------------------------------------------------------------------------------------------

void Sidebar(float width, float height)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kSidebar);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    const bool open = BeginPanel("sidebar", ImVec2(width, height), ImVec2(S(16), S(20)));
    ImGui::PopStyleVar();
    if (open) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImGui::PushFont(g_Ui.title);
        ImGui::TextUnformatted("HighGround");
        ImGui::PopFont();
        // A short blade under the name.
        const ImVec2 at = ImGui::GetCursorScreenPos();
        draw->AddRectFilled(ImVec2(at.x, at.y - S(2)), ImVec2(at.x + S(150), at.y + S(1)), colour::kAccent, S(2));
        draw->AddRectFilled(ImVec2(at.x - S(3), at.y - S(5)), ImVec2(at.x + S(160), at.y + S(4)), IM_COL32(58, 150, 255, 40), S(5));
        ImGui::Dummy(ImVec2(0, S(6)));
        ImGui::PushFont(g_Ui.caption);
        MutedText(T("Star Wars: Episode III\nRevenge of the Sith, on PC"));
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, S(18)));

        const bool installed = GameInstalled(g_Ui.gameData);
        const char* const pages[] = { installed ? N_("Play") : N_("Install"), N_("Online"), N_("Settings"), N_("Controls"), N_("Mods") };
        static const char* const kPageIds[] = { "play", "online", "settings", "controls", "mods" };
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.0f, 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(18), S(12)));
        ImGui::PushFont(g_Ui.bold);
        ImGui::BeginDisabled(g_Ui.locked);
        for (int i = 0; i < int(std::size(pages)); ++i) {
            const bool current = g_Ui.page == i;
            ImGui::PushStyleColor(ImGuiCol_Button, current ? IM_COL32(30, 54, 98, 255) : IM_COL32(0, 0, 0, 0));
            if (ImGui::Button(Label(pages[i], kPageIds[i]).c_str(), ImVec2(-FLT_MIN, 0)))
                g_Ui.page = i;
            ImGui::PopStyleColor();
            if (current) {
                const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
                draw->AddRectFilled(ImVec2(low.x, low.y + S(8)), ImVec2(low.x + S(4), high.y - S(8)), colour::kAccent, S(2));
            }
        }
        ImGui::EndDisabled();
        ImGui::PopFont();
        ImGui::PopStyleVar(2);

        // At the bottom: the launcher's language, the version, and the check for a newer one.
        ImGui::PushFont(g_Ui.caption);
        const float bottom = ImGui::GetFrameHeight() + ImGui::GetTextLineHeightWithSpacing() * 2.0f +
            ImGui::GetTextLineHeight() + S(8) + ImGui::GetStyle().ItemSpacing.y * 2.0f + S(10);
        ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - bottom - S(20)));
        ImGui::SetNextItemWidth(-FLT_MIN);
        // Each language under its own name; the choice applies at once and is kept in settings.ini.
        if (ImGui::BeginCombo("##language", LanguageName(CurrentLanguage()))) {
            for (int i = 0; i < int(Language::Count); ++i) {
                const bool current = CurrentLanguage() == Language(i);
                if (ImGui::Selectable(LanguageName(Language(i)), current) && !current)
                    SetLanguage(Language(i), &g_Ui.ini);
                if (current)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::Dummy(ImVec2(0, S(2)));
        MutedText(Tf("Version {0}", { SWROTS_VERSION }).c_str());
        UpdateLine();
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void Footer()
{
    ImGui::PushFont(g_Ui.caption);
    ImGui::PushStyleColor(ImGuiCol_Text, colour::kMuted);
    ImGui::TextUnformatted(T("Enter or A: select      Esc or B: back      Arrows or D-pad: move      Alt+F4: quit"));
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void Frame()
{
    // A room's link is asked about on the Online page, once no other dialog or installation is in the way.
    if (g_Ui.link && !g_Ui.locked && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        g_Ui.page = 1;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::Begin("launcher", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    const ImVec2 size = ImGui::GetContentRegionAvail();
    const float sidebar = S(232);
    Sidebar(sidebar, size.y);
    ImGui::SameLine(0, 0);
    if (BeginPanel("page", ImVec2(size.x - sidebar, size.y), ImVec2(S(30), S(24)), 0,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const float footer = ImGui::GetTextLineHeightWithSpacing() + S(6);
        if (BeginPanel("content", ImVec2(0, -footer), ImVec2(0, 0))) {
            switch (g_Ui.page) {
            case 0: PlayPage(); break;
            case 1: OnlinePage(); break;
            case 2: SettingsPage(); break;
            case 3: ControlsPage(); break;
            default: ModsPage(); break;
            }
        }
        ImGui::EndChild();
        ImGui::Dummy(ImVec2(0, S(4)));
        Footer();
    }
    ImGui::EndChild();
    ImGui::End();
}

// --- Window and device --------------------------------------------------------------------------------------

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return 1;
    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            g_ResizeWidth = LOWORD(lParam);
            g_ResizeHeight = HIWORD(lParam);
        }
        return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = LONG(S(940));
        info->ptMinTrackSize.y = LONG(S(600));
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU) // no menu on Alt: the keys are the pages'
            return 0;
        break;
    case WM_COPYDATA: { // a room's link opened while the launcher is (core/joinlink.h)
        std::string code;
        if (g_Ui.play || g_Ui.closing || !ReadGivenLink(reinterpret_cast<const COPYDATASTRUCT*>(lParam), code))
            return FALSE;
        g_Ui.link = true;
        g_Ui.linkCode = code;
        if (IsIconic(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        return TRUE;
    }
    case WM_CLOSE:
        g_Ui.closing = true; // the loop ends once nothing is running
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool CreateDevice()
{
    g_D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (!g_D3D)
        return false;
    g_Present = {};
    g_Present.Windowed = TRUE;
    g_Present.SwapEffect = D3DSWAPEFFECT_DISCARD;
    g_Present.BackBufferFormat = D3DFMT_UNKNOWN;
    g_Present.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    for (const DWORD processing : { DWORD(D3DCREATE_HARDWARE_VERTEXPROCESSING), DWORD(D3DCREATE_SOFTWARE_VERTEXPROCESSING) })
        if (SUCCEEDED(g_D3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, g_Ui.window, processing, &g_Present, &g_Ui.device)))
            return true;
    return false;
}

void ResetDevice()
{
    ImGui_ImplDX9_InvalidateDeviceObjects();
    if (g_Ui.device->Reset(&g_Present) == D3D_OK)
        g_DeviceLost = false;
    ImGui_ImplDX9_CreateDeviceObjects();
}

void SetWindowIcon()
{
    // The game's own emblem, made from the player's game files when they were installed.
    const std::wstring icon = g_Ui.exeDir + L"\\swrots.ico";
    for (const int size : { ICON_BIG, ICON_SMALL }) {
        const int pixels = GetSystemMetrics(size == ICON_BIG ? SM_CXICON : SM_CXSMICON);
        if (HANDLE image = LoadImageW(nullptr, icon.c_str(), IMAGE_ICON, pixels, pixels, LR_LOADFROMFILE))
            SendMessageW(g_Ui.window, WM_SETICON, WPARAM(size), LPARAM(image));
    }
}

} // namespace
} // namespace swrots::launcher

namespace swrots {

bool RunLauncher(const std::wstring& exeDir, const std::wstring& installImage, const std::string* linkCode,
    std::string& join, std::wstring& save)
{
    using namespace launcher;
    g_Ui.exeDir = exeDir;
    g_Ui.gameData = exeDir + L"\\GameData";
    g_Ui.ini = exeDir + L"\\settings.ini";
    g_Ui.installImage = installImage;
    g_Ui.link = linkCode != nullptr;
    g_Ui.linkCode = linkCode ? *linkCode : std::string();
    LoadLanguage(g_Ui.ini);

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = CreateSolidBrush(RGB(9, 12, 20));
    wc.lpszClassName = L"HighGroundLauncher";
    RegisterClassExW(&wc);

    // Sized for the primary monitor's scale, within its work area, in its middle.
    const UINT dpi = GetDpiForSystem();
    g_Ui.scale = std::clamp(float(dpi) / 96.0f, 1.0f, 4.0f);
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT frame = { 0, 0, LONG(S(1180)), LONG(S(740)) };
    AdjustWindowRectExForDpi(&frame, style, FALSE, 0, dpi);
    const int width = std::min<int>(frame.right - frame.left, work.right - work.left);
    const int height = std::min<int>(frame.bottom - frame.top, work.bottom - work.top);
    g_Ui.window = CreateWindowExW(0, wc.lpszClassName, L"HighGround", style,
        work.left + (work.right - work.left - width) / 2, work.top + (work.bottom - work.top - height) / 2, width, height,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (!g_Ui.window || !CreateDevice()) {
        LOG_ERROR("The launcher's window could not be created (%lu)", GetLastError());
        if (g_Ui.window)
            DestroyWindow(g_Ui.window);
        const bool installed = GameInstalled(g_Ui.gameData);
        MessageBoxW(nullptr,
            (installed ? Tw("The launcher's window could not be created (Direct3D 9 is not available). The game starts "
                            "directly.")
                       : Tw("The launcher's window could not be created (Direct3D 9 is not available), so the game cannot "
                            "be installed. Update your graphics driver."))
                .c_str(),
            L"HighGround", MB_OK | MB_ICONWARNING);
        return installed;
    }
    SetWindowIcon();
    ShowWindow(g_Ui.window, SW_SHOWDEFAULT);
    UpdateWindow(g_Ui.window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ApplyStyle();
    LoadFonts();
    ImGui_ImplWin32_Init(g_Ui.window);
    ImGui_ImplDX9_Init(g_Ui.device);
    LOG_INFO("Launcher: window %dx%d, scale %.2f", width, height, g_Ui.scale);

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT)
                g_Ui.closing = true;
        }
        if (g_Ui.closing || g_Ui.play) {
            // An installation is cancelled first (nothing half-copied is left); a removal finishes.
            if (PlayPageBusy()) {
                PlayPageStop();
                g_Ui.play = false;
            } else {
                done = true;
                continue;
            }
        }
        if (g_DeviceLost) {
            const HRESULT state = g_Ui.device->TestCooperativeLevel();
            if (state == D3DERR_DEVICELOST) {
                Sleep(20);
                continue;
            }
            if (state == D3DERR_DEVICENOTRESET)
                ResetDevice();
        }
        if (IsIconic(g_Ui.window)) {
            Sleep(30);
            continue;
        }
        if (g_ResizeWidth && g_ResizeHeight) {
            g_Present.BackBufferWidth = g_ResizeWidth;
            g_Present.BackBufferHeight = g_ResizeHeight;
            g_ResizeWidth = g_ResizeHeight = 0;
            ResetDevice();
        }

        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        Frame();
        ImGui::EndFrame();

        g_Ui.device->SetRenderState(D3DRS_ZENABLE, FALSE);
        g_Ui.device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        g_Ui.device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        g_Ui.device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(9, 12, 20), 1.0f, 0);
        if (g_Ui.device->BeginScene() >= 0) {
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            g_Ui.device->EndScene();
        }
        if (g_Ui.device->Present(nullptr, nullptr, nullptr, nullptr) == D3DERR_DEVICELOST)
            g_DeviceLost = true;
    }

    const bool play = g_Ui.play && !g_Ui.closing && GameInstalled(g_Ui.gameData);
    join = play ? g_Ui.join : std::string();
    save = play ? g_Ui.save : std::wstring();
    ModsPageClose();
    UpdatesClose();
    SaberBarClose();
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_Ui.device->Release();
    g_Ui.device = nullptr;
    g_D3D->Release();
    g_D3D = nullptr;
    DestroyWindow(g_Ui.window);
    g_Ui.window = nullptr;
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    LOG_INFO("Launcher closed: %s", play ? "starting the game" : "quit");
    return play;
}

} // namespace swrots
