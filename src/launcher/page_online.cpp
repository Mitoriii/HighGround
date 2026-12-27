// The launcher's Online page: the public rooms (the game's own lobby client, net/lobby.h: its thread asks for the
// list, only while this page is shown), each with Join and Copy code, and a field to join with a room code. Join
// starts the game with that code (`swrots.exe --play --join=<code>`).
// The rooms' names, hosts and codes come from the network: shown as plain text, cut, never as a format.

#include <windows.h>

#include <algorithm>

#include "core/log.h"
#include "launcher/lang.h"
#include "launcher/ui.h"
#include "net/lobby.h"
#include "net/transport.h"

namespace swrots::launcher {

namespace {

constexpr size_t kMostRooms = 200; // (what the lobby keeps)
constexpr ULONGLONG kCopiedMs = 2000;

char g_Code[48] = "";        // the code typed or pasted
std::string g_CodeRead;      // what g_CodeGood was worked out for
bool g_CodeGood = false;
std::string g_Copied;        // the code last copied, and when
ULONGLONG g_CopiedAt = 0;

bool GoodCode(const std::string& code)
{
    net::Endpoint a, b;
    return net::ReadRoomCode(code, 0, a, b);
}

// A code as its 15 characters, in capitals.
std::string PlainCode(const std::string& code)
{
    std::string plain;
    for (char c : code)
        if (c >= 'a' && c <= 'z')
            plain += char(c - 'a' + 'A');
        else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            plain += c;
    return plain;
}

// As the game shows it: XXXXX-XXXXX-XXXXX.
std::string ShownCode(const std::string& plain)
{
    return plain.size() == 15 ? plain.substr(0, 5) + "-" + plain.substr(5, 5) + "-" + plain.substr(10) : plain;
}

// A text from the network: printable ASCII, at most `most` characters.
std::string Shown(const std::string& text, size_t most)
{
    std::string out;
    for (char c : text)
        if (c >= 0x20 && c < 0x7F && out.size() < most)
            out += c;
    return out;
}

void Join(const std::string& code)
{
    g_Ui.join = PlainCode(code);
    g_Ui.play = true;
    LOG_INFO("Launcher: joining the room %s", g_Ui.join.c_str());
}

void Cell(const std::string& text, ImU32 tint)
{
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, tint);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

void Rooms(const std::vector<net::PublicRoom>& rooms, bool ready, float height)
{
    if (!ImGui::BeginTable("rooms", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
            ImVec2(0, height)))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(T("Room"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn(T("Host"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn(T("Mode"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Players"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(T("Code"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    // the buttons keep one width whatever they say
    const float pad = ImGui::GetStyle().FramePadding.x * 2.0f;
    const float joinWidth = std::max(ImGui::CalcTextSize(T("Join")).x, ImGui::CalcTextSize(T("Full")).x) + pad;
    const float copyWidth = std::max(ImGui::CalcTextSize(T("Copy code")).x, ImGui::CalcTextSize(T("Copied")).x) + pad;
    for (const net::PublicRoom& room : rooms) {
        const bool full = room.players >= room.slots;
        const ImU32 tint = full ? colour::kMuted : colour::kText;
        ImGui::PushID(room.code.c_str());
        ImGui::TableNextRow();
        Cell(Shown(room.name, 24), tint);
        Cell(Shown(room.host, 16), tint);
        Cell(room.mode == "VERSUS" ? T("Versus") : room.mode == "COOPERATIVE" ? T("Cooperative") : Shown(room.mode, 16), tint);
        Cell(std::to_string(std::clamp(room.players, 0, 9)) + "/" + std::to_string(std::clamp(room.slots, 0, 9)), tint);
        Cell(ShownCode(room.code), tint);
        ImGui::TableNextColumn();
        ImGui::BeginDisabled(full || !ready);
        if (AccentButton(Label(full ? "Full" : "Join", "join").c_str(), ImVec2(joinWidth, 0)))
            Join(room.code);
        ImGui::EndDisabled();
        if (full && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", T("This room already has its two players."));
        ImGui::SameLine();
        const bool copied = g_Copied == room.code && GetTickCount64() - g_CopiedAt < kCopiedMs;
        if (ImGui::Button(Label(copied ? "Copied" : "Copy code", "copy").c_str(), ImVec2(copyWidth, 0))) {
            ImGui::SetClipboardText(ShownCode(room.code).c_str());
            g_Copied = room.code;
            g_CopiedAt = GetTickCount64();
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

} // namespace

void OnlinePage()
{
    net::LobbyWantList(); // (asked for every 5 s while this is called)
    std::vector<net::PublicRoom> rooms;
    std::string status;
    net::LobbyRooms(rooms, status);
    rooms.erase(std::remove_if(rooms.begin(), rooms.end(), [](const net::PublicRoom& r) { return !GoodCode(r.code); }),
        rooms.end());
    std::stable_partition(rooms.begin(), rooms.end(), [](const net::PublicRoom& r) { return r.players < r.slots; });
    if (rooms.size() > kMostRooms)
        rooms.resize(kMostRooms);
    const bool ready = PlayPageReady();

    PageTitle(T("Online"), T("The public rooms open right now. Join starts the game and takes you into the room."));
    if (!ready) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
        ImGui::TextWrapped("%s", T("Install the game first (the Install page): then you can join a room."));
        ImGui::PopStyleColor();
    }
    const bool searching = status.rfind("SEARCHING", 0) == 0;
    const bool noServer = status == "NO LOBBY SERVER";
    const bool failed = !status.empty() && !searching && !noServer;
    ImGui::BeginDisabled(noServer || searching || net::LobbyRefreshing());
    if (ImGui::Button(Label(failed ? "Try again" : "Refresh", "refresh").c_str(), ImVec2(S(150), 0)))
        net::LobbyRefresh();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (searching)
        MutedText(T("Searching for rooms..."));
    else if (status.empty())
        MutedText(T("The list refreshes by itself every few seconds."));
    else
        ImGui::NewLine();
    ImGui::Dummy(ImVec2(0, S(4)));

    // the list, or why there is none; under it the code field
    const float below = ImGui::GetFrameHeightWithSpacing() * 2.0f + ImGui::GetTextLineHeightWithSpacing() * 2.0f + S(20);
    const float height = std::max(S(120), ImGui::GetContentRegionAvail().y - below);
    if (!rooms.empty()) {
        Rooms(rooms, ready, height);
    } else {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, colour::kCard);
        if (BeginPanel("none", ImVec2(0, height), ImVec2(S(18), S(14)), ImGuiChildFlags_Borders)) {
            if (searching) {
                MutedText(T("Searching for rooms..."));
            } else if (noServer) {
                ImGui::TextWrapped("%s", T("Public rooms are not available."));
            } else if (failed) {
                ImGui::PushStyleColor(ImGuiCol_Text, colour::kBad);
                ImGui::TextWrapped("%s", T("The list of rooms cannot be reached. Check your connection."));
                ImGui::PopStyleColor();
                MutedText(T("A friend's room code still works below."));
            } else {
                ImGui::TextWrapped("%s", T("No public rooms right now."));
                MutedText(T("To open one: in the game, Online, Host Game."));
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    SectionTitle(T("Join with a room code"));
    ImGui::SetNextItemWidth(S(280));
    const bool enter = ImGui::InputTextWithHint("##code", "XXXXX-XXXXX-XXXXX", g_Code, sizeof g_Code,
        ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue);
    if (g_CodeRead != g_Code) {
        g_CodeRead = g_Code;
        g_CodeGood = GoodCode(g_CodeRead);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!ready || !g_CodeGood);
    if (AccentButton(Label("Join", "joincode").c_str(), ImVec2(S(150), 0)) || (enter && ready && g_CodeGood))
        Join(g_CodeRead);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (!g_CodeGood && PlainCode(g_CodeRead).size() >= 15)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(colour::kBad), "%s", T("This room code is not right."));
    else
        MutedText(T("The host's game shows it (Ctrl+V pastes)."));
}

} // namespace swrots::launcher
