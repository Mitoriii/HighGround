#pragma once
// The languages of the port's own texts in the game (online play's screens, popups and notices). Such a text is
// written in English in the code and passed through T(); a language is a list of "English text -> its text" pairs
// (lang_*.cpp), as the launcher's (launcher/lang.h). The language is the one the game is told the console uses
// (ConsoleLanguage: [Game] Language in settings.ini, or the disc's), so these texts go with the game's own menus.
// A text a language does not have, and a language without a list (German), are shown in English.
//
// The game's fonts have capitals only, accented ones included (A to Y with every accent of these languages, the
// Spanish opening marks), and draw small letters as capitals; they have no curly quotes, no guillemets and no
// ligatures (OE): write ' and ".

#include <cstddef>
#include <initializer_list>
#include <string>

namespace swrots::game {

struct Translation {
    const char* english;
    const char* text;
};

// `english` in the game's language, as UTF-8. The pointer stays valid for good.
const char* T(const char* english);
// T(), with {0}, {1}... replaced by `args`.
std::string Tf(const char* english, std::initializer_list<std::string> args);
// T() as UTF-16, for the menus' texts (SetMenuText).
std::wstring Tw(const char* english);
// Marks a text that is translated where it is shown (a list's entries), so tools/check_translations.py finds it.
#define N_(text) text

// UTF-8 to UTF-16.
std::wstring WideText(const std::string& utf8);

// lang_*.cpp
extern const Translation kFrench[];
extern const size_t kFrenchCount;
extern const Translation kItalian[];
extern const size_t kItalianCount;
extern const Translation kSpanish[];
extern const size_t kSpanishCount;

} // namespace swrots::game
