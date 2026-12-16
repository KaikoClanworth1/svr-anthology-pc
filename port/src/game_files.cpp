// The PC port's changes to the installed disc files, made at startup (once;
// a patched file is left alone), so an install from the launcher needs no
// extra tools. The same changes as tools/patch_strings.py and
// tools/patch_menu.py (keep them in sync):
//   pac/string.pac     console wording -> PC wording (dlc.cpp's table)
//   pac/menu/menu.pac  CONTROLS, GRAPHICS, LANGUAGE, BACKGROUNDS and WEAPONS in MY WWE -> OPTIONS, ACHIEVEMENTS in MY WWE,
//                      EXIT in the main menu (the port supplies their labels,
//                      menu_hooks.cpp)
#include "game_files.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <utility>
#include <vector>

#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>

#include "anthology.h"
#include "dlc.h"

namespace {

// menu.pac: MFLO/0000 is a table of 0x74-byte records (big-endian):
// +0x00 label string id, +0x04 description id, +0x18 group, +0x1C node id
// (ascending: the game finds a node by binary search), +0x3C flags (2 = last
// of its group), +0x40 "NEW" badge / skip bit (+0x41 bit 0).
constexpr size_t kMflo = 0x25F000, kMfloSlot = 0x6800, kRec = 0x74, kFirst = kMflo + 0x28;

uint32_t Be32(const std::vector<uint8_t>& d, size_t o) {
  return uint32_t(d[o]) << 24 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 8 | d[o + 3];
}
void SetBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v);
}

bool DropSkipped(std::vector<uint8_t>& d, uint32_t label, uint32_t group) {
  const uint32_t total = Be32(d, kMflo + 4);
  for (uint32_t i = 0; i < total; ++i) {
    const size_t o = kFirst + i * kRec;
    if (Be32(d, o) != label || Be32(d, o + 0x18) != group) continue;
    if (!(d[o + 0x41] & 1) || (Be32(d, o + 0x3C) & 2)) continue;
    const size_t end = kFirst + total * kRec;
    std::memmove(&d[o], &d[o + kRec], end - o - kRec);
    std::memset(&d[end - kRec], 0, kRec);
    SetBe32(&d[kMflo + 4], total - 1);
    return true;
  }
  return false;
}

// A hidden record that is its group's last (the game skips it): out, the
// record before it becomes the group's last.
bool DropSkippedLast(std::vector<uint8_t>& d, uint32_t label, uint32_t group) {
  const uint32_t total = Be32(d, kMflo + 4);
  for (uint32_t i = 1; i < total; ++i) {
    const size_t o = kFirst + i * kRec, prev = o - kRec;
    if (Be32(d, o) != label || Be32(d, o + 0x18) != group) continue;
    if (!(d[o + 0x41] & 1) || !(Be32(d, o + 0x3C) & 2) || Be32(d, prev + 0x18) != group) return false;
    SetBe32(&d[prev + 0x3C], Be32(d, prev + 0x3C) | 2);
    const size_t end = kFirst + total * kRec;
    std::memmove(&d[o], &d[o + kRec], end - o - kRec);
    std::memset(&d[end - kRec], 0, kRec);
    SetBe32(&d[kMflo + 4], total - 1);
    return true;
  }
  return false;
}

// The record with this label in this group (0: none).
size_t Find(const std::vector<uint8_t>& d, uint32_t label, uint32_t group) {
  const uint32_t total = Be32(d, kMflo + 4);
  for (uint32_t i = 0; i < total; ++i) {
    const size_t o = kFirst + i * kRec;
    if (Be32(d, o) == label && Be32(d, o + 0x18) == group) return o;
  }
  return 0;
}

constexpr uint32_t kNoText = 0x05F5E0FF;

