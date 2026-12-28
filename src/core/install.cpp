#include "core/install.h"

#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/icon.h"
#include "core/joinlink.h"
#include "core/log.h"
#include "core/xbe.h"
#include "game/game.h"
#include "launcher/lang.h" // (the launcher shows these messages; the command line keeps them in English)

namespace swrots {

using launcher::Tw;

namespace {

const wchar_t* kTitle = L"Star Wars: Episode III - Revenge of the Sith";

// --- Helpers ------------------------------------------------------------------------------------

std::wstring Lower(std::wstring s)
{
    for (wchar_t& c : s)
        c = wchar_t(towlower(c));
    return s;
}

bool EndsWith(const std::wstring& s, const wchar_t* suffix)
{
    const size_t n = wcslen(suffix);
    return s.size() >= n && Lower(s.substr(s.size() - n)) == suffix;
}

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

void DeleteTree(const std::wstring& path)
{
    if (!Exists(path))
        return;
    std::wstring from = path;
    from.push_back(L'\0'); // double-terminated list
    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NO_UI;
    SHFileOperationW(&op);
}

uint64_t FileSize(const std::wstring& path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a))
        return 0;
    return (uint64_t(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
}

// Runs Windows' tar.exe (libarchive: reads 7z, zip, rar, ...). `output`
// receives stdout if given. While it runs, `poll` is called every 200 ms.
bool RunTar(const std::wstring& args, std::string* output, SetupProgress& p, const std::function<void()>& poll)
{
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(system) + L"\\tar.exe\" " + args;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (output) {
        CreatePipe(&readPipe, &writePipe, &sa, 0);
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    }
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writePipe;
    si.hStdError = nullptr;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        if (readPipe) CloseHandle(readPipe);
        if (writePipe) CloseHandle(writePipe);
        return false;
    }
    if (writePipe)
        CloseHandle(writePipe);
    std::thread reader;
    if (output)
        reader = std::thread([&] {
            char buf[4096];
            DWORD n;
            while (ReadFile(readPipe, buf, sizeof(buf), &n, nullptr) && n)
                output->append(buf, n);
        });
    while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT) {
        if (p.cancel) {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        if (poll)
            poll();
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    if (reader.joinable())
        reader.join();
    if (readPipe)
        CloseHandle(readPipe);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0 && !p.cancel;
}

// Where the Xbox game partition's header ("MICROSOFT*XBOX*MEDIA", sector 32) can be: an XISO
// starts with the game partition, full disc images have the video partition first.
constexpr uint64_t kXboxPartitionBases[] = { 0ull, 0x18300000ull, 0xFD90000ull, 0x2080000ull };
constexpr uint64_t kXboxHeaderOffset = 32 * 2048;
constexpr char kXboxMagic[] = "MICROSOFT*XBOX*MEDIA";

// Streams the start of `member` out of the archive (tar -xO) and looks for the Xbox game
// partition header, stopping as soon as it is found or cannot be there any more: a few
// seconds, instead of unpacking gigabytes to find out.
bool ArchiveImageIsXbox(const std::wstring& archive, const std::wstring& member, SetupProgress& p)
{
    p.SetStatus(Tw("Checking the disc image..."));
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(system) + L"\\tar.exe\" -xOf \"" + archive + L"\" \"" + member + L"\"";
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 1 << 20))
        return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writePipe;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return false;
    }
    CloseHandle(writePipe);

    uint64_t last = 0;
    for (uint64_t base : kXboxPartitionBases)
        last = std::max(last, base + kXboxHeaderOffset + sizeof(kXboxMagic) - 1);
    char seen[std::size(kXboxPartitionBases)][sizeof(kXboxMagic)] = {};
    std::vector<char> buffer(1 << 20);
    uint64_t position = 0;
    bool found = false;
    DWORD n = 0;
    while (!found && !p.cancel && position < last && ReadFile(readPipe, buffer.data(), DWORD(buffer.size()), &n, nullptr) && n) {
        for (size_t i = 0; i < std::size(kXboxPartitionBases); ++i) {
            const uint64_t at = kXboxPartitionBases[i] + kXboxHeaderOffset;
            for (uint64_t b = std::max(at, position); b < std::min(at + sizeof(kXboxMagic) - 1, position + n); ++b)
                seen[i][b - at] = buffer[size_t(b - position)];
            if (position + n >= at + sizeof(kXboxMagic) - 1 && memcmp(seen[i], kXboxMagic, sizeof(kXboxMagic) - 1) == 0)
                found = true;
        }
        position += n;
    }
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(readPipe);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    LOG_INFO("Setup: %ls %s an Xbox disc image (%llu bytes read)", member.c_str(), found ? "is" : "is not", position);
    return found;
}

