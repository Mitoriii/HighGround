// Online play's lobby: announcing a public room, listing the public rooms (see lobby.h).

#include "net/lobby.h"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "core/log.h"
#include "net/session.h"
#include "version.h"

namespace swrots::net {

namespace {

// The project's lobby (lobby/, on Cloudflare's free Workers plan); [Online] Lobby in settings.ini overrides it.
constexpr const wchar_t* kDefaultLobby = L"https://highground-lobby.highground.workers.dev";
constexpr size_t kVersionMax = 24; // as the lobby cuts it
constexpr auto kAnnounceEvery = std::chrono::seconds(30);
constexpr auto kListEvery = std::chrono::seconds(5);
constexpr auto kListWanted = std::chrono::seconds(2);
using Clock = std::chrono::steady_clock;

std::mutex g_Lock;
std::vector<PublicRoom> g_Rooms;
std::string g_Status = "SEARCHING...";
Clock::time_point g_ListWantedAt = {};
std::atomic<bool> g_Refresh{ false }; // the list asked for now, not at its next turn
std::atomic<bool> g_Started{ false };
thread_local DWORD g_LastError = 0; // this thread's last request's WinHTTP error

std::wstring LobbyAddress()
{
    wchar_t test[512] = L"";
    if (GetEnvironmentVariableW(L"SWROTS_ONLINE_LOBBY", test, 512)) // tests: a lobby on this PC
        return test;
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring ini = path;
    ini = ini.substr(0, ini.find_last_of(L"\\/")) + L"\\settings.ini";
    wchar_t url[512] = L"";
    GetPrivateProfileStringW(L"Online", L"Lobby", kDefaultLobby, url, 512, ini.c_str());
    std::wstring u = url;
    while (!u.empty() && (u.back() == L'/' || u.back() == L' '))
        u.pop_back();
    return u;
}

// One HTTPS (or HTTP) request; the answer's status (0: no answer) and body.
int Request(const std::wstring& base, const wchar_t* method, const std::wstring& path, const std::string& body,
    std::string& answer, int answerMs = 6000)
{
    answer.clear();
    g_LastError = 0;
    const std::wstring url = base + path;
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = L"", rest[1024] = L"";
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = rest;
    parts.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts))
        return 0;
    HINTERNET session = WinHttpOpen(L"HighGround", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        session = WinHttpOpen(L"HighGround", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        return 0;
    WinHttpSetTimeouts(session, 4000, 4000, 4000, answerMs);
    int status = 0;
    HINTERNET connection = WinHttpConnect(session, host, parts.nPort, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(connection, method, rest, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (request) {
        const wchar_t* headers = body.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : L"Content-Type: application/json\r\n";
        if (WinHttpSendRequest(request, headers, body.empty() ? 0 : DWORD(-1), body.empty() ? nullptr : (void*)body.data(),
                DWORD(body.size()), DWORD(body.size()), 0) &&
            WinHttpReceiveResponse(request, nullptr)) {
            DWORD code = 0, size = sizeof(code);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size,
                nullptr);
            status = int(code);
            for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available) || !available || answer.size() > (1 << 20))
                    break;
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) || !read)
                    break;
                answer.append(chunk.data(), read);
            }
        }
        if (!status)
            g_LastError = GetLastError();
        WinHttpCloseHandle(request);
    } else {
        g_LastError = GetLastError();
    }
    if (connection)
        WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return status;
}

std::string Json(const std::string& text)
{
    std::string out = "\"";
    for (char c : text)
        if (c == '"' || c == '\\')
            out += std::string("\\") + c;
        else if (uint8_t(c) >= 0x20 && uint8_t(c) < 0x7F)
            out += c;
    return out + "\"";
}

std::vector<std::string> Split(const std::string& line, char by)
{
    std::vector<std::string> parts(1);
    for (char c : line)
        if (c == by)
            parts.emplace_back();
        else if (c != '\r')
            parts.back() += c;
    return parts;
}

// A text from the network: its printable characters, cut.
std::string Clean(const std::string& text, size_t most)
{
    std::string out;
    for (const char c : text)
        if (c >= 32 && c < 127 && out.size() < most)
            out += c;
    return out;
}

