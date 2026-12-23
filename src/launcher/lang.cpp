#include "launcher/lang.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string_view>
#include <unordered_map>

#include "core/log.h"
#include "launcher/net.h"

namespace swrots::launcher {

namespace {

constexpr int kCount = int(Language::Count);
const char* const kNames[kCount] = { "English", "Fran\xC3\xA7" "ais", "Italiano", "Deutsch", "Espa\xC3\xB1ol" };
const char* const kKeys[kCount] = { "English", "French", "Italian", "German", "Spanish" };

std::atomic<int> g_Language = 0;

using Table = std::unordered_map<std::string_view, const char*>;

// Every language's table, built on first use and never changed afterwards (worker threads read them).
const Table& TableOf(int language)
{
    static const struct Tables {
        Table of[kCount];
        Tables()
        {
            const struct {
                const Translation* list;
                size_t count;
            } lists[kCount] = { { nullptr, 0 }, { kFrench, kFrenchCount }, { kItalian, kItalianCount },
                { kGerman, kGermanCount }, { kSpanish, kSpanishCount } };
            for (int i = 1; i < kCount; ++i)
                for (size_t n = 0; n < lists[i].count; ++n)
                    if (lists[i].list[n].text && *lists[i].list[n].text)
                        of[i].emplace(lists[i].list[n].english, lists[i].list[n].text);
        }
    } tables;
    return tables.of[language];
}

template <typename Text>
Text Filled(Text text, std::initializer_list<Text> args)
{
    using Char = typename Text::value_type;
    Text out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == Char('{') && i + 2 < text.size() && text[i + 2] == Char('}') && text[i + 1] >= Char('0') &&
            size_t(text[i + 1] - Char('0')) < args.size()) {
            out += *(args.begin() + size_t(text[i + 1] - Char('0')));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

} // namespace

const char* LanguageName(Language language) { return kNames[int(language)]; }
const char* LanguageKey(Language language) { return kKeys[int(language)]; }

Language SystemLanguage()
{
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_FRENCH: return Language::French;
    case LANG_ITALIAN: return Language::Italian;
    case LANG_GERMAN: return Language::German;
    case LANG_SPANISH: return Language::Spanish;
    default: return Language::English;
    }
}

void LoadLanguage(const std::wstring& ini)
{
    wchar_t value[32] = {};
    GetPrivateProfileStringW(L"Launcher", L"Language", L"", value, 32, ini.c_str());
    Language language = SystemLanguage();
    const std::string named = Utf8(value);
    for (int i = 0; i < kCount; ++i)
        if (_stricmp(named.c_str(), kKeys[i]) == 0)
            language = Language(i);
    SetLanguage(language);
    LOG_INFO("Launcher: language %s%s", kKeys[int(language)], named.empty() ? " (the system's)" : "");
}

void SetLanguage(Language language, const std::wstring* ini)
{
    g_Language = int(language);
    if (ini)
        WritePrivateProfileStringW(L"Launcher", L"Language", Wide(kKeys[int(language)]).c_str(), ini->c_str());
}

Language CurrentLanguage() { return Language(g_Language.load()); }

const char* T(const char* english)
{
    const int language = g_Language;
    if (language == 0)
        return english;
    const Table& table = TableOf(language);
    const auto found = table.find(english);
    return found == table.end() ? english : found->second;
}

std::string Tf(const char* english, std::initializer_list<std::string> args) { return Filled(std::string(T(english)), args); }

std::string NumberText(double value, int decimals)
{
    char text[32];
    snprintf(text, sizeof text, "%.*f", decimals, value);
    std::string number = text;
    const size_t mark = number.find('.');
    if (mark != std::string::npos)
        number.replace(mark, 1, T(".")); // the decimal mark
    return number;
}

std::wstring Tw(const char* english) { return Wide(T(english)); }

std::wstring Tw(const char* english, std::initializer_list<std::wstring> args) { return Filled(Wide(T(english)), args); }

std::string Label(const char* english, const char* id) { return std::string(T(english)) + "###" + id; }

} // namespace swrots::launcher