// Finds the disc image in an archive and unpacks it to `dir`. Returns its path.
std::wstring UnpackArchive(const std::wstring& archive, const std::wstring& dir, SetupProgress& p)
{
    p.SetStatus(L"Reading " + archive.substr(archive.find_last_of(L"\\/") + 1) + L"...");
    std::string listing;
    if (!RunTar(L"-tvf \"" + archive + L"\"", &listing, p, nullptr)) {
        if (!p.cancel)
            p.error = Tw("Could not read the archive. Unpack it yourself and choose the .iso inside.");
        p.wrongImage = !p.cancel;
        return {};
    }
    // bsdtar -tv: "mode links uid gid size month day year|time name"
    std::string name;
    uint64_t size = 0;
    size_t start = 0;
    while (start < listing.size()) {
        size_t end = listing.find('\n', start);
        std::string line = listing.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? listing.size() : end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        size_t pos = 0;
        std::string fields[8];
        for (std::string& field : fields) {
            while (pos < line.size() && line[pos] == ' ')
                ++pos;
            size_t e = line.find(' ', pos);
            field = line.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
            pos = e == std::string::npos ? line.size() : e;
        }
        while (pos < line.size() && line[pos] == ' ')
            ++pos;
        std::string member = line.substr(pos);
        if ((member.size() > 4 && _stricmp(member.c_str() + member.size() - 4, ".iso") == 0)
            || (member.size() > 5 && _stricmp(member.c_str() + member.size() - 5, ".xiso") == 0)) {
            name = member;
            size = _strtoui64(fields[4].c_str(), nullptr, 10);
            break;
        }
    }
    if (name.empty()) {
        p.error = Tw("The archive does not contain an .iso disc image.");
        p.wrongImage = true;
        return {};
    }
    std::wstring wname(name.begin(), name.end());
    if (!ArchiveImageIsXbox(archive, wname, p)) {
        if (!p.cancel) {
            p.error = Tw("The disc image in this archive is not an Xbox disc.");
            p.wrongImage = true;
        }
        return {};
    }
    std::wstring out = dir + L"\\" + wname;
    p.SetStatus(L"Unpacking " + wname + L"...");
    p.done = 0;
    p.total = size;
    CreateDirectoryW(dir.c_str(), nullptr);
    if (!RunTar(L"-xf \"" + archive + L"\" -C \"" + dir + L"\" \"" + wname + L"\"", nullptr, p,
            [&] { p.done = FileSize(out); })) {
        if (!p.cancel)
            p.error = Tw("Could not unpack the disc image from the archive.");
        return {};
    }
    return out;
}

// --- XISO ---------------------------------------------------------------------------------------

constexpr uint32_t kSector = 2048;

struct IsoFile {
    std::wstring path; // relative
    uint32_t sector, size;
    bool directory;
};

class Iso {
public:
    ~Iso()
    {
        if (m_file != INVALID_HANDLE_VALUE)
            CloseHandle(m_file);
    }