// A room code as the lobby keeps it: its 15 characters, without the dashes the game shows.
std::string PlainCode(const std::string& code)
{
    std::string plain;
    for (char c : code)
        if (c != '-' && c != ' ')
            plain += c;
    return plain;
}

// What the host's room shows in the list (empty: nothing to announce).
std::string Announcement(std::string& code)
{
    const OnlineStatusInfo s = OnlineStatus();
    const bool open = s.host && s.room.open && !s.roomCode.empty() && s.phase != OnlinePhase::Off &&
        s.phase != OnlinePhase::Ended;
    code = open ? PlainCode(s.roomCode) : std::string();
    if (!open)
        return {};
    static const char* const kArenas[] = { "HOST PICKS", "RANDOM", "LOSER PICKS", "WINNER PICKS" };
    const std::string arena = !s.arenaPlayed.empty() ? s.arenaPlayed : kArenas[s.room.arena < 4 ? s.room.arena : 0];
    const std::string name = s.room.name[0] ? std::string(s.room.name) : s.localName + "'S ROOM";
    const std::string mode = s.room.mode == 1 ? "COOPERATIVE" : "VERSUS";
    return "{\"code\":" + Json(code) + ",\"name\":" + Json(name) + ",\"host\":" + Json(s.localName) + ",\"mode\":" +
        Json(mode) + ",\"arena\":" + Json(arena) + ",\"players\":" + std::to_string(s.guestHere ? 2 : 1) + ",\"version\":" +
        std::to_string(OnlineProtocol()) + ",\"game\":" + Json(GameVersion()) + "}";
}

void Run()
{
    {
        const std::wstring base = LobbyAddress();
        LOG_INFO("Lobby: %ls", base.empty() ? L"none ([Online] Lobby empty): no Public Rooms" : base.c_str());
    }
    std::string announced, announcedCode;
    int lastListStatus = 200;
    Clock::time_point announcedAt = {}, listedAt = {};
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        const std::wstring base = LobbyAddress();
        const auto now = Clock::now();
        std::string code;
        const std::string body = Announcement(code);
        if (!base.empty()) {
            // the host's public room: announced again every 30 s, at once when it changes; taken away once closed
            if (!announcedCode.empty() && announcedCode != code) {
                std::string answer;
                const int status = Request(base, L"DELETE", L"/rooms/" + std::wstring(announcedCode.begin(),
                    announcedCode.end()), "", answer);
                LOG_INFO("Lobby: room %s taken away (%d)", announcedCode.c_str(), status);
                announcedCode.clear();
                announced.clear();
            }
            if (!body.empty() && (body != announced || now - announcedAt > kAnnounceEvery)) {
                std::string answer;
                const int status = Request(base, L"POST", L"/rooms", body, answer);
                if (body != announced)
                    LOG_INFO("Lobby: room %s announced (%d, error %lu: %s)", code.c_str(), status,
                        status ? 0ul : g_LastError, answer.substr(0, 40).c_str());
                announcedAt = now;
                if (status == 200) {
                    announced = body;
                    announcedCode = code;
                }
            }
        }
        // the list, while Public Rooms is up
        bool wanted;
        {
            std::lock_guard<std::mutex> lock(g_Lock);
            wanted = now - g_ListWantedAt < kListWanted;
        }
        if (!wanted || (now - listedAt < kListEvery && !g_Refresh))
            continue;
        listedAt = now;
        std::vector<PublicRoom> rooms;
        std::string status;
        if (base.empty()) {
            status = "NO LOBBY SERVER";
        } else {
            std::string answer;
            const int code200 = Request(base, L"GET", L"/rooms.txt?version=" + std::to_wstring(OnlineProtocol()), "",
                answer);
            if (code200 != lastListStatus)
                LOG_INFO("Lobby: list answer %d (error %lu) %s", code200, code200 ? 0ul : g_LastError,
                    answer.substr(0, 60).c_str());
            lastListStatus = code200;
            if (code200 != 200) {
                status = "LOBBY UNREACHABLE";
            } else {
                for (const std::string& line : Split(answer, '\n')) {
                    const std::vector<std::string> f = Split(line, '\t');
                    if (f.size() < 6 || PlainCode(f[0]).size() != 15)
                        continue;
                    PublicRoom r;
                    r.code = PlainCode(f[0]);
                    r.name = f[1];
                    r.mode = f[2];
                    r.arena = f[3];
                    r.players = atoi(f[4].c_str());
                    r.slots = atoi(f[5].c_str());
                    if (f.size() > 6)
                        r.host = Clean(f[6], size_t(kPlayerNameMax)); // (cut as every player's name)
                    if (f.size() > 7)
                        r.version = Clean(f[7], kVersionMax);
                    if (r.code != code) // not this PC's own room
                        rooms.push_back(r);
                }
            }
        }
        std::lock_guard<std::mutex> lock(g_Lock);
        g_Rooms = rooms;
        g_Status = status;
        g_Refresh = false;
    }
}

} // namespace

