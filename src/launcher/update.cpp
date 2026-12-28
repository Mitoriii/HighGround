#include "launcher/update.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <thread>
#include <vector>

#include "core/log.h"
#include "launcher/json.h"
#include "launcher/net.h"
#include "version.h"

namespace swrots::launcher {

namespace {

const wchar_t* const kLatestRelease = L"https://api.github.com/repos/Mitoriii/HighGround/releases/latest";
constexpr ULONGLONG kAskAgainMs = 60 * 60 * 1000; // an answer is kept that long
constexpr ULONGLONG kRetryMs = 60 * 1000;         // no answer: asked again after that

std::atomic<Update> g_State = Update::NotAsked;
std::atomic<ULONGLONG> g_AnsweredAt = 0;

// "v1.2.3" or "1.2-4-gabcdef" as numbers; false for a build without a release tag (a bare commit).
bool VersionNumbers(const char* text, int numbers[3])
{
    if (*text == 'v' || *text == 'V')
        ++text;
    numbers[0] = numbers[1] = numbers[2] = 0;
    int count = 0;
    while (count < 3 && *text >= '0' && *text <= '9') {
        char* end = nullptr;
        numbers[count++] = int(std::strtol(text, &end, 10));
        text = end;
        if (count < 3 && *text == '.' && text[1] >= '0' && text[1] <= '9')
            ++text;
        else
            break;
    }
    return count >= 2 && (*text == 0 || *text == '-' || *text == '+');
}

Update Compare(const std::string& tag)
{
    int latest[3] = {}, mine[3] = {};
    if (!VersionNumbers(tag.c_str(), latest) || !VersionNumbers(SWROTS_VERSION, mine))
        return Update::Other;
    return std::lexicographical_compare(mine, mine + 3, latest, latest + 3) ? Update::Newer : Update::Same;
}

} // namespace

Update AskLatestRelease(std::string& tag, Transfer* transfer)
{
    tag.clear();
    std::vector<uint8_t> body;
    std::wstring error;
    Update result = Update::Failed;
    if (Download(kLatestRelease, body, 1 << 20, transfer, error)) {
        Json json;
        std::string problem;
        if (ParseJson(std::string(body.begin(), body.end()), json, problem))
            tag = json.Text("tag_name");
        // Only what a tag is made of is shown.
        const bool plain = !tag.empty() && tag.size() <= 40 &&
            tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_+") == std::string::npos;
        if (plain)
            result = Compare(tag);
        else
            tag.clear();
    } else if (transfer->status == 404) {
        result = Update::None; // the project has no release yet
    }
    LOG_INFO("Update check: this is %s, the latest release is %s", SWROTS_VERSION, tag.empty() ? "unknown" : tag.c_str());
    return result;
}

void WantLatestRelease()
{
    Update state = g_State;
    if (state == Update::Asking)
        return;
    const ULONGLONG since = GetTickCount64() - g_AnsweredAt;
    if (state != Update::NotAsked && since < (state == Update::Failed ? kRetryMs : kAskAgainMs))
        return;
    char test[32] = "";
    if (GetEnvironmentVariableA("SWROTS_ONLINE_LATEST", test, sizeof(test))) { // tests: this version as the latest
        g_AnsweredAt = GetTickCount64();
        g_State = Compare(test);
        return;
    }
    g_State = Update::Asking;
    std::thread([] {
        std::string tag;
        Transfer transfer;
        const Update result = AskLatestRelease(tag, &transfer);
        g_AnsweredAt = GetTickCount64();
        g_State = result;
    }).detach();
}

Update LatestReleaseState()
{
    return g_State;
}

} // namespace swrots::launcher
