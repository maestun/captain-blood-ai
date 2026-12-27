#include "blood.h"
#include <stdio.h>
#include <string.h>

// $18356 and $183fa copy the planet flags, 256 story bytes and 235
// longwords from $16aae. The rest of the 4 KiB file is unused work RAM.
// Byte offsets into the original big-endian image. Keep the two position
// copies distinct so that a damaged save fails validation before installation.
enum {
  SaveSize = 4096,
  SiteBytes = 4,
  HistoryEntryBytes = 2,
  Sites = 0x1c0,
  Destroyed = 0x2c0,
  Landings = 0x3c6,
  SaveRuined = 0x18,
  SavePosition = 0x1a,
  SaveStory = 0x1c,
  SaveBonus = 0x11c,
  SaveMinuteSecond = 0x120,
  SaveClock = 0x124,
  SaveDeadline = 0x126,
  SaveClockPrefix = 0x12c,
  SaveDateHigh = 0x12e,
  SaveDateLow = 0x130,
  SaveHour = 0x132,
  SaveMinute = 0x133,
  SaveSecond = 0x134,
  SaveExtra = 0x136,
  SaveDestructionCount = 0x1b6,
  SavePositionCopy = 0x1b8,
  SaveResident = 0x1ba,
  SaveStatus = 0x1bc,
  SavePassenger = 0x1be,
  SaveDestroyedNext = 0x3c0,
  SaveVisitIndex = 0x3c2,
  SaveVisitedNext = 0x3c4,
  SaveFirst = 0x4c6
};
_Static_assert(Sites + SiteCount * SiteBytes == Destroyed, "site table size");
_Static_assert(Destroyed + HistoryLength * HistoryEntryBytes ==
                   SaveDestroyedNext,
               "destruction history size");
_Static_assert(Landings + HistoryLength * HistoryEntryBytes == SaveFirst,
               "landing history size");

static Byte extra[SaveDestructionCount - SaveExtra];

static unsigned word_at(const Byte* b, int p) { return b[p] * 256u + b[p + 1]; }
static void put(Byte* b, int p, unsigned v) {
  b[p] = v >> 8;
  b[p + 1] = v;
}
static unsigned bcd(unsigned v) { return v / 10 * 16 + v % 10; }
static int site_offset(int i) { return i < 0 ? UINT16_MAX : i * SiteBytes; }
// Site references are byte offsets, with $ffff reserved for an empty slot.
static int site_number(unsigned v) {
  if (v == UINT16_MAX) return -1;
  if (v % SiteBytes || v >= SiteCount * SiteBytes) return -2;
  return (int)(v / SiteBytes);
}

static bool history_offset_valid(unsigned offset) {
  return offset % HistoryEntryBytes == 0 &&
         offset / HistoryEntryBytes < HistoryLength;
}

static void encode(Byte* b, unsigned seconds) {
  Galaxy* g = &galaxy;
  memset(b, 0, SaveSize);
  put(b, SaveRuined, g->ruined ? RuinedFlag : 0);
  put(b, SavePosition, g->position);
  memcpy(b + SaveStory, story, sizeof story);
  put(b, SaveBonus, g->bonus);
  seconds %= SecondsPerDay;
  unsigned h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
  put(b, SaveMinuteSecond, bcd(m) * 256 + bcd(s));
  put(b, SaveClock, game_clock(seconds));
  put(b, SaveDeadline, g->deadline);
  // Preserve the fixed date words written alongside the running BCD time.
  put(b, SaveClockPrefix, 7);
  put(b, SaveDateHigh, 0x1b99);
  put(b, SaveDateLow, 0x1231);
  b[SaveHour] = bcd(h);
  b[SaveMinute] = bcd(m);
  b[SaveSecond] = bcd(s);
  memcpy(b + SaveExtra, extra, sizeof extra);
  put(b, SaveDestructionCount, g->destruction_count);
  put(b, SavePositionCopy, g->position);
  put(b, SaveResident, site_offset(g->resident));
  put(b, SaveStatus, g->status);
  put(b, SavePassenger, site_offset(g->passenger));
  for (int i = 0; i < SiteCount; i++) {
    put(b, Sites + i * SiteBytes, g->site[i][0]);
    put(b, Sites + i * SiteBytes + 2, g->site[i][1]);
  }
  put(b, SaveDestroyedNext, g->destroyed_next * HistoryEntryBytes);
  put(b, SaveVisitIndex, UINT16_MAX);
  put(b, SaveVisitedNext, g->visited_next * HistoryEntryBytes);
  for (int i = 0; i < HistoryLength; i++) {
    put(b, Destroyed + i * HistoryEntryBytes, g->destroyed[i]);
    put(b, Landings + i * HistoryEntryBytes, g->visited[i]);
    if (!g->ruined && g->visited[i] == g->position)
      put(b, SaveVisitIndex, HistoryLength - 1 - i);
  }
  put(b, SaveFirst, site_offset(g->first));
}