    bool Open(const std::wstring& path)
    {
        m_file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (m_file == INVALID_HANDLE_VALUE)
            return false;
        // The game partition starts at 0 (XISO) or after the video partition (full disc images).
        for (uint64_t base : { 0ull, 0x18300000ull, 0xFD90000ull, 0x2080000ull }) {
            char magic[20];
            if (Read(base + 32 * kSector, magic, 20) && memcmp(magic, "MICROSOFT*XBOX*MEDIA", 20) == 0) {
                m_base = base;
                uint32_t root[2];
                Read(base + 32 * kSector + 20, root, 8);
                m_rootSector = root[0];
                m_rootSize = root[1];
                return true;
            }
        }
        return false;
    }

    bool Read(uint64_t offset, void* out, uint32_t bytes)
    {
        OVERLAPPED ov = {};
        ov.Offset = DWORD(offset);
        ov.OffsetHigh = DWORD(offset >> 32);
        DWORD n = 0;
        return ReadFile(m_file, out, bytes, &n, &ov) && n == bytes;
    }

    bool List(std::vector<IsoFile>& files) { return ListDirectory(m_rootSector, m_rootSize, L"", files); }

    bool ReadFileData(const IsoFile& f, std::vector<uint8_t>& out)
    {
        out.resize(f.size);
        return f.size == 0 || Read(Offset(f.sector), out.data(), f.size);
    }

    uint64_t Offset(uint32_t sector) const { return m_base + uint64_t(sector) * kSector; }

private:
    // A directory is a binary tree of entries: left/right subtree offsets (in
    // dwords, 0xFFFF = none), start sector, size, attributes, name.
    bool ListDirectory(uint32_t sector, uint32_t size, const std::wstring& prefix, std::vector<IsoFile>& files)
    {
        if (size == 0)
            return true;
        std::vector<uint8_t> table(size);
        if (!Read(Offset(sector), table.data(), size))
            return false;
        std::vector<uint32_t> pending = { 0 };
        while (!pending.empty()) {
            const uint32_t off = pending.back() * 4;
            pending.pop_back();
            if (off + 14 > size)
                continue;
            const uint8_t* e = table.data() + off;
            const uint16_t left = uint16_t(e[0] | e[1] << 8), right = uint16_t(e[2] | e[3] << 8);
            if (left == 0xFFFF && right == 0xFFFF && e[13] == 0xFF)
                continue; // padding
            uint32_t start, bytes;
            memcpy(&start, e + 4, 4);
            memcpy(&bytes, e + 8, 4);
            const uint8_t attributes = e[12], nameLength = e[13];
            if (off + 14 + nameLength > size)
                return false;
            std::wstring name;
            for (int i = 0; i < nameLength; ++i)
                name += wchar_t(e[14 + i]);
            if (name.empty() || name == L"." || name == L".." || name.find_first_of(L"\\/:") != std::wstring::npos)
                return false;
            const std::wstring path = prefix + name;
            const bool directory = (attributes & 0x10) != 0;
            files.push_back({ path, start, bytes, directory });
            if (directory && !ListDirectory(start, bytes, path + L"\\", files))
                return false;
            if (left && left != 0xFFFF)
                pending.push_back(left);
            if (right && right != 0xFFFF)
                pending.push_back(right);
        }
        return true;
    }

    HANDLE m_file = INVALID_HANDLE_VALUE;
    uint64_t m_base = 0;
    uint32_t m_rootSector = 0, m_rootSize = 0;
};

// A line of the log for a file about to be copied.
void LogFile(SetupProgress& p, const std::wstring& path, uint32_t bytes)
{
    wchar_t size[32];
    if (bytes >= 1 << 20)
        swprintf_s(size, L"  (%.1f MB)", bytes / 1048576.0);
    else
        swprintf_s(size, L"  (%u KB)", (bytes + 1023) / 1024);
    p.Log(path + size);
}

