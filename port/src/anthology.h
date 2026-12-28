// The SvR Anthology build (branch anthology, SVR2011_ANTHOLOGY): the game runs
// SVR Anthology by Yumboy11 - the player's own install, made from their own
// SvR 2011 ISO with Yumboy11's own installer - straight from its folder
// (--game_data_root). Nothing of the Anthology is part of this port, and
// nothing is ever written to its folder.
//
// The build has no mods (no_mods.h is always on), no texture packs and no
// online. The port's changes to string.pac and menu.pac (game_files.cpp) are
// made to copies in UserData\Anthology: string.pac only when it is still the
// original game's, menu.pac when its menu table is (otherwise the Anthology's own is used as it is).
#pragma once

#include <cstdint>
#include <filesystem>

// The game's own function `fn` (a hook's original): in this build Yumboy11's
// version when the port redoes one of his changes in it (tools/anthology_redo.py).
#ifdef SVR2011_ANTHOLOGY
#define SVR2011_IMP(fn) anth_##fn
#else
#define SVR2011_IMP(fn) __imp__##fn
#endif

namespace rex::filesystem {
class VirtualFileSystem;
}
namespace rex::memory {
class Memory;
}

namespace svr2011 {

#ifdef SVR2011_ANTHOLOGY
constexpr bool kAnthology = true;
#else
constexpr bool kAnthology = false;
#endif

// Where the disc files are read from: --game_data_root, else beside the program.
const std::filesystem::path& GameDataFolder();
void SetGameDataFolder(const std::filesystem::path& dir);

// The port's text and menu changes for an Anthology install: copies in
// user_data\Anthology, linked over the game's files (GAME:\pac\...).
void PatchAnthologyFiles(rex::filesystem::VirtualFileSystem* vfs, const std::filesystem::path& user_data);

// menu.pac as the game reads it (the patched copy when there is one).
std::filesystem::path MenuPacFile();
void SetAnthologyMenuPac(const std::filesystem::path& file);

// The hooks that let the original disc program read the Anthology's data
// (docs/ANTHOLOGY_CHANGES.md: each one is Yumboy11's change, redone here).
void InstallAnthology(rex::memory::Memory* memory);

// The game's menu table as it is read (match_types.cpp, sub_82BAA6E8): the
// main menu's Xbox LIVE row hidden - no online in this build - and OPTIONS' BACKGROUNDS and WEAPONS (no mods).
void HideOnlineRows(uint8_t* table, uint32_t size);

// The names Yumboy11 wrote in the English text only (entrances, themes, movies, arenas, superstars): the other languages'
// tables have nothing there, or the original's "SUPERSTAR 04". `text` = the string the game found for `id` (0 or `missing`:
// none); the English name's guest string where his is the only name there is, else 0. In a CREATE AN ENTRANCE list
// (AnthologyEntranceList(true) while it is filled) its own table's names. Report 239faf.
uint32_t AnthologyName(uint8_t* base, uint32_t id, uint32_t text, uint32_t missing);
void AnthologyEntranceList(bool filling);

// Online, texture packs: off in this build (after the settings are loaded).
void ForceAnthologySettings();

}  // namespace svr2011
