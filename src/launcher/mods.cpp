#include "launcher/mods.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <thread>

#include "core/log.h"
#include "launcher/json.h"
#include "launcher/net.h"

namespace swrots::launcher {

const char* const kModCategories[6] = { "Gameplay", "Characters", "Maps", "Skins", "Audio", "Other" };

namespace {

constexpr uint64_t kMaxCatalogue = 4ull << 20, kMaxPicture = 4ull << 20, kMaxZip = 512ull << 20;
constexpr uint64_t kMaxInstalledBytes = 4ull << 30;
constexpr size_t kMaxFiles = 20000;

// File types a mod may not bring: programs and scripts Windows would run. A mod is game data.
const wchar_t* const kRefused[] = { L".exe", L".dll", L".bat", L".cmd", L".com", L".scr", L".pif", L".cpl", L".msi",
    L".msp", L".ps1", L".psm1", L".vbs", L".vbe", L".js", L".jse", L".wsf", L".wsh", L".hta", L".jar", L".lnk", L".url",
    L".reg", L".sys", L".drv", L".ocx" };

std::wstring g_ExeDir, g_Catalogue;

std::mutex g_Lock; // everything below, up to the worker
ModsSnapshot g_State;
std::wstring g_Activity;
std::deque<ModPicture> g_Pictures;
std::deque<std::function<void()>> g_Tasks;
bool g_Stop = false;
std::condition_variable g_Wake;
std::atomic<uint64_t> g_Revision = 1;
std::thread g_Worker;
Transfer g_Transfer;
std::atomic<bool> g_Downloading = false;

// --- Small helpers ------------------------------------------------------------------------------------------

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring Lower(std::wstring s)
{
    CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}

std::wstring Extension(const std::wstring& path)
{
    const size_t dot = path.find_last_of(L".\\/");
    return dot != std::wstring::npos && path[dot] == L'.' ? Lower(path.substr(dot)) : std::wstring();
}

std::wstring Parent(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

void MakeDirectories(const std::wstring& path)
{
    if (path.empty() || Exists(path))
        return;
    MakeDirectories(Parent(path));
    CreateDirectoryW(path.c_str(), nullptr);
}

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

struct Entry {
    std::wstring path; // relative, backslashes
    uint64_t size;
    bool link;
};

// Every file under `root` (not the directories). False when there are too many.
bool Walk(const std::wstring& root, const std::wstring& prefix, std::vector<Entry>& out)
{
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((root + L"\\" + prefix + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return true;
    bool ok = true;
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L"..")
            continue;
        const bool link = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !link)
            ok = Walk(root, prefix + name + L"\\", out);
        else
            out.push_back({ prefix + name, (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow, link });
        if (out.size() > kMaxFiles)
            ok = false;
    } while (ok && FindNextFileW(find, &data));
    FindClose(find);
    return ok;
}

void Touch() { ++g_Revision; }

void SetActivity(const std::wstring& text)
{
    std::lock_guard<std::mutex> g(g_Lock);
    g_Activity = text;
}

void Note(const std::wstring& line)
{
    LOG_INFO("Mods: %ls", line.c_str());
    std::lock_guard<std::mutex> g(g_Lock);
    g_State.log.push_back(line);
    Touch();
}

void Finish(const std::wstring& message, bool error)
{
    if (error)
        LOG_WARN("Mods: %ls", message.c_str());
    else
        LOG_INFO("Mods: %ls", message.c_str());
    std::lock_guard<std::mutex> g(g_Lock);
    g_State.message = message;
    g_State.messageIsError = error;
    g_State.log.push_back(message);
    Touch();
}

void BeginOperation()
{
    std::lock_guard<std::mutex> g(g_Lock);
    g_State.message.clear();
    g_State.log.clear();
    Touch();
}

std::wstring InstalledDir() { return g_ExeDir + L"\\launcher\\installed"; }
std::wstring CacheDir() { return g_ExeDir + L"\\launcher\\cache"; }
std::wstring ModsDir() { return g_ExeDir + L"\\mods"; }

bool ValidId(const std::string& id)
{
    if (id.size() < 2 || id.size() > 48)
        return false;
    for (size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        const bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!alnum && (i == 0 || (c != '-' && c != '_')))
            return false;
    }
    return true;
}

std::string Clip(std::string text, size_t max)
{
    if (text.size() > max) {
        text.resize(max);
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) // not through a UTF-8 character
            text.pop_back();
        if (!text.empty() && static_cast<unsigned char>(text.back()) >= 0xC0)
            text.pop_back();
    }
    return text;
}

std::string Category(const std::string& text)
{
    for (const char* name : kModCategories)
        if (_stricmp(text.c_str(), name) == 0)
            return name;
    return "Other";
}

// The fields a mod.json and a catalogue entry share.
bool ReadCommon(const Json& json, ModInfo& mod, std::wstring& error)
{
    mod.id = json.Text("id");
    mod.name = Clip(json.Text("name"), 80);
    mod.version = Clip(json.Text("version", "1.0"), 24);
    mod.author = Clip(json.Text("author", "Unknown"), 60);
    mod.description = Clip(json.Text("description"), 2000);
    mod.category = Category(json.Text("category"));
    if (!ValidId(mod.id)) {
        error = L"its \"id\" must be 2 to 48 lowercase letters, digits, '-' or '_' (found \"" + Wide(Clip(mod.id, 60)) + L"\")";
        return false;
    }
    if (mod.name.empty()) {
        error = L"it has no \"name\"";
        return false;
    }
    return true;
}

// --- Pictures -----------------------------------------------------------------------------------------------

// Decodes a .png / .jpg with Windows' codecs, scaled down to at most 640 pixels wide.
bool DecodePicture(const std::wstring& path, ModPicture& picture)
{
    IWICImagingFactory* wic = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* converter = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame))) {
        UINT w = 0, h = 0;
        frame->GetSize(&w, &h);
        if (w >= 1 && h >= 1 && w <= 8192 && h <= 8192) {
            UINT outW = w, outH = h;
            if (w > 640) {
                outW = 640;
                outH = std::max(1u, h * 640 / w);
            }
            IWICBitmapSource* source = frame;
            if (outW != w && SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(frame, outW, outH, WICBitmapInterpolationModeFant)))
                source = scaler;
            else
                outW = w, outH = h;
            if (SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
                SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                    WICBitmapPaletteTypeCustom))) {
                picture.width = int(outW);
                picture.height = int(outH);
                picture.pixels.resize(size_t(outW) * outH);
                ok = SUCCEEDED(converter->CopyPixels(nullptr, outW * 4, UINT(picture.pixels.size() * 4),
                    reinterpret_cast<BYTE*>(picture.pixels.data())));
            }
        }
    }
    for (IUnknown* object : { static_cast<IUnknown*>(converter), static_cast<IUnknown*>(scaler),
             static_cast<IUnknown*>(frame), static_cast<IUnknown*>(decoder), static_cast<IUnknown*>(wic) })
        if (object)
            object->Release();
    return ok;
}

