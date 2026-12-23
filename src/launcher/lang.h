#pragma once
// The launcher's languages. Every text the launcher shows is written in English in the code and passed
// through T(); a language is a list of "English text -> its text" pairs (lang_*.cpp). A text a language
// does not have is shown in English.

#include <cstddef>
#include <initializer_list>
#include <string>

namespace swrots::launcher {

enum class Language { English, French, Italian, German, Spanish, Count };

struct Translation {
    const char* english;
    const char* text;
};

// A language's own name ("Français"), and the name settings.ini keeps ("French").
const char* LanguageName(Language language);
const char* LanguageKey(Language language);

// The language of Windows for this user when the launcher has it, English otherwise.
Language SystemLanguage();
// What settings.ini names ([Launcher] Language), else the system's. Makes it the current language.
void LoadLanguage(const std::wstring& ini);
// Changes the language at once; with `ini`, it is also remembered there.
void SetLanguage(Language language, const std::wstring* ini = nullptr);
Language CurrentLanguage();

// `english` in the current language. The pointer stays valid for good. Until a language is set (the game,
// the command line's --prepare), every text is English.
const char* T(const char* english);
// T(), with {0}, {1}... replaced by `args`.
std::string Tf(const char* english, std::initializer_list<std::string> args);
// A number with `decimals` decimals and the language's decimal mark ("1.8", "1,8").
std::string NumberText(double value, int decimals);
// The same as UTF-16, for the texts the installer and the mod manager build.
std::wstring Tw(const char* english);
std::wstring Tw(const char* english, std::initializer_list<std::wstring> args);
// Marks a text that is translated where it is shown (a list's entries), so the translation check finds it.
#define N_(text) text

// A widget's label that keeps its identity when the language changes: "<text>###<id>".
std::string Label(const char* english, const char* id);

// lang_*.cpp
extern const Translation kFrench[];
extern const size_t kFrenchCount;
extern const Translation kItalian[];
extern const size_t kItalianCount;
extern const Translation kGerman[];
extern const size_t kGermanCount;
extern const Translation kSpanish[];
extern const size_t kSpanishCount;

} // namespace swrots::launcher
