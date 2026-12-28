#include "debug/console.h"

#include "debug/binds.h"
#include "debug/chat.h"
#include "debug/menu.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <iterator>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>

#include "core/log.h"
#include "core/window.h"
#include "core/patch.h"
#include "core/window.h"
#include "d3d/recorder.h"
#include "debug/charmenu.h"
#include "debug/menu.h"
#include "game/achievements.h"
#include "game/freecam.h"
#include "game/game.h"
#include "core/settings.h"
#include "game/characters.h"
#include "game/custommaps.h"
#include "game/devmap.h"
#include "game/release.h"
#include "game/session.h"
#include "game/versus.h"
#include "input/controls.h"
#include "kernel/kernel.h"
#include "net/rollback.h"
#include "game/menus.h"
#include "game/onlinemenu.h"
#include "net/duelstate.h"
#include "net/props.h"
#include "net/session.h"

namespace swrots::debug {

namespace {

constexpr size_t kMaxLines = 4000;
// spawn: how many characters at a time, and how far apart (one is about 70 tall)
constexpr int kMaxSpawnCount = 10;
constexpr float kSpawnSpacing = 60.0f;
// give health <amount>: a clone or droid has 50, a Jedi 1000
constexpr int kLeastMaxHealth = 100, kMostMaxHealth = 1000;

// A command's switch, `<command> [1|0]`: 1 or 0, or none to flip what it is now. False for anything else.
bool ReadSwitch(const std::vector<std::string>& words, bool now, bool& on)
{
    if (words.size() == 1)
        on = !now;
    else if (words.size() == 2 && (words[1] == "1" || words[1] == "0"))
        on = words[1] == "1";
    else
        return false;
    return true;
}

// The custom maps' ids, for the console's help ("none" without any).
std::string CustomMapList()
{
    std::string text;
    for (const game::CustomMap& m : game::CustomMaps())
        text += (text.empty() ? "" : ", ") + m.id;
    return text.empty() ? "none" : text;
}

std::mutex g_Lock;
std::deque<ConsoleLine> g_Lines;
size_t g_Dropped = 0; // lines removed from the front, so indexes stay stable
struct Queued {
    std::string line;
    bool typed; // from the console's input: "/" and the cheats apply
};
std::vector<Queued> g_Queue;
std::atomic<bool> g_Cheats = false;
bool g_Echo = true; // game thread: a command prints its own "> line" (a typed one was echoed already)
bool g_Cleared = false;

void AddLines(LineKind kind, const char* text)
{
    // One log line per text line.
    std::lock_guard<std::mutex> lock(g_Lock);
    const char* p = text;
    while (true) {
        const char* end = p + strcspn(p, "\r\n");
        if (end != p || *end == '\0')
            g_Lines.push_back({ kind, std::string(p, end) });
        if (*end == '\0')
            break;
        p = end + 1;
        if (*p == '\0')
            break;
    }
    while (g_Lines.size() > kMaxLines) {
        g_Lines.pop_front();
        ++g_Dropped;
    }
}

void Print(LineKind kind, const char* format, ...)
{
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    AddLines(kind, text);
    if (kind == LineKind::Error)
        LOG_WARN("Console: %s", text); // the log has what the console showed, for reports
    else
        LOG_INFO("Console: %s", text);
}

// --- The engine's print slots (empty stubs in the Xbox build) ------------------------------------

// The engine prints either engine strings (TString: a pointer to the characters)
// or plain C strings; tell them apart by whether the first bytes read as text.
const char* TextOf(const void* arg)
{
    if (!arg)
        return nullptr;
    __try {
        auto* s = static_cast<const unsigned char*>(arg);
        bool text = true;
        for (int i = 0; i < 4 && s[i]; ++i)
            text &= (s[i] >= 0x20 && s[i] < 0x7F) || s[i] == '\t' || s[i] == '\n' || s[i] == '\r';
        if (text)
            return static_cast<const char*>(arg);
        const char* deref = *static_cast<const char* const*>(arg);
        volatile char probe = deref ? deref[0] : 0;
        (void)probe;
        return deref;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void EnginePrint(const void* text)
{
    const char* s = TextOf(text);
    if (!s)
        return;
    const size_t n = strlen(s);
    constexpr char kInvalid[] = ": invalid command";
    const bool error = n >= sizeof(kInvalid) - 1 && strcmp(s + n - (sizeof(kInvalid) - 1), kInvalid) == 0;
    AddLines(error ? LineKind::Error : LineKind::Output, s);
}

void __fastcall ConsolePrint(void* self, void* edx, const void* text)
{
    (void)self;
    (void)edx;
    EnginePrint(text);
}

// --- Engine objects -----------------------------------------------------------------------------

template <typename Fn> Fn Slot(const void* object, uint32_t offset)
{
    return reinterpret_cast<Fn>((*reinterpret_cast<void* const* const*>(object))[offset / 4]);
}

// The engine's console object; also registers it as the global console the commands use.
uint8_t* Console()
{
    auto* holder = *reinterpret_cast<uint8_t**>(uintptr_t(game::kLaunchSettingsHolder));
    auto* console = holder ? *reinterpret_cast<uint8_t**>(holder + game::kConsoleInHolder) : nullptr;
    if (!console || *reinterpret_cast<uint32_t*>(console) != game::kConsoleVtable)
        return nullptr;
    auto** global = reinterpret_cast<uint8_t**>(uintptr_t(game::kConsole));
    if (*global != console) {
        *global = console;
        LOG_INFO("Console %p registered as the global console", console);
    }
    return console;
}

struct Entry {
    std::string name;
    uint8_t* value;
};

// The entries of one of the console's hash tables (registry or commands), sorted by name.
std::vector<Entry> TableEntries(uint8_t* owner)
{
    std::vector<Entry> entries;
    const uint32_t count = *reinterpret_cast<uint32_t*>(owner + 8);
    if (count == 0 || count > 1024)
        return entries;
    auto** buckets = reinterpret_cast<uint8_t**>(owner + game::kHashBuckets);
    for (uint32_t b = 0; b < count; ++b)
        for (uint8_t* node = buckets[b]; node; node = *reinterpret_cast<uint8_t**>(node + 8))
            if (const char* name = *reinterpret_cast<const char**>(node + 4))
                entries.push_back({ name, *reinterpret_cast<uint8_t**>(node) });
    std::sort(entries.begin(), entries.end(),
        [](const Entry& a, const Entry& b) { return _stricmp(a.name.c_str(), b.name.c_str()) < 0; });
    return entries;
}

uint8_t* FindVariable(uint8_t* registry, const char* name)
{
    return Slot<uint8_t*(__fastcall*)(void*, void*, const char*)>(registry, game::kRegistryFindSlot)(registry, nullptr, name);
}

// Variables can point at fields of game objects that are gone (e.g. between levels); reading
// them is guarded, like the console's own display would not be.
bool SafeType(uint8_t* var, char* out, size_t size)
{
    __try {
        const char* type = Slot<const char*(__fastcall*)(void*, void*)>(var, 0x08)(var, nullptr);
        strncpy_s(out, size, type ? type : "?", _TRUNCATE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The value as the engine formats it (Get into an engine string).
bool SafeValue(uint8_t* var, char* out, size_t size)
{
    __try {
        uint32_t text = 0; // TString: one pointer
        reinterpret_cast<void(__fastcall*)(void*, void*)>(uintptr_t(game::kTStringCtor))(&text, nullptr);
        Slot<void(__fastcall*)(void*, void*, void*)>(var, 0x00)(var, nullptr, &text);
        strncpy_s(out, size, text ? reinterpret_cast<const char*>(uintptr_t(text)) : "", _TRUNCATE);
        reinterpret_cast<void(__fastcall*)(void*, void*)>(uintptr_t(game::kTStringDtor))(&text, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string VariableType(uint8_t* var)
{
    char text[64];
    return SafeType(var, text, sizeof(text)) ? text : "?";
}

std::string VariableValue(uint8_t* var)
{
    char text[512];
    return SafeValue(var, text, sizeof(text)) ? text : "(unreadable)";
}

void SetVariable(uint8_t* registry, const char* name, const char* value)
{
    Slot<void(__fastcall*)(void*, void*, const char*, const char*, int)>(registry, game::kRegistrySetSlot)(
        registry, nullptr, name, value, 1);
}

// --- Port-side commands ---------------------------------------------------------------------------
// The Xbox build's help, listvars and set do nothing (their table walks and the registry's set are
// stubs); these do the same through the parts that work.

std::vector<std::string> Words(const std::string& line)
{
    std::vector<std::string> words;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && isspace(static_cast<unsigned char>(line[i])))
            ++i;
        size_t start = i;
        while (i < line.size() && !isspace(static_cast<unsigned char>(line[i])))
            ++i;
        if (i > start)
            words.push_back(line.substr(start, i - start));
    }
    return words;
}

bool Contains(const std::string& text, const std::string& part)
{
    auto it = std::search(text.begin(), text.end(), part.begin(), part.end(),
        [](char a, char b) { return tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(b)); });
    return it != text.end();
}

void Help(uint8_t* console)
{
    Print(LineKind::Port, "Always available:");
    Print(LineKind::Output, "  /help                    this list");
    Print(LineKind::Output, "  /clear                   empties the console");
    Print(LineKind::Output, "  /screenshot [name]       saves the game's picture (without the console) to screenshots");
    Print(LineKind::Output, "  /cg_draw2D [<0-1>]       the HUD: 0 hides it, 1 shows it, between the two it is see-through");
    Print(LineKind::Output, "  /cg_drawFPS [1|0]        the frames per second");
    Print(LineKind::Output, "  /cg_drawDebug [1|0]      the engine's debug displays: frame rate, memory");
    Print(LineKind::Output, "  /cg_drawPing [1|0]       online: the ping in milliseconds");
    Print(LineKind::Output, "  /cg_lagometer [1|0]      online: a graph of how good the connection is");
    Print(LineKind::Output, "  /cg_drawTimer [1|0]      the mission's time, without the pauses");
    Print(LineKind::Output, "  /cg_fov [<50-120>]       how wide the view is: 80 is the game's own, more shows more");
    Print(LineKind::Output, "  /cg_thirdPersonRange [<40-200>]  how far the camera stands: 80 is the game's own, more is farther");
    Print(LineKind::Output, "  /bind [<key> [<command>]]  a key that runs a command, e.g. /bind F6 say Hello; /bindlist, /unbind <key|all>");
    Print(LineKind::Output, "  /exec <file>             runs the commands of <file>.cfg, next to swrots.exe (autoexec.cfg: at every start)");
    Print(LineKind::Output, "  /condump [<file>]        saves the console's text to logs\\<file>.txt");
    Print(LineKind::Output, "  /reconnect               online: joins the last room again, from the main menu");
    Print(LineKind::Output, "  /connect <room code>     online: joins that room, from the main menu");
    Print(LineKind::Output, "  /disconnect              online: leaves the room or the match");
    Print(LineKind::Output, "  /say <message>           online: a chat message to the other player (or the Chat key)");
    Print(LineKind::Output, "  /quit                    closes the game");
    Print(LineKind::Port, "Cheats (%s):", CheatsEnabled() ? "on" : "off");
    Print(LineKind::Output, "  /god                     you take no damage (again: back to normal)");
    Print(LineKind::Output, "  /give <health|force|all> fills your health, your Force, or both");
    Print(LineKind::Output, "  /give health <100-1000>  your maximum health, filled (until the mission restarts)");
    Print(LineKind::Output, "  /notarget [1|0]          the other characters stop acting");
    Print(LineKind::Output, "  /infiniteforce [1|0]     your Force stays full");
    Print(LineKind::Output, "  /kill                    your character falls at once");
    Print(LineKind::Output, "  /setforceall <0-3>       your Force powers' level");
    Print(LineKind::Output, "  /setsaberoffense <0-3>   your combat moves' level");
    Print(LineKind::Output, "  /sabercolor <red|green|blue|purple|<r> <g> <b>|off>  your saber's colour");
    Print(LineKind::Output, "  /scale [<size>] [spawned]  your size (or the last spawned character's), 1 being its own");
    Print(LineKind::Output, "  /npc spawn <class> [<count>] [default|ally|neutral|enemy|riot] [costume <costume>] [skin <set>]");
    Print(LineKind::Output, "                           [mesh <mesh>] [scale <size>]: characters in front of you (1 to %d;", kMaxSpawnCount);
    Print(LineKind::Output, "                           default: the side its class has in the game)");
    Print(LineKind::Output, "  /npc kill all            every other character of the level falls");
    Print(LineKind::Output, "  /npc remove              removes the characters you spawned");
    Print(LineKind::Output, "  /npc list                every character of the level");
    Print(LineKind::Output, "  /playermodel [<class>|- [<costume>] [skin <set>] [mesh <mesh>|off]|off]");
    Print(LineKind::Output, "                           play as a character, costume or mesh (- = the level's own class)");
    Print(LineKind::Output, "  /variants <class>        a character class's costumes");
    Print(LineKind::Output, "  /meshes [text]           the character meshes on the disc (those containing text)");
    Print(LineKind::Output, "  /duelist [<slot> <class>]  versus select slots, or put a class in one");
    Print(LineKind::Output, "  /versus <class> <class> [map <map>] [rounds <n>]  a Versus duel (you, the computer)");
    Print(LineKind::Output, "  /devmap [<map>]          the developer map: an empty, lit, flat floor to test anything,");
    Print(LineKind::Output, "                           or a custom map on it (mods/maps; now: %s)", CustomMapList().c_str());
    Print(LineKind::Output, "  /map <map>               a mission or an arena of the game, or a custom map; /dir maps lists them");
    Print(LineKind::Output, "  /map_restart             restarts the mission");
    Print(LineKind::Output, "  /timescale [<speed>]     the game's speed: 1 normal, 0.5 half");
    Print(LineKind::Output, "  /thereisnospoon          slow motion for a few seconds");
    Print(LineKind::Output, "  /g_spskill [<0-3>]       the difficulty");
    Print(LineKind::Output, "  /debugdisplays [1|0]     the engine's debug displays (frame profiler, memory)");
    Print(LineKind::Output, "  /viewpos                 who you are, where, and your health and Force");
    Print(LineKind::Output, "  /meminfo                 the memory the game uses");
    Print(LineKind::Output, "  /freecam [1|0]           free camera: fly the view, the player stands still");
    Print(LineKind::Output, "  /unlockprofile           unlocks everything in the signed-in profile (it is saved with it)");
    Print(LineKind::Output, "  /cvarlist [text]         the game's variables, or those whose name contains text");
    Print(LineKind::Output, "  /set <variable> <value>, /get <variable>, /toggle <variable>");
    Print(LineKind::Output, "  /autorestart [1|0]       whether /playermodel applies at once (live, or by restarting)");
    Print(LineKind::Output, "  /peek, /team, /findrefs   research");
    Print(LineKind::Output, "  /online, /synctest, /nettest, /duelrec, /duelsnap, /duelplay, /objects, /press   online play, tests");
    if (!console) {
        Print(LineKind::Port, "The game's own commands are listed once its menus are up.");
        return;
    }
    Print(LineKind::Port, "Game commands:");
    std::string line = " ";
    for (const Entry& e : TableEntries(console + game::kConsoleCommands)) {
        if (line.size() + e.name.size() > 90) {
            Print(LineKind::Output, "%s", line.c_str());
            line = " ";
        }
        line += " " + e.name;
    }
    Print(LineKind::Output, "%s", line.c_str());
}

void ListVars(uint8_t* console, const std::string& filter)
{
    int shown = 0;
    for (const Entry& e : TableEntries(console + game::kConsoleRegistry)) {
        if (!filter.empty() && !Contains(e.name, filter))
            continue;
        Print(LineKind::Output, "%-28s [%s] %s", e.name.c_str(), VariableType(e.value).c_str(),
            VariableValue(e.value).c_str());
        ++shown;
    }
    Print(LineKind::Port, "%d variable(s)", shown);
}

void Get(uint8_t* registry, const std::string& name)
{
    uint8_t* var = FindVariable(registry, name.c_str());
    if (!var) {
        Print(LineKind::Error, "%s: unknown variable", name.c_str());
        return;
    }
    Print(LineKind::Output, "%s [%s] %s", name.c_str(), VariableType(var).c_str(), VariableValue(var).c_str());
}

void Set(uint8_t* registry, const std::string& name, const std::string& value)
{
    uint8_t* var = FindVariable(registry, name.c_str());
    if (!var) {
        Print(LineKind::Error, "%s: unknown variable", name.c_str());
        return;
    }
    SetVariable(registry, name.c_str(), value.c_str());
    Print(LineKind::Output, "%s = %s", name.c_str(), VariableValue(var).c_str());
}

void Toggle(uint8_t* registry, const std::string& name)
{
    uint8_t* var = FindVariable(registry, name.c_str());
    if (!var || VariableType(var) != "boolean") {
        Print(LineKind::Error, "%s: not an on/off variable", name.c_str());
        return;
    }
    Set(registry, name, VariableValue(var) == "true" ? "false" : "true");
}

void Duelist(const std::vector<std::string>& words)
{
    if (words.size() == 3) {
        int slot = atoi(words[1].c_str());
        if (slot < 0 || slot >= game::kDuelistCount) {
            Print(LineKind::Error, "slot must be 0-%d", game::kDuelistCount - 1);
            return;
        }
        if (!game::SetDuelist(slot, words[2].c_str())) {
            Print(LineKind::Error, "%s: not a class the game knows", words[2].c_str());
            return;
        }
    } else if (words.size() != 1) {
        Print(LineKind::Error, "duelist [<slot> <class>]");
        return;
    }
    for (int i = 0; i < game::kDuelistCount; ++i)
        Print(LineKind::Output, "  %d  %s", i, game::Duelist(i));
}

void ShowPlayer()
{
    const char* current = game::PlayerClass();
    const std::string variant = game::PlayerVariantChoice(), mesh = game::PlayerMesh(), skin = game::PlayerSkin();
    if (!current && variant.empty() && mesh.empty()) {
        Print(LineKind::Output, "  player: each level's own");
        return;
    }
    Print(LineKind::Output, "  player: %s%s%s%s%s%s%s", current ? current : "the level's own class",
        variant.empty() ? "" : ", costume ", variant.c_str(), skin.empty() ? "" : ", texture set ", skin.c_str(),
        mesh.empty() ? "" : ", mesh ", mesh.c_str());
}

void Restart()
{
    if (!game::PlayerInLevel()) {
        Print(LineKind::Error, "no mission is running");
        return;
    }
    Print(LineKind::Output, "  restarting the mission...");
    kernel::RestartMission();
}

// After a change of character: the mission restarts with it, or it waits for the next level start.
// After a change of character: during a mission it happens at once, the new character taking the old
// one's place; when that cannot be done, the mission restarts with it (or, with autorestart 0, it waits
// for the next level start).
void PlayerChanged()
{
    ShowPlayer();
    if (game::PlayerInLevel() && !game::PlayerObject()) {
        // A level without a story player (Versus creates its fighters its own way): nothing to change
        // or restart into.
        Print(LineKind::Output, "  (from the next story level: not in Versus)");
        return;
    }
    if (game::PlayerIsAsChosen()) {
        Print(LineKind::Output, "  you are playing it already");
        return;
    }
    std::string error;
    if (game::PlayerInLevel() && game::RestartOnChange() && game::ReplacePlayer(error)) {
        Print(LineKind::Output, "  changed at once");
        return;
    }
    if (!error.empty())
        Print(LineKind::Output, "  not at once (%s): restarting instead", error.c_str());
    if (game::PlayerInLevel() && game::RestartOnChange())
        Restart();
    else if (game::PlayerInLevel())
        Print(LineKind::Output, "  (from the next level start: restart to see it, or autorestart 1)");
    else
        Print(LineKind::Output, "  (from the next level start)");
}

// player [<class>|- [<costume>] [skin <set>] [mesh <mesh>|off] | mesh <mesh>|off | off]
void Player(const std::vector<std::string>& words)
{
    if (words.size() == 1) {
        ShowPlayer();
        const game::PlayerInfo now = game::CurrentPlayer();
        if (now.valid)
            Print(LineKind::Output, "  now: %s%s%s, health %.0f / %.0f%s, at %.0f %.0f %.0f", now.className.c_str(),
                now.costume.empty() ? "" : " ", now.costume.c_str(), now.health, now.maxHealth,
                now.hasPower ? (", Force " + std::to_string(int(now.power))).c_str() : "", now.position[0],
                now.position[1], now.position[2]);
        return;
    }
    if (_stricmp(words[1].c_str(), "off") == 0 && words.size() == 2) {
        game::SetPlayerClass(nullptr);
        PlayerChanged();
        return;
    }
    // The mesh, from "mesh <mesh>" anywhere after the class.
    std::string mesh, skin;
    bool meshGiven = false;
    std::vector<std::string> rest;
    for (size_t i = 1; i < words.size(); ++i) {
        if (_stricmp(words[i].c_str(), "skin") == 0) {
            if (i + 1 >= words.size()) {
                Print(LineKind::Error, "skin <set>: a texture set's number or name (see variants <class>)");
                return;
            }
            skin = words[++i];
        } else if (_stricmp(words[i].c_str(), "mesh") == 0) {
            if (i + 1 >= words.size()) {
                Print(LineKind::Error, "mesh <mesh>: a mesh name (see meshes), or off");
                return;
            }
            meshGiven = true;
            if (_stricmp(words[i + 1].c_str(), "off") != 0) {
                std::string error;
                mesh = game::ResolveMesh(words[i + 1], error);
                if (mesh.empty()) {
                    Print(LineKind::Error, "%s", error.c_str());
                    return;
                }
            }
            ++i;
        } else {
            rest.push_back(words[i]);
        }
    }
    if (!rest.empty() && rest[0] == "-") {
        // Each level's own class (and so its own costume).
        if (rest.size() > 1 || !skin.empty()) {
            Print(LineKind::Error, "a costume or texture set needs a class: player <class> <costume> skin <set>");
            return;
        }
        game::SetPlayerClass(nullptr);
    } else if (!rest.empty()) {
        const char* name = game::RegisteredClassName(rest[0].c_str());
        if (!name) {
            Print(LineKind::Error, "%s: not a class the game knows", rest[0].c_str());
            return;
        }
        if (rest.size() > 2) {
            Print(LineKind::Error, "player <class> [<costume>] [mesh <mesh>]");
            return;
        }
        std::string variant = rest.size() == 2 ? rest[1] : "";
        if (!variant.empty() && game::FindVariantList(name) && game::ClassVariantIndex(name, variant) < 0) {
            Print(LineKind::Error, "%s has no costume '%s' (see variants %s)", name, variant.c_str(), name);
            return;
        }
        if (!skin.empty() && game::ClassTextureSetIndex(name, skin) < 0) {
            Print(LineKind::Error, "%s has no texture set '%s' (see variants %s)", name, skin.c_str(), name);
            return;
        }
        if (!game::ClassHasBody(name)) {
            Print(LineKind::Error, "%s was cut from the game: none of its costumes is on the disc (see variants %s), "
                "and it crashes the game as the player", name, name);
            return;
        }
        game::SetPlayerClass(name);
        game::SetPlayerVariant(variant);
        game::SetPlayerSkin(skin);
        if (!meshGiven)
            game::SetPlayerMesh("");
    }
    if (meshGiven) {
        game::SetPlayerMesh(mesh);
        if (!mesh.empty() && !game::CharacterMeshes("").empty()) {
            bool onDisc = false;
            for (const std::string& m : game::CharacterMeshes(mesh))
                onDisc = onDisc || m == mesh;
            if (!onDisc)
                Print(LineKind::Output, "  %s is not on the disc: a loose copy under mods\\meshes\\chars\\ must provide it",
                    mesh.c_str());
        }
    }
    PlayerChanged();
}

void Saber(const std::vector<std::string>& words)
{
    if (words.size() == 2 && _stricmp(words[1].c_str(), "off") == 0) {
        game::SetPlayerSaberColor(nullptr);
        Print(LineKind::Output, "  saber: the game's colours (from the next level start)");
        return;
    }
    if (words.size() > 1) {
        std::string spec = words[1];
        for (size_t i = 2; i < words.size(); ++i)
            spec += " " + words[i];
        float rgb[3];
        if (!game::ParseSaberColor(spec, rgb)) {
            Print(LineKind::Error, "saber red|green|blue|purple, saber <r> <g> <b> (0-255), or saber off");
            return;
        }
        game::SetPlayerSaberColor(rgb);
    }
    float rgb[3];
    if (game::PlayerSaberColor(rgb))
        Print(LineKind::Output, "  saber: %d %d %d, the player's only (Jedi-like characters: those with sabers)",
            int(rgb[0] * 255 + 0.5f), int(rgb[1] * 255 + 0.5f), int(rgb[2] * 255 + 0.5f));
    else
        Print(LineKind::Output, "  saber: the game's colours");
}

// spawn <class> [<count>] [<side>] [costume <costume>] [skin <set>] [mesh <mesh>] [scale <size>]: characters in front
// of the player. A number alone is how many (`count <n>` too), a side's name alone the side (`side <side>` too), any
// other word alone the costume. A body of another class's is worn as a private copy (see game::PrivateBodyName), so
// the characters wearing the original keep theirs.
constexpr char kSpawnUsage[] = "spawn <class> [<count>] [default|ally|neutral|enemy|riot] [costume <costume>] [skin <set>] "
    "[mesh <mesh>] [scale <size>]";

void Spawn(const std::vector<std::string>& words)
{
    std::string costume, skin, mesh;
    game::SpawnSide side = game::SpawnSide::Default;
    float scale = 0.0f;
    int count = 1;
    bool bad = words.size() < 2;
    const auto number = [](const std::string& word) {
        return !word.empty() && word.find_first_not_of("0123456789") == std::string::npos;
    };
    for (size_t i = 2; i < words.size() && !bad; ++i) {
        const std::string& word = words[i];
        const bool more = i + 1 < words.size();
        const auto is = [&](const char* name) { return _stricmp(word.c_str(), name) == 0; };
        game::SpawnSide named;
        if (is("scale") && more) {
            scale = float(atof(words[++i].c_str()));
        } else if (is("count") && more && number(words[i + 1])) {
            count = atoi(words[++i].c_str());
        } else if (is("side") && more) {
            bad = !game::ParseSide(words[++i], side);
        } else if (is("costume") && more) {
            costume = words[++i];
        } else if (is("skin") && more) {
            skin = words[++i];
        } else if (is("mesh") && more) {
            mesh = words[++i];
        } else if (game::ParseSide(word, named)) {
            side = named;
        } else if (number(word)) {
            count = atoi(word.c_str());
        } else if (costume.empty() && !is("scale") && !is("count") && !is("side") && !is("costume") && !is("skin") && !is("mesh")) {
            costume = word;
        } else {
            bad = true;
        }
    }
    if (bad) {
        Print(LineKind::Error, "%s", kSpawnUsage);
        return;
    }
    if (count < 1 || count > kMaxSpawnCount) {
        Print(LineKind::Error, "spawn: 1 to %d characters at a time", kMaxSpawnCount);
        return;
    }
    const char* name = game::RegisteredClassName(words[1].c_str());
    if (name && !costume.empty() && game::FindVariantList(name) && game::ClassVariantIndex(name, costume) < 0) {
        Print(LineKind::Error, "%s has no costume '%s' (see variants %s)", name, costume.c_str(), name);
        return;
    }
    if (name && !skin.empty() && game::ClassTextureSetIndex(name, skin) < 0) {
        Print(LineKind::Error, "%s has no texture set '%s' (see variants %s)", name, skin.c_str(), name);
        return;
    }
    // Side by side in front of the player; with the Characters menu's preview standing there, on both sides of it.
    const bool aroundPreview = game::PreviewObject() != nullptr;
    int spawned = 0;
    std::string error;
    for (int i = 0; i < count; ++i) {
        const float sideways = aroundPreview ? float(i / 2 + 1) * kSpawnSpacing * (i % 2 ? -1.0f : 1.0f)
                                             : (float(i) - float(count - 1) * 0.5f) * kSpawnSpacing;
        if (!game::SpawnCharacter(words[1].c_str(), costume, skin, mesh, side, error, sideways))
            break;
        if (scale >= 0.05f && scale <= 20.0f)
            game::SetCharacterScale(game::LastSpawnedObject(), scale);
        ++spawned;
    }
    if (spawned == 1)
        Print(LineKind::Output, "  spawned %s (%s)", name, game::SideName(side));
    else if (spawned)
        Print(LineKind::Output, "  spawned %d %s (%s)", spawned, name, game::SideName(side));
    if (spawned < count)
        Print(LineKind::Error, "%s", error.c_str());
}

// peek <hex offset> [count] [spawned]: the player's (or the last spawned character's) dwords from
// there, as hex and as floats (research).
bool ReadDword(uintptr_t a, uint32_t& v);

void Peek(const std::vector<std::string>& words)
{
    // "spawned": the last spawned character; "at <hex address>" as the 4th word: any address.
    const bool spawned = words.size() > 3 && _stricmp(words[3].c_str(), "spawned") == 0;
    const bool at = words.size() > 4 && _stricmp(words[3].c_str(), "at") == 0;
    uint8_t* player = spawned ? game::LastSpawnedObject() : game::PlayerObject();
    if (at) {
        // "at <hex>" an address; "at *<hex>" the pointer stored there.
        const bool deref = words[4][0] == '*';
        uint32_t address = uint32_t(strtoul(words[4].c_str() + (deref ? 1 : 0), nullptr, 16));
        if (deref && !ReadDword(address, address))
            address = 0;
        player = reinterpret_cast<uint8_t*>(uintptr_t(address));
    }
    if (!player || words.size() < 2) {
        Print(LineKind::Error, player ? "peek <hex offset> [count] [spawned | at <hex address>]" : "no mission is running");
        return;
    }
    const uint32_t offset = uint32_t(strtoul(words[1].c_str(), nullptr, 16)) & ~3u;
    const int count = words.size() > 2 ? std::clamp(atoi(words[2].c_str()), 1, 2048) : 8;
    for (int i = 0; i < count; ++i) {
        uint32_t value = 0;
        __try {
            value = *reinterpret_cast<const uint32_t*>(player + offset + i * 4);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            Print(LineKind::Error, "  +%X: unreadable", offset + i * 4);
            return;
        }
        float f;
        std::memcpy(&f, &value, 4);
        Print(LineKind::Output, "  +%03X: %08X  %g", offset + i * 4, value, f);
    }
}

void InfiniteForceCommand(const std::vector<std::string>& words)
{
    // (alone, it says what it is)
    bool on = false;
    if (words.size() != 1) {
        if (!ReadSwitch(words, false, on)) {
            Print(LineKind::Error, "infiniteforce [1|0]");
            return;
        }
        game::SetInfiniteForce(on);
    }
    Print(LineKind::Output, "  infinite Force: %d", game::InfiniteForce() ? 1 : 0);
}

void Memory()
{
    const kernel::MemoryUsage m = kernel::QueryMemoryUsage();
    Print(LineKind::Output, "  memory: Xbox %.1f / %.0f MiB, other %.1f MiB, %zu pool blocks; %d spawned in this level",
        m.contiguousUsed / 1048576.0, m.contiguousSize / 1048576.0, m.virtualCommitted / 1048576.0, m.poolBlocks,
        game::SpawnedCount());
}

// team [spawned] [<hex teams>]: the player's (or last spawned character's) teams (research).
void Team(const std::vector<std::string>& words)
{
    size_t next = 1;
    const bool spawned = words.size() > next && _stricmp(words[next].c_str(), "spawned") == 0;
    if (spawned)
        ++next;
    uint8_t* character = spawned ? game::LastSpawnedObject() : game::PlayerObject();
    uint32_t teams = 0;
    if (words.size() > next && !game::SetCharacterTeams(character, uint32_t(strtoul(words[next].c_str(), nullptr, 16)))) {
        Print(LineKind::Error, "no such character, or it has no AI data");
        return;
    }
    if (!game::CharacterTeams(character, teams)) {
        Print(LineKind::Error, "no such character, or it has no AI data");
        return;
    }
    Print(LineKind::Output, "  %s teams: %08X", spawned ? "spawned" : "player", teams);
    // Research: the AI data's first fields ("Enemies" +0x20, "Preferred Enemies" +0x38).
    const uint8_t* ai = character ? *reinterpret_cast<uint8_t* const*>(character + 0xA00) : nullptr;
    for (uint32_t off = 0; ai && off < 0x60; off += 0x10) {
        const auto* w = reinterpret_cast<const uint32_t*>(ai + off);
        Print(LineKind::Output, "  ai+%02X: %08X %08X %08X %08X", off, w[0], w[1], w[2], w[3]);
    }
}

// characters: every character in the level, with its side (the AI's "Target Player": an enemy of
// yours), teams, behaviour (the AI's controller), health, distance and what it is attacking.
struct CharacterSummary {
    char type[40];
    char target[40];
    uint32_t teams;
    int controller;
    bool targetsPlayer;
    float health;
    float distance;
};

void CopyName(char* out, size_t size, uint8_t* object)
{
    const auto typeName = reinterpret_cast<const char*(__fastcall*)(uint8_t*, void*)>((*reinterpret_cast<void* const* const*>(object))[3]);
    const char* name = typeName(object, nullptr);
    strncpy_s(out, size, name ? name : "?", _TRUNCATE);
}

// Reads one character's summary; false when it cannot be read (one being removed).
bool Summarize(uint8_t* c, const uint8_t* player, CharacterSummary& out)
{
    __try {
        CopyName(out.type, sizeof(out.type), c);
        const uint8_t* ai = *reinterpret_cast<uint8_t* const*>(c + 0xA00);
        out.teams = *reinterpret_cast<const uint32_t*>(ai + 0x214);
        out.controller = *reinterpret_cast<const int32_t*>(ai + 0x08);
        out.targetsPlayer = ai[0x50] != 0;
        out.health = *reinterpret_cast<const float*>(c + 0x130);
        const float* m = reinterpret_cast<const float*>(c + 0x150);
        const float* pm = player ? reinterpret_cast<const float*>(player + 0x150) : m;
        const float dx = m[12] - pm[12], dz = m[14] - pm[14];
        out.distance = std::sqrt(dx * dx + dz * dz);
        strcpy_s(out.target, "-");
        // The AI controller's target (character +0x9FC, +0x41C).
        if (const uint8_t* brain = *reinterpret_cast<uint8_t* const*>(c + 0x9FC)) {
            if (uint8_t* target = *reinterpret_cast<uint8_t* const*>(brain + 0x41C)) {
                // An AI's target can be stale (a character gone): named only when it is still an object (its
                // vtable in the game's .rdata).
                const uint32_t vtable = IsBadReadPtr(target, 4) ? 0 : *reinterpret_cast<const uint32_t*>(target);
                if (target == player)
                    strcpy_s(out.target, "you");
                else if (vtable >= game::kRDataStart && vtable < game::kRDataEnd)
                    CopyName(out.target, sizeof(out.target), target);
                else
                    strcpy_s(out.target, "(gone)");
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const char* ControllerName(int controller)
{
    static const char* const kNames[] = { "class", "pursue", "attack", "idle", "patrol", "roam", "stalk", "wall", "goto",
        "giveitem", "?", "?", "?", "?", "follow", "runaway" };
    return controller >= 0 && controller < int(std::size(kNames)) ? kNames[controller] : "?";
}

void Characters()
{
    uint8_t* player = game::PlayerObject();
    int i = 0, listed = 0;
    for (uint8_t* c : game::LevelCharacters()) {
        CharacterSummary s{};
        if (!Summarize(c, player, s))
            continue;
        ++listed;
        Print(LineKind::Output, "  %2d %08X %-20s %-6s teams %04X %-8s health %5.0f dist %6.0f target %s", i++,
            uint32_t(uintptr_t(c)), s.type, c == player ? "you" : s.targetsPlayer ? "enemy" : "ally", s.teams,
            ControllerName(s.controller), s.health, s.distance, s.target);
    }
    Print(LineKind::Output, "  %d character(s)", listed);
}

// scale [<factor>] [spawned]: your size (or the last spawned character's), 1 being its own.
void Scale(const std::vector<std::string>& words)
{
    size_t next = 1;
    float factor = 0.0f;
    if (words.size() > next && _stricmp(words[next].c_str(), "spawned") != 0)
        factor = float(atof(words[next++].c_str()));
    const bool spawned = words.size() > next && _stricmp(words[next].c_str(), "spawned") == 0;
    uint8_t* character = spawned ? game::LastSpawnedObject() : game::PlayerObject();
    if (factor != 0.0f && (factor < 0.05f || factor > 20.0f || !game::SetCharacterScale(character, factor))) {
        Print(LineKind::Error, character ? "scale: 0.05 to 20" : "no such character");
        return;
    }
    float scale = 0.0f;
    if (!game::CharacterScale(character, scale)) {
        Print(LineKind::Error, "no such character");
        return;
    }
    Print(LineKind::Output, "  %s scale: %.2f", spawned ? "spawned" : "your", scale);
}

// findrefs [spawned]: where the game keeps pointers to the player (or the last spawned character):
// every aligned dword in its memory and static data pointing at the character or into it (within
// 0x1200 bytes), with the object around it found by its vtable (research: what a live swap must move).
bool IsVtable(uint32_t value)
{
    if (value < game::kRDataStart || value >= game::kRDataEnd || (value & 3))
        return false;
    const uint32_t first = *reinterpret_cast<const uint32_t*>(uintptr_t(value));
    return first >= game::Va(0x00011000) && first < game::Va(0x004FEB00);
}

bool ReadDword(uintptr_t a, uint32_t& v)
{
    __try {
        v = *reinterpret_cast<const uint32_t*>(a);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The nearest vtable pointer at or before `a` (within 0x1000 bytes, not before `base`), and its type.
void OwnerOf(uintptr_t a, uintptr_t base, uintptr_t& owner, uint32_t& vtable, const char*& type)
{
    owner = 0;
    vtable = 0;
    type = nullptr;
    __try {
        for (uintptr_t o = a & ~uintptr_t(3); o + 0x1000 > a && o >= base; o -= 4) {
            const uint32_t w = *reinterpret_cast<const uint32_t*>(o);
            if (IsVtable(w)) {
                owner = o;
                vtable = w;
                break;
            }
        }
        // No type name: calling a vtable's slot is only safe for real objects, and a match may not be
        // one (name the vtables from the symbol map instead).
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        type = nullptr;
    }
}

void FindRefs(const std::vector<std::string>& words)
{
    const bool spawned = words.size() > 1 && _stricmp(words[1].c_str(), "spawned") == 0;
    const bool replaced = words.size() > 1 && _stricmp(words[1].c_str(), "old") == 0;
    uint8_t* target = spawned ? game::LastSpawnedObject() : replaced ? game::ReplacedPlayerObject() : game::PlayerObject();
    // "field <hex offset>" (last two words): the object the character points to there instead.
    if (target && words.size() >= 3 && _stricmp(words[words.size() - 2].c_str(), "field") == 0) {
        const uint32_t off = uint32_t(strtoul(words.back().c_str(), nullptr, 16));
        uint32_t v = 0;
        target = ReadDword(uintptr_t(target) + off, v) ? reinterpret_cast<uint8_t*>(uintptr_t(v)) : nullptr;
    }
    if (!target) {
        Print(LineKind::Error, "no such character");
        return;
    }
    const uintptr_t lo = uintptr_t(target), hi = lo + 0x1200;
    std::vector<std::pair<uintptr_t, size_t>> regions = kernel::GameMemoryRegions();
    std::sort(regions.begin(), regions.end());
    regions.erase(std::unique(regions.begin(), regions.end()), regions.end());
    regions.push_back({ game::kDataStart, game::kImageEnd - game::kDataStart }); // the image's .data and .bss
    int shown = 0, total = 0;
    for (const auto& [base, size] : regions) {
        for (uintptr_t a = base; a + 4 <= base + size; a += 4) {
            uint32_t v;
            if (!ReadDword(a, v))
                break;
            if (v < lo || v >= hi || (a >= lo && a < hi))
                continue;
            ++total;
            if (shown >= 300)
                continue;
            ++shown;
            uintptr_t owner;
            uint32_t vtable;
            const char* type;
            OwnerOf(a, base, owner, vtable, type);
            Print(LineKind::Output, "  %08X -> +%03X   in %08X+%03X vtable %08X %s", uint32_t(a), uint32_t(v - lo),
                uint32_t(owner), uint32_t(a - owner), vtable, type ? type : "");
            if (!vtable && v == lo) {
                // No object around it: the data before and after, to tell what holds it.
                char line[200] = "     around:";
                for (int k = -6; k <= 6; ++k) {
                    uint32_t w = 0;
                    ReadDword(a + k * 4, w);
                    char word[12];
                    sprintf_s(word, k == 0 ? " [%08X]" : " %08X", w);
                    strcat_s(line, word);
                }
                Print(LineKind::Output, "%s", line);
            }
        }
    }
    Print(LineKind::Output, "  %d reference(s) to %s %08X", total, spawned ? "spawned" : "player", uint32_t(lo));
}

void AutoRestart(const std::vector<std::string>& words)
{
    // (alone, it says what it is)
    bool on = false;
    if (words.size() != 1) {
        if (!ReadSwitch(words, false, on)) {
            Print(LineKind::Error, "autorestart [1|0]");
            return;
        }
        game::SetRestartOnChange(on);
    }
    Print(LineKind::Output, "  autorestart: %s", game::RestartOnChange() ? "1 (player changes restart the mission)" :
        "0 (player changes apply from the next level start)");
}

void Variants(const std::vector<std::string>& words)
{
    if (words.size() != 2) {
        Print(LineKind::Error, "variants <class>");
        return;
    }
    const char* name = game::RegisteredClassName(words[1].c_str());
    if (!name) {
        Print(LineKind::Error, "%s: not a class the game knows", words[1].c_str());
        return;
    }
    const std::vector<game::Variant> variants = game::ClassVariants(name);
    if (variants.empty()) {
        Print(LineKind::Output, "  %s: no costume list found", name);
        return;
    }
    Print(LineKind::Output, "  %s's costumes (player %s <name or number>):", name, name);
    for (size_t i = 0; i < variants.size(); ++i)
        Print(LineKind::Output, "  %2zu  %-24s %-36s%s", i, variants[i].name, variants[i].mesh,
            variants[i].onDisc ? "" : "  (not on the disc)");
    const std::vector<std::string> sets = game::ClassTextureSets(name);
    if (!sets.empty()) {
        Print(LineKind::Output, "  texture sets (player %s <costume> skin <number or name>):", name);
        Print(LineKind::Output, "   0  (plain)");
        for (size_t i = 0; i < sets.size(); ++i)
            Print(LineKind::Output, "  %2zu  %s", i + 1, sets[i].c_str());
    }
}

void Meshes(const std::vector<std::string>& words)
{
    const std::vector<std::string> meshes = game::CharacterMeshes(words.size() > 1 ? words[1] : "");
    for (const std::string& mesh : meshes)
        Print(LineKind::Output, "  %s", mesh.c_str());
    Print(LineKind::Output, "  %zu mesh(es); use one with player mesh <mesh> or player <class> mesh <mesh>", meshes.size());
}

void FreeCamera(const std::vector<std::string>& words)
{
    bool on;
    if (!ReadSwitch(words, game::FreeCameraOn(), on)) {
        Print(LineKind::Error, "freecam [1|0]");
        return;
    }
    game::SetFreeCamera(on);
    if (game::FreeCameraOn()) {
        Print(LineKind::Output, "  free camera on (close the console to fly): mouse / right stick look, W A S D / left stick move,");
        Print(LineKind::Output, "  E Q / RB LB up and down, Shift / RT faster, Alt / LT slower, wheel / D-pad base speed");
    } else {
        Print(LineKind::Output, "  free camera off");
    }
}

// synctest [<distance> [<every>]] | off | (nothing): netplay's rollback check (net/rollback.h): every <every>
// frames (1), back <distance> frames (4) and played again; the checksums must come out the same. Results in the log.
void SyncTest(const std::vector<std::string>& words)
{
    if (words.size() >= 2 && _stricmp(words[1].c_str(), "off") == 0) {
        net::StopRollback();
        Print(LineKind::Output, "  SyncTest off (results in the log)");
        return;
    }
    if (words.size() < 2) {
        Print(LineKind::Output, "  %s", net::RollbackStatus().c_str());
        Print(LineKind::Output, "  synctest <distance> [<every>] starts it, synctest off stops it");
        return;
    }
    const int distance = std::atoi(words[1].c_str());
    const int every = words.size() >= 3 ? std::atoi(words[2].c_str()) : 1;
    const bool det = words.size() >= 4 && _strnicmp(words[3].c_str(), "det", 3) == 0;
    const bool next = words.size() >= 5 && _stricmp(words[4].c_str(), "next") == 0; // the next start, not a restart
    if (distance < 1 || distance > 30 || every < 1) {
        Print(LineKind::Output, "  synctest <distance 1-30> [<every 1+>] [det]");
        return;
    }
    net::StartSyncTest(uint32_t(distance), uint32_t(every), det, !next);
    Print(LineKind::Output, "  SyncTest from the next frame: back %d frames every %d frame(s)", distance, every);
}

// nettest record|compare <name> [<frames>]: the cross-run determinism test for lockstep (net/rollback.h).
void NetTest(const std::vector<std::string>& words)
{
    const bool record = words.size() >= 3 && _stricmp(words[1].c_str(), "record") == 0;
    const bool compare = words.size() >= 3 && _stricmp(words[1].c_str(), "compare") == 0;
    if (!record && !compare) {
        Print(LineKind::Output, "  nettest record <name> [<frames>] | nettest compare <name>");
        return;
    }
    const int frames = words.size() >= 4 ? std::atoi(words[3].c_str()) : 1800;
    net::StartNetTest(record, words[2], uint32_t(std::max(frames, 60)));
    Print(LineKind::Output, "  nettest %s '%s' from the next settled level frame (results in the log)",
        record ? "record" : "compare", words[2].c_str());
}

// online host | online join <code or address> | online leave | online: online play (net/session.h).
void Online(const std::vector<std::string>& words)
{
    const std::string what = words.size() >= 2 ? words[1] : "";
    if (_stricmp(what.c_str(), "host") == 0) {
        net::OnlineHost();
    } else if (_stricmp(what.c_str(), "join") == 0 && words.size() >= 3) {
        std::string code;
        for (size_t i = 2; i < words.size(); ++i)
            code += words[i];
        net::OnlineJoin(code);
    } else if (_stricmp(what.c_str(), "leave") == 0) {
        net::OnlineLeave();
    } else if (_stricmp(what.c_str(), "set") == 0 && words.size() >= 5) { // online set <rounds> <arena 0|1> <rematch 0|1> [public] [time] [mode]
        net::OnlineRoomSettings room = net::OnlineStatus().room; // its name kept
        room.rounds = uint8_t(std::clamp(std::atoi(words[2].c_str()), 1, 5));
        room.arena = uint8_t(std::clamp(std::atoi(words[3].c_str()), 0, 3));
        room.rematch = uint8_t(std::atoi(words[4].c_str()) ? 1 : 0);
        room.open = uint8_t(words.size() > 5 && std::atoi(words[5].c_str()) ? 1 : 0); // [public 0|1]
        room.time = uint8_t(words.size() > 6 ? std::clamp(std::atoi(words[6].c_str()), 0, 99) : 0); // [time 0|30|60|99]
        room.mode = uint8_t(words.size() > 7 && std::atoi(words[7].c_str()) == 1 ? 1 : 0); // [mode 0 Versus|1 Cooperative]
        net::SetOnlineRoom(room);
    } else if (_stricmp(what.c_str(), "boot") == 0) { // online boot: the main menu once, as soon as the shell is up (tests)
        static bool done = false;
        if (!done && game::GoToShellScreen("main_menu")) {
            done = true;
            Print(LineKind::Output, "  to the main menu");
        }
    } else if (_stricmp(what.c_str(), "keyboard") == 0) { // online keyboard: the room code's keyboard (tests)
        game::OnlineOpenCodeKeyboard();
    } else if (_stricmp(what.c_str(), "ready") == 0) { // online ready [0|1]: this player's Ready in the room
        net::SetOnlineReady(words.size() < 3 || std::atoi(words[2].c_str()) != 0);
    } else if (_stricmp(what.c_str(), "arena") == 0 && words.size() >= 6) {
        // online arena <class 1> <class 2> <map> <arena number>: a Versus duel as the select screens start one (tests)
        kernel::LaunchGame("v_sessionCreated:1 v_ch01:0 v_ch02:0 v_ch03:0 v_ch04:0 v_ch05:0 v_ch06:0 v_c1:" + words[2] +
            " v_p1:0 v_c2:" + words[3] + " v_p2:1 v_roundcount:3 v_arena:" + words[5] +
            " controller:0 memoryunit:0 pack:2 session: sessionload:1 nextmap:0 preservebackbuffer:0 useSelectScreen:0 "
            "preservelogfile:1 spawnindex:-1 map:" + words[4] + " title:0 previousmap: cheats:0 resurrected:0 checkpoint:0 "
            "spawnindex:-1 language:english autosave:1 playlicensemovie:0 allowgameskipmovie:0 alreadyPlayedMovieList: "
            "v_checkpointIndex:-1 v_versusMode:0 v_bonusMissionMode:0 v_challengeMissionMode:0 v_shellBetweenLevels:0 ");
        Print(LineKind::Output, "  starting the duel");
    } else if (_stricmp(what.c_str(), "hurt") == 0 && words.size() >= 4) { // online hurt <player 1|2> <health> (tests)
        uint8_t* fighter = game::GamePlayerSlot(std::atoi(words[2].c_str()) == 2 ? 1 : 0);
        if (fighter)
            game::ChangeHealthDirect(fighter, -float(std::atof(words[3].c_str())));
        Print(LineKind::Output, fighter ? "  hurt" : "  no such fighter");
    } else if (_stricmp(what.c_str(), "start") == 0) { // the room's Start (tests)
        Print(LineKind::Output, game::OnlineStartVersus() ? "  to the Versus select" : "  not in the front end");
        return;
    } else if (_stricmp(what.c_str(), "close") == 0) { // online close: the window closed as Alt+F4 does (tests)
        if (HWND game = GameWindow())
            PostMessageW(GetAncestor(game, GA_ROOT), WM_CLOSE, 0, 0);
        return;
    } else if (_stricmp(what.c_str(), "menu") == 0) { // the Online screen (from any front-end screen; tests)
        Print(LineKind::Output, game::GoToShellScreen("main_menu") ? "  to the main menu" : "  not in the front end");
        return;
    } else if (!what.empty()) {
        Print(LineKind::Output, "  online host | online join <room code or host[:port]> | online leave | online menu | online");
        return;
    }
    Print(LineKind::Output, "  %s", net::OnlineStatusLine().c_str());
}

// Returns false when the line is for the game's own console.
bool RunPortCommand(uint8_t* console, const std::string& line)
{
    std::vector<std::string> words = Words(line);
    if (words.empty())
        return true;
    std::string command = words[0];
    for (char& c : command)
        c = char(tolower(static_cast<unsigned char>(c)));
    uint8_t* registry = console ? console + game::kConsoleRegistry : nullptr;

    // name=value / name:value, as in vars_xbox.cfg
    if (words.size() == 1) {
        size_t sep = words[0].find_first_of("=:");
        if (sep != std::string::npos && sep > 0) {
            if (g_Echo)
                Print(LineKind::Output, "> %s", line.c_str());
            Set(registry, words[0].substr(0, sep), words[0].substr(sep + 1));
            return true;
        }
    }
    if (command == "clear" || command == "cls") {
        ClearConsole();
        return true;
    }
    if (command != "help" && command != "listvars" && command != "get" && command != "set" && command != "toggle" &&
        command != "duelist" && command != "player" && command != "variants" && command != "meshes" &&
        command != "restart" && command != "autorestart" && command != "unlockprofile" &&
        command != "freecam" && command != "saber" && command != "spawn" && command != "peek" &&
        command != "infiniteforce" && command != "memory" && command != "team" &&
        command != "findrefs" && command != "despawn" && command != "characters" && command != "scale" &&
        command != "screenshot" && command != "devmap" && command != "versus" && command != "kill" &&
        command != "synctest" && command != "nettest" && command != "press" && command != "objects" &&
        command != "online" && command != "duelrec" && command != "duelsnap" && command != "duelplay" &&
        command != "charmenu")
        return false;
    if (g_Echo)
        Print(LineKind::Output, "> %s", line.c_str());
    if (command == "duelist") {
        Duelist(words);
    } else if (command == "player") {
        Player(words);
    } else if (command == "variants") {
        Variants(words);
    } else if (command == "meshes") {
        Meshes(words);
    } else if (command == "restart") {
        Restart();
    } else if (command == "autorestart") {
        AutoRestart(words);
    } else if (command == "freecam") {
        FreeCamera(words);
    } else if (command == "synctest") {
        SyncTest(words);
    } else if (command == "nettest") {
        NetTest(words);
    } else if (command == "online") {
        Online(words);
    } else if (command == "duelrec") { // duelrec <name> <frames> | duelrec off: the duel's state (net/duelstate.h)
        if (words.size() >= 6) // duelrec <name> <frames> <shots from> <to> <every>
            net::SetDuelRecorderShots(uint32_t(std::atoi(words[3].c_str())), uint32_t(std::atoi(words[4].c_str())),
                uint32_t(std::atoi(words[5].c_str())));
        if (words.size() >= 3)
            net::StartDuelRecorder(words[1], uint32_t(std::max(0, std::atoi(words[2].c_str()))));
        else if (words.size() == 2)
            net::StartDuelRecorder("", 0);
        Print(LineKind::Output, "  %s", net::DuelRecorderStatus().c_str());
    } else if (command == "duelsnap") { // duelsnap save | load [full|fields|pos] | test <a> <b> | mode <m>
        auto word = [&](size_t i) { return i < words.size() ? words[i] : std::string(); };
        Print(LineKind::Output, "  %s", net::DuelSnapCommand(word(1), word(2), word(3)).c_str());
    } else if (command == "duelplay") { // duelplay <name> <from> <frames> [shots every] [fighters 1|2|3]
        auto num = [&](size_t i) { return i < words.size() ? uint32_t(std::max(0, std::atoi(words[i].c_str()))) : 0u; };
        Print(LineKind::Output, "  %s",
            words.size() >= 4 ? net::StartDuelPlay(words[1], num(2), num(3), num(4), num(5)).c_str()
                              : "usage: duelplay <name> <from frame> <frames> [screenshot every n] [fighters 1|2|3]");
    } else if (command == "saber") {
        Saber(words);
    } else if (command == "spawn") {
        Spawn(words);
    } else if (command == "peek") {
        Peek(words);
    } else if (command == "infiniteforce") {
        InfiniteForceCommand(words);
    } else if (command == "memory") {
        Memory();
    } else if (command == "team") {
        Team(words);
    } else if (command == "findrefs") {
        FindRefs(words);
    } else if (command == "characters") {
        Characters();
    } else if (command == "scale") {
        Scale(words);
    } else if (command == "charmenu") {
        // charmenu [off]: the Characters menu without its pause menu row (unattended tests)
        if (words.size() == 2 && _stricmp(words[1].c_str(), "off") == 0)
            CloseCharactersMenu();
        else
            OpenCharactersMenu();
    } else if (command == "versus") {
        // versus <player 1's class> <the computer's class> [map <map>] [rounds <n>]: the game's Versus duel on the
        // developer map or a custom map
        std::string map;
        int rounds = 0;
        bool human = false; // "human": player 2 on the second pad (an online match's guest) instead of the computer
        std::vector<std::string> classes;
        for (size_t i = 1; i < words.size(); ++i) {
            if (words[i] == "human")
                human = true;
            else if (words[i] == "map" && i + 1 < words.size())
                map = words[++i];
            else if (words[i] == "rounds" && i + 1 < words.size())
                rounds = std::atoi(words[++i].c_str());
            else
                classes.push_back(words[i]);
        }
        // the names as registered; before any level (the title, the menus) the classes are not registered yet: then
        // as typed
        const char* first = classes.size() == 2 ? game::RegisteredClassName(classes[0].c_str()) : nullptr;
        const char* second = classes.size() == 2 ? game::RegisteredClassName(classes[1].c_str()) : nullptr;
        if (classes.size() == 2 && !first && !second && !game::PlayerObject()) {
            first = classes[0].c_str();
            second = classes[1].c_str();
        }
        if (!first || !second) {
            Print(LineKind::Error, "versus <your class> <the computer's class> [map <map>] [rounds <n>]");
            return true;
        }
        if (!map.empty() && !game::FindCustomMap(map)) {
            Print(LineKind::Error, "no map %s (maps: %s)", map.c_str(), CustomMapList().c_str());
            return true;
        }
        Print(LineKind::Output, "  starting a duel...");
        game::StartDuel(first, second, map, rounds, game::ProfileSessionArguments(), human);
    } else if (command == "kill") {
        // kill: the player's character is defeated at once, as by a killing blow (to see a mission's
        // Game Over)
        if (!game::KillPlayer())
            Print(LineKind::Error, "no player in the level");
        else
            Print(LineKind::Output, "  the player falls");
        return true;
    } else if (command == "devmap") {
        // devmap [<map>]: the floor, or a custom map (mods/maps/<map>/map.ini)
        if (words.size() > 1 && !game::FindCustomMap(words[1])) {
            Print(LineKind::Error, "no map %s (maps: %s)", words[1].c_str(), CustomMapList().c_str());
            return true;
        }
        Print(LineKind::Output, "  starting the developer map...");
        game::StartDevMap(words.size() > 1 ? "custommap:" + words[1] : "");
    } else if (command == "objects") { // objects [list [class]] | move <class> <up> | destroy <class>
        const std::string verb = words.size() > 1 ? words[1] : "list";
        Print(LineKind::Output, "  %s", net::ObjectsCommand(verb, words.size() > 2 ? words[2] : "",
            words.size() > 3 ? float(std::atof(words[3].c_str())) : 0.0f).c_str());
    } else if (command == "press") { // player 1's buttons held a while (a test's): press Start+A 0.2
        input::ScriptButtons(words.size() > 1 ? words[1].c_str() : "", words.size() > 2 ? std::atof(words[2].c_str()) : 0.15);
        Print(LineKind::Output, "  pressed");
    } else if (command == "screenshot") {
        // screenshot [name] [overlay]: `overlay` keeps the port's overlay in the picture (developer tools)
        const bool overlay = words.size() > 2 && _stricmp(words[2].c_str(), "overlay") == 0;
        d3d::RequestScreenshot(words.size() > 1 ? words[1] : "", overlay);
        Print(LineKind::Output, overlay ? "  saved at the next frame, with the console, to the screenshots folder" :
            "  saved at the next frame, without the console, to the screenshots folder");
    } else if (command == "despawn") {
        Print(LineKind::Output, "  %d spawned character(s) removed", game::RemoveSpawned());
    } else if (command == "unlockprofile") {
        // The game's own developer command (TVaderGameOptions), not registered in the retail build.
        reinterpret_cast<void(__cdecl*)()>(uintptr_t(game::kUnlockProfile))();
        Print(LineKind::Output, "  unlocked: story, fighters, arenas, bonus missions, concept art (saved with the profile)");
    } else if (command == "help") {
        Help(console);
    } else if (command == "listvars") {
        ListVars(console, words.size() > 1 ? words[1] : "");
    } else if (command == "get") {
        if (words.size() < 2)
            Print(LineKind::Error, "get <variable>");
        else
            Get(registry, words[1]);
    } else if (command == "toggle") {
        if (words.size() < 2)
            Print(LineKind::Error, "toggle <variable>");
        else
            Toggle(registry, words[1]);
    } else { // set
        std::string name = words.size() > 1 ? words[1] : "";
        std::string value = words.size() > 2 ? words[2] : "";
        size_t sep = name.find_first_of("=:");
        if (words.size() == 2 && sep != std::string::npos) {
            value = name.substr(sep + 1);
            name = name.substr(0, sep);
        }
        if (name.empty() || value.empty())
            Print(LineKind::Error, "set <variable> <value>");
        else
            Set(registry, name, value);
    }
    return true;
}

} // namespace

void InstallConsoleHooks()
{
    const void* print = reinterpret_cast<const void*>(&ConsolePrint);
    PatchBytes(game::kConsoleVtable + game::kConsolePrintSlot, &print, 4);
    PatchBytes(game::kConsoleVtable + game::kConsolePrintTextSlot, &print, 4);
}

void AddConsoleLine(LineKind kind, const char* text)
{
    if (text)
        AddLines(kind, text);
}

void QueueConsoleCommand(const std::string& line)
{
    std::lock_guard<std::mutex> lock(g_Lock);
    g_Queue.push_back({ line, false });
}

void QueueTypedCommand(const std::string& line)
{
    std::lock_guard<std::mutex> lock(g_Lock);
    g_Queue.push_back({ line, true });
}

bool CheatsEnabled() { return g_Cheats && !net::OnlineSession(); }

namespace {

// What can be typed after the "/". `free`: works without the cheats. `usage`: its arguments and what it
// does, for the console's suggestions (none: an earlier name, understood but not suggested).
const struct TypedCommand {
    const char* name;
    bool free;
    const char* usage;
} kTyped[] = {
    { "helpusobi", true, "<1|0>   turns the cheats on or off" },
    { "help", true, "  lists the commands" },
    { "cmdlist", true, "  lists the commands" },
    { "clear", true, "  empties the console" },
    { "cls", true, nullptr },
    { "screenshot", true, "[name]   saves the game's picture" },
    { "connect", true, "<room code>   online: joins that room" },
    { "disconnect", true, "  online: leaves the room" },
    { "say", true, "<message>   online: a chat message to the other player" },
    { "reconnect", true, "  online: joins the last room again" },
    { "quit", true, "  closes the game" },
    { "bind", true, "<key> [<command>]   a key that runs a command, e.g. /bind F6 say Hello" },
    { "unbind", true, "<key|all>   takes a key's command away" },
    { "bindlist", true, "  the keys that run a command" },
    { "exec", true, "<file>   runs the commands of a .cfg file" },
    { "condump", true, "[<file>]   saves the console's text to a file" },
    { "cg_fov", true, "[<50-120>]   how wide the view is: 80 is the game's own" },
    { "cg_thirdpersonrange", true, "[<40-200>]   how far the camera stands: 80 is the game's own" },
    { "cg_drawtimer", true, "[1|0]   the mission's time" },
    { "cg_draw2d", true, "[<0-1>]   the HUD: 0 hides it, 1 shows it, between the two it is see-through" },
    { "cg_drawfps", true, "[1|0]   the frames per second" },
    { "cg_drawdebug", true, "[1|0]   the engine's debug displays: frame rate, memory" },
    { "cg_drawping", true, "[1|0]   online: the ping in milliseconds" },
    { "cg_lagometer", true, "[1|0]   online: a graph of how good the connection is" },
    { "god", false, "  you take no damage (again: back to normal)" },
    { "give", false, "<health|force|all>   fills your health, your Force, or both; health <100-1000> sets your maximum" },
    { "notarget", false, "[1|0]   the other characters stop acting" },
    { "infiniteforce", false, "[1|0]   your Force stays full" },
    { "kill", false, "  your character falls at once" },
    { "setforceall", false, "<0-3>   your Force powers' level" },
    { "setsaberoffense", false, "<0-3>   your combat moves' level" },
    { "sabercolor", false, "<red|green|blue|purple|<r> <g> <b>|off>   your saber's colour" },
    { "scale", false, "[<size>] [spawned]   your size, 1 being your own" },
    { "npc", false, "spawn <class> [<count>] [<side>] [...] | kill all | remove | list   the level's characters" },
    { "playermodel", false, "[<class>|- [<costume>] [skin <set>] [mesh <mesh>|off]|off]   play as a character" },
    { "variants", false, "<class>   a character class's costumes" },
    { "meshes", false, "[text]   the character meshes on the disc" },
    { "duelist", false, "[<slot> <class>]   the versus select screen's fighters" },
    { "versus", false, "<class> <class> [map <map>] [rounds <n>]   a Versus duel against the computer" },
    { "devmap", false, "[<map>]   the developer map, or a custom map on it" },
    { "map", false, "<map>   a mission or an arena of the game, or a custom map" },
    { "dir", false, "maps   the game's missions and arenas, and the custom maps" },
    { "thereisnospoon", false, "  slow motion for a few seconds" },
    { "map_restart", false, "  restarts the mission" },
    { "timescale", false, "[<speed>]   the game's speed: 1 normal, 0.5 half" },
    { "g_spskill", false, "[<0-3>]   the difficulty" },
    { "debugdisplays", false, "[1|0]   the engine's debug displays (frame profiler, memory)" },
    { "viewpos", false, "  who you are, where, and your health and Force" },
    { "meminfo", false, "  the memory the game uses" },
    { "freecam", false, "[1|0]   free camera" },
    { "unlockprofile", false, "  unlocks everything in the signed-in profile" },
    { "cvarlist", false, "[text]   the game's variables" },
    { "set", false, "<variable> <value>   changes a variable" },
    { "get", false, "<variable>   shows a variable" },
    { "toggle", false, "<variable>   flips an on/off variable" },
    { "autorestart", false, "[1|0]   whether /playermodel applies at once" },
    { "peek", false, "<hex offset> [count]   research: your character's raw fields" },
    { "team", false, "[spawned] [<hex teams>]   research: teams and AI data" },
    { "findrefs", false, "[spawned]   research: pointers to a character" },
    { "online", false, "[host | join <code or address> | leave | menu]   online play, and its state" },
    { "synctest", false, "[<distance> [<every>] | off]   research: netplay's rollback check" },
    { "nettest", false, "record <name> [<frames>] | compare <name>   research: netplay's determinism check" },
    { "duelrec", false, "<name> <frames> | off   research: records a duel's state" },
    { "duelsnap", false, "save | load [full|fields|pos] | test <a> <b> | mode <m>   research: a duel's snapshot" },
    { "duelplay", false, "<name> <from frame> <frames>   research: plays a recorded duel" },
    { "objects", false, "[list [class]] | move <class> <up> | destroy <class>   research: the level's objects" },
    { "press", false, "<buttons> [<seconds>]   research: holds player 1's buttons" },
    // the port's earlier names, still understood
    { "spawn", false, nullptr }, { "despawn", false, nullptr },
    { "characters", false, nullptr }, { "saber", false, nullptr }, { "restart", false, nullptr },
    { "listvars", false, nullptr }, { "memory", false, nullptr },
};

// Runs a command as the Characters menu gives it: the port's own, else the game's console.
void RunLine(const std::string& line)
{
    uint8_t* console = Console();
    if (!console) {
        // The port's own character commands need no game console (it is made with the game's menus,
        // and gone while a level loads).
        const std::vector<std::string> words = Words(line);
        static const char* const kStandalone[] = { "player", "variants", "meshes", "restart", "autorestart",
            "duelist", "freecam", "saber", "spawn", "peek", "infiniteforce", "memory", "team", "findrefs", "despawn",
            "characters", "scale", "screenshot", "devmap", "versus", "kill", "synctest", "nettest",
            "online", "press", "objects", "clear", "cls", "help", "charmenu" };
        const bool standalone = !words.empty() && std::any_of(std::begin(kStandalone), std::end(kStandalone),
            [&](const char* c) { return _stricmp(words[0].c_str(), c) == 0; });
        if (standalone) {
            LOG_INFO("Console: %s", line.c_str());
            if (_stricmp(words[0].c_str(), "help") == 0)
                Help(nullptr);
            else
                RunPortCommand(nullptr, line);
        } else {
            AddLines(LineKind::Port, "The game's console does not exist yet: try again once the menus are up.");
        }
        return;
    }
    LOG_INFO("Console: %s", line.c_str());
    if (RunPortCommand(console, line))
        return;
    using ExecuteFn = void(__fastcall*)(void* self, void* edx, const char* line, int echo);
    Slot<ExecuteFn>(console, game::kConsoleExecuteSlot)(console, nullptr, line.c_str(), 1);
}

std::string Rest(const std::vector<std::string>& words, size_t from)
{
    std::string rest;
    for (size_t i = from; i < words.size(); ++i)
        rest += " " + words[i];
    return rest;
}

bool IsNumber(const std::string& word)
{
    return !word.empty() && word.find_first_not_of("0123456789.") == std::string::npos;
}

// A level from 0 to 3, the argument of /setforceall and /setsaberoffense; -1 otherwise.
int Level(const std::vector<std::string>& words)
{
    return words.size() == 2 && words[1].size() == 1 && words[1][0] >= '0' && words[1][0] <= '3' ? words[1][0] - '0' : -1;
}

// The options object: [[kEngineServices] + 0x38] + 8. Null while the game has none.
uint8_t* Options()
{
    auto* services = *reinterpret_cast<uint8_t**>(uintptr_t(game::kEngineServices));
    auto* core = services ? *reinterpret_cast<uint8_t**>(services + 0x38) : nullptr;
    return core ? *reinterpret_cast<uint8_t**>(core + 8) : nullptr;
}

constexpr char kNotYet[] = "not available yet: try again once the menus are up";

// notarget [1|0]: Jedi Outcast's enemies no longer see you; here the characters' AI stops, theirs and your allies'.
void NoTarget(const std::vector<std::string>& words)
{
    bool on;
    if (!ReadSwitch(words, AiDisabled(), on)) {
        Print(LineKind::Error, "/notarget [1|0]");
        return;
    }
    if (!SetAiDisabled(on))
        Print(LineKind::Error, "%s", kNotYet);
    else
        Print(LineKind::Output, "notarget %s", on ? "ON" : "OFF");
}

// viewpos: the player's class, costume, place and numbers.
void ViewPos()
{
    const game::PlayerInfo player = game::CurrentPlayer();
    if (!player.valid) {
        Print(LineKind::Error, "no player in the level");
        return;
    }
    Print(LineKind::Output, "  %s%s%s", player.className.c_str(), player.costume.empty() ? "" : ", costume ",
        player.costume.c_str());
    Print(LineKind::Output, "  position %.0f %.0f %.0f, facing %.0f degrees", player.position[0], player.position[1],
        player.position[2], player.facing);
    if (player.hasPower)
        Print(LineKind::Output, "  health %.0f / %.0f, Force %.0f / %.0f", player.health, player.maxHealth, player.power,
            player.maxPower);
    else
        Print(LineKind::Output, "  health %.0f / %.0f", player.health, player.maxHealth);
}

// A game variable from 0 to `most` under Jedi Outcast's name for it: set, then shown (alone, shown).
void NumberVariable(const std::vector<std::string>& words, const char* usage, const char* variable, const char* label,
    int most, bool whole)
{
    uint8_t* console = Console();
    uint8_t* registry = console ? console + game::kConsoleRegistry : nullptr;
    uint8_t* var = registry ? FindVariable(registry, variable) : nullptr;
    if (!var) {
        Print(LineKind::Error, "%s", kNotYet);
        return;
    }
    if (words.size() > 1) {
        if (words.size() != 2 || !IsNumber(words[1]) || atof(words[1].c_str()) > most ||
            (whole && words[1].find('.') != std::string::npos)) {
            Print(LineKind::Error, "%s", usage);
            return;
        }
        SetVariable(registry, variable, words[1].c_str());
    }
    Print(LineKind::Output, "  %s (%s): %s", label, variable, VariableValue(var).c_str());
}

// The engine's debug displays, which nothing in the game itself can show, and its frame rate, one of them.
bool g_ShownForFps = false; // cg_drawdebug 1 brought the displays up: cg_drawdebug 0 takes them away again

void DebugDisplays(const std::vector<std::string>& words)
{
    uint8_t* options = Options();
    if (!options) {
        Print(LineKind::Error, "%s", kNotYet);
        return;
    }
    bool on;
    if (!ReadSwitch(words, options[game::kOptionsHideDebugDisplays] == 0, on)) {
        Print(LineKind::Error, "/debugdisplays [1|0]");
        return;
    }
    options[game::kOptionsHideDebugDisplays] = on ? 0 : 1;
    g_ShownForFps = false;
    Print(LineKind::Output, "  debug displays: %d", on ? 1 : 0);
}

void DrawDebug(const std::vector<std::string>& words)
{
    uint8_t* options = Options();
    if (!options) {
        Print(LineKind::Error, "%s", kNotYet);
        return;
    }
    uint8_t& hidden = options[game::kOptionsHideDebugDisplays];
    bool on;
    if (!ReadSwitch(words, options[game::kOptionsFps] != 0 && !hidden, on)) {
        Print(LineKind::Error, "/cg_drawDebug [1|0]");
        return;
    }
    options[game::kOptionsFps] = on ? 1 : 0;
    if (on && hidden) {
        hidden = 0;
        g_ShownForFps = true;
    } else if (!on && g_ShownForFps) {
        hidden = 1;
        g_ShownForFps = false;
    }
    Print(LineKind::Output, "  debug displays: %d", on ? 1 : 0);
}

// An online session starts: the cheats go off, and what they changed in the port goes back (the game's own variables
// do with the restart into the match).
void EndCheats()
{
    if (g_Cheats.exchange(false))
        LOG_INFO("Console: cheats off (an online session)");
    game::SetInfiniteForce(false);
    game::SetFreeCamera(false);
    game::SetPlayerClass(nullptr); // (its costume, texture set and mesh with it)
    game::SetPlayerSaberColor(nullptr);
    game::ResetDuelists();
}

// /cg_drawFPS, /cg_drawPing, /cg_lagometer: [Display] and [Online] in settings.ini, kept for the next times.
void OnlineDisplay(const std::vector<std::string>& words, const char* name, bool Settings::*shown)
{
    if (words.size() > 2 || (words.size() == 2 && words[1] != "0" && words[1] != "1")) {
        Print(LineKind::Error, "/%s [1|0]", name);
        return;
    }
    if (words.size() == 2) {
        EditSettings().*shown = words[1] == "1";
        SaveSettings();
    }
    Print(LineKind::Output, "  %s %d", name, GetSettings().*shown ? 1 : 0);
}

// /cg_fov, /cg_thirdPersonRange: a number of the port's own camera, 80 being the game's.
void ViewNumber(const std::vector<std::string>& words, const char* name, float least, float most, void (*set)(float), float (*get)())
{
    const float value = words.size() == 2 && IsNumber(words[1]) ? float(atof(words[1].c_str())) : -1.0f;
    if (words.size() > 2 || (words.size() == 2 && (value < least || value > most))) {
        Print(LineKind::Error, "/%s [<%.0f-%.0f>]", name, least, most);
        return;
    }
    if (words.size() == 2)
        set(value);
    Print(LineKind::Output, "  %s %g%s", name, get(), get() == game::kViewDefault ? " (the game's own)" : "");
}

// thereisnospoon: Jedi Outcast's Matrix effect, the slow motion of it. The game's speed goes down for a few seconds (the
// pauses not counted), then back to what it was.
constexpr uint64_t kSpoonMs = 4000;
constexpr float kSpoonSpeed = 0.3f;
uint64_t g_SpoonUntil = 0; // game::GameTime; 0: off
std::string g_SpoonBack;

uint8_t* TimeScale(uint8_t*& registry)
{
    uint8_t* console = Console();
    registry = console ? console + game::kConsoleRegistry : nullptr;
    return registry ? FindVariable(registry, "timeScale") : nullptr;
}

bool AtSpoonSpeed(uint8_t* var) { return std::fabs(float(atof(VariableValue(var).c_str())) - kSpoonSpeed) < 0.005f; }

void Spoon()
{
    uint8_t* registry = nullptr;
    uint8_t* var = TimeScale(registry);
    if (!var) {
        Print(LineKind::Error, "%s", kNotYet);
        return;
    }
    if (!g_SpoonUntil || !AtSpoonSpeed(var)) // (asked again meanwhile: only longer)
        g_SpoonBack = VariableValue(var);
    SetVariable(registry, "timeScale", "0.3");
    g_SpoonUntil = game::GameTime() + kSpoonMs;
    Print(LineKind::Output, "  there is no spoon");
    CloseConsole();
}

void SpoonFrame()
{
    if (!g_SpoonUntil || (game::GameTime() < g_SpoonUntil && !net::OnlineSession()))
        return;
    g_SpoonUntil = 0;
    uint8_t* registry = nullptr;
    uint8_t* var = TimeScale(registry);
    if (var && AtSpoonSpeed(var)) // (else another speed was chosen, or another level started)
        SetVariable(registry, "timeScale", g_SpoonBack.c_str());
}

// bind [<key> [<command>]], unbind <key|all>, bindlist.
void ShowBinds()
{
    const auto binds = AllBinds();
    if (binds.empty())
        Print(LineKind::Output, "  no key runs a command: /bind <key> <command>");
    for (const auto& [vk, commands] : binds)
        Print(LineKind::Output, "  %-10s %s", input::KeyName(vk).c_str(), commands.c_str());
}

void BindCommand(const std::vector<std::string>& words, bool remove)
{
    if (words.size() < 2 || (remove && words.size() > 2)) {
        Print(LineKind::Error, remove ? "/unbind <key|all>" : "/bind <key> <command>, e.g. /bind F6 say Hello");
        return;
    }
    if (remove && _stricmp(words[1].c_str(), "all") == 0) {
        for (const auto& bind : AllBinds())
            SetBind(bind.first, "");
        Print(LineKind::Output, "  no key runs a command any more");
        return;
    }
    const int vk = input::KeyFromName(words[1]);
    if (!CanBind(vk)) {
        Print(LineKind::Error, "%s: not a key that can be used (A, 5, F6, Numpad3, Home...)", words[1].c_str());
        return;
    }
    const std::string key = input::KeyName(vk);
    if (remove) {
        SetBind(vk, "");
        Print(LineKind::Output, "  %s runs no command", key.c_str());
        return;
    }
    if (words.size() == 2) {
        const std::string commands = BindOf(vk);
        Print(LineKind::Output, "  %s %s", key.c_str(), commands.empty() ? "runs no command" : commands.c_str());
        return;
    }
    std::string commands = Rest(words, 2).substr(1);
    if (commands.size() >= 2 && commands.front() == '"' && commands.back() == '"') // Jedi Outcast's quotes
        commands = commands.substr(1, commands.size() - 2);
    SetBind(vk, commands);
    Print(LineKind::Output, "  %s runs: %s", key.c_str(), commands.c_str());
    for (int i = 0; i < input::ActionCount(); ++i) {
        const std::vector<int>& keys = input::ActionKeyList(i);
        if (std::find(keys.begin(), keys.end(), vk) != keys.end())
            Print(LineKind::Port, "  (%s is also %ls in the game: it will do both)", key.c_str(), input::ActionName(i));
    }
}

void RunTyped(const std::string& typed);

// exec <file>: its commands, one after the other, as if typed.
bool Exec(const std::string& name)
{
    static int depth = 0; // (files that run each other)
    std::vector<std::string> commands;
    if (depth >= 8 || !ReadCommandFile(name, commands))
        return false;
    ++depth;
    for (const std::string& command : commands)
        RunTyped(command);
    --depth;
    return true;
}

// autoexec.cfg, once, as soon as the game's console is there.
void AutoExecFrame()
{
    static bool done = false;
    if (done || !Console())
        return;
    done = true;
    if (!kernel::LaunchArguments().empty()) // (a level change that had to restart the program: not a new start)
        return;
    if (Exec("autoexec"))
        LOG_INFO("Console: autoexec.cfg run");
}

void ConDump(const std::vector<std::string>& words)
{
    std::string text;
    {
        std::lock_guard<std::mutex> lock(g_Lock);
        for (const ConsoleLine& line : g_Lines)
            text += line.text + "\r\n";
    }
    const std::string file = words.size() > 2 ? std::string() : WriteConsoleFile(words.size() == 2 ? words[1] : "condump", text);
    if (file.empty())
        Print(LineKind::Error, "/condump [<file>]: the file could not be written");
    else
        Print(LineKind::Output, "  saved to %s", file.c_str());
}

// dir maps: what /map takes.
void ListMaps()
{
    static const struct {
        game::LevelKind kind;
        const char* title;
    } kKinds[] = { { game::LevelKind::Story, "Story missions:" }, { game::LevelKind::Bonus, "Bonus missions:" },
        { game::LevelKind::Arena, "Versus arenas:" } };
    const std::vector<game::DiscLevel> levels = game::DiscLevels();
    for (const auto& kind : kKinds) {
        Print(LineKind::Port, "%s", kind.title);
        for (const game::DiscLevel& level : levels)
            if (level.kind == kind.kind)
                Print(LineKind::Output, "  %s", level.name.c_str());
    }
    Print(LineKind::Port, "Custom maps: %s", CustomMapList().c_str());
}

// map <map>: a custom map, or a level of the disc by its name or its start ("m05"). True when it is for the custom
// maps' own command.
bool Map(const std::vector<std::string>& words)
{
    if (words.size() != 2) {
        Print(LineKind::Error, "/map <map>  (/dir maps lists them)");
        return false;
    }
    if (game::FindCustomMap(words[1]))
        return true;
    std::vector<game::DiscLevel> found;
    for (const game::DiscLevel& level : game::DiscLevels()) {
        if (_stricmp(level.name.c_str(), words[1].c_str()) == 0) {
            found.assign(1, level);
            break;
        }
        if (_strnicmp(level.name.c_str(), words[1].c_str(), words[1].size()) == 0)
            found.push_back(level);
    }
    if (found.empty()) {
        Print(LineKind::Error, "%s: no such map (/dir maps lists them)", words[1].c_str());
    } else if (found.size() > 1) {
        Print(LineKind::Error, "%s: which one?", words[1].c_str());
        for (const game::DiscLevel& level : found)
            Print(LineKind::Output, "  %s", level.name.c_str());
    } else {
        Print(LineKind::Output, "  starting %s...", found[0].name.c_str());
        CloseConsole();
        game::StartLevel(found[0]);
    }
    return false;
}

// A line typed in the console: echoed, then, when it is a command the player may use now, turned into
// the port's or the game's command and run.
void RunTyped(const std::string& typed)
{
    Print(LineKind::Output, "]%s", typed.c_str());
    size_t start = typed.find_first_not_of(" \t");
    if (start == std::string::npos)
        return;
    if (typed[start] != '/' && typed[start] != '\\') {
        Print(LineKind::Error, "Commands start with a slash: /help lists them.");
        return;
    }
    const std::string line = typed.substr(start + 1);
    std::vector<std::string> words = Words(line);
    if (words.empty())
        return;
    std::string command = words[0];
    for (char& c : command)
        c = char(tolower(static_cast<unsigned char>(c)));
    LOG_INFO("Console (typed): %s", typed.c_str());

    if (command == "helpusobi") {
        if (words.size() == 2 && words[1] == "1" && net::OnlineSession()) {
            Print(LineKind::Error, "Cheats cannot be activated.");
        } else if (words.size() == 2 && (words[1] == "1" || words[1] == "0")) {
            const bool were = g_Cheats;
            g_Cheats = words[1] == "1";
            if (g_Cheats && !were)
                game::AchievementsCheatsOn();
            if (g_Cheats)
                game::EnableOptionalMoves(true); // spawned duelists get their moves from the next level on
            Print(LineKind::Port, g_Cheats ? "Cheats are ON." : "Cheats are OFF.");
        } else {
            Print(LineKind::Error, "Unable to run this command.");
        }
        return;
    }
    const bool free = std::any_of(std::begin(kTyped), std::end(kTyped),
        [&](const TypedCommand& c) { return c.free && command == c.name; });
    if (!free && !CheatsEnabled()) {
        // (one answer for everything else, known or not: the game's own commands are cheats too)
        Print(LineKind::Error, "Unable to run this command.");
        return;
    }

    // What acts on the running level needs one, with a character to play.
    static const char* const kInMission[] = { "god", "notarget", "viewpos", "give", "infiniteforce", "kill", "setforceall", "setsaberoffense",
        "sabercolor", "saber", "scale", "npc", "spawn", "despawn", "characters", "map_restart", "restart", "freecam",
        "thereisnospoon" };
    if (std::any_of(std::begin(kInMission), std::end(kInMission), [&](const char* name) { return command == name; }) &&
        ((!game::CurrentPlayer().valid && !game::PlayerObject()) || game::CutscenePlaying())) {
        Print(LineKind::Error, "Unable to run this command.");
        return;
    }
    if (command == "player") {
        // (the Characters menu's own name for it; typed, the command is /playermodel only)
        Print(LineKind::Error, "Unknown command: /player. To play as a character: /playermodel");
        return;
    }
    std::string run = line; // what the port or the game understands
    if (command == "help" || command == "cmdlist") {
        Help(Console());
        return;
    } else if (command == "cg_draw2d") {
        NumberVariable(words, "/cg_draw2D [<0-1>]", "hud", "HUD", 1, false);
        return;
    } else if (command == "cg_drawfps") {
        OnlineDisplay(words, "cg_drawFPS", &Settings::drawFps);
        return;
    } else if (command == "cg_drawdebug") {
        DrawDebug(words);
        return;
    } else if (command == "cg_drawtimer") {
        OnlineDisplay(words, "cg_drawTimer", &Settings::drawTimer);
        return;
    } else if (command == "cg_fov") {
        ViewNumber(words, "cg_fov", game::kLeastFov, game::kMostFov, &game::SetViewFov, &game::ViewFov);
        return;
    } else if (command == "cg_thirdpersonrange") {
        ViewNumber(words, "cg_thirdPersonRange", game::kLeastRange, game::kMostRange, &game::SetViewRange, &game::ViewRange);
        return;
    } else if (command == "bind" || command == "unbind") {
        BindCommand(words, command == "unbind");
        return;
    } else if (command == "bindlist") {
        ShowBinds();
        return;
    } else if (command == "exec") {
        if (words.size() != 2)
            Print(LineKind::Error, "/exec <file>");
        else if (!Exec(words[1]))
            Print(LineKind::Error, "%s: no such file next to swrots.exe", words[1].c_str());
        return;
    } else if (command == "condump") {
        ConDump(words);
        return;
    } else if (command == "reconnect") {
        const std::string code = net::OnlineLastCode();
        const char* why = code.empty() ? "You have not joined a room yet: /connect <room code>" : game::OnlineConnect(code);
        if (why) {
            Print(LineKind::Error, "%s", why);
            return;
        }
        Print(LineKind::Output, "  joining the last room again");
        CloseConsole();
        return;
    } else if (command == "connect" || command == "disconnect") {
        const bool join = command == "connect";
        if (join ? words.size() < 2 : words.size() > 1) {
            Print(LineKind::Error, join ? "/connect <room code>" : "/disconnect");
            return;
        }
        if (const char* why = join ? game::OnlineConnect(Rest(words, 1)) : game::OnlineDisconnect()) {
            Print(LineKind::Error, "%s", why);
            return;
        }
        Print(LineKind::Output, join ? "  joining the room" : "  left the room");
        CloseConsole(); // the rest shows in the game
        return;
    } else if (command == "say") {
        if (!ChatSay(Rest(words, 1)))
            Print(LineKind::Error, words.size() < 2 ? "/say <message>" : "Not sent: no other player is here.");
        return;
    } else if (command == "cg_drawping") {
        OnlineDisplay(words, "cg_drawPing", &Settings::drawPing);
        return;
    } else if (command == "cg_lagometer") {
        OnlineDisplay(words, "cg_lagometer", &Settings::lagometer);
        return;
    } else if (command == "quit") {
        HWND window = GameWindow();
        HWND frame = window ? GetAncestor(window, GA_ROOT) : nullptr;
        LogFlush();
        if (frame)
            PostMessageW(frame, WM_CLOSE, 0, 0); // as the window's close button
        return;
    } else if (command == "god") {
        uint8_t* console = Console();
        uint8_t* var = console ? FindVariable(console + game::kConsoleRegistry, "god") : nullptr;
        if (!var) {
            Print(LineKind::Error, "not available yet: try again in a mission");
            return;
        }
        const bool on = VariableValue(var) != "true";
        SetVariable(console + game::kConsoleRegistry, "god", on ? "true" : "false");
        Print(LineKind::Output, "godmode %s", VariableValue(var) == "true" ? "ON" : "OFF");
        return;
    } else if (command == "give") {
        const std::string what = words.size() >= 2 ? words[1] : "";
        const bool amount = words.size() == 3 && what == "health" && IsNumber(words[2]);
        const float health = amount ? float(atof(words[2].c_str())) : 0.0f;
        if ((what != "health" && what != "force" && what != "all") || (words.size() != 2 && !amount) ||
            (amount && (health < kLeastMaxHealth || health > kMostMaxHealth))) {
            Print(LineKind::Error, "/give <health|force|all>, /give health <%d-%d>", kLeastMaxHealth, kMostMaxHealth);
            return;
        }
        if (!game::CurrentPlayer().valid) {
            Print(LineKind::Error, "no player in the level");
            return;
        }
        if (amount) {
            game::SetPlayerMaxHealth(health);
            Print(LineKind::Output, "  health and its maximum: %.0f", health);
            return;
        }
        if (what != "force")
            game::RefillPlayerHealth();
        if (what != "health" && !game::RefillPlayerForce() && what == "force") {
            Print(LineKind::Error, "this character has no Force");
            return;
        }
        Print(LineKind::Output, "  %s filled", what == "all" ? "health and Force" : what.c_str());
        return;
    } else if (command == "setforceall" || command == "setsaberoffense") {
        const int level = Level(words);
        if (level < 0) {
            Print(LineKind::Error, "/%s <0-3>", command.c_str());
            return;
        }
        const std::string value = std::to_string(level);
        g_Echo = false;
        if (command == "setforceall") {
            RunLine("set forcelevel " + value);
            RunLine("set forcepowerlevel " + value);
        } else {
            RunLine("set combatskilllevel " + value);
        }
        g_Echo = true;
        return;
    } else if (command == "sabercolor") {
        // Jedi Outcast's form (a colour) is the player's own saber; the game's own command of that name
        // (a colour's name, then the colour it becomes) goes to the game.
        if (words.size() == 5 && !IsNumber(words[1]))
            run = line;
        else
            run = "saber" + Rest(words, 1);
    } else if (command == "npc") {
        const std::string what = words.size() > 1 ? words[1] : "";
        if (what == "spawn" && words.size() > 2) {
            run = "spawn" + Rest(words, 2);
        } else if (what == "kill" && words.size() == 3 && words[2] == "all") {
            if (!game::CurrentPlayer().valid)
                Print(LineKind::Error, "no player in the level");
            else
                Print(LineKind::Output, "  %d character(s) fell", game::KillOtherCharacters());
            return;
        } else if (what == "remove") {
            run = "despawn";
        } else if (what == "list") {
            run = "characters";
        } else {
            Print(LineKind::Error, "/npc spawn <class> [<count>] [default|ally|neutral|enemy|riot] [...], /npc kill all, "
                "/npc remove, /npc list");
            return;
        }
    } else if (command == "playermodel") {
        run = "player" + Rest(words, 1);
    } else if (command == "map") {
        if (!Map(words))
            return;
        run = "devmap " + words[1];
    } else if (command == "dir") {
        if (words.size() == 2 && _stricmp(words[1].c_str(), "maps") == 0)
            ListMaps();
        else
            Print(LineKind::Error, "/dir maps");
        return;
    } else if (command == "thereisnospoon") {
        Spoon();
        return;
    } else if (command == "map_restart") {
        run = "restart";
    } else if (command == "timescale") {
        run = words.size() == 2 && IsNumber(words[1]) ? "set timeScale " + words[1] : "get timeScale";
    } else if (command == "notarget") {
        NoTarget(words);
        return;
    } else if (command == "viewpos") {
        ViewPos();
        return;
    } else if (command == "g_spskill") {
        NumberVariable(words, "/g_spskill [<0-3>]", "difficultyLevel", "difficulty", 3, true);
        return;
    } else if (command == "cg_draw2d") {
        NumberVariable(words, "/cg_draw2D [<0-1>]", "hud", "HUD", 1, false);
        return;
    } else if (command == "debugdisplays") {
        DebugDisplays(words);
        return;
    } else if (command == "meminfo") {
        run = "memory";
    } else if (command == "cvarlist") {
        run = "listvars" + Rest(words, 1);
    }
    g_Echo = false;
    RunLine(run);
    g_Echo = true;
}

} // namespace

const std::vector<TypedCommandInfo>& TypedCommands()
{
    static const std::vector<TypedCommandInfo> commands = [] {
        std::vector<TypedCommandInfo> list;
        for (const TypedCommand& command : kTyped)
            list.push_back({ command.name, command.usage ? command.usage : "", command.free });
        std::sort(list.begin(), list.end(), [](const TypedCommandInfo& a, const TypedCommandInfo& b) { return a.name < b.name; });
        return list;
    }();
    return commands;
}

void RunQueuedConsoleCommands()
{
    static bool wasOnline = false;
    const bool online = net::OnlineSession();
    if (online && !wasOnline)
        EndCheats();
    wasOnline = online;
    SpoonFrame();
    AutoExecFrame();
    std::vector<Queued> queue;
    {
        std::lock_guard<std::mutex> lock(g_Lock);
        queue.swap(g_Queue);
    }
    for (const Queued& queued : queue) {
        if (queued.typed)
            RunTyped(queued.line);
        else
            RunLine(queued.line);
    }
}

size_t CopyConsoleLines(size_t first, std::vector<ConsoleLine>& out)
{
    std::lock_guard<std::mutex> lock(g_Lock);
    size_t total = g_Dropped + g_Lines.size();
    size_t start = first < g_Dropped ? g_Dropped : first;
    for (size_t i = start; i < total; ++i)
        out.push_back(g_Lines[i - g_Dropped]);
    return total;
}

void ClearConsole()
{
    std::lock_guard<std::mutex> lock(g_Lock);
    g_Dropped += g_Lines.size();
    g_Lines.clear();
    g_Cleared = true;
}

bool ConsoleCleared()
{
    std::lock_guard<std::mutex> lock(g_Lock);
    bool cleared = g_Cleared;
    g_Cleared = false;
    return cleared;
}

} // namespace swrots::debug