void OfferPicture(const std::string& key, const std::wstring& path)
{
    ModPicture picture;
    picture.key = key;
    if (!DecodePicture(path, picture))
        return;
    std::lock_guard<std::mutex> g(g_Lock);
    g_Pictures.push_back(std::move(picture));
}

std::wstring PreviewIn(const std::wstring& dir)
{
    for (const wchar_t* name : { L"\\preview.png", L"\\preview.jpg", L"\\preview.jpeg" })
        if (Exists(dir + name))
            return dir + name;
    return {};
}

// --- What is installed --------------------------------------------------------------------------------------

std::vector<std::wstring> ReadLines(const std::wstring& path)
{
    std::vector<uint8_t> bytes;
    std::vector<std::wstring> lines;
    if (!ReadWholeFile(path, bytes, 8ull << 20))
        return lines;
    std::string line;
    bytes.push_back('\n');
    for (const uint8_t c : bytes) {
        if (c == '\n') {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (!line.empty())
                lines.push_back(Wide(line));
            line.clear();
        } else {
            line += char(c);
        }
    }
    return lines;
}

// A path a files.txt may name: inside mods\, nothing clever.
bool SafeRelative(const std::wstring& path)
{
    if (path.empty() || path[0] == L'\\' || path[0] == L'/' || path.find(L':') != std::wstring::npos)
        return false;
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find_first_of(L"\\/", start);
        if (end == std::wstring::npos)
            end = path.size();
        const std::wstring part = path.substr(start, end - start);
        if (part.empty() || part == L"." || part == L"..")
            return false;
        start = end + 1;
    }
    return true;
}