bool ExtractIso(const std::wstring& image, const std::wstring& target, SetupProgress& p)
{
    p.SetStatus(Tw("Reading the disc image..."));
    Iso iso;
    std::vector<IsoFile> files;
    if (!iso.Open(image) || !iso.List(files)) {
        p.error = Tw("This file is not an Xbox disc image.");
        p.wrongImage = true;
        return false;
    }
    // The game itself, checked before any file is copied.
    p.SetStatus(Tw("Checking the game..."));
    auto xbe = std::find_if(files.begin(), files.end(),
        [](const IsoFile& f) { return !f.directory && _wcsicmp(f.path.c_str(), L"default.xbe") == 0; });
    std::vector<uint8_t> xbeBytes;
    if (xbe == files.end() || !iso.ReadFileData(*xbe, xbeBytes)) {
        p.error = Tw("The disc image does not contain the game (no default.xbe).");
        p.wrongImage = true;
        return false;
    }
    game::Release release;
    if (!game::FindRelease(Md5Hex(xbeBytes.data(), xbeBytes.size()), &release)) {
        p.error = Tw("This disc image is a different version of the game. Supported: {0}.", { game::kSupportedReleases });
        p.wrongImage = true;
        return false;
    }
    LOG_INFO("Setup: %s release", game::ReleaseName(release));
    {
        const std::string name = game::ReleaseName(release);
        p.Log(L"Release: " + std::wstring(name.begin(), name.end()));
    }
    uint64_t total = 0;
    for (const IsoFile& f : files)
        if (!f.directory)
            total += f.size;
    p.done = 0;
    p.total = total;
    CreateDirectoryW(target.c_str(), nullptr);
    std::vector<uint8_t> buffer(4 << 20);
    for (const IsoFile& f : files) {
        if (p.cancel)
            return false;
        const std::wstring out = target + L"\\" + f.path;
        if (f.directory) {
            CreateDirectoryW(out.c_str(), nullptr);
            continue;
        }
        p.SetStatus(Tw("Copying game files...") + L"\n" + f.path);
        LogFile(p, f.path, f.size);
        HANDLE h = CreateFileW(out.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            p.error = Tw("Could not write {0}", { out });
            return false;
        }
        uint64_t offset = iso.Offset(f.sector);
        uint32_t left = f.size;
        bool ok = true;
        while (left && ok && !p.cancel) {
            const uint32_t n = std::min<uint32_t>(left, uint32_t(buffer.size()));
            DWORD written = 0;
            ok = iso.Read(offset, buffer.data(), n) && WriteFile(h, buffer.data(), n, &written, nullptr) && written == n;
            offset += n;
            left -= n;
            p.done += n;
        }
        CloseHandle(h);
        if (!ok) {
            p.error = Tw("Could not copy {0} (the disc image may be damaged, or the drive is full).", { f.path });
            return false;
        }
    }
    return !p.cancel;
}

// --- Extracted folder ---------------------------------------------------------------------------

