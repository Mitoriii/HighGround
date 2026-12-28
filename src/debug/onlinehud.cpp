// Online play's notices (see onlinehud.h).

#include "debug/onlinehud.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <string>
#include <vector>

#include "core/settings.h"
#include "d3d/d3d.h"
#include "debug/chat.h"
#include "debug/gamefont.h"
#include "debug/menu.h"
#include "game/devmap.h"
#include "game/frontend.h"
#include "game/lang.h"
#include "game/menus.h"
#include "game/onlinemenu.h"
#include "imgui.h"
#include "net/session.h"

namespace swrots::debug {

namespace {

constexpr ImU32 kWhite = IM_COL32(235, 235, 235, 255);
constexpr ImU32 kDim = IM_COL32(200, 200, 210, 200);
constexpr ImU32 kGold = IM_COL32(255, 196, 90, 255);
constexpr ImU32 kRed = IM_COL32(255, 85, 70, 255);
constexpr ImU32 kPanel = IM_COL32(10, 12, 18, 175);
constexpr ULONGLONG kEndShownMs = 7000;

ImDrawList* g_Draw = nullptr;

std::string Upper(std::string t)
{
    for (size_t i = 0; i < t.size(); ++i) {
        const uint8_t c = uint8_t(t[i]), before = i ? uint8_t(t[i - 1]) : uint8_t(0);
        if ((c >= 'a' && c <= 'z') || (before == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7)) // (UTF-8: a grave to thorn)
            t[i] = char(c - 0x20);
    }
    return t;
}

float Width(float h, const std::string& t)
{
    if (GameFontReady())
        return GameFontWidth(h, t);
    return ImGui::GetFont()->CalcTextSizeA(h, FLT_MAX, 0, t.c_str()).x;
}

// The chat's text, as it is written, in its own font (menu.h).
float ChatWidth(const std::string& t)
{
    return ChatFont()->CalcTextSizeA(ChatFontHeight(), FLT_MAX, 0, t.c_str()).x;
}

void ChatText(float x, float y, float u, ImU32 colour, const std::string& t)
{
    const ImVec2 at(std::floor(x), std::floor(y));
    const float edge = std::max(1.0f, std::floor(1.6f * u));
    g_Draw->AddText(ChatFont(), ChatFontHeight(), ImVec2(at.x + edge, at.y + edge), IM_COL32(0, 0, 0, colour >> 24), t.c_str());
    g_Draw->AddText(ChatFont(), ChatFontHeight(), at, colour, t.c_str());
}

void Text(float x, float y, float h, ImU32 colour, const std::string& text, float align)
{
    const std::string t = Upper(text);
    const ImVec2 at(x - Width(h, t) * align, y);
    if (!GameFontText(g_Draw, at, h, colour, t)) {
        g_Draw->AddText(ImGui::GetFont(), h, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, colour >> 24), t.c_str());
        g_Draw->AddText(ImGui::GetFont(), h, at, colour, t.c_str());
    }
}

// A banner across the screen at `y` (a fraction of its height): a title and a line under it.
void Banner(const ImGuiViewport* vp, float u, float y, ImU32 colour, const std::string& title, const std::string& line)
{
    const float cx = vp->Pos.x + vp->Size.x / 2, top = vp->Pos.y + vp->Size.y * y;
    const float h1 = 28 * u, h2 = 18 * u, pad = 10 * u;
    const float w = std::max(Width(h1, Upper(title)), Width(h2, Upper(line))) + 4 * pad;
    g_Draw->AddRectFilled(ImVec2(cx - w / 2, top - pad), ImVec2(cx + w / 2, top + h1 + (line.empty() ? 0 : h2 + pad) + pad), kPanel, 6 * u);
    Text(cx, top, h1, colour, title, 0.5f);
    if (!line.empty())
        Text(cx, top + h1 + pad * 0.6f, h2, kWhite, line, 0.5f);
}

// The room code's keyboard: a fourth legend among its own (Scroll, Select, Paste, Back: the code screen spreads them,
// onlinemenu.cpp), in the third place: the key's picture as the keyboard prompts draw one (a dark key with a frosty
// blue rim) and the action in the menus' font, on their line (the screen's 640 x 480: icons at y 333, 32 high; the
// Paste picture at x 375, its text at 408).
void PasteLegend(const ImGuiViewport* vp, float u)
{
    const std::string key = "CTRL+V", action = game::T("Paste");
    // the game's picture in the window (as d3d's PresentFrame fits it: 16:9 or 4:3, black bars)
    float w = vp->Size.x, hh = vp->Size.y;
    if (!GetSettings().stretch) {
        const float aspect = GetSettings().widescreen ? 16.0f / 9.0f : 4.0f / 3.0f;
        if (w > hh * aspect)
            w = hh * aspect;
        else
            hh = w / aspect;
    }
    const float left = vp->Pos.x + (vp->Size.x - w) / 2, top = vp->Pos.y + (vp->Size.y - hh) / 2;
    const float sx = w / 640.0f, sy = hh / 480.0f;
    const float cy = top + (333.0f + 16.0f) * sy;
    const float keyH = 13 * u, h = 36 * u, padX = 6 * u, boxH = 30 * u; // the legends' text as theirs (about 20 px at 720)
    const float keyW = ImGui::GetFont()->CalcTextSizeA(keyH, FLT_MAX, 0, key.c_str()).x + 2 * padX;
    const float textX = left + 408.0f * sx, iconRight = textX - 4 * u;
    const ImVec2 a(iconRight - keyW, cy - boxH / 2), b(iconRight, cy + boxH / 2);
    g_Draw->AddRectFilled(a, b, IM_COL32(12, 14, 20, 240), 5 * u);
    g_Draw->AddRect(a, b, IM_COL32(150, 190, 235, 255), 5 * u, 0, 1.5f * u);
    g_Draw->AddText(ImGui::GetFont(), keyH, ImVec2(a.x + padX, cy - keyH / 2), IM_COL32(235, 235, 235, 255), key.c_str());
    const ImVec2 at(textX + 6 * u, cy - h / 2);
    if (!GameFontTextOf(GameFont::Menu, g_Draw, at, h, IM_COL32(220, 232, 252, 255), action))
        Text(at.x, at.y, h, kWhite, action, 0.0f);
}

// The lagometer, as Quake 3's: a box in the top right corner under the ping (the bottom corners have the
// players' health), a column per frame, the newest at the right. Its upper
// part: how late the other PC's frames come; its lower part: the ping. Green good, yellow slow; a red column over the
// whole box: frames lost, or nothing from the other PC for a second.
void Lagometer(const ImGuiViewport* vp, float u, float top)
{
    constexpr ImU32 kGood = IM_COL32(70, 220, 90, 255), kSlow = IM_COL32(255, 210, 60, 255);
    constexpr float kSlowWaitMs = 80, kWaitTopMs = 200, kSlowPingMs = 100, kPingTopMs = 300;
    net::OnlineLagSample samples[net::kLagSamples];
    const int count = net::OnlineLag(samples);
    const float step = std::max(1.0f, std::floor(1.5f * u)), upper = 20 * u, lower = 36 * u, margin = 16 * u;
    const ImVec2 b(std::floor(vp->Pos.x + vp->Size.x - margin), std::floor(top + upper + lower));
    const ImVec2 a(b.x - step * net::kLagSamples, b.y - upper - lower);
    const float middle = a.y + upper;
    g_Draw->AddRectFilled(a, b, kPanel);
    for (int i = 0; i < count; ++i) {
        const net::OnlineLagSample& s = samples[i];
        const float x = b.x - step * float(count - i);
        if (s.lost || s.waitMs >= 1000) {
            g_Draw->AddRectFilled(ImVec2(x, a.y), ImVec2(x + step, b.y), kRed);
            continue;
        }
        const float wait = std::max(1.0f, upper * std::min(1.0f, s.waitMs / kWaitTopMs));
        const float ping = std::max(1.0f, lower * std::min(1.0f, s.pingMs / kPingTopMs));
        g_Draw->AddRectFilled(ImVec2(x, middle - wait), ImVec2(x + step, middle), s.waitMs > kSlowWaitMs ? kSlow : kGood);
        g_Draw->AddRectFilled(ImVec2(x, b.y - ping), ImVec2(x + step, b.y), s.pingMs > kSlowPingMs ? kSlow : kGood);
    }
    g_Draw->AddLine(ImVec2(a.x, middle), ImVec2(b.x, middle), IM_COL32(255, 255, 255, 60));
    g_Draw->AddRect(a, b, IM_COL32(255, 255, 255, 90));
}

// The frames shown per second, over the last half second (-1: not known yet).
int FramesPerSecond()
{
    static ULONGLONG from = 0, last = 0;
    static int frames = 0, shown = -1;
    const ULONGLONG now = GetTickCount64();
    if (now - last > 1000) { // it was off, or the game stood still
        from = now;
        frames = 0;
        shown = -1;
    } else if (++frames, now - from >= 500) {
        shown = int(std::lround(frames * 1000.0 / double(now - from)));
        from = now;
        frames = 0;
    }
    last = now;
    return shown;
}

// The chat, in the top left corner: "name: message", the newest last, each until it fades, then the line being typed.
// In a mission it is under the place of the game's objectives; elsewhere that corner is empty.
void Chat(const ImGuiViewport* vp, float u, bool level, bool mission)
{
    constexpr ImU32 kOne = IM_COL32(255, 196, 90, 255), kTwo = IM_COL32(255, 125, 110, 255); // the players' 1 and 2
    const size_t kRowsMost = level ? 5 : 3; // (above the menus' own titles)
    if (MenuOpen()) // the console is over that corner, with the messages in it
        return;
    struct Row {
        std::string name, text; // the name on a message's first row
        ImU32 colour;
        float alpha;
        bool entry;
    };
    const float h = ChatFontHeight(), step = 30.4f * u, left = vp->Pos.x + 16 * u, most = vp->Size.x * 0.6f;
    std::vector<Row> rows;
    const auto add = [&](const std::string& name, const std::string& text, ImU32 colour, float alpha, bool entry) {
        Row row{ name + ": ", "", colour, alpha, entry };
        const auto width = [&](const std::string& t) { return ChatWidth(row.name) + ChatWidth(t); };
        size_t i = 0;
        while (i < text.size()) { // a word at a time, one too long for a row cut
            size_t end = text.find(' ', i);
            end = end == std::string::npos ? text.size() : end + 1;
            const std::string word = text.substr(i, end - i);
            if (width(row.text + word) <= most) {
                row.text += word;
                i = end;
                continue;
            }
            if (row.text.empty()) {
                do { // (a character's bytes together)
                    do
                        row.text += text[i++];
                    while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80);
                } while (i < end && width(row.text + "W") <= most);
            }
            rows.push_back(row);
            row = Row{ "", "", colour, alpha, entry };
        }
        rows.push_back(row);
    };
    const ULONGLONG now = GetTickCount64();
    for (const ChatLine& line : ChatLines()) {
        const ULONGLONG age = std::min(now - line.at, kChatShownMs);
        add(line.name, line.text, line.playerOne ? kOne : kTwo, std::min(1.0f, float(kChatShownMs - age) / float(kChatFadeMs)), false);
    }
    std::string typed;
    const bool entry = ChatEntry(typed);
    if (entry)
        add(game::T("Message"), typed, kDim, 1.0f, true);
    if (rows.size() > kRowsMost)
        rows.erase(rows.begin(), rows.end() - kRowsMost);
    float y = vp->Pos.y + (mission ? vp->Size.y * 0.2f : 10 * u);
    float widest = 0; // one panel for them all, as wide as the longest row
    for (const Row& row : rows)
        widest = std::max(widest, ChatWidth(row.name) + ChatWidth(row.text));
    for (size_t i = 0; i < rows.size(); ++i, y += step) {
        const Row& row = rows[i];
        const auto faded = [&](ImU32 colour) {
            return (colour & 0x00FFFFFF) | ImU32(float(colour >> 24) * row.alpha) << 24;
        };
        const float name = ChatWidth(row.name), text = ChatWidth(row.text);
        g_Draw->AddRectFilled(ImVec2(left - 5 * u, y - 2 * u), ImVec2(left + widest + 7 * u, y + step - 2 * u),
            faded(IM_COL32(10, 12, 18, row.entry ? 190 : 110)));
        ChatText(left, y, u, faded(row.colour), row.name);
        ChatText(left + name, y, u, faded(kWhite), row.text);
        if (row.entry && i + 1 == rows.size() && now / 500 % 2 == 0)
            g_Draw->AddRectFilled(ImVec2(left + name + text + u, y), ImVec2(left + name + text + 3 * u, y + h), kWhite);
    }
}

