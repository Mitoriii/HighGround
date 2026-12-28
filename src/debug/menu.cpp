#include "debug/menu.h"

#include <d3d9.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "core/log.h"
#include "debug/chat.h"
#include "debug/charmenu.h"
#include "debug/console.h"
#include "game/achievements.h"
#include "game/characters.h"
#include "game/customchars.h"
#include "game/borrowedmoves.h"
#include "game/devmap.h"
#include "game/session.h"
#include "debug/gamefont.h"
#include "debug/onlinehud.h"
#include "game/game.h"
#include "imgui.h"
#include "kernel/kernel.h"
#include "net/session.h"
#include "version.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace swrots::debug {

namespace {

bool g_SwallowChar = false; // window thread: the character the console's key types

// The console: always there, Shift + the key left of 1 (² on a French keyboard, ~ on a US one), as in
// Jedi Outcast.
std::atomic<bool> g_ConsoleOpen = false;
constexpr UINT kConsoleScanCode = 0x29;
float g_ConsoleDrop = 0.0f; // game thread: how far it has come down (0-1)
constexpr float kConsoleSlideSeconds = 0.25f;
int g_Scale = 0;            // the overlay's whole-number scale (UpdateScale)
bool g_Ready = false;       // ImGui backends initialized (game thread)
bool g_JustOpened = false;  // game thread: focus the console input

struct QueuedMessage {
    HWND hwnd;
    UINT msg;
    WPARAM wParam;
    LPARAM lParam;
};
std::mutex g_MessageLock;
std::vector<QueuedMessage> g_Messages;
std::atomic<bool> g_OpenedSinceLastFrame = false;

bool IsInputMessage(UINT msg)
{
    switch (msg) {
    case WM_MOUSEMOVE: case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
    case WM_CHAR:
        return true;
    }
    return false;
}

// --- The console ---------------------------------------------------------------------------------

std::vector<ConsoleLine> g_Log;
size_t g_LogCount = 0;
char g_Input[512] = "";
std::vector<std::string> g_History;
int g_HistoryPos = -1;
bool g_ScrollToBottom = false;

int HistoryCallback(ImGuiInputTextCallbackData* data)
{
    if (data->EventFlag != ImGuiInputTextFlags_CallbackHistory || g_History.empty())
        return 0;
    const int previous = g_HistoryPos;
    if (data->EventKey == ImGuiKey_UpArrow)
        g_HistoryPos = g_HistoryPos == -1 ? int(g_History.size()) - 1 : std::max(0, g_HistoryPos - 1);
    else if (data->EventKey == ImGuiKey_DownArrow && g_HistoryPos != -1)
        g_HistoryPos = g_HistoryPos + 1 >= int(g_History.size()) ? -1 : g_HistoryPos + 1;
    if (previous != g_HistoryPos) {
        data->DeleteChars(0, data->BufTextLen);
        if (g_HistoryPos != -1)
            data->InsertChars(0, g_History[g_HistoryPos].c_str());
    }
    return 0;
}

// A line typed in the console: "/" and the cheats apply.
void SubmitTyped(const std::string& line)
{
    if (line.empty())
        return;
    if (g_History.empty() || g_History.back() != line)
        g_History.push_back(line);
    g_HistoryPos = -1;
    QueueTypedCommand(line);
    g_ScrollToBottom = true;
}

// Takes the console's new lines.
void UpdateLog()
{
    const size_t before = g_LogCount;
    if (ConsoleCleared())
        g_Log.clear();
    g_LogCount = CopyConsoleLines(g_LogCount, g_Log);
    if (g_LogCount != before)
        g_ScrollToBottom = true;
}

ImVec4 LineColor(LineKind kind)
{
    switch (kind) {
    case LineKind::Error: return ImVec4(1.0f, 0.45f, 0.45f, 1.0f);
    case LineKind::Engine: return ImVec4(1.0f, 0.85f, 0.45f, 1.0f);
    case LineKind::Port: return ImVec4(0.65f, 0.65f, 0.65f, 1.0f);
    case LineKind::Output: break;
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

// The commands a line being typed can still become: those whose name starts with what follows the "/"
// (the earlier names only once typed in full), or the one command already typed, for its arguments.
std::vector<const TypedCommandInfo*> Suggestions(const char* input)
{
    std::vector<const TypedCommandInfo*> found;
    if (input[0] != '/' && input[0] != '\\')
        return found;
    std::string start = input + 1;
    const size_t space = start.find(' ');
    const bool whole = space != std::string::npos; // the name is typed: its arguments are next
    start = start.substr(0, space);
    for (char& c : start)
        c = char(tolower(static_cast<unsigned char>(c)));
    for (const TypedCommandInfo& command : TypedCommands()) {
        if (whole ? command.name == start : command.name.compare(0, start.size(), start) == 0 && !command.usage.empty())
            found.push_back(&command);
    }
    return found;
}

int g_Suggested = 0; // the suggestion Tab takes (Up / Down move it while the list shows)

// Tab takes the highlighted suggestion; Up and Down move through the suggestions while a name is being
// typed, and through the earlier lines otherwise.
int InputCallback(ImGuiInputTextCallbackData* data)
{
    const std::string typed(data->Buf, size_t(data->BufTextLen));
    const bool naming = !typed.empty() && typed.find(' ') == std::string::npos;
    const std::vector<const TypedCommandInfo*> suggestions = naming ? Suggestions(typed.c_str()) : std::vector<const TypedCommandInfo*>();
    if (data->EventFlag == ImGuiInputTextFlags_CallbackEdit) {
        g_Suggested = 0;
        return 0;
    }
    if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        if (suggestions.size() < 2 || g_HistoryPos != -1)
            return HistoryCallback(data);
        const int count = int(suggestions.size());
        g_Suggested = (g_Suggested + (data->EventKey == ImGuiKey_UpArrow ? count - 1 : 1)) % count;
        return 0;
    }
    if (data->EventFlag != ImGuiInputTextFlags_CallbackCompletion || suggestions.empty())
        return 0;
    const TypedCommandInfo& taken = *suggestions[size_t(std::clamp(g_Suggested, 0, int(suggestions.size()) - 1))];
    data->DeleteChars(0, data->BufTextLen);
    data->InsertChars(0, ("/" + taken.name + " ").c_str());
    g_Suggested = 0;
    return 0;
}

// Under the console, while a command is typed: what it can become, the one Tab takes highlighted, each
// with its arguments and what it does.
void DrawSuggestions(const ImVec2& at, float width, float scale)
{
    const std::vector<const TypedCommandInfo*> suggestions = Suggestions(g_Input);
    if (suggestions.empty())
        return;
    const bool naming = strchr(g_Input, ' ') == nullptr;
    const int count = int(suggestions.size()), shown = std::min(count, 8);
    const int picked = naming ? std::clamp(g_Suggested, 0, count - 1) : -1;
    const int first = std::clamp(picked - shown + 1, 0, count - shown); // the highlighted one stays in view
    const float line = ImGui::GetTextLineHeightWithSpacing(), pad = 6.0f * scale;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 low(at.x, at.y), high(at.x + width, at.y + line * float(shown) + pad * 2.0f);
    draw->AddRectFilled(low, high, IM_COL32(5, 8, 20, 225));
    draw->AddRect(low, high, IM_COL32(230, 160, 40, 120));
    float nameWidth = 0.0f;
    for (int i = first; i < first + shown; ++i)
        nameWidth = std::max(nameWidth, ImGui::CalcTextSize(("/" + suggestions[size_t(i)]->name).c_str()).x);
    for (int i = first; i < first + shown; ++i) {
        const TypedCommandInfo& command = *suggestions[size_t(i)];
        const float y = at.y + pad + line * float(i - first);
        if (i == picked)
            draw->AddRectFilled(ImVec2(at.x + 1, y - 1), ImVec2(at.x + width - 1, y + line - 1), IM_COL32(230, 160, 40, 60));
        const bool locked = !command.free && !CheatsEnabled();
        draw->AddText(ImVec2(at.x + pad, y), locked ? IM_COL32(150, 150, 150, 255) : IM_COL32(255, 255, 255, 255),
            ("/" + command.name).c_str());
        draw->AddText(ImVec2(at.x + pad + nameWidth + 10.0f * scale, y), IM_COL32(170, 175, 190, 255),
            command.usage.c_str());
    }
    if (count > shown) {
        char more[32];
        snprintf(more, sizeof(more), "%d / %d", picked + 1, count);
        const ImVec2 size = ImGui::CalcTextSize(more);
        draw->AddText(ImVec2(high.x - size.x - pad, high.y - size.y - pad * 0.5f), IM_COL32(150, 150, 150, 255), more);
    }
}

// Moves the console towards its place, open or closed; turned round halfway, it goes back from where it is.
void SlideConsole(bool open)
{
    // ImGui's time since its last frame: when nothing was drawn before the console opened, that is all the time
    // since then, which would bring it down at once.
    const float step = std::min(ImGui::GetIO().DeltaTime, 0.05f) / kConsoleSlideSeconds;
    g_ConsoleDrop = std::clamp(g_ConsoleDrop + (open ? step : -step), 0.0f, 1.0f);
}

// The console, as Jedi Outcast's: it slides down over the top half of the picture, the lines above, the
// input line under them, a coloured line closing it, and slides back up once closed (`open` false: it then
// takes no input, the game has it back).
void BuildConsole(bool open)
{
    UpdateLog();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float scale = float(std::max(1, g_Scale));
    const float height = std::max(std::floor(viewport->WorkSize.y * 0.5f), ImGui::GetFrameHeight() * 2.0f);
    const float eased = g_ConsoleDrop * g_ConsoleDrop * (3.0f - 2.0f * g_ConsoleDrop); // starts and stops gently
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x, viewport->WorkPos.y - std::floor(height * (1.0f - eased))));
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 4.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.03f, 0.08f, 0.88f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    if (ImGui::Begin("##console", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoBringToFrontOnFocus | (open ? 0 : ImGuiWindowFlags_NoInputs))) {
        const float line = ImGui::GetFrameHeightWithSpacing();
        if (ImGui::BeginChild("log", ImVec2(0, -line - 3.0f * scale), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar)) {
            ImGuiListClipper clipper;
            clipper.Begin(int(g_Log.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    const ConsoleLine& entry = g_Log[i];
                    ImGui::PushStyleColor(ImGuiCol_Text, LineColor(entry.kind));
                    ImGui::TextUnformatted(entry.text.c_str());
                    ImGui::PopStyleColor();
                }
            }
            // Page Up / Page Down read back; a new line or a command brings the end back.
            const float page = ImGui::GetWindowHeight() * 0.8f;
            if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
                ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - page));
            else if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
                ImGui::SetScrollY(std::min(ImGui::GetScrollMaxY(), ImGui::GetScrollY() + page));
            else if (g_ScrollToBottom)
                ImGui::SetScrollHereY(1.0f);
            g_ScrollToBottom = false;
        }
        ImGui::EndChild();

        // The input line: "]", what is typed, and the port's version at its right end.
        char version[64];
        snprintf(version, sizeof(version), "HighGround %s%s", SWROTS_VERSION, CheatsEnabled() ? "  [cheats]" : "");
        const float versionWidth = ImGui::CalcTextSize(version).x;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("]");
        ImGui::SameLine(0, 2.0f * scale);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - versionWidth - 12.0f * scale);
        // The console keeps the keyboard.
        if (open && (g_JustOpened || !ImGui::IsAnyItemActive()))
            ImGui::SetKeyboardFocusHere();
        if (ImGui::InputText("##input", g_Input, sizeof(g_Input),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                    ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackEdit,
                InputCallback)) {
            SubmitTyped(g_Input);
            g_Input[0] = '\0';
        }
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - versionWidth - 8.0f * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", version);

        // The line that closes it.
        const ImVec2 low = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(low.x, low.y + size.y - 2.0f * scale), ImVec2(low.x + size.x, low.y + size.y),
            IM_COL32(230, 160, 40, 255));
        if (g_ConsoleDrop >= 1.0f)
            DrawSuggestions(ImVec2(low.x + 8.0f * scale, low.y + size.y + 2.0f * scale),
                std::min(size.x - 16.0f * scale, 900.0f * scale), scale);
    }
    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
}