// A new last entry of `group` after `after_label`: a copy of `template_label`
// (0: of that entry) with the label and description ids, and the node id of
// the entry before it (keeps the ids in order).
bool AddEntry(std::vector<uint8_t>& d, uint32_t after_label, uint32_t group, uint32_t new_label,
              uint32_t template_label = 0, uint32_t description = kNoText) {
  const uint32_t total = Be32(d, kMflo + 4);
  const size_t anchor = Find(d, after_label, group);
  if (!anchor || !(Be32(d, anchor + 0x3C) & 2)) return false;
  const size_t source = template_label ? Find(d, template_label, group) : anchor;
  if (!source) return false;
  const size_t end = kFirst + total * kRec;
  if (end + kRec > kMflo + kMfloSlot) return false;
  uint8_t rec[kRec];
  std::memcpy(rec, &d[source], kRec);
  SetBe32(rec + 0x00, new_label);
  SetBe32(rec + 0x04, description);
  SetBe32(rec + 0x1C, Be32(d, anchor + 0x1C));
  SetBe32(rec + 0x3C, Be32(d, source + 0x3C) | 2);  // the group's last
  SetBe32(rec + 0x40, 0);                           // no "NEW" badge
  SetBe32(&d[anchor + 0x3C], Be32(d, anchor + 0x3C) & ~2u);
  const size_t at = anchor + kRec;
  std::memmove(&d[at + kRec], &d[at], end - at);
  std::memcpy(&d[at], rec, kRec);
  SetBe32(&d[kMflo + 4], total + 1);
  SetBe32(&d[kMflo + 8], Be32(d, kMflo + 8) + 1);
  return true;
}

// ACHIEVEMENTS (v1.0-v1.0.3) kept TEAM MANAGEMENT's node id (0x1A) after
// OPTIONS (0x1C): out of order, the game's binary search couldn't find
// OPTIONS, so B did nothing in MY WWE -> OPTIONS (no parent). It takes
// OPTIONS' id. True when changed.
bool FixNodeOrder(std::vector<uint8_t>& d) {
  const size_t options = Find(d, 0xA030, 0x05), achievements = Find(d, 0xAFC2, 0x05);
  if (!options || !achievements || Be32(d, achievements + 0x1C) == Be32(d, options + 0x1C)) return false;
  SetBe32(&d[achievements + 0x1C], Be32(d, options + 0x1C));
  return true;
}

