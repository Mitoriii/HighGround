// The console's keys and files (see binds.h).

#include "debug/binds.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>

#include "core/log.h"
#include "debug/console.h"
#include "input/controls.h"

namespace swrots::debug {

namespace {

constexpr size_t kMostText = 1000;             // a bind's commands, a file's line
constexpr long kMostFile = 256 * 1024;         // a file of commands

std::mutex g_Lock; // the window thread reads the binds, the game thread changes them
std::map<int, std::string> g_Binds;
bool g_Loaded = false;

std::wstring GameFolder()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring file = path;
    return file.substr(0, file.find_last_of(L'\\'));
}

std::wstring Wide(const std::string& utf8)
{
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0)), L'\0');
    if (!out.empty())
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), int(out.size()));
    return out;
}

std::string Utf8(const std::wstring& text)
{
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    if (!out.empty())
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

std::string Trim(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// A bind's text as controls.ini keeps it. Windows writes that file in the PC's own code page, where a letter of another
// alphabet would be lost: every character that is not plain ASCII is written \uXXXX. So is a "\" that would read as one,
// and a quotation mark at either end, which Windows removes.
std::wstring ToFile(const std::string& utf8)
{
    const std::wstring text = Wide(utf8);
    std::wstring out;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        const bool quote = (c == L'"' || c == L'\'') && (i == 0 || i + 1 == text.size());
        if (c >= 0x20 && c < 0x7F && !quote && !(c == L'\\' && i + 1 < text.size() && text[i + 1] == L'u')) {
            out += c;
            continue;
        }
        wchar_t code[8];
        swprintf_s(code, L"\\u%04X", unsigned(c));
        out += code;
    }
    return out;
}

std::string FromFile(const std::wstring& text)
{
    std::wstring out;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned code = 0;
        int digits = 0;
        if (text[i] == L'\\' && i + 5 < text.size() && text[i + 1] == L'u')
            for (; digits < 4; ++digits) {
                const wchar_t c = text[i + 2 + digits];
                const int value = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'A' && c <= L'F' ? c - L'A' + 10
                    : c >= L'a' && c <= L'f' ? c - L'a' + 10 : -1;
                if (value < 0)
                    break;
                code = code * 16 + unsigned(value);
            }
        if (digits == 4 && code) {
            out += wchar_t(code);
            i += 5;
        } else {
            out += text[i];
        }
    }
    return Utf8(out);
}

// The text's first `most` bytes at most, ending with a whole character.
std::string Cut(const std::string& utf8, size_t most)
{
    size_t end = std::min(utf8.size(), most);
    while (end > 0 && end < utf8.size() && (utf8[end] & 0xC0) == 0x80)
        --end;
    return utf8.substr(0, end);
}

// With g_Lock held.
void Load()
{
    if (g_Loaded)
        return;
    g_Loaded = true;
    const std::wstring path = GameFolder() + L"\\controls.ini";
    for (int vk = 1; vk < 256; ++vk) {
        const std::string name = input::KeyName(vk);
        if (name.empty() || !CanBind(vk))
            continue;
        std::wstring value(kMostText * 6 + 1, L'\0'); // (six characters for one, at most)
        value.resize(GetPrivateProfileStringW(L"Binds", Wide(name).c_str(), L"", value.data(), DWORD(value.size()), path.c_str()));
        if (!value.empty())
            g_Binds[vk] = Cut(FromFile(value), kMostText);
    }
}

// A plain file name: no folder, no drive, nothing Windows refuses.
bool PlainName(const std::string& name)
{
    return !name.empty() && name.size() <= 64 && name[0] != '.' && name.find_first_of("\\/:*?\"<>|") == std::string::npos;
}

} // namespace

bool CanBind(int vk)
{
    switch (vk) {
    case VK_LBUTTON: case VK_RBUTTON: case VK_MBUTTON: case VK_XBUTTON1: case VK_XBUTTON2:
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
        return false;
    }
    return vk > 0 && vk < 256;
}

void SetBind(int vk, const std::string& commands)
{
    const std::string text = Cut(commands, kMostText);
    std::lock_guard<std::mutex> lock(g_Lock);
    Load();
    if (text.empty())
        g_Binds.erase(vk);
    else
        g_Binds[vk] = text;
    WritePrivateProfileStringW(L"Binds", Wide(input::KeyName(vk)).c_str(), text.empty() ? nullptr : ToFile(text).c_str(),
        (GameFolder() + L"\\controls.ini").c_str());
}

std::string BindOf(int vk)
{
    std::lock_guard<std::mutex> lock(g_Lock);
    Load();
    const auto it = g_Binds.find(vk);
    return it == g_Binds.end() ? std::string() : it->second;
}

std::vector<std::pair<int, std::string>> AllBinds()
{
    std::lock_guard<std::mutex> lock(g_Lock);
    Load();
    return { g_Binds.begin(), g_Binds.end() };
}

void BindWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    // (F10 alone comes as a system key)
    const bool f10 = msg == WM_SYSKEYDOWN && wParam == VK_F10 && !(lParam & (1 << 29));
    if ((msg != WM_KEYDOWN && !f10) || (lParam & (1 << 30))) // an auto-repeat is no new press
        return;
    for (const std::string& command : SplitCommands(BindOf(int(wParam))))
        QueueTypedCommand(command);
}

std::vector<std::string> SplitCommands(const std::string& line)
{
    std::vector<std::string> commands;
    for (size_t at = 0; at < line.size();) {
        std::string rest = Trim(line.substr(at));
        if (rest.empty())
            break;
        if (rest[0] != '/' && rest[0] != '\\')
            rest = "/" + rest;
        const std::string name = rest.substr(1, rest.find_first_of(" \t;") - 1);
        if (_stricmp(name.c_str(), "say") == 0 || _stricmp(name.c_str(), "bind") == 0) {
            commands.push_back(rest);
            break;
        }
        const size_t end = line.find(';', at);
        const std::string one = Trim(line.substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (!one.empty())
            commands.push_back(one[0] == '/' || one[0] == '\\' ? one : "/" + one);
        if (end == std::string::npos)
            break;
        at = end + 1;
    }
    return commands;
}

bool ReadCommandFile(const std::string& name, std::vector<std::string>& commands)
{
    std::string file = name;
    if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".cfg") != 0)
        file += ".cfg";
    if (!PlainName(file))
        return false;
    FILE* f = _wfopen((GameFolder() + L"\\" + Wide(file)).c_str(), L"rb");
    if (!f)
        return false;
    std::string text;
    char buffer[4096];
    for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0 && long(text.size()) < kMostFile;)
        text.append(buffer, n);
    fclose(f);
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) // Notepad's mark
        text.erase(0, 3);
    for (size_t at = 0; at < text.size();) {
        const size_t end = text.find('\n', at);
        const std::string line = Trim(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (!line.empty() && line.compare(0, 2, "//") != 0)
            for (const std::string& command : SplitCommands(line.substr(0, kMostText)))
                commands.push_back(command);
        if (end == std::string::npos)
            break;
        at = end + 1;
    }
    return true;
}

std::string WriteConsoleFile(const std::string& name, const std::string& text)
{
    std::string file = name;
    if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".txt") != 0)
        file += ".txt";
    if (!PlainName(file))
        return {};
    FILE* f = _wfopen((GameFolder() + L"\\logs\\" + Wide(file)).c_str(), L"wb");
    if (!f)
        return {};
    const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && written ? "logs\\" + file : std::string();
}

} // namespace swrots::debug