// Square corners, in the colours of the Slayer engine's own debug windows (Indiana Jones and
// Marc Ecko's Getting Up): white text, grey title bars, a dark see-through body.
void ApplyTheme()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = style.FrameRounding = style.TabRounding = style.ScrollbarRounding = style.GrabRounding = 0.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f; // checkboxes and input boxes stand out from the dark body
    ImVec4* c = style.Colors;
    const ImVec4 white(0.92f, 0.92f, 0.92f, 1.0f), grey(0.45f, 0.45f, 0.45f, 1.0f);
    const ImVec4 bar(0.2f, 0.2f, 0.2f, 0.95f), hover(0.3f, 0.3f, 0.3f, 0.9f), active(0.4f, 0.4f, 0.4f, 0.9f);
    c[ImGuiCol_Text] = white;
    c[ImGuiCol_TextDisabled] = grey;
    c[ImGuiCol_WindowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.75f);
    c[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.35f);
    c[ImGuiCol_PopupBg] = ImVec4(0.05f, 0.05f, 0.05f, 0.95f);
    c[ImGuiCol_Border] = ImVec4(0.55f, 0.55f, 0.55f, 0.8f);
    c[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.16f, 0.16f, 0.9f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.26f, 0.26f, 0.26f, 0.9f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.34f, 0.34f, 0.34f, 0.9f);
    c[ImGuiCol_TitleBg] = bar;
    c[ImGuiCol_TitleBgActive] = ImVec4(0.27f, 0.27f, 0.27f, 0.95f);
    c[ImGuiCol_TitleBgCollapsed] = bar;
    c[ImGuiCol_Button] = bar;
    c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_ButtonActive] = active;
    c[ImGuiCol_Header] = bar;
    c[ImGuiCol_HeaderHovered] = hover;
    c[ImGuiCol_HeaderActive] = active;
    c[ImGuiCol_Tab] = bar;
    c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_TabSelected] = ImVec4(0.35f, 0.35f, 0.35f, 0.95f);
    c[ImGuiCol_CheckMark] = white;
    c[ImGuiCol_SliderGrab] = white;
    c[ImGuiCol_Separator] = ImVec4(0.6f, 0.6f, 0.6f, 0.8f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.4f, 0.4f, 0.4f, 0.8f);
    c[ImGuiCol_ResizeGrip] = ImVec4(0.5f, 0.5f, 0.5f, 0.3f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.5f, 0.5f, 0.5f, 0.5f);
}