// True when the table has the port's rows (now, or already).
bool PatchMenu(const std::filesystem::path& file) {
  std::vector<uint8_t> d;
  {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    d.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  if (d.size() < kMflo + kMfloSlot) return false;
  // The table's header (records, shown records): the disc's, after each patch
  // (v0.1-v0.3: GRAPHICS, EXIT; + ACHIEVEMENTS; v1.0.4: + LANGUAGE; v2.0.3:
  // + JUKEBOX; v2.0.5: + CONTROLS; v2.0.6: + BACKGROUNDS; v2.1.4: + WEAPONS). Each step takes the table from one
  // state to the next.
  auto state = [&] { return std::pair(Be32(d, kMflo + 4), Be32(d, kMflo + 8)); };
  constexpr uint32_t kBackgroundsLabel = 0x0FA0B200;  // (v2.0.6: BACKGROUNDS - below)
  constexpr uint32_t kWeaponsLabel = 0x0FA0B201;      // (v2.1.4: WEAPONS - below)
  using State = std::pair<uint32_t, uint32_t>;
  const State before = state();
  const bool node_fixed = FixNodeOrder(d);  // (v1.0.4)
  auto fail = [&] { REXLOG_WARN("{}: unexpected menu table; not patched", file.string()); return false; };
  // Room for the records: hidden ones (never shown) go, the main menu's second
  // ONLINE and a NEW SUPERSTAR copy; the table can't move (tools/patch_menu.py).
  if (state() == State(0xE4, 0xDC)) {
    if (!DropSkipped(d, 0xA02E, 0x01) || !AddEntry(d, 0xA050, 0x11, 0xAFC0) ||  // GRAPHICS after CHEAT CODES
        !AddEntry(d, 0xA04B, 0x01, 0xAFC1))                                       // EXIT after SHOP
      return fail();
  }
  if (state() == State(0xE5, 0xDE)) {
    if (!Find(d, 0xAFC0, 0x11) || !DropSkipped(d, 0xA47E, 0x0E) ||
        !AddEntry(d, 0xA030, 0x05, 0xAFC2, 0xA0BD, 0xAFC3))  // ACHIEVEMENTS after OPTIONS
      return fail();
  }
  if (state() == State(0xE5, 0xDF)) {
    if (!Find(d, 0xAFC2, 0x05) || !DropSkipped(d, 0xA47F, 0x0E) || !AddEntry(d, 0xAFC0, 0x11, 0xAFC4))
      return fail();  // LANGUAGE after GRAPHICS
  }
  if (state() == State(0xE5, 0xE0)) {
    if (!Find(d, 0xAFC4, 0x11) || !DropSkipped(d, 0xA480, 0x0E) ||
        !AddEntry(d, 0xAFC2, 0x05, 0xAFC5, 0xA0BD, 0xAFC6))  // JUKEBOX after ACHIEVEMENTS
      return fail();
  }
  if (state() == State(0xE5, 0xE1)) {
    // (v2.0.5) CONTROLS above GRAPHICS: one more copy after LANGUAGE (another
    // hidden NEW SUPERSTAR copy goes), then the three port rows relabelled in
    // order CONTROLS, GRAPHICS, LANGUAGE (all copies of CHEAT CODES - only
    // their labels differ: the same bytes as tools/patch_menu.py makes).
    if (!Find(d, 0xAFC5, 0x05) || !DropSkipped(d, 0xA481, 0x0E) || !AddEntry(d, 0xAFC4, 0x11, 0xAFC7))
      return fail();
    const size_t graphics = Find(d, 0xAFC0, 0x11), language = Find(d, 0xAFC4, 0x11), controls = Find(d, 0xAFC7, 0x11);
    if (!graphics || !language || !controls) return fail();
    SetBe32(&d[graphics], 0xAFC7);
    SetBe32(&d[language], 0xAFC0);
    SetBe32(&d[controls], 0xAFC4);
  }
  if (state() == State(0xE5, 0xE2)) {
    // (v2.0.6) BACKGROUNDS after LANGUAGE (a copy of it); one more hidden NEW
    // SUPERSTAR copy goes. Its label id is outside the game's string ids
    // (menu_hooks.cpp supplies the text; 0xAFC8 is the game's own: the help bar's A).
    if (!Find(d, 0xAFC7, 0x11) || !DropSkipped(d, 0xA482, 0x0E) || !AddEntry(d, 0xAFC4, 0x11, kBackgroundsLabel))
      return fail();
  }
  if (state() == State(0xE5, 0xE3)) {
    // (v2.1.4) WEAPONS after BACKGROUNDS (a copy of it); the last hidden NEW
    // SUPERSTAR copy in CREATE goes (its group's last: the one before it takes that).
    if (!Find(d, kBackgroundsLabel, 0x11) || !DropSkippedLast(d, 0xA483, 0x0E) ||
        !AddEntry(d, kBackgroundsLabel, 0x11, kWeaponsLabel))
      return fail();
  }
  if (state() != State(0xE5, 0xE4) || !Find(d, 0xAFC5, 0x05) || !Find(d, 0xAFC7, 0x11) || !Find(d, kWeaponsLabel, 0x11))
    return fail();
  if (state() == before && !node_fixed) return true;  // patched already
  const auto tmp = file.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
    if (!out) return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, file, ec);
  if (!ec) REXLOG_INFO("{}: {}", file.string(), state() == before ? "MY WWE -> OPTIONS back fixed (node order)"
                                                                 : "added CONTROLS, GRAPHICS, LANGUAGE, BACKGROUNDS, WEAPONS, ACHIEVEMENTS, JUKEBOX and EXIT");
  return !ec;
}

}  // namespace