// What `dir` holds, folders before their files' own. False when a folder in it cannot be read.
bool ListFolder(const std::wstring& dir, const std::wstring& prefix, std::vector<IsoFile>& files)
{
    WIN32_FIND_DATAW found;
    HANDLE h = FindFirstFileW((dir + L"\\" + prefix + L"*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    bool ok = true;
    do {
        const std::wstring name = found.cFileName;
        if (name == L"." || name == L".." || (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        const bool directory = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        files.push_back({ prefix + name, 0, directory ? 0 : found.nFileSizeLow, directory });
        if (directory)
            ok = ListFolder(dir, prefix + name + L"\\", files);
    } while (ok && FindNextFileW(h, &found));
    FindClose(h);
    return ok;
}

// One file of CopyGameFolder, for the progress of its copy.
struct FolderCopy {
    SetupProgress* p;
    uint64_t before; // copied by the files before this one
};

DWORD CALLBACK FolderCopied(LARGE_INTEGER, LARGE_INTEGER done, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE,
    LPVOID data)
{
    const FolderCopy& copy = *static_cast<const FolderCopy*>(data);
    copy.p->done = copy.before + uint64_t(done.QuadPart);
    return copy.p->cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

// The same as ExtractIso, from a folder the player already extracted their disc image to.
bool CopyGameFolder(const std::wstring& folder, const std::wstring& target, SetupProgress& p)
{
    p.SetStatus(Tw("Checking the game..."));
    XbeFile xbe;
    std::string error;
    if (!xbe.Load(folder + L"\\default.xbe", error)) {
        p.error = Tw("This folder does not contain the game (no default.xbe).");
        p.wrongImage = true;
        return false;
    }
    game::Release release;
    if (!game::FindRelease(xbe.Md5Hex(), &release)) {
        p.error = Tw("This folder has a different version of the game. Supported: {0}.", { game::kSupportedReleases });
        p.wrongImage = true;
        return false;
    }
    LOG_INFO("Setup: %s release", game::ReleaseName(release));
    {
        const std::string name = game::ReleaseName(release);
        p.Log(L"Release: " + std::wstring(name.begin(), name.end()));
    }
    // Listed before anything is written, so a target inside the folder is not copied into itself.
    std::vector<IsoFile> files;
    if (!ListFolder(folder, L"", files)) {
        p.error = Tw("Could not read {0}", { folder });
        return false;
    }
    uint64_t total = 0;
    for (const IsoFile& f : files)
        total += f.size;
    p.done = 0;
    p.total = total;
    CreateDirectoryW(target.c_str(), nullptr);
    uint64_t before = 0;
    for (const IsoFile& f : files) {
        if (p.cancel)
            return false;
        const std::wstring out = target + L"\\" + f.path;
        if (f.directory) {
            CreateDirectoryW(out.c_str(), nullptr);
            continue;
        }
        p.SetStatus(Tw("Copying game files...") + L"\n" + f.path);
        LogFile(p, f.path, f.size);
        FolderCopy copy = { &p, before };
        if (!CopyFileExW((folder + L"\\" + f.path).c_str(), out.c_str(), &FolderCopied, &copy, nullptr, 0)) {
            if (!p.cancel)
                p.error = Tw("Could not copy {0} (it may be damaged, or the drive is full).", { f.path });
            return false;
        }
        SetFileAttributesW(out.c_str(), FILE_ATTRIBUTE_NORMAL); // files copied from a disc are read-only
        before += f.size;
        p.done = before;
    }
    return !p.cancel;
}

// --- Shortcuts ----------------------------------------------------------------------------------

const wchar_t* kShortcutName = L"\\Star Wars Episode III - Revenge of the Sith.lnk";

std::wstring ShortcutPath(REFKNOWNFOLDERID folder)
{
    PWSTR base = nullptr;
    if (FAILED(SHGetKnownFolderPath(folder, 0, nullptr, &base)))
        return {};
    const std::wstring link = std::wstring(base) + kShortcutName;
    CoTaskMemFree(base);
    return link;
}

void CreateShortcut(REFKNOWNFOLDERID folder, const std::wstring& exe, const std::wstring& dir, const std::wstring& icon)
{
    const std::wstring link = ShortcutPath(folder);
    IShellLinkW* sl = nullptr;
    if (link.empty() || FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl))))
        return;
    sl->SetPath(exe.c_str());
    sl->SetWorkingDirectory(dir.c_str());
    sl->SetDescription(kTitle);
    if (Exists(icon))
        sl->SetIconLocation(icon.c_str(), 0);
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) {
        pf->Save(link.c_str(), TRUE);
        pf->Release();
    }
    sl->Release();
}

// Deletes the shortcut in `folder` if it starts this copy of the game (another copy's is left alone).
void RemoveShortcut(REFKNOWNFOLDERID folder, const std::wstring& exe)
{
    const std::wstring link = ShortcutPath(folder);
    IShellLinkW* sl = nullptr;
    if (link.empty() || !Exists(link) ||
        FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl))))
        return;
    IPersistFile* pf = nullptr;
    bool ours = false;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) {
        wchar_t target[MAX_PATH] = {};
        if (SUCCEEDED(pf->Load(link.c_str(), STGM_READ)) && SUCCEEDED(sl->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)))
            ours = _wcsicmp(target, exe.c_str()) == 0;
        pf->Release();
    }
    sl->Release();
    if (ours)
        DeleteFileW(link.c_str());
}

