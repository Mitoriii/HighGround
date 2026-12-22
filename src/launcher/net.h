#pragma once
// The mod manager's downloads (HTTPS only, through WinHTTP) and file checks.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace swrots::launcher {

struct Transfer {
    std::atomic<uint64_t> done = 0, total = 0; // bytes; total 0 when the server does not say
    std::atomic<bool> cancel = false;
    std::atomic<int> status = 0; // the server's HTTP status, once it answered
};

// Whether `url` is one the launcher downloads from: https, on GitHub's hosts.
bool AllowedUrl(const std::wstring& url);

// Downloads `url` into memory, at most `maxBytes`. False with `error` set otherwise.
bool Download(const std::wstring& url, std::vector<uint8_t>& out, uint64_t maxBytes, Transfer* transfer,
    std::wstring& error);
// Downloads `url` into the file `path` (replaced), at most `maxBytes`.
bool DownloadToFile(const std::wstring& url, const std::wstring& path, uint64_t maxBytes, Transfer* transfer,
    std::wstring& error);

// A file's SHA-256 in lowercase hexadecimal; empty when it cannot be read.
std::string Sha256File(const std::wstring& path);

// Whole small files.
bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out, uint64_t maxBytes);
bool WriteWholeFile(const std::wstring& path, const void* data, size_t size);

// UTF-8 <-> UTF-16.
std::string Utf8(const std::wstring& text);
std::wstring Wide(const std::string& text);

} // namespace swrots::launcher
