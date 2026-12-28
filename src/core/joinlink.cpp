#include "core/joinlink.h"

#include <cwctype>

#include "core/log.h"
#include "net/transport.h"

namespace swrots {

namespace {

const wchar_t kKey[] = L"Software\\Classes\\highground";
const wchar_t kPrefix[] = L"highground://join/";
constexpr ULONG_PTR kGivenLink = 0x4B4E4C48; // "HLNK": marks the message as ours
const wchar_t kLauncherClass[] = L"HighGroundLauncher"; // (launcher.cpp)

std::wstring ThisExe()
{
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return exe;
}

// What Windows runs for a link. The link is one quoted argument; main.cpp takes nothing else from this command line.
std::wstring LinkCommand() { return L"\"" + ThisExe() + L"\" --link \"%1\""; }

std::wstring ReadValue(const std::wstring& key, const wchar_t* name)
{
    wchar_t value[1024] = {};
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
        return {};
    return value;
}

bool WriteValue(const std::wstring& key, const wchar_t* name, const std::wstring& value)
{
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
               DWORD((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

const std::wstring kCommandKey = std::wstring(kKey) + L"\\shell\\open\\command";

} // namespace

std::string LinkRoomCode(const std::wstring& link)
{
    // Windows and browsers may change the case of a link's first part, never the code's.
    const size_t prefix = std::size(kPrefix) - 1;
    if (link.size() <= prefix || _wcsnicmp(link.c_str(), kPrefix, prefix) != 0)
        return {};
    std::string code;
    for (size_t i = prefix; i < link.size(); ++i) {
        if (link[i] > 0x7F)
            return {};
        code += char(link[i]);
    }
    return net::PlainRoomCode(code) ? code : std::string();
}

void RegisterJoinLinks()
{
    const std::wstring command = LinkCommand();
    if (_wcsicmp(ReadValue(kCommandKey, nullptr).c_str(), command.c_str()) == 0)
        return;
    if (WriteValue(kKey, nullptr, L"URL:HighGround") && WriteValue(kKey, L"URL Protocol", L"") &&
        WriteValue(kCommandKey, nullptr, command))
        LOG_INFO("Room links (highground://) open with this copy");
    else
        LOG_WARN("Room links (highground://) could not be registered with Windows");
}

void RemoveJoinLinks()
{
    if (_wcsicmp(ReadValue(kCommandKey, nullptr).c_str(), LinkCommand().c_str()) == 0)
        RegDeleteTreeW(HKEY_CURRENT_USER, kKey);
}

bool GiveLinkToLauncher(const std::string& code)
{
    const std::wstring mine = ThisExe();
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, kLauncherClass, nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
        if (!handle)
            continue;
        wchar_t exe[MAX_PATH] = {};
        DWORD size = MAX_PATH;
        const bool same = QueryFullProcessImageNameW(handle, 0, exe, &size) && _wcsicmp(exe, mine.c_str()) == 0;
        CloseHandle(handle);
        if (!same)
            continue;
        AllowSetForegroundWindow(process);
        COPYDATASTRUCT data = {};
        data.dwData = kGivenLink;
        data.cbData = DWORD(code.size());
        data.lpData = const_cast<char*>(code.data());
        DWORD_PTR taken = 0;
        if (SendMessageTimeoutW(window, WM_COPYDATA, 0, LPARAM(&data), SMTO_ABORTIFHUNG, 5000, &taken) && taken)
            return true;
    }
    return false;
}

bool ReadGivenLink(const COPYDATASTRUCT* data, std::string& code)
{
    if (!data || data->dwData != kGivenLink)
        return false;
    // (any program can send it: checked again)
    code.assign(static_cast<const char*>(data->lpData), data->lpData && data->cbData <= 64 ? data->cbData : 0);
    if (!net::PlainRoomCode(code))
        code.clear();
    return true;
}

std::wstring GameMutexName(const std::wstring& exeDir, const std::wstring& copy)
{
    std::wstring key = exeDir;
    for (wchar_t& c : key)
        c = c == L'\\' || c == L':' ? L'_' : wchar_t(towlower(c));
    return L"Local\\HighGround-" + key + L"-" + copy;
}

bool GameRunning(const std::wstring& exeDir)
{
    for (int n = 1; n <= kMostGames; ++n)
        if (HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE,
                GameMutexName(exeDir, n == 1 ? std::wstring() : std::to_wstring(n)).c_str())) {
            CloseHandle(mutex);
            return true;
        }
    return false;
}

} // namespace swrots