// From the match's start to its room: both games restart (the host's profile, no mods) and come up at their main
// menu before the room; that is covered, with a line in the menus' font.
void EnteringCover(const net::OnlineStatusInfo& s, const ImGuiViewport* vp, float u)
{
    g_Draw->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), IM_COL32(0, 0, 0, 255));
    const int dots = int(GetTickCount64() / 400 % 4);
    const std::string line = Upper(s.leaving ? game::T("Leaving the room") : s.enteringRoom ?
        game::T("Back to the room") : s.host ? game::T("Opening the room") : game::T("Joining the room"));
    const float h = 30 * u, cx = vp->Pos.x + vp->Size.x / 2, y = vp->Pos.y + vp->Size.y * 0.47f;
    const float w = GameFontWidthOf(GameFont::Menu, h, line);
    const ImVec2 at(cx - w / 2, y);
    if (GameFontTextOf(GameFont::Menu, g_Draw, at, h, kWhite, line + std::string(size_t(dots), '.')))
        return;
    Text(cx, y, h, kWhite, line + std::string(size_t(dots), '.'), 0.5f);
}

} // namespace

bool OnlineHudWanted()
{
    return GetSettings().drawFps || net::OnlineStatus().phase != net::OnlinePhase::Off || game::OnlineCodeKeyboardShown() ||
        game::OnlineJoinHint();
}