// Validate indices and the time fields before replacing any live state.
static bool decode(const Byte* b, unsigned* seconds) {
  Galaxy g = {0};
  g.position = g.target = word_at(b, SavePositionCopy);
  g.resident = site_number(word_at(b, SaveResident));
  g.passenger = site_number(word_at(b, SavePassenger));
  g.first = site_number(word_at(b, SaveFirst));
  if (!g.position || g.position > PositionMask ||
      g.position != word_at(b, SavePosition) || g.resident < -1 ||
      g.passenger < -1 || g.first < -1 ||
      (g.first >= 0 && (g.first > 12 || g.first % 4)))
    return false;
  g.ruined = (word_at(b, SaveRuined) & RuinedFlag) != 0;
  g.destruction_count = word_at(b, SaveDestructionCount);
  g.bonus = word_at(b, SaveBonus);
  g.deadline = word_at(b, SaveDeadline);
  unsigned destroyed = word_at(b, SaveDestroyedNext);
  unsigned visited = word_at(b, SaveVisitedNext);
  if (!history_offset_valid(destroyed) || !history_offset_valid(visited))
    return false;
  g.destroyed_next = destroyed / HistoryEntryBytes;
  g.visited_next = visited / HistoryEntryBytes;
  for (int i = 0; i < SiteCount; i++) {
    g.site[i][0] = word_at(b, Sites + i * SiteBytes);
    g.site[i][1] = word_at(b, Sites + i * SiteBytes + 2);
    if (!g.site[i][1] || g.site[i][1] > PositionMask) return false;
  }
  for (int i = 0; i < HistoryLength; i++) {
    g.destroyed[i] = word_at(b, Destroyed + i * HistoryEntryBytes);
    g.visited[i] = word_at(b, Landings + i * HistoryEntryBytes);
  }
  unsigned time = 0;
  for (int i = 0; i < 3; i++) {
    unsigned v = b[SaveHour + i], n = v / 16 * 10 + v % 16;
    if (v % 16 > 9 || n >= (i ? 60 : 24)) return false;
    time = time * 60 + n;
  }
  memcpy(extra, b + SaveExtra, sizeof extra);
  memcpy(story, b + SaveStory, sizeof story);
  galaxy = g;
  galaxy.status = g.resident < 0 ? 0 : site_status(g.resident);
  *seconds = time;
  return true;
}

bool load_game(const char* path, unsigned* seconds) {
  Byte b[SaveSize];
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  bool ok =
      fread(b, 1, SaveSize, f) == SaveSize && fgetc(f) == EOF && !ferror(f);
  fclose(f);
  if (!ok || !decode(b, seconds)) return false;
  // $1839a refreshes the map lookup after restoring all save blocks.
  // Boarding previously cleared the cached resident but kept the site.
  arrive();
  return true;
}

bool save_game(const char* path, unsigned seconds) {
  char tmp[1024];
  int n = snprintf(tmp, sizeof tmp, "%s.tmp", path);
  if (n < 0 || (unsigned)n >= sizeof tmp) return false;
  Byte b[SaveSize];
  encode(b, seconds);
  FILE* f = fopen(tmp, "wbx");
  if (!f) return false;
  bool ok = fwrite(b, 1, SaveSize, f) == SaveSize;
  if (fclose(f) || !ok || rename(tmp, path)) {
    remove(tmp);
    return false;
  }
  return true;
}

