#include "launcher/net.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <functional>

#include "core/log.h"
#include "launcher/lang.h"

namespace swrots::launcher {

namespace {

// Hosts a download may start from. GitHub redirects release files to its own storage hosts; WinHTTP follows
// redirects by itself and never from https to http.
const wchar_t* const kHosts[] = { L"github.com", L"api.github.com", L"raw.githubusercontent.com", L"objects.githubusercontent.com",
    L"release-assets.githubusercontent.com", L"media.githubusercontent.com" };

struct Handle {
    HINTERNET h = nullptr;
    ~Handle()
    {
        if (h)
            WinHttpCloseHandle(h);
    }
};

bool Crack(const std::wstring& url, std::wstring& host, std::wstring& path, INTERNET_PORT& port)
{
    URL_COMPONENTS parts = { sizeof(parts) };
    wchar_t hostName[256] = {}, urlPath[2048] = {}, extra[1024] = {};
    parts.lpszHostName = hostName;
    parts.dwHostNameLength = DWORD(std::size(hostName));
    parts.lpszUrlPath = urlPath;
    parts.dwUrlPathLength = DWORD(std::size(urlPath));
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = DWORD(std::size(extra));
    if (!WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
        return false;
    host = hostName;
    path = std::wstring(urlPath) + extra;
    port = parts.nPort;
    return true;
}

bool Get(const std::wstring& url, uint64_t maxBytes, Transfer* transfer, std::wstring& error,
    const std::function<bool(const uint8_t*, DWORD)>& sink)
{
    std::wstring host, path;
    INTERNET_PORT port = 0;
    if (!AllowedUrl(url) || !Crack(url, host, path, port)) {
        error = Tw("This address is not one the launcher downloads from: {0}", { url });
        return false;
    }
    Handle session, connection, request;
    session.h = WinHttpOpen(L"HighGround-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) // Windows before 8.1
        session.h = WinHttpOpen(L"HighGround-Launcher", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, 0);
    if (session.h) {
        WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000);
        connection.h = WinHttpConnect(session.h, host.c_str(), port, 0);
    }
    if (connection.h)
        request.h = WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request.h || !WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        const DWORD code = GetLastError();
        LOG_WARN("Download of %ls failed (%lu)", url.c_str(), code);
        error = Tw("Could not reach {0} (error {1}). Check your connection.", { host, std::to_wstring(code) });
        return false;
    }
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
        &status, &size, WINHTTP_NO_HEADER_INDEX);
    if (transfer)
        transfer->status = int(status);
    if (status != 200) {
        LOG_WARN("Download of %ls: HTTP %lu", url.c_str(), status);
        error = status == 404 ? Tw("Not found on the server: {0}", { url })
                              : Tw("The server answered with error {0}.", { std::to_wstring(status) });
        return false;
    }
    wchar_t length[32] = {};
    size = sizeof(length);
    if (transfer && WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length,
                        &size, WINHTTP_NO_HEADER_INDEX))
        transfer->total = _wcstoui64(length, nullptr, 10);
    std::vector<uint8_t> buffer(64 * 1024);
    uint64_t received = 0;
    for (;;) {
        if (transfer && transfer->cancel) {
            error = Tw("Cancelled.");
            return false;
        }
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buffer.data(), DWORD(buffer.size()), &read)) {
            error = Tw("The download was interrupted.");
            return false;
        }
        if (!read)
            return true;
        received += read;
        if (received > maxBytes) {
            error = Tw("The file is larger than the launcher accepts.");
            return false;
        }
        if (!sink(buffer.data(), read)) {
            error = Tw("Could not write the downloaded file (is the drive full?).");
            return false;
        }
        if (transfer)
            transfer->done = received;
    }
}

} // namespace

bool AllowedUrl(const std::wstring& url)
{
    std::wstring host, path;
    INTERNET_PORT port = 0;
    if (!Crack(url, host, path, port) || port != 443)
        return false;
    for (const wchar_t* allowed : kHosts)
        if (_wcsicmp(host.c_str(), allowed) == 0)
            return true;
    return false;
}

bool Download(const std::wstring& url, std::vector<uint8_t>& out, uint64_t maxBytes, Transfer* transfer,
    std::wstring& error)
{
    out.clear();
    return Get(url, maxBytes, transfer, error, [&](const uint8_t* data, DWORD size) {
        out.insert(out.end(), data, data + size);
        return true;
    });
}

bool DownloadToFile(const std::wstring& url, const std::wstring& path, uint64_t maxBytes, Transfer* transfer,
    std::wstring& error)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = Tw("Could not create {0}", { path });
        return false;
    }
    const bool ok = Get(url, maxBytes, transfer, error, [&](const uint8_t* data, DWORD size) {
        DWORD written = 0;
        return ::WriteFile(file, data, size, &written, nullptr) && written == size;
    });
    CloseHandle(file);
    if (!ok)
        DeleteFileW(path.c_str());
    return ok;
}

std::string Sha256File(const std::wstring& path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    std::string hex;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
        BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
        std::vector<uint8_t> buffer(1 << 20);
        DWORD read = 0;
        bool ok = true;
        while (ok && ::ReadFile(file, buffer.data(), DWORD(buffer.size()), &read, nullptr) && read)
            ok = BCryptHashData(hash, buffer.data(), read, 0) >= 0;
        uint8_t digest[32];
        if (ok && BCryptFinishHash(hash, digest, sizeof digest, 0) >= 0) {
            static const char kDigits[] = "0123456789abcdef";
            for (const uint8_t byte : digest) {
                hex += kDigits[byte >> 4];
                hex += kDigits[byte & 15];
            }
        }
    }
    if (hash)
        BCryptDestroyHash(hash);
    if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    return hex;
}

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out, uint64_t maxBytes)
{
    out.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(file, &size) && uint64_t(size.QuadPart) <= maxBytes;
    if (ok) {
        out.resize(size_t(size.QuadPart));
        DWORD read = 0;
        ok = out.empty() || (::ReadFile(file, out.data(), DWORD(out.size()), &read, nullptr) && read == out.size());
    }
    CloseHandle(file);
    return ok;
}

bool WriteWholeFile(const std::wstring& path, const void* data, size_t size)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool ok = ::WriteFile(file, data, DWORD(size), &written, nullptr) && written == size;
    CloseHandle(file);
    return ok;
}

std::string Utf8(const std::wstring& text)
{
    if (text.empty())
        return {};
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& text)
{
    if (text.empty())
        return {};
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), int(text.size()), out.data(), int(out.size()));
    return out;
}

} // namespace swrots::launcher