std::vector<ModInfo> ReadInstalled()
{
    std::vector<ModInfo> mods;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((InstalledDir() + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return mods;
    do {
        const std::wstring name = data.cFileName;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name == L"." || name == L"..")
            continue;
        const std::wstring dir = InstalledDir() + L"\\" + name;
        std::vector<uint8_t> bytes;
        Json json;
        std::string jsonError;
        std::wstring error;
        ModInfo mod;
        if (!ReadWholeFile(dir + L"\\mod.json", bytes, 1 << 20) ||
            !ParseJson(std::string(bytes.begin(), bytes.end()), json, jsonError) || !ReadCommon(json, mod, error) ||
            Wide(mod.id) != name)
            continue;
        mod.approved = json.Bool("approved");
        mod.added = json.Text("installed");
        for (const std::wstring& file : ReadLines(dir + L"\\files.txt"))
            if (SafeRelative(file))
                mod.files.push_back(file);
        mods.push_back(std::move(mod));
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(mods.begin(), mods.end(), [](const ModInfo& a, const ModInfo& b) { return _stricmp(a.name.c_str(), b.name.c_str()) < 0; });
    return mods;
}

void Rescan()
{
    std::vector<ModInfo> mods = ReadInstalled();
    std::set<std::wstring> owned;
    for (const ModInfo& mod : mods)
        for (const std::wstring& file : mod.files)
            owned.insert(Lower(file));
    std::vector<Entry> files;
    Walk(ModsDir(), L"", files);
    int loose = 0;
    for (const Entry& file : files)
        if (!owned.count(Lower(file.path)))
            ++loose;
    for (const ModInfo& mod : mods) {
        const std::wstring preview = PreviewIn(InstalledDir() + L"\\" + Wide(mod.id));
        if (!preview.empty())
            OfferPicture("installed:" + mod.id, preview);
    }
    std::lock_guard<std::mutex> g(g_Lock);
    g_State.installed = std::move(mods);
    g_State.looseFiles = loose;
    Touch();
}

// --- The catalogue ------------------------------------------------------------------------------------------

bool IsWeb(const std::wstring& source) { return _wcsnicmp(source.c_str(), L"https://", 8) == 0; }

// An address a catalogue entry gives, against the catalogue's own.
std::wstring Resolve(const std::string& value)
{
    const std::wstring text = Wide(value);
    if (text.empty() || IsWeb(text))
        return text;
    if (text.find(L':') != std::wstring::npos || text.find(L"..") != std::wstring::npos)
        return {}; // another scheme, a drive, or a way out of the catalogue's folder
    std::wstring full = g_Catalogue.substr(0, g_Catalogue.find_last_of(L"\\/") + 1) + text;
    if (!IsWeb(g_Catalogue))
        std::replace(full.begin(), full.end(), L'/', L'\\'); // a catalogue on this PC: a Windows path
    return full;
}

bool ParseCatalogue(const std::vector<uint8_t>& bytes, std::vector<ModInfo>& mods, std::wstring& error)
{
    Json json;
    std::string jsonError;
    if (!ParseJson(std::string(bytes.begin(), bytes.end()), json, jsonError)) {
        error = L"The mod list could not be read (" + Wide(jsonError) + L").";
        return false;
    }
    const Json* list = json.Find("mods");
    if (!list || list->type != Json::Type::Array) {
        error = L"The mod list could not be read (no \"mods\").";
        return false;
    }
    std::set<std::string> seen;
    for (const Json& item : list->array) {
        ModInfo mod;
        std::wstring why;
        if (!ReadCommon(item, mod, why) || !seen.insert(mod.id).second) {
            LOG_WARN("Mods: a catalogue entry was skipped (%ls)", why.empty() ? L"its id is used twice" : why.c_str());
            continue;
        }
        mod.added = Clip(item.Text("added"), 10);
        mod.download = Resolve(item.Text("download"));
        mod.image = Resolve(item.Text("image"));
        mod.sha256 = item.Text("sha256");
        std::transform(mod.sha256.begin(), mod.sha256.end(), mod.sha256.begin(), [](char c) { return char(tolower(static_cast<unsigned char>(c))); });
        mod.size = uint64_t(std::max(0.0, item.Number("size")));
        mod.featured = item.Bool("featured");
        mod.approved = true;
        if (mod.download.empty() || (IsWeb(mod.download) && (mod.sha256.size() != 64 || !AllowedUrl(mod.download)))) {
            LOG_WARN("Mods: catalogue entry %s was skipped (no usable \"download\" and \"sha256\")", mod.id.c_str());
            continue;
        }
        mods.push_back(std::move(mod));
        if (mods.size() >= 2000)
            break;
    }
    return true;
}

// A picture's file in the cache: the mod's id and a number made from the picture's address, so a new picture
// is fetched again.
std::wstring PictureCache(const ModInfo& mod)
{
    uint32_t hash = 2166136261u;
    for (const wchar_t c : mod.image)
        hash = (hash ^ uint32_t(c)) * 16777619u;
    wchar_t number[16];
    swprintf_s(number, L"-%08x", hash);
    return CacheDir() + L"\\pictures\\" + Wide(mod.id) + number + Extension(mod.image);
}

void Queue(std::function<void()> task);

void FetchPictures(const std::vector<ModInfo>& mods)
{
    MakeDirectories(CacheDir() + L"\\pictures");
    for (size_t i = 0; i < mods.size(); ++i) {
        const ModInfo& mod = mods[i];
        {
            std::unique_lock<std::mutex> lock(g_Lock);
            if (g_Stop)
                return;
            if (!g_Tasks.empty()) {
                // Something the player asked for comes first; the remaining pictures after it.
                lock.unlock();
                Queue([rest = std::vector<ModInfo>(mods.begin() + ptrdiff_t(i), mods.end())] { FetchPictures(rest); });
                return;
            }
        }
        const std::wstring extension = Extension(mod.image);
        if (mod.image.empty() || (extension != L".png" && extension != L".jpg" && extension != L".jpeg"))
            continue;
        std::wstring file = mod.image;
        if (IsWeb(mod.image)) {
            file = PictureCache(mod);
            std::wstring error;
            if (!Exists(file) && !DownloadToFile(mod.image, file, kMaxPicture, nullptr, error))
                continue;
        }
        OfferPicture("catalogue:" + mod.id, file);
        Touch();
    }
}

void RefreshCatalogue()
{
    SetActivity(L"Loading the list of mods...");
    const std::wstring saved = CacheDir() + L"\\catalogue.json";
    std::vector<uint8_t> bytes;
    std::wstring error, note;
    bool fresh;
    if (IsWeb(g_Catalogue)) {
        fresh = Download(g_Catalogue, bytes, kMaxCatalogue, nullptr, error);
        if (fresh) {
            MakeDirectories(CacheDir());
            WriteWholeFile(saved, bytes.data(), bytes.size());
        }
    } else {
        fresh = ReadWholeFile(g_Catalogue, bytes, kMaxCatalogue);
        if (!fresh)
            error = L"Could not read " + g_Catalogue;
    }
    std::vector<ModInfo> mods;
    bool loaded = fresh && ParseCatalogue(bytes, mods, error);
    if (!loaded && IsWeb(g_Catalogue) && ReadWholeFile(saved, bytes, kMaxCatalogue)) {
        std::wstring ignored;
        mods.clear();
        loaded = ParseCatalogue(bytes, mods, ignored);
        note = error + L" Showing the list saved by an earlier visit.";
    } else if (!loaded) {
        note = error;
    }
    LOG_INFO("Mods: catalogue %ls: %zu mods%ls%ls", g_Catalogue.c_str(), mods.size(), note.empty() ? L"" : L", ",
        note.c_str());
    {
        std::lock_guard<std::mutex> g(g_Lock);
        g_State.catalogue = mods;
        g_State.catalogueLoaded = loaded;
        g_State.catalogueNote = note;
        g_Activity.clear();
        Touch();
    }
    FetchPictures(mods);
}

// --- Installing and removing --------------------------------------------------------------------------------

// Deletes the files a mod brought, then the folders they leave empty, then its record.
void RemoveFiles(const ModInfo& mod)
{
    std::set<std::wstring> folders;
    for (const std::wstring& file : mod.files) {
        DeleteFileW((ModsDir() + L"\\" + file).c_str());
        for (std::wstring dir = Parent(file); !dir.empty(); dir = Parent(dir))
            folders.insert(dir);
    }
    // Longest first: a folder before the one that holds it. Only empty ones go.
    std::vector<std::wstring> ordered(folders.begin(), folders.end());
    std::sort(ordered.begin(), ordered.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    for (const std::wstring& dir : ordered)
        RemoveDirectoryW((ModsDir() + L"\\" + dir).c_str());
    DeleteTree(InstalledDir() + L"\\" + Wide(mod.id));
}

bool RunTar(const std::wstring& arguments)
{
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(system) + L"\\tar.exe\" " + arguments;
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT)
        if (g_Transfer.cancel)
            TerminateProcess(pi.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

std::string Today()
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    char text[16];
    snprintf(text, sizeof text, "%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);
    return text;
}

// Installs the mod in `zip`. `expected` is the catalogue's entry (its id must be the zip's), or null for a
// file of the player's. Returns the outcome in words; `ok` tells which kind.
std::wstring InstallZip(const std::wstring& zip, const ModInfo* expected, bool& ok)
{
    ok = false;
    if (Extension(zip) != L".zip")
        return L"A mod is a .zip file.";
    const std::wstring staging = CacheDir() + L"\\staging";
    DeleteTree(staging);
    MakeDirectories(staging);
    struct Cleanup {
        std::wstring dir;
        ~Cleanup() { DeleteTree(dir); }
    } cleanup { staging };
    Note(L"Unpacking " + zip.substr(zip.find_last_of(L"\\/") + 1));
    if (!RunTar(L"-xf \"" + zip + L"\" -C \"" + staging + L"\""))
        return g_Transfer.cancel ? L"Cancelled." : L"The .zip could not be unpacked (it may be damaged).";

    // mod.json at the top, or in the one folder the zip holds.
    std::wstring root = staging;
    if (!Exists(root + L"\\mod.json")) {
        WIN32_FIND_DATAW data;
        std::vector<std::wstring> folders;
        int others = 0;
        HANDLE find = FindFirstFileW((staging + L"\\*").c_str(), &data);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring name = data.cFileName;
                if (name == L"." || name == L"..")
                    continue;
                if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    folders.push_back(name);
                else
                    ++others;
            } while (FindNextFileW(find, &data));
            FindClose(find);
        }
        if (folders.size() == 1 && others == 0 && Exists(staging + L"\\" + folders[0] + L"\\mod.json"))
            root = staging + L"\\" + folders[0];
        else
            return L"This .zip is not a mod: it has no mod.json at its top.";
    }
    std::vector<uint8_t> bytes;
    Json json;
    std::string jsonError;
    ModInfo mod;
    std::wstring why;
    if (!ReadWholeFile(root + L"\\mod.json", bytes, 1 << 20) || !ParseJson(std::string(bytes.begin(), bytes.end()), json, jsonError))
        return L"The mod's mod.json could not be read (" + Wide(jsonError) + L").";
    if (!ReadCommon(json, mod, why))
        return L"The mod's mod.json is not valid: " + why + L".";
    if (expected && expected->id != mod.id)
        return L"The download is not the mod the list names (\"" + Wide(mod.id) + L"\" instead of \"" + Wide(expected->id) + L"\").";
    mod.approved = expected != nullptr;

    // Its files: everything but mod.json and the preview.
    std::vector<Entry> entries, files;
    if (!Walk(root, L"", entries))
        return L"The mod has too many files.";
    uint64_t total = 0;
    for (const Entry& entry : entries) {
        const std::wstring lower = Lower(entry.path);
        if (lower == L"mod.json" || lower == L"preview.png" || lower == L"preview.jpg" || lower == L"preview.jpeg")
            continue;
        if (entry.link)
            return L"The mod contains a link (" + entry.path + L"), which the launcher does not install.";
        const std::wstring extension = Extension(entry.path);
        for (const wchar_t* refused : kRefused)
            if (extension == refused)
                return L"The mod contains a program or script (" + entry.path + L"), which the launcher does not install.";
        total += entry.size;
        files.push_back(entry);
    }
    if (files.empty())
        return L"The mod has no files besides its mod.json.";
    if (total > kMaxInstalledBytes)
        return L"The mod is larger than the launcher accepts.";

    // Nothing of another mod's, or of the player's, is replaced.
    std::vector<ModInfo> installed = ReadInstalled();
    const ModInfo* previous = nullptr;
    std::set<std::wstring> own;
    for (const ModInfo& other : installed)
        if (other.id == mod.id) {
            previous = &other;
            for (const std::wstring& file : other.files)
                own.insert(Lower(file));
        }
    for (const Entry& file : files) {
        const std::wstring lower = Lower(file.path);
        if (own.count(lower) || !Exists(ModsDir() + L"\\" + file.path))
            continue;
        for (const ModInfo& other : installed)
            for (const std::wstring& theirs : other.files)
                if (Lower(theirs) == lower)
                    return L"It changes the same file as the installed mod \"" + Wide(other.name) + L"\" (" + file.path +
                           L"). Remove that mod first.";
        return L"mods\\" + file.path + L" already exists and was not installed by the launcher. Move it away first.";
    }
    if (previous) {
        Note(L"Removing version " + Wide(previous->version));
        RemoveFiles(*previous);
    }

    // Copy, remembering what was copied.
    std::wstring list;
    for (const Entry& file : files) {
        const std::wstring to = ModsDir() + L"\\" + file.path;
        MakeDirectories(Parent(to));
        if (!CopyFileW((root + L"\\" + file.path).c_str(), to.c_str(), TRUE)) {
            RemoveFiles(mod);
            return L"Could not copy " + file.path + L" (is the drive full?).";
        }
        mod.files.push_back(file.path);
        list += file.path + L"\r\n";
        Note(L"mods\\" + file.path);
    }
    const std::wstring record = InstalledDir() + L"\\" + Wide(mod.id);
    MakeDirectories(record);
    const std::string text = "{\r\n  \"id\": " + JsonQuote(mod.id) + ",\r\n  \"name\": " + JsonQuote(mod.name) +
        ",\r\n  \"version\": " + JsonQuote(mod.version) + ",\r\n  \"author\": " + JsonQuote(mod.author) +
        ",\r\n  \"description\": " + JsonQuote(mod.description) + ",\r\n  \"category\": " + JsonQuote(mod.category) +
        ",\r\n  \"installed\": " + JsonQuote(Today()) + ",\r\n  \"approved\": " + (mod.approved ? "true" : "false") + "\r\n}\r\n";
    const std::string listText = Utf8(list);
    if (!WriteWholeFile(record + L"\\mod.json", text.data(), text.size()) ||
        !WriteWholeFile(record + L"\\files.txt", listText.data(), listText.size())) {
        RemoveFiles(mod);
        return L"Could not write the mod's record in launcher\\installed.";
    }
    const std::wstring preview = PreviewIn(root);
    if (!preview.empty())
        CopyFileW(preview.c_str(), (record + L"\\preview" + Extension(preview)).c_str(), FALSE);
    ok = true;
    return Wide(mod.name) + L" " + Wide(mod.version) + (previous ? L" is updated." : L" is installed.") +
           L" It takes effect the next time the game starts.";
}

void InstallFromCatalogue(const ModInfo entry)
{
    BeginOperation();
    SetActivity(L"Downloading " + Wide(entry.name) + L"...");
    g_Transfer.done = 0;
    g_Transfer.total = entry.size;
    g_Transfer.cancel = false;
    std::wstring zip = entry.download, error;
    bool ok = true;
    if (IsWeb(entry.download)) {
        MakeDirectories(CacheDir() + L"\\downloads");
        zip = CacheDir() + L"\\downloads\\" + Wide(entry.id) + L".zip";
        Note(L"Downloading " + entry.download);
        g_Downloading = true;
        ok = DownloadToFile(entry.download, zip, kMaxZip, &g_Transfer, error);
        g_Downloading = false;
    }
    if (ok && !entry.sha256.empty()) {
        SetActivity(L"Checking " + Wide(entry.name) + L"...");
        const std::string hash = Sha256File(zip);
        if (hash != entry.sha256) {
            ok = false;
            error = hash.empty() ? L"The downloaded file could not be read."
                                 : L"The downloaded file is not the one that was approved (its SHA-256 differs). Nothing was installed.";
        } else {
            Note(L"SHA-256 matches the approved file");
        }
    }
    if (ok) {
        SetActivity(L"Installing " + Wide(entry.name) + L"...");
        error = InstallZip(zip, &entry, ok);
    }
    if (IsWeb(entry.download))
        DeleteFileW(zip.c_str());
    Rescan();
    Finish(error, !ok);
    SetActivity(L"");
}

void InstallFromFile(const std::wstring zip)
{
    BeginOperation();
    g_Transfer.cancel = false;
    SetActivity(L"Installing " + zip.substr(zip.find_last_of(L"\\/") + 1) + L"...");
    bool ok = false;
    const std::wstring outcome = InstallZip(zip, nullptr, ok);
    Rescan();
    Finish(outcome, !ok);
    SetActivity(L"");
}

void Remove(const std::string id)
{
    BeginOperation();
    for (const ModInfo& mod : ReadInstalled()) {
        if (mod.id != id)
            continue;
        SetActivity(L"Removing " + Wide(mod.name) + L"...");
        for (const std::wstring& file : mod.files)
            Note(L"Removed mods\\" + file);
        RemoveFiles(mod);
        Rescan();
        Finish(Wide(mod.name) + L" is removed.", false);
        SetActivity(L"");
        return;
    }
    Rescan();
}

void Queue(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> g(g_Lock);
        g_Tasks.push_back(std::move(task));
    }
    g_Wake.notify_one();
}

void WorkerMain()
{
    const bool initialised = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(g_Lock);
            g_Wake.wait(lock, [] { return g_Stop || !g_Tasks.empty(); });
            if (g_Stop)
                break;
            task = std::move(g_Tasks.front());
            g_Tasks.pop_front();
        }
        task();
    }
    if (initialised)
        CoUninitialize();
}

} // namespace