static bool opaque_round_trip(Byte image[SaveSize], unsigned seconds) {
  Byte before[SaveSize], after[SaveSize], state_before[SaveSize];
  Byte opaque[sizeof extra];
  memcpy(opaque, extra, sizeof extra);
  memcpy(before, image, sizeof before);
  for (unsigned i = 0; i < sizeof extra; i++)
    image[SaveExtra + i] = (Byte)(i * 73 + 19);
  if (!decode(image, &seconds)) goto fail;

  encode(after, seconds);
  if (memcmp(image + SaveExtra, after + SaveExtra, sizeof extra)) goto fail;

  // A rejected image must leave the complete serialized state untouched.
  encode(state_before, seconds);
  image[SaveHour] = 0x2a;
  unsigned rejected_seconds = seconds;
  bool rejected = !decode(image, &rejected_seconds);
  encode(after, seconds);
  bool unchanged = rejected && rejected_seconds == seconds &&
                   !memcmp(state_before, after, sizeof after);
  memcpy(extra, opaque, sizeof extra);
  memcpy(image, before, sizeof before);
  return unchanged;

fail:
  memcpy(extra, opaque, sizeof extra);
  memcpy(image, before, sizeof before);
  return false;
}

int state_test(void) {
  Galaxy original = galaxy;
  Byte initial[StoryBytes], b[SaveSize], opaque[sizeof extra];
  memcpy(opaque, extra, sizeof opaque);
  memcpy(initial, story, sizeof initial);
  int site = galaxy.resident;
  if (!contact_begin() || can_board()) return 1;
  story[0] |= 64;
  if (!board() || board() || galaxy.passenger != site ||
      (site_status(site) & 4))
    return 1;
  galaxy.target = 0x0101;
  if (!travel() || galaxy.resident >= 0 || visited()) return 1;
  remember_landing();
  encode(b, 3723);
  if (!disintegrate() || (site_status(site) & 1)) return 1;
  unsigned seconds = 0;
  if (!decode(b, &seconds) || seconds != 3723 || !visited() || !unload())
    return 1;
  if (galaxy.site[site][0] != 0x0101 ||
      galaxy.site[site][1] != original.position)
    return 1;
  if (!destroy_planet() || destroy_planet() || (site_status(site) & 19))
    return 1;
  galaxy.target = 0x0102;
  if (!travel() || !destroy_planet()) return 1;
  galaxy.target = 0x0101;
  if (!travel() || !galaxy.ruined || visited()) return 1;
  galaxy.target = 0x0102;
  if (!travel() || !galaxy.ruined) return 1;
  put(b, SaveVisitedNext, 257);
  if (decode(b, &seconds) || !galaxy.ruined) return 1;
  galaxy = original;
  memcpy(story, initial, sizeof initial);
  galaxy.target = galaxy.site[27][0];
  if (!travel() || !contact_begin()) return 1;
  Record line;
  unsigned last = 0;
  while (contact_reply(NULL, 0, 151, &line)) last = line.offset;
  if (last != 0x442f || !can_board() || rescued() || !board() || !rescued() ||
      galaxy.passenger != -1 || galaxy.deadline != UINT16_MAX || can_board())
    return 1;
  encode(b, 7201);
  story[254] = 0;
  if (!decode(b, &seconds) || !rescued() || seconds != 7201 ||
      galaxy.deadline != UINT16_MAX)
    return 1;
  if (!opaque_round_trip(b, 7201)) return 1;
  puts("Opaque save bytes and rejected-load rollback passed");
  puts("Torka rescue and restore passed");
  galaxy = original;
  memcpy(story, initial, sizeof initial);
  memcpy(extra, opaque, sizeof extra);
  puts("Transport, planet state and save round trip passed");
  return 0;
}