std::string GameVersion()
{
    return std::string(SWROTS_VERSION).substr(0, kVersionMax);
}

void StartLobby()
{
    bool expected = false;
    if (!g_Started.compare_exchange_strong(expected, true))
        return;
    std::thread(&Run).detach();
}

void LobbyCall(const std::string& roomCode, const Endpoint& own, uint32_t nonce)
{
    std::thread([code = PlainCode(roomCode), own, nonce] {
        const std::wstring base = LobbyAddress();
        if (base.empty())
            return;
        std::string answer;
        const int status = Request(base, L"POST", L"/calls/" + std::wstring(code.begin(), code.end()),
            "{\"endpoint\":" + Json(own.ToString()) + ",\"nonce\":" + std::to_string(nonce) + "}", answer);
        LOG_INFO("Lobby: the host asked to call back (%d, error %lu: %s)", status, status ? 0ul : g_LastError,
            answer.substr(0, 40).c_str());
    }).detach();
}

void LobbyListen(const std::string& roomCode)
{
    static std::atomic<uint32_t> s_Latest{ 0 };
    std::thread([code = PlainCode(roomCode), mine = ++s_Latest] {
        int last = 200;
        while (mine == s_Latest && OnlineAwaitsCalls(code)) {
            const std::wstring base = LobbyAddress();
            if (base.empty())
                return;
            std::string answer;
            // (the lobby keeps the request open for up to 20 s)
            const int status = Request(base, L"GET", L"/calls/" + std::wstring(code.begin(), code.end()), "", answer, 30000);
            if (status != last)
                LOG_INFO("Lobby: waiting for calls (%d, error %lu)", status, status ? 0ul : g_LastError);
            last = status;
            if (status != 200) { // (a lobby without calls, none reached: tried again now and then)
                for (int i = 0; i < 20 && mine == s_Latest && OnlineAwaitsCalls(code); ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                continue;
            }
            for (const std::string& line : Split(answer, '\n')) {
                const std::vector<std::string> f = Split(line, '\t');
                unsigned a, b, c, d, port;
                if (f.size() != 2 || std::sscanf(f[0].c_str(), "%u.%u.%u.%u:%u", &a, &b, &c, &d, &port) != 5 || a > 255 ||
                    b > 255 || c > 255 || d > 255 || port > 65535)
                    continue;
                OnlineCalled(code, { a << 24 | b << 16 | c << 8 | d, uint16_t(port) },
                    uint32_t(std::strtoul(f[1].c_str(), nullptr, 10)));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250)); // (never a tight loop, whatever answers)
        }
    }).detach();
}

void LobbyWantList()
{
    StartLobby();
    std::lock_guard<std::mutex> lock(g_Lock);
    if (Clock::now() - g_ListWantedAt > std::chrono::seconds(10)) { // a new visit: SEARCHING... until the first answer
        g_Status = "SEARCHING...";
        g_Rooms.clear(); // (the last visit's)
    }
    g_ListWantedAt = Clock::now();
}

void LobbyRefresh()
{
    g_Refresh = true;
}

bool LobbyRefreshing()
{
    return g_Refresh;
}

void LobbyRooms(std::vector<PublicRoom>& rooms, std::string& status)
{
    std::lock_guard<std::mutex> lock(g_Lock);
    rooms = g_Rooms;
    status = g_Status;
}

} // namespace swrots::net
