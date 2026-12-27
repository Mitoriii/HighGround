// The player's saved games, read from their files (see saves.h).

#include "core/saves.h"

#include <algorithm>
#include <cstdint>

namespace swrots {

std::vector<SavedGame> ListSavedGames(const std::wstring& savesFolder)
{
    std::vector<SavedGame> games;
    const std::wstring root = savesFolder + L"\\UDATA\\4c410017\\";
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW((root + L"*").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE)
        return games;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == L'.')
            continue;
        SavedGame game;
        game.folder = found.cFileName;
        HANDLE file = CreateFileW((root + game.folder + L"\\jedi").c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            continue;
        uint8_t head[0x18] = {};
        DWORD read = 0;
        const bool whole = ReadFile(file, head, sizeof(head), &read, nullptr) && read == sizeof(head);
        GetFileTime(file, nullptr, nullptr, &game.written);
        CloseHandle(file);
        for (size_t i = 4; whole && i < sizeof(head); i += 2) {
            const wchar_t c = wchar_t(head[i] | head[i + 1] << 8);
            if (!c)
                break;
            if (c >= 32)
                game.name += c;
        }
        games.push_back(game);
    } while (FindNextFileW(find, &found));
    FindClose(find);
    std::stable_sort(games.begin(), games.end(), [](const SavedGame& a, const SavedGame& b) {
        return CompareFileTime(&a.written, &b.written) > 0;
    });
    return games;
}

bool SavedGameFolderName(const std::wstring& name)
{
    return name.size() == 12 && std::all_of(name.begin(), name.end(), [](wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F') || (c >= L'a' && c <= L'f');
    });
}

} // namespace swrots