void ModsStart(const std::wstring& exeDir, const std::wstring& catalogue)
{
    if (g_Worker.joinable())
        return;
    g_ExeDir = exeDir;
    g_Catalogue = catalogue;
    g_Stop = false;
    g_Worker = std::thread(&WorkerMain);
    Queue(&Rescan);
}

void ModsStop()
{
    if (!g_Worker.joinable())
        return;
    {
        std::lock_guard<std::mutex> g(g_Lock);
        g_Stop = true;
        g_Tasks.clear();
    }
    g_Transfer.cancel = true;
    g_Wake.notify_one();
    g_Worker.join();
}

uint64_t ModsRevision() { return g_Revision; }

ModsSnapshot ModsRead()
{
    std::lock_guard<std::mutex> g(g_Lock);
    return g_State;
}

std::wstring ModsActivity()
{
    std::lock_guard<std::mutex> g(g_Lock);
    return g_Activity.empty() && !g_Tasks.empty() ? L"Working..." : g_Activity;
}

float ModsProgress()
{
    const uint64_t total = g_Transfer.total, done = g_Transfer.done;
    return g_Downloading && total ? float(std::min(1.0, double(done) / double(total))) : -1.0f;
}

void ModsCancel() { g_Transfer.cancel = true; }

void ModsRefreshCatalogue() { Queue(&RefreshCatalogue); }
void ModsInstall(const ModInfo& entry) { Queue([entry] { InstallFromCatalogue(entry); }); }
void ModsInstallFile(const std::wstring& zip) { Queue([zip] { InstallFromFile(zip); }); }
void ModsRemove(const std::string& id) { Queue([id] { Remove(id); }); }
void ModsRescan() { Queue(&Rescan); }

bool ModsTakePicture(ModPicture& picture)
{
    std::lock_guard<std::mutex> g(g_Lock);
    if (g_Pictures.empty())
        return false;
    picture = std::move(g_Pictures.front());
    g_Pictures.pop_front();
    return true;
}

} // namespace swrots::launcher