// The console's pixel font is only sharp at whole multiples of its 13 px, rendered at that size
// (stretching it with FontGlobalScale blurs it): 1x up to about 1440 lines, then 2x, 3x.
ImFont* g_ChatFont = nullptr;
int g_ChatHeight = 0; // its pixels: 25.6 at 720 lines
IDirect3DDevice9* g_MenuDevice = nullptr;
ImGuiStyle g_BaseStyle;
HWND g_MenuWindow = nullptr;

// The picture's size; a minimised window (unattended test runs) has none: the render target's then.
ImVec2 PictureSize()
{
    RECT client = {};
    GetClientRect(g_MenuWindow, &client);
    ImVec2 size(float(client.right - client.left), float(client.bottom - client.top));
    IDirect3DSurface9* target = nullptr;
    if ((size.x <= 0 || size.y <= 0) && g_MenuDevice && SUCCEEDED(g_MenuDevice->GetRenderTarget(0, &target))) {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(target->GetDesc(&desc)))
            size = ImVec2(float(desc.Width), float(desc.Height));
        target->Release();
    }
    return size;
}

void UpdateScale()
{
    const float height = PictureSize().y;
    const int scale = std::clamp(int(height / 720.0f + 0.25f), 1, 4);
    const int chat = std::clamp(int(height * 25.6f / 720.0f + 0.5f), 14, 160);
    if (scale == g_Scale && chat == g_ChatHeight)
        return;
    const bool scaled = scale != g_Scale;
    g_Scale = scale;
    g_ChatHeight = chat;
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    ImFontConfig font;
    font.SizePixels = 13.0f * float(scale);
    io.Fonts->AddFontDefault(&font);
    ImFontConfig line; // the chat's
    line.SizePixels = float(chat);
    line.OversampleH = line.OversampleV = 2; // (no whole multiple of 13: its edges are smoothed)
    g_ChatFont = io.Fonts->AddFontDefault(&line);
    ImGui_ImplDX9_InvalidateDeviceObjects(); // the font texture is rebuilt by the next NewFrame
    if (scaled) {
        ImGui::GetStyle() = g_BaseStyle;
        ImGui::GetStyle().ScaleAllSizes(float(scale));
    }
}

} // namespace

