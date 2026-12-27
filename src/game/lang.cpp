// The languages of the port's own texts in the game (see lang.h).

#include "game/lang.h"

#include <windows.h>

#include <string_view>
#include <unordered_map>

#include "game/release.h"

namespace swrots::game {

namespace {

using Table = std::unordered_map<std::string_view, const char*>;

Table MakeTable(const Translation* list, size_t count)
{
    Table table;
    for (size_t i = 0; i < count; ++i)
        table.emplace(list[i].english, list[i].text);
    return table;
}

// The game's language's list, or null (English, or a language without one).
const Table* CurrentTable()
{
    static const Table french = MakeTable(kFrench, kFrenchCount), spanish = MakeTable(kSpanish, kSpanishCount),
                       italian = MakeTable(kItalian, kItalianCount);
    switch (ConsoleLanguage()) {
    case 4: return &french;
    case 5: return &spanish;
    case 6: return &italian;
    default: return nullptr;
    }
}

} // namespace

const char* T(const char* english)
{
    const Table* table = CurrentTable();
    if (!table)
        return english;
    const auto found = table->find(english);
    return found == table->end() ? english : found->second;
}

std::string Tf(const char* english, std::initializer_list<std::string> args)
{
    const std::string text = T(english);
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{' && i + 2 < text.size() && text[i + 2] == '}' && text[i + 1] >= '0' &&
            size_t(text[i + 1] - '0') < args.size()) {
            out += *(args.begin() + size_t(text[i + 1] - '0'));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::wstring Tw(const char* english) { return WideText(T(english)); }

std::wstring WideText(const std::string& utf8)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring out(size_t(length > 0 ? length : 0), L'\0');
    if (length > 0)
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), length);
    return out;
}

} // namespace swrots::game
