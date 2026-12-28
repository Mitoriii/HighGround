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
#include "launcher/lang.h"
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

// (`label` and `help` in English: translated here)
void Row(const char* label, const char* help = nullptr)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(T(label));
    if (help) {
        ImGui::PushFont(g_Ui.caption);
        MutedText(T(help));
        ImGui::PopFont();
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

// A list of choices given in English, shown in the launcher's language.
bool Choice(const char* id, int* value, const char* const* items, int count)
{
    bool changed = false;
    if (ImGui::BeginCombo(id, *value >= 0 && *value < count ? T(items[*value]) : "")) {
        for (int i = 0; i < count; ++i) {
            const bool selected = i == *value;
            ImGui::PushID(i);
            if (ImGui::Selectable(T(items[i]), selected) && !selected) {
                *value = i;
                changed = true;
            }
            ImGui::PopID();
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

// "Auto" for 0, else "16:9".
std::string ShapeText(float shape) { return shape <= 0.0f ? std::string(T("Auto")) : RatioText(shape); }

// A shape (width / height) among the usual ones; 0 is automatic.
bool ShapeChoice(const char* id, float* shape)
{
    static const float kShapes[] = { 0.0f, 16.0f / 9.0f, 16.0f / 10.0f, 21.0f / 9.0f, 32.0f / 9.0f, 32.0f / 10.0f, 48.0f / 9.0f };
    const std::string current = ShapeText(*shape);
    bool changed = false;
    if (ImGui::BeginCombo(id, current.c_str())) {
        for (const float option : kShapes) {
            const bool selected = std::fabs(option - *shape) < 0.0005f;
            if (ImGui::Selectable(ShapeText(option).c_str(), selected) && !selected) {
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

    SectionTitle(T("Display"));
    if (BeginRows("display")) {
        Row(N_("Window"), N_("Fullscreen is a borderless window covering the main monitor."));
        int mode = s.fullscreen ? 1 : 0;
        static const char* const kModes[] = { N_("Windowed"), N_("Fullscreen") };
        if (Choice("##mode", &mode, kModes, 2)) {
            s.fullscreen = mode == 1;
            changed = true;
        }

        Row(N_("Window size"), N_("The size of the picture in a window, in screen pixels."));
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
        Row(N_("Custom size"), N_("Any other width and height."));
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

        Row(N_("Vertical sync"), N_("Waits for the display's refresh: no tearing, a little more input delay."));
        changed |= ImGui::Checkbox("##vsync", &s.vsync);
        Row(N_("Stretch to the window"), N_("Fills the window without black bars; the picture may look squashed."));
        changed |= ImGui::Checkbox("##stretch", &s.stretch);
        ImGui::EndTable();
    }

    SectionTitle(T("Graphics"));
    if (BeginRows("graphics")) {
        Row(N_("Internal resolution"), N_("Multiples of the Xbox's 640 x 480. Automatic fits the window or screen."));
        static const char* const kScales[] = { N_("Automatic"), N_("1x (640 x 480, original)"), "2x (1280 x 960)", "3x (1920 x 1440)",
            "4x (2560 x 1920)", "5x (3200 x 2400)", "6x (3840 x 2880)", "7x (4480 x 3360)", "8x (5120 x 3840)" };
        changed |= Choice("##scale", &s.resolutionScale, kScales, 9);

        Row(N_("Picture shape"), N_("True widescreen (experimental) shows more at the sides instead of stretching."));
        static const char* const kShapes[] = { N_("4:3, with side bars"), N_("16:9, the game's widescreen"), N_("True widescreen, any shape") };
        changed |= Choice("##widescreen", &s.widescreen, kShapes, 3);

        ImGui::BeginDisabled(s.widescreen != 2);
        Row(N_("Aspect ratio"), N_("True widescreen: the picture's shape. Auto follows the screen or the window."));
        changed |= ShapeChoice("##aspect", &s.aspectRatio);
        Row(N_("HUD at the screen's edges"), N_("True widescreen: the health and Force bars follow the edges."));
        changed |= ImGui::Checkbox("##hudanchor", &s.hudAnchor);
        Row(N_("HUD area"), N_("True widescreen: keeps the HUD within this shape in the middle (16:9 on a 32:9 screen)."));
        changed |= ShapeChoice("##hudaspect", &s.hudAspect);
        ImGui::EndDisabled();

        Row(N_("Texture filtering"), N_("Anisotropic filtering: sharper textures at a distance."));
        static const char* const kFilters[] = { N_("Off"), "2x", "4x", "8x", "16x" };
        int filter = s.anisotropy >= 16 ? 4 : s.anisotropy >= 8 ? 3 : s.anisotropy >= 4 ? 2 : s.anisotropy >= 2 ? 1 : 0;
        if (Choice("##anisotropy", &filter, kFilters, 5)) {
            s.anisotropy = 1 << filter;
            changed = true;
        }
        Row(N_("Bloom"), N_("The game's soft glow around bright areas."));
        changed |= ImGui::Checkbox("##bloom", &s.bloom);
        ImGui::EndTable();
    }

    SectionTitle(T("Audio"));
    if (BeginRows("audio")) {
        Row(N_("Surround sound"), N_("With Windows set to 5.1 or 7.1: uses the rear speakers, the centre and the subwoofer. Stereo and headphones are not changed."));
        changed |= ImGui::Checkbox("##surround", &s.surround);
        ImGui::EndTable();
    }

    SectionTitle(T("Game"));
    if (BeginRows("game")) {
        Row(N_("Frame rate"), N_("30 is the original; 60 is experimental."));
        int rate = s.fpsLimit >= 60 ? 1 : 0;
        static const char* const kRates[] = { N_("30 frames per second"), N_("60 frames per second (experimental)") };
        if (Choice("##fps", &rate, kRates, 2)) {
            s.fpsLimit = rate ? 60 : 30;
            changed = true;
        }

        // Only the European disc has voices in several languages (English unless another is chosen). With another there is
        // nothing to choose, unless settings.ini already names a language: then the disc's own can be put back.
        if (GameHasLanguages()) {
            Row(N_("Game language"), N_("The language of the voices and the texts."));
            static const char* const kLanguages[] = { "Auto", "Italian", "Spanish" };
            static const char* const kLanguageNames[] = { N_("English"), N_("Italian"), N_("Spanish") };
            int language = s.language == "Italian" ? 1 : s.language == "Spanish" ? 2 : 0;
            if (Choice("##gamelanguage", &language, kLanguageNames, 3)) {
                s.language = kLanguages[language];
                changed = true;
            }
        } else if (s.language != "Auto") {
            Row(N_("Game language"), N_("The voices may be missing in this language."));
            const char* names[] = { N_("English"), N_("Your disc's language") };
            for (const char* name : { N_("French"), N_("German"), N_("Italian"), N_("Spanish") })
                if (s.language == name)
                    names[0] = name;
            int language = 0;
            if (Choice("##gamelanguage", &language, names, 2)) {
                s.language = "Auto";
                changed = true;
            }
        }

        Row(N_("Button prompts"), N_("The buttons shown on screen: the device used last (a PlayStation controller shows its own), or always one of them."));
        static const char* const kPrompts[] = { N_("Automatic"), N_("Controller buttons"), N_("Keyboard keys"),
            N_("PlayStation buttons"), N_("Xbox buttons") };
        int prompts = s.buttonPrompts + 1;
        if (Choice("##prompts", &prompts, kPrompts, 5)) {
            s.buttonPrompts = prompts - 1;
            changed = true;
        }
        ImGui::EndTable();
    }

    SectionTitle(T("Advanced"));
    if (BeginRows("advanced")) {
        Row(N_("Restore the defaults"), N_("Every setting on this tab back to its original value."));
        if (ImGui::Button(T("Restore defaults"))) {
            s = Settings();
            changed = true;
        }
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0, S(8)));
    ImGui::PushFont(g_Ui.caption);
    MutedText(T("Changes are saved to settings.ini at once and apply the next time the game starts."));
    ImGui::PopFont();

    if (changed)
        SaveSettings();
}

// --- controls.ini ---------------------------------------------------------------------------------------------

// An action's name for the player. The game's manual gives the words of a few.
std::string ActionLabel(const wchar_t* name)
{
    static const struct {
        const wchar_t* name;
        const char* label;
    } kLabels[] = {
        { L"MoveForward", N_("Move forward") },
        { L"MoveBack", N_("Move back") },
        { L"MoveLeft", N_("Move left") },
        { L"MoveRight", N_("Move right") },
        { L"ForceTargetUp", N_("Force target up") },
        { L"ForceTargetDown", N_("Force target down") },
        { L"ForceTargetLeft", N_("Force target left") },
        { L"ForceTargetRight", N_("Force target right") },
        { L"Jump", N_("Jump") },
        { L"FastAttack", N_("Fast attack") },
        { L"StrongAttack", N_("Strong attack") },
        { L"CriticalAttack", N_("Critical attack / use") },
        { L"Block", N_("Block / strafe") },
        { L"PushGrasp", N_("Force Push / Grasp") },
        { L"SaberThrow", N_("Saber Throw") },
        { L"StunLightning", N_("Force Stun / Lightning") },
        { L"ForceHeal", N_("Force Heal") },
        { L"Pause", N_("Pause") },
        { L"Back", N_("Back") },
        { L"MenuUp", N_("Menu up") },
        { L"MenuDown", N_("Menu down") },
        { L"MenuLeft", N_("Menu left") },
        { L"MenuRight", N_("Menu right") },
        { L"MenuAccept", N_("Menu accept") },
        { L"MenuBack", N_("Menu back") },
        { L"LeftStickClick", N_("Left stick click") },
        { L"RightStickClick", N_("Right stick click") },
        { L"Walk", N_("Walk (hold while moving)") },
        { L"Chat", N_("Chat (online)") },
    };
    for (const auto& known : kLabels)
        if (wcscmp(known.name, name) == 0)
            return T(known.label);
    // An action this list does not know yet: "MoveForward" -> "Move forward".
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

// The controller's side of an action ("Left stick up"), which input/ names in English: every name it can
// give is listed here for the translations.
const char* ButtonText(int action)
{
    static const char* const kNames[] = { N_("Left stick up"), N_("Left stick down"), N_("Left stick left"),
        N_("Left stick right"), N_("Right stick up"), N_("Right stick down"), N_("Right stick left"), N_("Right stick right"),
        N_("Black"), N_("White"), N_("Left trigger"), N_("Right trigger"), N_("D-pad up"), N_("D-pad down"), N_("D-pad left"),
        N_("D-pad right"), N_("Start"), N_("Back"), N_("Left stick click"), N_("Right stick click"),
        N_("Left + right stick click") };
    (void)kNames;
    return T(input::ActionButton(action));
}

int g_Capture = -1;        // the action waiting for a key
bool g_CaptureAdds = false; // the key is added to the action's keys instead of replacing them
bool g_CaptureArmed = false; // every key was released since the question was asked

void CaptureDialog()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(Label("Press a key", "capture").c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::TextUnformatted(Tf("Press the key or mouse button for \"{0}\".", { ActionLabel(input::ActionName(g_Capture)) }).c_str());
    ImGui::Dummy(ImVec2(S(380), S(4)));
    // Not reachable with the keyboard: every key is an answer here.
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool close = ImGui::Button(T("Cancel"), ImVec2(S(130), 0));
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
    MutedText(T("Each action takes one or more keys or mouse buttons. Controllers keep their own layout."));
    int ask = -1;
    bool askAdds = false;
    if (ImGui::BeginTable("keys", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(Label("Action", "action").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn(Label("Controller", "controller").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn(Label("Keys", "keys").c_str(), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        // (as wide as its three buttons are in this language)
        const ImGuiStyle& style = ImGui::GetStyle();
        float buttons = style.ItemSpacing.x * 2.0f + style.CellPadding.x * 2.0f;
        for (const char* label : { N_("Change"), N_("Add"), N_("Clear") })
            buttons += ImGui::CalcTextSize(T(label)).x + style.FramePadding.x * 2.0f;
        ImGui::TableSetupColumn("##change", ImGuiTableColumnFlags_WidthFixed, std::max(S(250), buttons));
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
            ImGui::TextUnformatted(ButtonText(i));
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            std::string keys;
            for (const int vk : input::ActionKeyList(i))
                keys += (keys.empty() ? "" : ", ") + input::KeyName(vk);
            if (keys.empty())
                MutedText(T("(none)"));
            else
                ImGui::TextUnformatted(keys.c_str());
            ImGui::TableNextColumn();
            if (ImGui::Button(Label("Change", "change").c_str())) {
                ask = i;
                askAdds = false;
            }
            ImGui::SameLine();
            if (ImGui::Button(Label("Add", "add").c_str())) {
                ask = i;
                askAdds = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(Label("Clear", "clear").c_str()))
                input::SetActionKeys(i, {});
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ask >= 0) {
        g_Capture = ask;
        g_CaptureAdds = askAdds;
        g_CaptureArmed = false;
        ImGui::OpenPopup("###capture");
    }
    if (g_Capture >= 0)
        CaptureDialog();

    SectionTitle(T("Mouse and movement"));
    // A working copy, so a slider keeps its value while it is dragged; written when it is let go.
    static input::KeyboardOptions options;
    static bool dragging = false;
    if (!dragging)
        options = input::GetKeyboardOptions();
    dragging = false;
    bool changed = false;
    if (BeginRows("mouse")) {
        Row(N_("Mouse moves the right stick"), N_("Circle the mouse while blocking to deflect blaster bolts; it also picks Force targets."));
        changed |= ImGui::Checkbox("##rightstick", &options.mouseRightStick);
        Row(N_("Mouse sensitivity"), N_("Higher: less mouse movement for a full push of the stick."));
        ImGui::SliderFloat("##sensitivity", &options.mouseSensitivity, 0.1f, 5.0f, "%.2f");
        dragging |= ImGui::IsItemActive();
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        Row(N_("Walk speed"), N_("How far the Walk key pushes the stick: 1 is a run."));
        ImGui::SliderFloat("##walk", &options.walkSpeed, 0.1f, 1.0f, "%.2f");
        dragging |= ImGui::IsItemActive();
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        Row(N_("Restore the defaults"), N_("Every key and option on this tab back to its original value."));
        if (ImGui::Button(T("Restore defaults"))) {
            input::ResetControls();
            options = input::GetKeyboardOptions();
        }
        ImGui::EndTable();
    }
    if (changed)
        input::SetKeyboardOptions(options);
    ImGui::PushFont(g_Ui.caption);
    MutedText(T("Changes are saved to controls.ini at once and apply the next time the game starts."));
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
    ImGui::TextUnformatted(Tf("Xbox-style controllers connected: {0}", { std::to_string(connected) }).c_str());
    MutedText(T("Xbox controllers, and anything Windows exposes through XInput, use the original layout below. "
              "PlayStation controllers (DualShock 4, DualSense) work directly over USB or Bluetooth: Cross = A, "
              "Circle = B, Square = X, Triangle = Y, L1 = White, R1 = Black, L2 / R2 = the triggers, Options = Start, "
              "Share or a touchpad click = Back. Controllers can be connected at any time, and this launcher can be "
              "used with one too. The controller's layout is the game's own and cannot be changed here."));
    ImGui::Dummy(ImVec2(0, S(4)));
    if (ImGui::BeginTable("pad", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(Label("Action", "action").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(Label("Controller", "controller").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < input::ActionCount(); ++i) {
            if (wcscmp(input::ActionName(i), L"Walk") == 0 || wcscmp(input::ActionName(i), L"Chat") == 0)
                continue; // the keyboard's own: the stick walks by itself, the chat is typed
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ActionLabel(input::ActionName(i)).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ButtonText(i));
        }
        ImGui::EndTable();
    }
}

} // namespace

void SettingsPage()
{
    PageTitle(T("Settings"));
    if (BeginPanel("settings", ImVec2(0, 0), ImVec2(S(4), S(8))))
        GameSettings();
    ImGui::EndChild();
}

void ControlsPage()
{
    PageTitle(T("Controls"));
    if (!ImGui::BeginTabBar("controls"))
        return;
    // Each tab scrolls by itself, so the tabs stay in view.
    const auto tab = [](const char* name, const char* id, void (*body)()) {
        if (!ImGui::BeginTabItem(Label(name, id).c_str()))
            return;
        if (BeginPanel("tab", ImVec2(0, 0), ImVec2(S(4), S(8))))
            body();
        ImGui::EndChild();
        ImGui::EndTabItem();
    };
    tab(N_("Keyboard / mouse"), "keyboard", &KeyboardSettings);
    tab(N_("Controller"), "controller", &ControllerSettings);
    ImGui::EndTabBar();
}

} // namespace swrots::launcher
