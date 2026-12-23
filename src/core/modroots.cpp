// The folders mods are read from (see modroots.h).
#include "modroots.h"

#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <mutex>
#include <shared_mutex>

namespace modroots {

const wchar_t* const kLoadOrderFile = L"load_order.txt";

namespace {

std::shared_mutex g_Lock;
std::wstring g_Folder;
std::vector<std::wstring> g_Roots;

bool SameName(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }

// The folders of mods\ that are mods (a mod.json at their top), by name.
std::vector<std::wstring> ModFolders(const std::wstring& mods)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW((mods + L"\\*").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == L'.')
            continue;
        const DWORD json = GetFileAttributesW((mods + L"\\" + found.cFileName + L"\\mod.json").c_str());
        if (json != INVALID_FILE_ATTRIBUTES && !(json & FILE_ATTRIBUTE_DIRECTORY))
            names.push_back(found.cFileName);
    } while (FindNextFileW(find, &found));
    FindClose(find);
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    return names;
}

// load_order.txt's lines (UTF-8, a byte order mark allowed), trimmed; empty lines and `;` or `#` comments left out.
std::vector<std::wstring> OrderLines(const std::wstring& mods)
{
    std::vector<std::wstring> lines;
    HANDLE file = CreateFileW((mods + L"\\" + kLoadOrderFile).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return lines;
    std::string text;
    char buffer[4096];
    DWORD got = 0;
    while (text.size() < (1 << 20) && ReadFile(file, buffer, sizeof buffer, &got, nullptr) && got)
        text.append(buffer, got);
    CloseHandle(file);
    if (text.rfind("\xEF\xBB\xBF", 0) == 0)
        text.erase(0, 3);
    size_t at = 0;
    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == ';' || line[first] == '#')
            continue;
        line.erase(0, first);
        const int chars = MultiByteToWideChar(CP_UTF8, 0, line.data(), int(line.size()), nullptr, 0);
        std::wstring wide(size_t(chars > 0 ? chars : 0), L'\0');
        if (chars > 0)
            MultiByteToWideChar(CP_UTF8, 0, line.data(), int(line.size()), wide.data(), chars);
        if (!wide.empty())
            lines.push_back(wide);
    }
    return lines;
}

} // namespace

std::vector<Entry> ReadLoadOrder(const std::wstring& mods)
{
    std::vector<Entry> order;
    const std::vector<std::wstring> folders = ModFolders(mods);
    const auto listed = [&](const std::wstring& id) {
        return std::any_of(order.begin(), order.end(), [&](const Entry& e) { return SameName(e.id, id); });
    };
    for (std::wstring line : OrderLines(mods)) {
        const bool off = line[0] == L'-';
        if (off) {
            line.erase(0, 1);
            while (!line.empty() && (line[0] == L' ' || line[0] == L'\t'))
                line.erase(0, 1);
        }
        // the folder's own spelling; a line that names no mod folder (a mod since removed) is left out
        const auto folder = std::find_if(folders.begin(), folders.end(), [&](const std::wstring& f) { return SameName(f, line); });
        if (folder != folders.end() && !listed(*folder))
            order.push_back({ *folder, !off });
    }
    for (const std::wstring& folder : folders)
        if (!listed(folder))
            order.push_back({ folder, true });
    return order;
}

bool WriteLoadOrder(const std::wstring& mods, const std::vector<Entry>& order)
{
    std::string text = "; The order HighGround looks into the mods of this folder: the first one named wins when two\r\n"
                       "; mods have the same file. A line starting with - turns that mod off. Written by the launcher.\r\n";
    for (const Entry& entry : order) {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, entry.id.data(), int(entry.id.size()), nullptr, 0, nullptr, nullptr);
        std::string id(size_t(bytes > 0 ? bytes : 0), '\0');
        if (bytes > 0)
            WideCharToMultiByte(CP_UTF8, 0, entry.id.data(), int(entry.id.size()), id.data(), bytes, nullptr, nullptr);
        text += (entry.enabled ? "" : "-") + id + "\r\n";
    }
    HANDLE file = CreateFileW((mods + L"\\" + kLoadOrderFile).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size();
    CloseHandle(file);
    return ok;
}

void Set(const std::wstring& mods)
{
    std::vector<std::wstring> roots = { mods };
    for (const Entry& entry : ReadLoadOrder(mods)) {
        if (entry.enabled)
            roots.push_back(mods + L"\\" + entry.id);
        LOG_INFO("Mods: %ls%s", entry.id.c_str(), entry.enabled ? "" : " (turned off)");
    }
    std::unique_lock<std::shared_mutex> lock(g_Lock);
    g_Folder = mods;
    g_Roots = std::move(roots);
}

std::vector<std::wstring> Roots()
{
    std::shared_lock<std::shared_mutex> lock(g_Lock);
    return g_Roots;
}

std::wstring Folder()
{
    std::shared_lock<std::shared_mutex> lock(g_Lock);
    return g_Folder;
}

bool Find(const std::wstring& rest, std::wstring& root, unsigned long* attributes)
{
    std::shared_lock<std::shared_mutex> lock(g_Lock);
    for (const std::wstring& candidate : g_Roots) {
        const DWORD found = GetFileAttributesW((candidate + rest).c_str());
        if (found == INVALID_FILE_ATTRIBUTES)
            continue;
        root = candidate;
        if (attributes)
            *attributes = found;
        return true;
    }
    return false;
}

std::wstring FindFile(const std::wstring& rest)
{
    std::shared_lock<std::shared_mutex> lock(g_Lock);
    for (const std::wstring& candidate : g_Roots) {
        const DWORD found = GetFileAttributesW((candidate + rest).c_str());
        if (found != INVALID_FILE_ATTRIBUTES && !(found & FILE_ATTRIBUTE_DIRECTORY))
            return candidate + rest;
    }
    return {};
}

} // namespace modroots