std::wstring ExePath()
{
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return exe;
}

// Copies the game files from `image` (a disc image, an archive containing one, or the folder one was extracted
// to) into `gameData`, through GameData.partial so that a setup cut short never looks finished. Sets p.ok, or
// p.error.
void InstallFiles(const std::wstring& exeDir, const std::wstring& gameData, const std::wstring& image, SetupProgress& p)
{
    const std::wstring partial = gameData + L".partial", unpackDir = exeDir + L"\\cache\\setup";
    DeleteTree(partial);
    const DWORD attributes = GetFileAttributesW(image.c_str());
    const bool folder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
    std::wstring iso = image;
    if (!folder && !EndsWith(image, L".iso") && !EndsWith(image, L".xiso")) {
        CreateDirectoryW((exeDir + L"\\cache").c_str(), nullptr);
        iso = UnpackArchive(image, unpackDir, p);
        if (iso.empty())
            return;
    }
    if (folder ? !CopyGameFolder(image, partial, p) : !ExtractIso(iso, partial, p))
        return;
    p.SetStatus(Tw("Checking the game files..."));
    XbeFile xbe;
    std::string error;
    if (!xbe.Load(partial + L"\\default.xbe", error)) {
        p.error = Tw("The disc image does not contain the game (no default.xbe).");
        p.wrongImage = true;
        return;
    }
    game::Release release;
    if (!game::FindRelease(xbe.Md5Hex(), &release)) {
        p.error = Tw("This disc image is a different version of the game. Supported: {0}.", { game::kSupportedReleases });
        p.wrongImage = true;
        return;
    }
    p.ok = MoveFileExW(partial.c_str(), gameData.c_str(), 0) != 0;
    if (!p.ok)
        p.error = Tw("Could not create {0}", { gameData });
}

// The game's own icon (swrots.ico, for the window and the shortcuts), from its executable.
void WriteGameIcon(const std::wstring& exeDir, const std::wstring& gameData)
{
    XbeFile xbe;
    std::string error;
    if (xbe.Load(gameData + L"\\default.xbe", error))
        WriteIconFile(xbe, exeDir + L"\\swrots.ico");
}

// --- Windowless setup (--prepare) ---------------------------------------------------------------

// A line for whoever started --prepare (a launcher reads them from standard output): UTF-8.
void PrintLine(const std::wstring& line)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE)
        return;
    std::string text(size_t(WideCharToMultiByte(CP_UTF8, 0, line.c_str(), int(line.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), int(line.size()), text.data(), int(text.size()), nullptr, nullptr);
    text += "\n";
    DWORD written = 0;
    WriteFile(out, text.data(), DWORD(text.size()), &written, nullptr);
    FlushFileBuffers(out);
}

void PrintProgress(double fraction, const std::wstring& status)
{
    wchar_t number[16];
    swprintf_s(number, L"%.3f", std::clamp(fraction, 0.0, 1.0));
    // One line: the status's first line ("Copying game files..." without the file name).
    PrintLine(L"progress " + std::wstring(number) + L" " + status.substr(0, status.find(L'\n')));
}

} // namespace

void SetupProgress::SetStatus(const std::wstring& s)
{
    std::lock_guard<std::mutex> g(lock);
    status = s;
}

void SetupProgress::Log(const std::wstring& line)
{
    std::lock_guard<std::mutex> g(lock);
    log.push_back(line);
}

