// The Characters menu (see charmenu.h).

#include "debug/charmenu.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/log.h"
#include "debug/console.h"
#include "game/characters.h"
#include "game/charscreen.h"
#include "game/freecam.h"
#include "game/game.h"
#include "game/pausemenu.h"
#include "game/release.h"
#include "input/controls.h"
#include "kernel/kernel.h"

namespace swrots::debug {

namespace {

// --- What is picked ----------------------------------------------------------------------------------------------

struct Picks {
    std::string className; // empty: each level's own
    std::string costume;   // a costume's name; empty: the usual one
    std::string skin;      // a texture set's name; empty: the usual one
    std::string mesh;      // "folder\file"; empty: the costume's own
    bool operator==(const Picks& other) const
    {
        return className == other.className && costume == other.costume && skin == other.skin && mesh == other.mesh;
    }
};

enum Row { RowClass, RowCostume, RowSkin, RowMesh, RowPlayAs, RowNormal, RowAtOnce, RowCount, RowSide, RowSpawn, RowRemove, kRows };
static_assert(kRows == game::kCharactersRows);
constexpr int kMaxSpawn = 10, kSides = 5, kPage = 10; // kPage: the triggers' step
constexpr const char* kSideWords[] = { "", " ally", " neutral", " enemy", " riot" };

std::atomic<bool> g_Wanted = false, g_Unwanted = false; // the console asked for it, or for its end
ULONGLONG g_WantedBy = 0;           // the pause menu was opened for it: its row is chosen by then
bool g_Open = false;                // game thread: the screen is up and the level is set up for it
Picks g_Picks;
int g_Focus = RowClass;
int g_SpawnCount = 1, g_SpawnSide = 0;

std::vector<std::string> g_Classes, g_Meshes; // cached: the game's lists do not change once filled
std::string g_VariantsOf;
std::vector<std::string> g_Costumes, g_Skins; // of g_VariantsOf

// What the console answered to the menu's last command.
size_t g_LinesSeen = 0;
ConsoleLine g_Answer = {};
ULONGLONG g_AnswerUntil = 0;
ULONGLONG g_NextCommandAt = 0; // a press while the last command is still being done is not another one
constexpr ULONGLONG kCommandMs = 400;
constexpr ULONGLONG kAnswerMs = 8000;

// The preview.
Picks g_PreviewWanted, g_PreviewShown;
bool g_PreviewUpToDate = false;
ULONGLONG g_PreviewChanged = 0;
std::wstring g_PreviewError;
constexpr ULONGLONG kPreviewDelayMs = 350; // the pick rests that long before its character is made
float g_Turn = 0.0f, g_Distance = 115.0f;  // the view of it: turned about it, that far from it
constexpr float kNearest = 45.0f, kFarthest = 260.0f;
constexpr float kEyeHeight = 45.0f, kLookHeight = 38.0f; // a character is about 70 tall
// The two machines that are far taller: seen from as many times farther, and made as many times farther away.
constexpr struct { const char* className; float size; } kTall[] = { { "ICrabDroid", 3.6f }, { "ICloneWalker", 2.4f } };
constexpr float kAside = 0.47f; // the view turned that much (radians) to the left: the character right of the rows

// The level as it was before the menu.
bool g_AiWasDisabled = false;
bool g_Releasing = false; // closed: player 1's input goes back to the game once its buttons are let go
ULONGLONG g_ReleaseBy = 0;

uint8_t* Options()
{
    auto* services = *reinterpret_cast<uint8_t**>(uintptr_t(game::kEngineServices));
    auto* core = services ? *reinterpret_cast<uint8_t**>(services + 0x38) : nullptr;
    return core ? *reinterpret_cast<uint8_t**>(core + 8) : nullptr;
}

void LoadLists()
{
    if (g_Classes.empty())
        for (const std::string& name : game::CharacterClasses(false))
            if (game::ClassHasBody(name.c_str())) // a class whose costumes were all cut is not playable
                g_Classes.push_back(name);
    if (g_Meshes.empty())
        g_Meshes = game::CharacterMeshes("");
}

void LoadVariants()
{
    if (g_VariantsOf == g_Picks.className)
        return;
    g_VariantsOf = g_Picks.className;
    g_Costumes.clear();
    g_Skins.clear();
    if (g_Picks.className.empty())
        return;
    for (const game::Variant& variant : game::ClassVariants(g_Picks.className.c_str()))
        if (variant.onDisc)
            g_Costumes.push_back(variant.name);
    g_Skins = game::ClassTextureSets(g_Picks.className.c_str());
}

std::string* PickOf(int row)
{
    switch (row) {
    case RowClass: return &g_Picks.className;
    case RowCostume: return &g_Picks.costume;
    case RowSkin: return &g_Picks.skin;
    case RowMesh: return &g_Picks.mesh;
    }
    return nullptr;
}

const std::vector<std::string>& ValuesOf(int row)
{
    static const std::vector<std::string> none;
    switch (row) {
    case RowClass: return g_Classes;
    case RowCostume: return g_Costumes;
    case RowSkin: return g_Skins;
    case RowMesh: return g_Meshes;
    }
    return none;
}

// A row's pick as a place in its list: 0 for none, then its values.
int PickIndex(int row)
{
    const std::string* pick = PickOf(row);
    if (!pick || pick->empty())
        return 0;
    const std::vector<std::string>& values = ValuesOf(row);
    for (size_t i = 0; i < values.size(); ++i)
        if (_stricmp(values[i].c_str(), pick->c_str()) == 0)
            return int(i) + 1;
    return 0;
}

void SetPick(int row, int index)
{
    std::string* pick = PickOf(row);
    if (!pick)
        return;
    const std::vector<std::string>& values = ValuesOf(row);
    const std::string value = index >= 1 && index <= int(values.size()) ? values[size_t(index) - 1] : std::string();
    if (row == RowClass && _stricmp(value.c_str(), pick->c_str()) != 0) {
        g_Picks.costume.clear(); // another class: its own costumes and texture sets
        g_Picks.skin.clear();
    }
    *pick = value;
    LoadVariants();
}

bool RowEnabled(int row)
{
    switch (row) {
    case RowCostume: return !g_Picks.className.empty() && !g_Costumes.empty();
    case RowSkin: return !g_Picks.className.empty() && !g_Skins.empty();
    case RowSpawn: return !g_Picks.className.empty();
    case RowRemove: return game::SpawnedCount() > 0;
    case RowNormal: return !game::PlayerIsLevelsOwn(); // nothing to give back
    }
    return true;
}

// What the screen says, in the game's language (its font has these letters as capitals).
struct Words {
    const wchar_t* rows[kRows];
    const wchar_t *levelsOwn, *costumesOwn, *standard, *yes, *no;
    const wchar_t* sides[kSides];
    const wchar_t *pick, *loading, *noMemory, *cannotShow, *turn, *mouse, *stick;
};
const Words& Text()
{
    static const Words english = { { L"Class", L"Costume", L"Textures", L"Mesh", L"Play as this character",
        L"The level's own character", L"At once", L"How many", L"Side", L"Spawn", L"Remove the spawned" },
        L"The level's", L"The costume's", L"Default", L"Yes", L"No", { L"Default", L"Ally", L"Neutral", L"Enemy", L"Riot" },
        L"Pick a class to see it here", L"Loading...", L"Not enough memory for a preview: restart the mission",
        L"This character cannot be shown here", L"Turn", L"Mouse", L"Right stick" };
    static const Words german = { { L"Klasse", L"Kost\u00FCm", L"Texturen", L"Modell", L"Diese Figur spielen",
        L"Figur des Levels", L"Sofort", L"Anzahl", L"Seite", L"Erscheinen lassen", L"Figuren entfernen" },
        L"Wie im Level", L"Wie Kost\u00FCm", L"Standard", L"Ja", L"Nein",
        { L"Standard", L"Verb\u00FCndet", L"Neutral", L"Feind", L"Aufruhr" },
        L"W\u00E4hle eine Klasse, um sie hier zu sehen", L"L\u00E4dt...",
        L"Zu wenig Speicher f\u00FCr die Vorschau: Mission neu starten", L"Diese Figur kann hier nicht gezeigt werden",
        L"Drehen", L"Maus", L"Rechter Stick" };
    static const Words french = { { L"Classe", L"Costume", L"Textures", L"Mod\u00E8le", L"Jouer ce personnage",
        L"Personnage du niveau", L"Imm\u00E9diat", L"Nombre", L"Camp", L"Faire appara\u00EEtre", L"Retirer les personnages" },
        L"Du niveau", L"Du costume", L"Par d\u00E9faut", L"Oui", L"Non",
        { L"Par d\u00E9faut", L"Alli\u00E9", L"Neutre", L"Ennemi", L"\u00C9meute" },
        L"Choisissez une classe pour la voir ici", L"Chargement...",
        L"M\u00E9moire insuffisante pour l'aper\u00E7u : relancez la mission", L"Ce personnage ne peut pas \u00EAtre montr\u00E9 ici",
        L"Tourner", L"Souris", L"Stick droit" };
    static const Words spanish = { { L"Clase", L"Traje", L"Texturas", L"Modelo", L"Jugar con este personaje",
        L"Personaje del nivel", L"Al instante", L"Cantidad", L"Bando", L"Hacer aparecer", L"Quitar los personajes" },
        L"Del nivel", L"Del traje", L"Por defecto", L"S\u00ED", L"No",
        { L"Por defecto", L"Aliado", L"Neutral", L"Enemigo", L"Disturbio" },
        L"Elige una clase para verla aqu\u00ED", L"Cargando...",
        L"No hay memoria para la vista previa: reinicia la misi\u00F3n", L"Este personaje no se puede mostrar aqu\u00ED",
        L"Girar", L"Rat\u00F3n", L"Stick derecho" };
    static const Words italian = { { L"Classe", L"Costume", L"Texture", L"Modello", L"Gioca con lui",
        L"Personaggio del livello", L"Subito", L"Quanti", L"Fazione", L"Fai apparire", L"Rimuovi i personaggi" },
        L"Del livello", L"Del costume", L"Predefinito", L"S\u00EC", L"No",
        { L"Predefinita", L"Alleato", L"Neutrale", L"Nemico", L"Rivolta" },
        L"Scegli una classe per vederla qui", L"Caricamento...",
        L"Memoria insufficiente per l'anteprima: riavvia la missione", L"Questo personaggio non si pu\u00F2 mostrare qui",
        L"Ruota", L"Mouse", L"Stick destro" };
    switch (game::ConsoleLanguage()) {
    case 3: return german;
    case 4: return french;
    case 5: return spanish;
    case 6: return italian;
    default: return english;
    }
}

std::wstring Wide(const std::string& text)
{
    std::wstring wide;
    for (char c : text)
        wide += wchar_t(static_cast<unsigned char>(c));
    return wide;
}

std::wstring RowValue(int row)
{
    const Words& words = Text();
    switch (row) {
    case RowClass: case RowCostume: case RowSkin: case RowMesh: {
        const std::string& pick = *PickOf(row);
        if (pick.empty())
            return row == RowClass ? words.levelsOwn : row == RowMesh ? words.costumesOwn : words.standard;
        // without the classes' "I" (IVader), and a body's folder when its file has the same name (obi\obi)
        if (row == RowClass && pick.size() > 2 && pick[0] == 'I' && pick[1] >= 'A' && pick[1] <= 'Z')
            return Wide(pick.substr(1));
        const size_t slash = pick.find('\\');
        if (row == RowMesh && slash != std::string::npos && pick.substr(0, slash) == pick.substr(slash + 1))
            return Wide(pick.substr(slash + 1));
        return Wide(pick);
    }
    case RowAtOnce: return game::RestartOnChange() ? words.yes : words.no;
    case RowCount: return std::to_wstring(g_SpawnCount);
    case RowSide: return words.sides[g_SpawnSide];
    }
    return std::wstring();
}

// The menu's own commands (run as they are, whatever the console's rules).
std::string PlayerCommand()
{
    if (g_Picks.className.empty() && g_Picks.mesh.empty())
        return "player off";
    std::string line = "player " + (g_Picks.className.empty() ? std::string("-") : g_Picks.className);
    if (!g_Picks.className.empty() && !g_Picks.costume.empty())
        line += " " + g_Picks.costume;
    if (!g_Picks.className.empty() && !g_Picks.skin.empty())
        line += " skin " + g_Picks.skin;
    line += " mesh " + (g_Picks.mesh.empty() ? std::string("off") : g_Picks.mesh);
    return line;
}

std::string SpawnCommand()
{
    std::string line = "spawn " + g_Picks.className;
    if (!g_Picks.costume.empty())
        line += " costume " + g_Picks.costume;
    if (!g_Picks.skin.empty())
        line += " skin " + g_Picks.skin;
    if (!g_Picks.mesh.empty())
        line += " mesh " + g_Picks.mesh;
    line += " count " + std::to_string(g_SpawnCount);
    line += kSideWords[g_SpawnSide];
    return line;
}

void Run(const std::string& command)
{
    std::vector<ConsoleLine> skipped;
    g_LinesSeen = CopyConsoleLines(g_LinesSeen, skipped); // the answer is what comes after
    g_AnswerUntil = 0;
    LOG_INFO("Characters menu: %s", command.c_str());
    QueueConsoleCommand(command);
}

void LoadPicks()
{
    g_Picks = Picks();
    g_Picks.className = game::PlayerClass() ? game::PlayerClass() : "";
    g_Picks.mesh = game::PlayerMesh();
    g_VariantsOf = "\x01"; // looked up again
    LoadVariants();
    if (!g_Picks.className.empty()) {
        const int index = game::ClassVariantIndex(g_Picks.className.c_str(), game::PlayerVariantChoice());
        const std::vector<game::Variant> variants = game::ClassVariants(g_Picks.className.c_str());
        g_Picks.costume = index >= 0 && index < int(variants.size()) ? variants[size_t(index)].name : "";
        g_Picks.skin = game::PlayerSkin();
    }
}

// --- Input -------------------------------------------------------------------------------------------------------

struct Held {
    bool down = false;
    double since = 0, next = 0;
};
// A press, repeated while the button stays down, faster the longer it does.
bool Step(bool down, Held& held, double now)
{
    if (!down) {
        held.down = false;
        return false;
    }
    if (!held.down) {
        held.down = true;
        held.since = now;
        held.next = now + 0.35;
        return true;
    }
    if (now < held.next)
        return false;
    held.next = now + (now - held.since > 2.5 ? 0.04 : now - held.since > 1.2 ? 0.07 : 0.13);
    return true;
}

struct Presses {
    bool up, down, left, right, pageUp, pageDown, accept, back, start;
    float turn, zoom; // -1 to 1
};
Held g_Up, g_Down, g_Left, g_Right, g_PageUp, g_PageDown;
bool g_AcceptWasDown = true, g_BackWasDown = true, g_StartWasDown = true; // as it opens the buttons that chose it are still down

double Seconds()
{
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return double(now.QuadPart) / double(frequency.QuadPart);
}

Presses ReadPresses(bool listening)
{
    Presses p = {};
    const double now = Seconds();
    const input::MenuPad pad = input::ReadMenuPad();
    if (listening) {
        p.up = Step(pad.up, g_Up, now);
        p.down = Step(pad.down, g_Down, now);
        p.left = Step(pad.left, g_Left, now);
        p.right = Step(pad.right, g_Right, now);
        p.pageUp = Step(pad.leftTrigger || pad.white, g_PageUp, now);
        p.pageDown = Step(pad.rightTrigger || pad.black, g_PageDown, now);
        p.accept = pad.a && !g_AcceptWasDown;
        p.back = pad.b && !g_BackWasDown;
        p.start = pad.start && !g_StartWasDown;
        p.turn = pad.lookX;
        p.zoom = pad.lookY;
    }
    g_AcceptWasDown = pad.a;
    g_BackWasDown = pad.b;
    g_StartWasDown = pad.start;
    return p;
}

bool AnyButtonDown()
{
    const input::MenuPad pad = input::ReadMenuPad();
    return pad.a || pad.b || pad.x || pad.y || pad.black || pad.white || pad.leftTrigger || pad.rightTrigger ||
        pad.start || pad.back || pad.up || pad.down || pad.left || pad.right;
}

// --- The menu's moves --------------------------------------------------------------------------------------------

void MoveFocus(int by)
{
    for (int i = 0; i < kRows; ++i) {
        g_Focus = (g_Focus + by + kRows) % kRows;
        if (RowEnabled(g_Focus))
            return;
    }
}

// Whether Left and Right change the row (the others do something when chosen).
bool HasValue(int row) { return !RowValue(row).empty(); }

void ChangeValue(int row, int by)
{
    switch (row) {
    case RowClass: case RowCostume: case RowSkin: case RowMesh: {
        const int count = int(ValuesOf(row).size()) + 1, at = PickIndex(row);
        // one step goes round; a page stops at the ends first
        const int to = at + by;
        SetPick(row, std::abs(by) == 1 ? (to + count) % count : at == 0 && by < 0 ? count - 1 : at == count - 1 && by > 0 ? 0 :
            std::clamp(to, 0, count - 1));
        break;
    }
    case RowAtOnce:
        Run(game::RestartOnChange() ? "autorestart 0" : "autorestart 1");
        break;
    case RowCount:
        g_SpawnCount = std::clamp(g_SpawnCount + by, 1, kMaxSpawn);
        break;
    case RowSide:
        g_SpawnSide = (g_SpawnSide + (by > 0 ? 1 : kSides - 1)) % kSides;
        break;
    }
}

void Activate(int row)
{
    if (!RowEnabled(row))
        return;
    if (row == RowPlayAs || row == RowNormal || row == RowSpawn || row == RowRemove) {
        if (GetTickCount64() < g_NextCommandAt)
            return;
        g_NextCommandAt = GetTickCount64() + kCommandMs;
    }
    switch (row) {
    case RowPlayAs:
        Run(PlayerCommand());
        break;
    case RowNormal:
        g_Picks = Picks();
        LoadVariants();
        Run("player off");
        break;
    case RowSpawn:
        Run(SpawnCommand());
        break;
    case RowRemove:
        Run("despawn");
        break;
    default:
        ChangeValue(row, 1);
        break;
    }
}

void Handle(const Presses& p)
{
    const int before = g_Focus;
    if (p.up)
        MoveFocus(-1);
    if (p.down)
        MoveFocus(1);
    if (g_Focus != before) {
        game::FocusCharactersRow(g_Focus);
        game::PlayMenuSound(0);
    }
    const int by = p.left ? -1 : p.right ? 1 : p.pageUp ? -kPage : p.pageDown ? kPage : 0;
    if (by && HasValue(g_Focus) && RowEnabled(g_Focus)) {
        ChangeValue(g_Focus, by);
        game::PlayMenuSound(0);
    }
    if (p.accept) {
        Activate(g_Focus);
        game::PlayMenuSound(1);
    }
}

// --- The view of the preview --------------------------------------------------------------------------------------

struct Vec {
    float x, y, z;
};
Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator*(Vec a, float s) { return { a.x * s, a.y * s, a.z * s }; }
Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
Vec Unit(Vec a)
{
    const float length = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
    return length > 1e-6f ? a * (1.0f / length) : Vec{ 0, 0, 1 };
}

float SizeOf(const std::string& className)
{
    for (const auto& tall : kTall)
        if (_stricmp(tall.className, className.c_str()) == 0)
            return tall.size;
    return 1.0f;
}

// The camera's placement (rows: right, up, forward, position): in front of the preview, turned about it by the
// right stick, looking at it a little to the left so that it stands in the right half of the picture (the menu has the
// left one).
bool PreviewCamera(float rows[16], float)
{
    float placement[16];
    if (!g_Open || !game::PreviewPlacement(placement))
        return false;
    const float size = SizeOf(g_PreviewShown.className);
    const Vec position = { placement[12], placement[13], placement[14] };
    const Vec up = { 0.0f, 1.0f, 0.0f };
    Vec front = Unit(Vec{ placement[8], 0.0f, placement[10] }); // where it faces, level with the ground
    const float c = std::cos(g_Turn), s = std::sin(g_Turn);
    front = { front.x * c + front.z * s, 0.0f, -front.x * s + front.z * c };
    const Vec eye = position + front * (g_Distance * size) + up * (kEyeHeight * size);
    Vec forward = Unit(position + up * (kLookHeight * size) - eye);
    Vec right = Unit(Cross(up, forward));
    forward = Unit(forward * std::cos(kAside) - right * std::sin(kAside));
    right = Unit(Cross(up, forward));
    const Vec above = Cross(forward, right);
    const Vec out[4] = { right, above, forward, eye };
    std::memset(rows, 0, sizeof(float) * 16);
    for (int r = 0; r < 4; ++r) {
        rows[r * 4 + 0] = out[r].x;
        rows[r * 4 + 1] = out[r].y;
        rows[r * 4 + 2] = out[r].z;
    }
    rows[15] = 1.0f;
    return true;
}

// The character the picks make: the picked class, or the level's own in the picked mesh.
Picks PreviewOf(const Picks& picks)
{
    Picks preview = picks;
    if (preview.className.empty() && !preview.mesh.empty()) {
        const game::PlayerInfo player = game::CurrentPlayer();
        if (player.valid && game::RegisteredClassName(player.className.c_str()))
            preview.className = game::RegisteredClassName(player.className.c_str());
    }
    if (preview.className.empty())
        preview = Picks();
    return preview;
}

void UpdatePreview()
{
    const Picks wanted = PreviewOf(g_Picks);
    const ULONGLONG now = GetTickCount64();
    if (!(wanted == g_PreviewWanted)) {
        g_PreviewWanted = wanted;
        g_PreviewChanged = now;
        g_PreviewUpToDate = false;
    }
    if (g_PreviewUpToDate || now - g_PreviewChanged < kPreviewDelayMs)
        return;
    g_PreviewUpToDate = true;
    g_PreviewShown = wanted;
    g_PreviewError.clear();
    game::RemovePreview();
    if (wanted.className.empty())
        return;
    // Each character made loads its model: not with the Xbox's memory nearly full.
    const kernel::MemoryUsage memory = kernel::QueryMemoryUsage();
    if (memory.contiguousSize && memory.contiguousUsed > memory.contiguousSize / 100 * 92) {
        g_PreviewError = Text().noMemory;
        return;
    }
    std::string error;
    if (!game::SpawnPreview(wanted.className.c_str(), wanted.costume, wanted.skin, wanted.mesh, SizeOf(wanted.className), error)) {
        g_PreviewError = Text().cannotShow;
        LOG_INFO("Characters menu: no preview of %s (%s)", wanted.className.c_str(), error.c_str());
    }
}

// --- What the screen shows ----------------------------------------------------------------------------------------

// The first key of the action that presses a controller input, as controls.ini names it.
std::wstring KeyFor(const char* button)
{
    for (int i = 0; i < input::ActionCount(); ++i)
        if (std::strcmp(input::ActionButton(i), button) == 0 && !input::ActionKeyList(i).empty())
            return Wide(input::KeyName(input::ActionKeyList(i)[0]));
    return std::wstring();
}

// The line under the rows when nothing else is to be said: the buttons the screen's own prompts do not show.
std::wstring Hint()
{
    std::wstring less = L"LT", more = L"RT", turn = Text().stick;
    if (input::KeyboardPrompts()) {
        less = KeyFor("Left trigger");
        more = KeyFor("Right trigger");
        turn = input::MouseIsRightStick() ? Text().mouse : L"";
    } else if (input::PlayStationPrompts()) {
        less = L"L2";
        more = L"R2";
    }
    std::wstring hint;
    if (!less.empty() && !more.empty())
        hint = less + L" / " + more + L": -/+" + std::to_wstring(kPage);
    if (!turn.empty())
        hint += (hint.empty() ? L"" : L"   ") + turn + L": " + Text().turn;
    return hint;
}

void ShowRows()
{
    for (int row = 0; row < kRows; ++row) {
        game::CharactersRow shown = { Text().rows[row], RowValue(row), RowEnabled(row) };
        if (row == RowRemove && game::SpawnedCount() > 0)
            shown.label += L" (" + std::to_wstring(game::SpawnedCount()) + L")";
        game::SetCharactersRow(row, shown);
    }
    std::vector<ConsoleLine> lines;
    g_LinesSeen = CopyConsoleLines(g_LinesSeen, lines);
    for (const ConsoleLine& line : lines) {
        const size_t from = line.text.find_first_not_of(' ');
        if (from == std::string::npos || line.text[from] == '>' || (line.kind != LineKind::Output && line.kind != LineKind::Error))
            continue;
        g_Answer = { line.kind, line.text.substr(from) };
        g_AnswerUntil = GetTickCount64() + kAnswerMs;
    }
    if (GetTickCount64() < g_AnswerUntil)
        game::SetCharactersStatus(Wide(g_Answer.text), g_Answer.kind == LineKind::Error);
    else if (!g_PreviewError.empty())
        game::SetCharactersStatus(g_PreviewError, true);
    else if (!g_PreviewUpToDate)
        game::SetCharactersStatus(Text().loading, false);
    else if (g_Picks.className.empty() && g_Picks.mesh.empty())
        game::SetCharactersStatus(Text().pick, false);
    else
        game::SetCharactersStatus(Hint(), false);
    game::ShowCharactersRows(true);
}

// --- Opening and closing ------------------------------------------------------------------------------------------

// The screen came up: the level under it stays paused, but is shown sharp and seen from the preview's side; only the
// preview is updated (game::UpdateWhilePaused), without its AI. Player 1's input is the menu's.
void Enter()
{
    g_Open = true;
    LoadLists();
    LoadPicks();
    g_Focus = RowClass;
    g_AcceptWasDown = g_BackWasDown = g_StartWasDown = true;
    g_Turn = 0.0f;
    g_Distance = 115.0f;
    g_PreviewWanted = g_PreviewShown = Picks();
    g_PreviewUpToDate = true; // nothing shown, nothing wanted yet: UpdatePreview sees the picks
    g_PreviewError.clear();
    std::vector<ConsoleLine> skipped;
    g_LinesSeen = CopyConsoleLines(g_LinesSeen, skipped);
    g_AnswerUntil = 0;
    uint8_t* options = Options();
    if (options)
        g_AiWasDisabled = options[game::kOptionsAiDisabled] != 0;
    if (options)
        options[game::kOptionsAiDisabled] = 1;
    g_Releasing = false;
    input::HoldPlayerInputForMenu(true);
    game::ForgetPausedCharacters(); // (those made before had the running game's own updates)
    game::ShowPausedLevelSharp(true);
    game::SetCameraOverride(&PreviewCamera);
    LOG_INFO("Characters menu: open");
}

void EnableAi()
{
    if (uint8_t* options = Options())
        options[game::kOptionsAiDisabled] = g_AiWasDisabled ? 1 : 0;
}

enum class LeftFor { PauseMenu, Game, Nothing }; // Nothing: the level went

void Leave(LeftFor where)
{
    g_Open = false;
    game::SetCameraOverride(nullptr);
    game::ShowCharactersRows(false);
    if (where == LeftFor::Nothing) {
        g_Releasing = false;
        input::HoldPlayerInputForMenu(false);
    } else {
        game::RemovePreview();
        game::UpdateWhilePaused(0.0f); // the preview goes now: nothing else would take it away while paused
        EnableAi();
        if (where == LeftFor::PauseMenu)
            game::ShowPausedLevelSharp(false);
        // the button that closed it is still down: the game gets player 1's input back once it is let go
        g_Releasing = true;
        g_ReleaseBy = GetTickCount64() + 1500;
    }
    game::ForgetPausedCharacters();
    LOG_INFO("Characters menu: closed");
}

} // namespace

bool CharactersMenuOffered()
{
    return CheatsEnabled() && game::PlayerObject() != nullptr;
}

void OpenCharactersMenu() { g_Wanted = true; }
void CloseCharactersMenu() { g_Unwanted = true; }
bool CharactersMenuOpen() { return g_Open; }

bool AiDisabled()
{
    const uint8_t* options = Options();
    return options && (g_Open ? g_AiWasDisabled : options[game::kOptionsAiDisabled] != 0);
}

bool SetAiDisabled(bool disabled)
{
    uint8_t* options = Options();
    if (!options)
        return false;
    if (g_Open)
        g_AiWasDisabled = disabled; // given back when the menu closes
    else
        options[game::kOptionsAiDisabled] = disabled ? 1 : 0;
    return true;
}

void CharactersMenuFrame(bool listening)
{
    static double lastFrame = 0;
    const double now = Seconds();
    const float dt = std::clamp(float(now - lastFrame), 0.0f, 0.1f);
    lastFrame = now;

    if (g_Releasing && (!AnyButtonDown() || GetTickCount64() >= g_ReleaseBy)) {
        g_Releasing = false;
        input::HoldPlayerInputForMenu(false);
    }
    const bool playable = game::PlayerObject() != nullptr, up = game::CharactersScreenUp();

    // Asked for by the console: the pause menu, then its row.
    if (g_Wanted.exchange(false) && !up) {
        if (playable && !game::CutscenePlaying() && (game::PauseMenuUp() || game::OpenPauseMenu()))
            g_WantedBy = GetTickCount64() + 1500;
        else
            AddConsoleLine(LineKind::Error, "The Characters menu opens during a story mission, outside cutscenes.");
    }
    if (g_WantedBy) {
        if (up || game::ChooseCharactersRow()) {
            g_WantedBy = 0;
        } else if (GetTickCount64() >= g_WantedBy) {
            g_WantedBy = 0;
            AddConsoleLine(LineKind::Error, "The Characters menu is not in this pause menu (are the cheats on?).");
        }
    }

    const bool unwanted = g_Unwanted.exchange(false);
    if (!g_Open) {
        if (up && playable)
            Enter();
        else
            return;
    } else if (!up) { // the level went (a restart, another level), or another screen came (Game Over)
        Leave(!playable ? LeftFor::Nothing : game::PauseMenuUp() ? LeftFor::PauseMenu : LeftFor::Game);
        return;
    }
    const Presses presses = ReadPresses(listening);
    if (!playable || presses.start || unwanted || game::CutscenePlaying()) { // on with the game
        Leave(playable ? LeftFor::Game : LeftFor::Nothing);
        game::ShowPausedLevelSharp(false); // as Resume Game expects it
        game::ResumeFromPauseMenu();
        return;
    }
    if (presses.back) {
        game::LeaveCharactersScreen();
        Leave(LeftFor::PauseMenu);
        return;
    }
    Handle(presses);
    g_Turn += presses.turn * 2.4f * dt;
    g_Distance = std::clamp(g_Distance * std::exp(-presses.zoom * 1.5f * dt), kNearest, kFarthest);
    UpdatePreview();
    game::UpdateWhilePaused(dt);
    ShowRows();
}

} // namespace swrots::debug
