// The launcher's Settings page: what settings.ini holds, the keyboard and mouse bindings of controls.ini, and
// the controller's layout. Every change is written at once; the game reads the files when it starts.

#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "core/settings.h"
#include "input/controls.h"
#include "launcher/net.h"
#include "launcher/ui.h"

namespace swrots::launcher {

namespace {

// --- Rows: a label (with a line of help) on the left, its control on the right -------------------------------

bool BeginRows(const char* id)
{
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_None))
        return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, S(330));
    return true;
}

void Row(const char* label, const char* help = nullptr)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (help) {
        ImGui::PushFont(g_Ui.caption);
        MutedText(help);
        ImGui::PopFont();
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

bool Choice(const char* id, int* value, const char* const* items, int count)
{
    return ImGui::Combo(id, value, items, count);
}

// A shape (width / height) among the usual ones; 0 is automatic.
bool ShapeChoice(const char* id, float* shape)
{
    static const float kShapes[] = { 0.0f, 16.0f / 9.0f, 16.0f / 10.0f, 21.0f / 9.0f, 32.0f / 9.0f, 32.0f / 10.0f, 48.0f / 9.0f };
    const std::string current = RatioText(*shape);
    bool changed = false;
    if (ImGui::BeginCombo(id, current.c_str())) {
        for (const float option : kShapes) {
            const bool selected = std::fabs(option - *shape) < 0.0005f;
            if (ImGui::Selectable(RatioText(option).c_str(), selected) && !selected) {
                *shape = option;
                changed = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

// --- settings.ini ---------------------------------------------------------------------------------------------

void GameSettings()
{
    Settings& s = EditSettings();
    bool changed = false;

    SectionTitle("Display");
    if (BeginRows("display")) {
        Row("Window", "Fullscreen is a borderless window covering the main monitor.");
        int mode = s.fullscreen ? 1 : 0;
        static const char* const kModes[] = { "Windowed", "Fullscreen" };
        if (Choice("##mode", &mode, kModes, 2)) {
            s.fullscreen = mode == 1;
            changed = true;
        }

        Row("Window size", "The size of the picture in a window, in screen pixels.");
        static const struct {
            int w, h;
        } kSizes[] = { { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1080 }, { 2560, 1440 },
            { 3440, 1440 }, { 3840, 2160 } };
        char size[32];
        snprintf(size, sizeof size, "%d x %d", s.width, s.height);
        ImGui::BeginDisabled(s.fullscreen);
        if (ImGui::BeginCombo("##size", size)) {
            for (const auto& option : kSizes) {
                char name[32];
                snprintf(name, sizeof name, "%d x %d", option.w, option.h);
                const bool selected = option.w == s.width && option.h == s.height;
                if (ImGui::Selectable(name, selected) && !selected) {
                    s.width = option.w;
                    s.height = option.h;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        Row("Custom size", "Any other width and height.");
        // Typed freely; checked once the field is left.
        static int custom[2];
        static bool editing = false;
        if (!editing) {
            custom[0] = s.width;
            custom[1] = s.height;
        }
        ImGui::InputInt2("##custom", custom);
        editing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            s.width = std::clamp(custom[0], 320, 16384);
            s.height = std::clamp(custom[1], 240, 16384);
            changed = true;
        }
        ImGui::EndDisabled();

        Row("Vertical sync", "Waits for the display's refresh: no tearing, a little more input delay.");
        changed |= ImGui::Checkbox("##vsync", &s.vsync);
        Row("Stretch to the window", "Fills the window without black bars; the picture may look squashed.");
        changed |= ImGui::Checkbox("##stretch", &s.stretch);
        ImGui::EndTable();
    }

    SectionTitle("Graphics");
    if (BeginRows("graphics")) {
        Row("Internal resolution", "Multiples of the Xbox's 640 x 480. Automatic fits the window or screen.");
        static const char* const kScales[] = { "Automatic", "1x (640 x 480, original)", "2x (1280 x 960)", "3x (1920 x 1440)",
            "4x (2560 x 1920)", "5x (3200 x 2400)", "6x (3840 x 2880)", "7x (4480 x 3360)", "8x (5120 x 3840)" };
        changed |= Choice("##scale", &s.resolutionScale, kScales, 9);

        Row("Picture shape", "True widescreen (experimental) shows more at the sides instead of stretching.");
        static const char* const kShapes[] = { "4:3, with side bars", "16:9, the game's widescreen", "True widescreen, any shape" };
        changed |= Choice("##widescreen", &s.widescreen, kShapes, 3);

        ImGui::BeginDisabled(s.widescreen != 2);
        Row("Aspect ratio", "True widescreen: the picture's shape. Auto follows the screen or the window.");
        changed |= ShapeChoice("##aspect", &s.aspectRatio);
        Row("HUD at the screen's edges", "True widescreen: the health and Force bars follow the edges.");
        changed |= ImGui::Checkbox("##hudanchor", &s.hudAnchor);
        Row("HUD area", "True widescreen: keeps the HUD within this shape in the middle (16:9 on a 32:9 screen).");
        changed |= ShapeChoice("##hudaspect", &s.hudAspect);
        ImGui::EndDisabled();

        Row("Texture filtering", "Anisotropic filtering: sharper textures at a distance.");
        static const char* const kFilters[] = { "Off", "2x", "4x", "8x", "16x" };
        int filter = s.anisotropy >= 16 ? 4 : s.anisotropy >= 8 ? 3 : s.anisotropy >= 4 ? 2 : s.anisotropy >= 2 ? 1 : 0;
        if (Choice("##anisotropy", &filter, kFilters, 5)) {
            s.anisotropy = 1 << filter;
            changed = true;
        }
        Row("Bloom", "The game's soft glow around bright areas.");
        changed |= ImGui::Checkbox("##bloom", &s.bloom);
        ImGui::EndTable();
    }

    SectionTitle("Game");
    if (BeginRows("game")) {
        Row("Frame rate", "30 is the original; 60 is experimental.");
        int rate = s.fpsLimit >= 60 ? 1 : 0;
        static const char* const kRates[] = { "30 frames per second", "60 frames per second (experimental)" };
        if (Choice("##fps", &rate, kRates, 2)) {
            s.fpsLimit = rate ? 60 : 30;
            changed = true;
        }

        Row("Game language", "The language the game is told the console uses. Choose one your disc has.");
        static const char* const kLanguages[] = { "Auto", "English", "French", "German", "Italian", "Spanish" };
        static const char* const kLanguageNames[] = { "Automatic (the disc's)", "English", "French", "German", "Italian", "Spanish" };
        int language = 0;
        for (int i = 0; i < 6; ++i)
            if (s.language == kLanguages[i])
                language = i;
        if (Choice("##gamelanguage", &language, kLanguageNames, 6)) {
            s.language = kLanguages[language];
            changed = true;
        }

        Row("Button prompts", "The buttons shown on screen: the device used last, or always one of them.");
        static const char* const kPrompts[] = { "Automatic", "Controller buttons", "Keyboard keys" };
        int prompts = s.buttonPrompts + 1;
        if (Choice("##prompts", &prompts, kPrompts, 3)) {
            s.buttonPrompts = prompts - 1;
            changed = true;
        }
        ImGui::EndTable();
    }

    SectionTitle("Advanced");
    if (BeginRows("advanced")) {
        Row("Debug menu", "The modding and debugging menu, opened in game with the ~ key.");
        bool debugMenu = GetPrivateProfileIntW(L"Debug", L"DebugMenu", 0, g_Ui.ini.c_str()) != 0;
        if (ImGui::Checkbox("##debugmenu", &debugMenu))
            WritePrivateProfileStringW(L"Debug", L"DebugMenu", debugMenu ? L"1" : L"0", g_Ui.ini.c_str());
        Row("Restore the defaults", "Every setting on this tab back to its original value.");
        if (ImGui::Button("Restore defaults")) {
            s = Settings();
            changed = true;
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, S(8)));
    ImGui::PushFont(g_Ui.caption);
    MutedText("Changes are saved to settings.ini at once and apply the next time the game starts.");
    ImGui::PopFont();

    if (changed)
        SaveSettings();
}

// --- controls.ini ---------------------------------------------------------------------------------------------

// "MoveForward" -> "Move forward"; a few actions get the words the game's manual uses.
std::string ActionLabel(const wchar_t* name)
{
    static const struct {
        const wchar_t* name;
        const char* label;
    } kLabels[] = {
        { L"CriticalAttack", "Critical attack / use" },
        { L"Block", "Block / strafe" },
        { L"PushGrasp", "Force Push / Grasp" },
        { L"SaberThrow", "Saber Throw" },
        { L"StunLightning", "Force Stun / Lightning" },
        { L"ForceHeal", "Force Heal" },
        { L"Walk", "Walk (hold while moving)" },
    };
    for (const auto& known : kLabels)
        if (wcscmp(known.name, name) == 0)
            return known.label;
    std::string label;
    for (const wchar_t* c = name; *c; ++c) {
        if (c != name && *c >= L'A' && *c <= L'Z') {
            label += ' ';
            label += char(*c - L'A' + 'a');
        } else {
            label += char(*c);
        }
    }
    return label;
}

int g_Capture = -1;        // the action waiting for a key
bool g_CaptureAdds = false; // the key is added to the action's keys instead of replacing them
bool g_CaptureArmed = false; // every key was released since the question was asked

void CaptureDialog()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Press a key", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::Text("Press the key or mouse button for \"%s\".", ActionLabel(input::ActionName(g_Capture)).c_str());
    ImGui::Dummy(ImVec2(S(380), S(4)));
    // Not reachable with the keyboard: every key is an answer here.
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool close = ImGui::Button("Cancel", ImVec2(S(130), 0));
    const bool overCancel = ImGui::IsItemHovered();
    ImGui::PopItemFlag();

    if (!close && GetForegroundWindow() == g_Ui.window) {
        int pressed = 0;
        bool anyDown = false;
        for (int vk = 1; vk < 255; ++vk) {
            if (input::KeyName(vk).empty() || !(GetAsyncKeyState(vk) & 0x8000))
                continue;
            anyDown = true;
            const bool mouse = vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
            if (!pressed && !(mouse && overCancel))
                pressed = vk;
        }
        if (!g_CaptureArmed) {
            g_CaptureArmed = !anyDown;
        } else if (pressed) {
            std::vector<int> keys = g_CaptureAdds ? input::ActionKeyList(g_Capture) : std::vector<int>();
            if (std::find(keys.begin(), keys.end(), pressed) == keys.end())
                keys.push_back(pressed);
            input::SetActionKeys(g_Capture, keys);
            close = true;
        }
    }
    if (close) {
        g_Capture = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void KeyboardSettings()
{
    MutedText("Each action takes one or more keys or mouse buttons. Controllers keep their own layout.");
    int ask = -1;
    bool askAdds = false;
    if (ImGui::BeginTable("keys", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("##change", ImGuiTableColumnFlags_WidthFixed, S(250));
        ImGui::TableHeadersRow();
        for (int i = 0; i < input::ActionCount(); ++i) {
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(ActionLabel(input::ActionName(i)).c_str());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, colour::kMuted);
            ImGui::TextUnformatted(input::ActionButton(i));
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            std::string keys;
            for (const int vk : input::ActionKeyList(i))
                keys += (keys.empty() ? "" : ", ") + input::KeyName(vk);
            if (keys.empty())
                MutedText("(none)");
            else
                ImGui::TextUnformatted(keys.c_str());
            ImGui::TableNextColumn();
            if (ImGui::Button("Change")) {
                ask = i;
                askAdds = false;
            }
            ImGui::SameLine();
            if (ImGui::Button("Add")) {
                ask = i;
                askAdds = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear"))
                input::SetActionKeys(i, {});
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ask >= 0) {
        g_Capture = ask;
        g_CaptureAdds = askAdds;
        g_CaptureArmed = false;
        ImGui::OpenPopup("Press a key");
    }
    if (g_Capture >= 0)
        CaptureDialog();

    SectionTitle("Mouse and movement");
    // A working copy, so a slider keeps its value while it is dragged; written when it is let go.
    static input::KeyboardOptions options;
    static bool dragging = false;
    if (!dragging)
        options = input::GetKeyboardOptions();
    dragging = false;
    bool changed = false;
    if (BeginRows("mouse")) {
        Row("Mouse moves the right stick", "Circle the mouse while blocking to deflect blaster bolts; it also picks Force targets.");
        changed |= ImGui::Checkbox("##rightstick", &options.mouseRightStick);
        Row("Mouse sensitivity", "Higher: less mouse movement for a full push of the stick.");
        ImGui::SliderFloat("##sensitivity", &options.mouseSensitivity, 0.1f, 5.0f, "%.2f");
        dragging |= ImGui::IsItemActive();
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        Row("Walk speed", "How far the Walk key pushes the stick: 1 is a run.");
        ImGui::SliderFloat("##walk", &options.walkSpeed, 0.1f, 1.0f, "%.2f");
        dragging |= ImGui::IsItemActive();
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        Row("Restore the defaults", "Every key and option on this tab back to its original value.");
        if (ImGui::Button("Restore defaults")) {
            input::ResetControls();
            options = input::GetKeyboardOptions();
        }
        ImGui::EndTable();
    }
    if (changed)
        input::SetKeyboardOptions(options);
    ImGui::PushFont(g_Ui.caption);
    MutedText("Changes are saved to controls.ini at once and apply the next time the game starts.");
    ImGui::PopFont();
}

void ControllerSettings()
{
    int connected = 0;
    for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
        XINPUT_STATE state = {};
        if (XInputGetState(slot, &state) == ERROR_SUCCESS)
            ++connected;
    }
    ImGui::Text("Xbox-style controllers connected: %d", connected);
    MutedText("Xbox controllers, and anything Windows exposes through XInput, use the original layout below. "
              "PlayStation controllers (DualShock 4, DualSense) work directly over USB or Bluetooth: Cross = A, "
              "Circle = B, Square = X, Triangle = Y, L1 = White, R1 = Black, L2 / R2 = the triggers, Options = Start, "
              "Share or a touchpad click = Back. Controllers can be connected at any time, and this launcher can be "
              "used with one too. The controller's layout is the game's own and cannot be changed here.");
    ImGui::Dummy(ImVec2(0, S(4)));
    if (ImGui::BeginTable("pad", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < input::ActionCount(); ++i) {
            if (wcscmp(input::ActionName(i), L"Walk") == 0)
                continue; // a keyboard helper: the stick does it by itself
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ActionLabel(input::ActionName(i)).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(input::ActionButton(i));
        }
        ImGui::EndTable();
    }
}

} // namespace

void SettingsPage()
{
    PageTitle("Settings");
    if (BeginPanel("settings", ImVec2(0, 0), ImVec2(S(4), S(8))))
        GameSettings();
    ImGui::EndChild();
}

void ControlsPage()
{
    PageTitle("Controls");
    if (!ImGui::BeginTabBar("controls"))
        return;
    // Each tab scrolls by itself, so the tabs stay in view.
    const auto tab = [](const char* name, void (*body)()) {
        if (!ImGui::BeginTabItem(name))
            return;
        if (BeginPanel("tab", ImVec2(0, 0), ImVec2(S(4), S(8))))
            body();
        ImGui::EndChild();
        ImGui::EndTabItem();
    };
    tab("Keyboard / mouse", &KeyboardSettings);
    tab("Controller", &ControllerSettings);
    ImGui::EndTabBar();
}

} // namespace swrots::launcher