bool GameInstalled(const std::wstring& gameData) { return Exists(gameData + L"\\default.xbe"); }

std::wstring ChooseDiscImage(HWND owner)
{
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = owner;
    const std::wstring title = Tw("Choose your Star Wars: Episode III disc image");
    std::wstring filter = Tw("Disc images and archives (*.iso, *.xiso, *.7z, *.zip, *.rar)");
    filter.append(L"\0*.iso;*.xiso;*.7z;*.zip;*.rar\0", 31);
    filter += Tw("All files");
    filter.append(L"\0*.*\0", 6);
    ofn.lpstrTitle = title.c_str();
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? std::wstring(file) : std::wstring();
}

void InstallGame(const std::wstring& exeDir, const std::wstring& gameData, const std::wstring& image, SetupProgress& p)
{
    const std::wstring partial = gameData + L".partial", unpackDir = exeDir + L"\\cache\\setup";
    // An empty or unusable folder from an earlier attempt.
    if (Exists(gameData) && !GameInstalled(gameData) && !RemoveDirectoryW(gameData.c_str())) {
        p.error = Tw("The folder {0} exists but does not contain the game. Move or delete it, then install again.", { gameData });
        p.finished = true;
        return;
    }
    LOG_INFO("Setup: installing game files from %ls", image.c_str());
    p.Log(Tw("Installing from {0}", { image }));
    InstallFiles(exeDir, gameData, image, p);
    DeleteTree(unpackDir);
    if (p.ok) {
        // The game's own icon, for the window and the shortcuts.
        WriteGameIcon(exeDir, gameData);
        LOG_INFO("Setup: game files installed");
        p.SetStatus(Tw("The game is installed."));
        p.Log(Tw("The game is installed."));
    } else {
        DeleteTree(partial);
        LOG_WARN("Setup did not finish: %ls", p.cancel ? L"cancelled" : p.error.c_str());
        p.Log(p.cancel ? Tw("Installation cancelled.") : Tw("Installation failed: {0}", { p.error }));
    }
    p.finished = true;
}

void CreateGameShortcuts(const std::wstring& exeDir, bool startMenu, bool desktop)
{
    const std::wstring icon = exeDir + L"\\swrots.ico", exe = ExePath();
    const bool initialised = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    if (startMenu)
        CreateShortcut(FOLDERID_Programs, exe, exeDir, icon);
    if (desktop)
        CreateShortcut(FOLDERID_Desktop, exe, exeDir, icon);
    if (initialised)
        CoUninitialize();
}