void DrawOnlineHud()
{
    static net::OnlinePhase last = net::OnlinePhase::Off;
    static ULONGLONG endedAt = 0;
    static std::string endedWhy;
    const net::OnlineStatusInfo s = net::OnlineStatus();
    if (s.phase != last) {
        if (s.phase == net::OnlinePhase::Ended && last != net::OnlinePhase::Off) {
            endedAt = GetTickCount64();
            endedWhy = s.message;
        }
        last = s.phase;
    }
    g_Draw = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float u = std::max(0.5f, vp->Size.y / 720.0f);
    if (game::OnlineCodeKeyboardShown() && !game::OnlinePastePromptBuilt())
        PasteLegend(vp, u);
    // Across the restarts to the room and back: the menus' last picture (with the game's popup) held on screen
    // (d3d::SetFrameHold); a black cover only if it could not be kept and the game's restart shows.
    static uint32_t coverFrom = 0;
    if (s.entering || s.leaving) {
        if (!coverFrom)
            coverFrom = d3d::DeviceGeneration();
        if (s.enteringRoom || (!d3d::FrameHeld() && d3d::DeviceGeneration() != coverFrom))
            EnteringCover(s, vp, u); // (back to the room: its line over the held picture, the mission's last)
        return;
    }
    coverFrom = 0;
    if (const char* hint = game::OnlineJoinHint())
        Banner(vp, u, 0.06f, kGold, hint, "");
    float right = vp->Pos.y + 10 * u; // the top right corner, from the top: the frame rate, the ping, the lagometer
    const auto corner = [&](const std::string& text) {
        Text(vp->Pos.x + vp->Size.x - 16 * u, right, 14 * u, kDim, text, 1.0f);
        right += 18 * u;
    };
    if (GetSettings().drawFps) {
        const int fps = FramesPerSecond();
        corner(fps < 0 ? std::string() : std::to_string(fps) + " fps");
    }
    switch (s.phase) {
    case net::OnlinePhase::Playing: {
        if (GetSettings().drawPing)
            corner(s.pingMs < 0 ? std::string() : std::to_string(s.pingMs) + " ms");
        if (GetSettings().lagometer && s.inLevel && game::GamePlayShown())
            Lagometer(vp, u, std::max(right + 4 * u, vp->Pos.y + 32 * u));
        Chat(vp, u, s.inLevel, s.inLevel && !game::BootIsVersusDuel());
        if (s.desync)
            Banner(vp, u, 0.12f, kRed, game::T("Connection Problem"), "");
        break;
    }
    default:
        break;
    }
    (void)endedAt; // a lost session: the game's own popup (onlinemenu.cpp)
}

} // namespace swrots::debug