namespace svr2011 {

void PatchGameFiles(const std::filesystem::path& game_dir) {
  if (kAnthology) return;  // (PatchAnthologyFiles: never the Anthology's own files)
  PatchOnlineStrings(game_dir / "pac" / "string.pac");
  PatchMenu(game_dir / "pac" / "menu" / "menu.pac");
}

void PatchAnthologyFiles(rex::filesystem::VirtualFileSystem* vfs, const std::filesystem::path& user_data) {
  if (!kAnthology || !vfs) return;
  namespace fs = std::filesystem;
  // Test aid: SVR2011_ANTHOLOGY_EXTRA=<folder> - that folder as GAME:\anthx (e.g. a pac list for
  // SVR2011_TEST_PLIST=anthx, made outside the Anthology's folder).
  if (const char* x = std::getenv("SVR2011_ANTHOLOGY_EXTRA"); x && *x) {
    auto dev = std::make_unique<rex::filesystem::HostPathDevice>("\\ANTHOLOGYX", fs::u8path(x), true);
    if (dev->Initialize() && vfs->RegisterDevice(std::move(dev)))
      vfs->RegisterSymbolicLink("\\Device\\Harddisk0\\Partition1\\anthx", "\\ANTHOLOGYX");
  }
  // The original game's files (size, FNV-1a 64) get the port's changes; an Anthology file that differs is the
  // Anthology's and is used as it is - but menu.pac: Yumboy11's differs from the disc's by one byte of its
  // directory, the menu table is the disc's, so a copy of his takes the port's rows too (GRAPHICS, CONTROLS...:
  // players' reports, 16 Dec). PatchMenu checks the table; one it doesn't know is used as it is.
  struct Original {
    const char* rel;
    uintmax_t size;
    uint64_t fnv;
  };
  static constexpr Original kOriginals[] = {
      {"pac/string.pac", 30156800, 0xebfd45bed15ff5c3ull},
      {"pac/menu/menu.pac", 2537472, 0x5bbcd185be68f036ull},
  };
  const fs::path out = user_data / "Anthology";
  std::vector<const Original*> linked;
  for (const Original& o : kOriginals) {
    const fs::path src = GameDataFolder() / fs::u8path(o.rel), dst = out / fs::u8path(o.rel);
    std::error_code ec;
    std::vector<uint8_t> d;
    if (fs::file_size(src, ec) == o.size && !ec) {
      std::ifstream in(src, std::ios::binary);
      d.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint8_t b : d) h = (h ^ b) * 0x100000001b3ull;
    const bool menu = fs::path(o.rel).filename() == "menu.pac";
    if (d.size() != o.size || (h != o.fnv && !menu)) {
      REXLOG_INFO("[svr2011] anthology: {} is the Anthology's own - used as it is", o.rel);
      fs::remove(dst, ec);
      continue;
    }
    // (a fresh copy each start: the patchers then take it to the current state)
    fs::create_directories(dst.parent_path(), ec);
    const fs::path tmp = dst.string() + ".tmp";
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
      if (!f) continue;
    }
    fs::rename(tmp, dst, ec);
    if (ec) continue;
    if (!menu) {
      PatchOnlineStrings(dst);
    } else {
      if (!PatchMenu(dst)) {
        REXLOG_WARN("[svr2011] anthology: {}'s menu table is not one the port knows - used as it is", o.rel);
        fs::remove(dst, ec);
        continue;
      }
      SetAnthologyMenuPac(dst);
    }
    linked.push_back(&o);
  }
  if (linked.empty()) return;
  // The copies over the game's files: a device of their own (made after they are written).
  auto device = std::make_unique<rex::filesystem::HostPathDevice>("\\ANTHOLOGYPC", out, true);
  if (!device->Initialize() || !vfs->RegisterDevice(std::move(device))) {
    REXLOG_WARN("[svr2011] anthology: could not mount {}", out.string());
    SetAnthologyMenuPac({});
    return;
  }
  for (const Original* o : linked) {
    std::string rel = o->rel;
    for (char& c : rel)
      if (c == '/') c = '\\';
    // (a link for one file is only found by the path the game opens it with - virtual_file_system.cpp OpenFile: it
    // opens D:\pac\..., so the drive's names too, not only what they stand for)
    for (const char* root : {"d:\\", "game:\\", "\\Device\\Harddisk0\\Partition1\\"})
      vfs->RegisterSymbolicLink(root + rel, "\\ANTHOLOGYPC\\" + rel);
    REXLOG_INFO("[svr2011] anthology: {} with the port's changes (a copy in {})", o->rel, out.string());
  }
}

}  // namespace svr2011