bool MenuOpen() { return g_ConsoleOpen; }
bool MenuShown() { return g_ConsoleOpen || g_ConsoleDrop > 0.0f; }
void CloseConsole() { g_ConsoleOpen = false; }

bool MenuWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result)
{
    // The console: Shift and the key left of 1, whatever the layout prints on it. Open, the key alone closes
    // it (it is not a character to type there), and so does Esc.
    // (by its place, or by its meaning in the layout: a remote desktop or a keyboard tool may send no place)
    const bool thatKey = msg == WM_KEYDOWN && !(lParam & (1 << 24)) && (((lParam >> 16) & 0xFF) == kConsoleScanCode ||
        (((lParam >> 16) & 0xFF) == 0 && wParam == MapVirtualKeyW(kConsoleScanCode, MAPVK_VSC_TO_VK)));
    const bool shift = GetKeyState(VK_SHIFT) < 0 || GetAsyncKeyState(VK_SHIFT) < 0;
    const bool consoleKey = thatKey && (shift || g_ConsoleOpen);
    if (thatKey && !(lParam & (1 << 30)))
        LOG_INFO("Console key: Shift %s, the console %s", shift ? "held" : "not held",
            g_ConsoleOpen ? "closes" : consoleKey ? "opens" : "stays closed");
    if (consoleKey || (msg == WM_KEYDOWN && wParam == VK_ESCAPE && g_ConsoleOpen)) {
        if (!(lParam & (1 << 30))) { // not an auto-repeat
            g_ConsoleOpen = !g_ConsoleOpen;
            if (g_ConsoleOpen)
                g_OpenedSinceLastFrame = true;
        }
        g_SwallowChar = true;
        *result = 0;
        return true;
    }
    if (msg == WM_CHAR && g_SwallowChar) {
        g_SwallowChar = false;
        *result = 0;
        return true;
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
        g_SwallowChar = false;
    if (!MenuOpen())
        return false;
    if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        *result = TRUE;
        return true;
    }
    if (!IsInputMessage(msg))
        return false;
    {
        std::lock_guard<std::mutex> lock(g_MessageLock);
        g_Messages.push_back({ hwnd, msg, wParam, lParam });
    }
    *result = 0;
    return true;
}