void UninstallGame(const std::wstring& exeDir, const UninstallOptions& options, SetupProgress& p)
{
    struct Item {
        bool chosen;
        const char* status; // while it is removed
        std::vector<std::wstring> paths; // relative to exeDir
    };
    const Item items[] = {
        { true, N_("Removing the game files..."), { L"GameData", L"GameData.partial" } },
        { options.cache, N_("Removing the cache..."), { L"cache", L"launcher\\cache" } },
        { options.saves, N_("Removing the saved games..."), { L"saves" } },
        { options.settings, N_("Removing the settings and key bindings..."), { L"settings.ini", L"controls.ini" } },
        { options.mods, N_("Removing the mods..."), { L"mods", L"launcher\\installed" } },
        { options.logs, N_("Removing the logs, screenshots and dumps..."), { L"logs", L"screenshots", L"dump", L"flight" } },
    };
    uint64_t steps = options.shortcuts ? 1 : 0;
    for (const Item& item : items)
        steps += item.chosen ? item.paths.size() : 0;
    p.done = 0;
    p.total = steps;
    LOG_INFO("Uninstall: cache %d, shortcuts %d, saves %d, settings %d, mods %d, logs %d", options.cache,
        options.shortcuts, options.saves, options.settings, options.mods, options.logs);
    if (options.logs)
        LogClose(); // its own file is in the logs folder
    RemoveJoinLinks(); // (registered again by the next installation)
    for (const Item& item : items) {
        if (!item.chosen)
            continue;
        p.SetStatus(Tw(item.status));
        for (const std::wstring& path : item.paths) {
            const std::wstring full = exeDir + L"\\" + path;
            if (Exists(full)) {
                DeleteTree(full);
                p.Log(Tw(Exists(full) ? "Could not remove {0}" : "Removed {0}", { path }));
                if (Exists(full))
                    p.error = Tw("Some files could not be removed (they may be open in another program).");
            }
            ++p.done;
        }
    }
    if (options.shortcuts) {
        p.SetStatus(Tw("Removing the shortcuts..."));
        const std::wstring exe = ExePath();
        const bool initialised = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        RemoveShortcut(FOLDERID_Programs, exe);
        RemoveShortcut(FOLDERID_Desktop, exe);
        if (initialised)
            CoUninitialize();
        DeleteFileW((exeDir + L"\\swrots.ico").c_str());
        p.Log(Tw("Removed the shortcuts and the icon"));
        ++p.done;
    }
    RemoveDirectoryW((exeDir + L"\\launcher").c_str()); // when nothing is left in it
    p.ok = p.error.empty();
    p.SetStatus(p.ok ? Tw("The game is uninstalled.") : p.error);
    p.Log(p.ok ? Tw("The game is uninstalled.") : p.error);
    p.finished = true;
}

int PrepareGameData(const std::wstring& exeDir, const std::wstring& gameData, const std::wstring& imagePath)
{
    // A run that was stopped (a launcher ends the whole process) leaves these behind: start clean.
    const std::wstring partial = gameData + L".partial", unpackDir = exeDir + L"\\cache\\setup";
    DeleteTree(partial);
    DeleteTree(unpackDir);

    if (Exists(gameData + L"\\default.xbe")) {
        if (!Exists(exeDir + L"\\swrots.ico"))
            WriteGameIcon(exeDir, gameData);
        LOG_INFO("Setup (--prepare): the game files are already installed");
        PrintLine(L"progress 1 Already built");
        return 0;
    }
    if (imagePath.empty()) {
        PrintLine(L"The game files are not installed yet. Choose your disc image to set the game up.");
        return 1;
    }
    if (Exists(gameData) && !RemoveDirectoryW(gameData.c_str())) {
        PrintLine(L"The folder " + gameData + L" exists but does not contain the game. Move or delete it, then set the "
                  L"game up again.");
        return 1;
    }
    LOG_INFO("Setup (--prepare): installing game files from %ls", imagePath.c_str());

    SetupProgress p;
    std::thread worker([&] {
        InstallFiles(exeDir, gameData, imagePath, p);
        p.finished = true;
    });
    std::wstring last;
    ULONGLONG lastTime = 0;
    while (!p.finished) {
        Sleep(200);
        std::wstring status;
        {
            std::lock_guard<std::mutex> g(p.lock);
            status = p.status;
        }
        const uint64_t total = p.total, done = p.done;
        // A line when the step changes, and every few seconds while files are copied.
        if (status != last || GetTickCount64() - lastTime >= 2000) {
            PrintProgress(total ? 0.99 * double(done) / double(total) : 0.0, status);
            last = status;
            lastTime = GetTickCount64();
        }
    }
    worker.join();
    DeleteTree(unpackDir);
    if (!p.ok) {
        DeleteTree(partial);
        LOG_WARN("Setup (--prepare) did not finish: %ls", p.error.c_str());
        // The reason last, in words the player can act on.
        PrintLine(p.wrongImage ? L"wrong-input game " + p.error : L"Setup could not finish. " + p.error);
        return 1;
    }
    WriteGameIcon(exeDir, gameData);
    LOG_INFO("Setup (--prepare): game files installed");
    PrintLine(L"progress 1 Game files installed");
    return 0;
}

} // namespace swrots