void MenuDeviceCreated(IDirect3DDevice9* device, HWND window)
{
    if (!ImGui::GetCurrentContext()) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; // the window thread sets the cursor
        ApplyTheme();
        g_BaseStyle = ImGui::GetStyle();
        ImGui_ImplWin32_Init(window);
    }
    ImGui_ImplDX9_Init(device);
    GameFontDeviceCreated(device);
    g_MenuDevice = device;
    g_MenuWindow = window;
    g_Ready = true;
}

void MenuDeviceReleasing()
{
    GameFontDeviceReleasing();
    if (g_Ready)
        ImGui_ImplDX9_Shutdown();
    g_Ready = false;
}

bool OverlayShown()
{
    // online play's notices
    return g_Ready && OnlineHudWanted();
}

void RenderMenu()
{
    // With the menu and the console closed, only for the overlay: no window of ImGui's own is made then, so it takes
    // no input (the window's messages are queued only while one of them is open).
    if (!g_Ready || (!MenuShown() && !OverlayShown()))
        return;
    if (g_OpenedSinceLastFrame.exchange(false)) {
        g_JustOpened = true;
        ImGui::GetIO().ClearInputKeys(); // keys released while the console was closed
    }
    const bool open = g_ConsoleOpen;

    std::vector<QueuedMessage> messages;
    {
        std::lock_guard<std::mutex> lock(g_MessageLock);
        messages.swap(g_Messages);
    }
    if (open) {
        for (const QueuedMessage& m : messages)
            ImGui_ImplWin32_WndProcHandler(m.hwnd, m.msg, m.wParam, m.lParam);
    } else {
        // closed, it hears of no key being released: one still held would repeat while it slides up
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputKeys();
        ImGui::GetIO().ClearInputMouse();
    }

    UpdateScale();
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    if (io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0)
        io.DisplaySize = PictureSize();
    ImGui::NewFrame();
    DrawOnlineHud();
    SlideConsole(open);
    if (g_ConsoleDrop > 0.0f)
        BuildConsole(open);
    g_JustOpened = false;
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
}

ImFont* ChatFont() { return g_ChatFont ? g_ChatFont : ImGui::GetFont(); }
float ChatFontHeight() { return float(std::max(g_ChatHeight, 14)); }

void MenuAfterFrame()
{
    RunQueuedConsoleCommands();
    ChatFrame();
    CharactersMenuFrame(!MenuOpen());
    game::GameTimeFrame();
    game::CharactersFrame();
    game::CustomCharactersFrame();
    game::PlayerFrame();
    game::BorrowedMovesFrame();
    game::DevMapFrame();
    game::AchievementsFrame();
}

} // namespace swrots::debug
