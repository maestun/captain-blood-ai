#include "blood.h"
#include <string.h>
#include <stdio.h>

Galaxy galaxy;

// $1afe0. The first encounter follows the player to an unoccupied
// destination until the first contact routine releases it at $18de6.
void arrive(void) {
  Galaxy* g = &galaxy;
  g->ruined = false;
  g->resident = -1;
  g->status = 0;
  for (int i = SiteCount - 1; i >= 0; i--) {
    if ((g->site[i][0] & PositionMask) != g->position) continue;
    if (g->site[i][0] & RuinedFlag) {
      g->ruined = true;
      return;
    }
    // $1b054 records the site even when its occupant is aboard. Its
    // status still controls detection on the approach to this planet.
    g->resident = i;
    break;
  }
  if (g->resident < 0) {
    for (int i = 0; i < HistoryLength; i++)
      if (g->destroyed[i] == (g->position | RuinedFlag)) {
        g->ruined = true;
        return;
      }
  }
  if (g->resident < 0 && g->first >= 0) {
    g->resident = g->first;
    g->site[g->first][0] = g->site[g->first][1] = g->position;
  }
  if (g->resident >= 0) g->status = site_status(g->resident);
}

// $16968. XBIOS Random returns a long, of which only the low word is used.
bool generate_world(int (*random_word)(void)) {
  Galaxy* g = &galaxy;
  *g = (Galaxy){.passenger = -1, .deadline = 120 * ClockMinute};
  memset(g->visited, 255, sizeof g->visited);
  int next = SiteCount - 1;
  while (next >= 0) {
    int r = random_word();
    if (r < 0) return false;
    uint16_t p = (uint16_t)r >> 1;
    if ((Byte)p <= 8 || (Byte)p > 247 || p <= 0x1400 || p > 0x7800) continue;
    int i = SiteCount - 1;
    while (i > next && g->site[i][0] != p) i--;
    // A duplicate restarts the entire table, consuming a new sequence of random
    // words.
    if (i > next) {
      next = SiteCount - 1;
      continue;
    }
    g->site[next][0] = g->site[next][1] = p;
    next--;
  }
  int r = random_word();
  if (r < 0) return false;
  g->first = (r & 0x30) / 4;
  g->target = g->position = g->site[g->first][0];
  arrive();
  return true;
}

bool travel(void) {
  if (!galaxy.target || galaxy.target == galaxy.position) return false;
  galaxy.position = galaxy.target;
  arrive();
  return true;
}

// Map coordinates wrap at the edges for keyboard input. The mouse
// instead clamps to the side margins and ignores the cockpit above and below.
void map_move(int dx, int dy) {
  int x = (galaxy.target + dx) & (PanelWidth - 1);
  int y = ((galaxy.target >> 8) + dy) & (ViewHeight - 1);
  galaxy.target = (y << 8) | x;
}

static uint16_t map_position(int x, int y) {
  if (y < ViewTop || y > ViewBottom) return UINT16_MAX;
  x -= PanelLeft;
  if (x < 0) x = 0;
  if (x >= PanelWidth) x = PanelWidth - 1;
  return ((ViewBottom - y) << 8) | x;
}

void map_select(int x, int y) {
  uint16_t position = map_position(x, y);
  if (position != UINT16_MAX) galaxy.target = position;
}

// Nine scan lines per decimal glyph, $17cf8. Repeated rows are expanded
// here in the same order used by the planar text blitter at $17da0.
static void digits_at(uint32_t* dst, int x, int y, unsigned n, int length) {
  static const Byte digits[11][9] = {{127, 99, 99, 99, 99, 99, 99, 99, 127},
                                     {28, 12, 12, 12, 12, 12, 12, 12, 30},
                                     {127, 3, 3, 3, 127, 96, 96, 96, 127},
                                     {127, 3, 3, 3, 63, 3, 3, 3, 127},
                                     {99, 99, 99, 99, 127, 3, 3, 3, 3},
                                     {127, 96, 96, 96, 127, 3, 3, 3, 127},
                                     {127, 96, 96, 96, 127, 99, 99, 99, 127},
                                     {127, 3, 3, 3, 3, 3, 3, 3, 3},
                                     {127, 99, 99, 99, 127, 99, 99, 99, 127},
                                     {127, 99, 99, 99, 127, 3, 3, 3, 127},
                                     {0, 0, 0, 0, 0, 0, 0, 0, 127}};
  for (int d = length - 1; d >= 0; d--, n /= 10)
    for (int r = 0; r < 9; r++)
      for (int c = 0; c < 8; c++)
        dst[(y + r) * W + x + d * 8 + c] =
            (digits[length == 6 && !n && d < 5 ? 10 : n % 10][r] & (128 >> c))
                ? 0xff6d6dda
                : 0xff000000;
}

static void number(uint32_t* dst, int x, int y, unsigned n) {
  digits_at(dst, x, y, n, 3);
}

void draw_clock(uint32_t* pixels, unsigned clock) {
  digits_at(pixels, 136, 21, clock, 6);
}

void map_cursor(uint32_t* pixels, int x, int y) {
  uint16_t position = map_position(x, y);
  if (position == UINT16_MAX) return;
  number(pixels, 8, 25, position & 255);
  number(pixels, 40, 25, position >> 8);
}

void blank_position(uint32_t* pixels) {
  for (int x = 128; x < 192; x++) {
    if (x >= 152 && x < 168) continue;
    for (int y = 5; y < 14; y++)
      pixels[y * W + x] = y == 13 && (x % 8) ? 0xff6d6dda : 0xff000000;
  }
}

void draw_position(uint32_t* pixels) {
  number(pixels, 128, 5, galaxy.position & 255);
  number(pixels, 168, 5, galaxy.position >> 8);
}

void navigation(uint32_t* pixels, bool map, unsigned step) {
  if (map)
    bridge_screen(pixels, 0x20, 0);
  else if (!rescued() || !rescue_scene(pixels, step))
    screen(pixels, 2);
  draw_position(pixels);
  if (!map) return;
  static uint32_t layer[W * H];
  screen(layer, 3);
  // The map shutter at $17e84 leaves three border lines on each edge.
  static const uint32_t border[] = {0xff000000, 0xff2448da, 0xff6d91b6};
  for (int i = 0; i < 3; i++)
    for (int x = 0; x < W; x++)
      pixels[(15 + i) * W + x] = pixels[(148 - i) * W + x] = border[i];
  memcpy(pixels + ViewTop * W, layer, ViewHeight * W * sizeof *layer);
  unsigned x = galaxy.target & 255, y = galaxy.target >> 8;
  for (int r = ViewTop; r < ViewBottom; r++)
    pixels[r * W + PanelLeft + x] = 0xffff6d00;
  for (int c = 0; c < W; c++) pixels[(ViewBottom - y) * W + c] = 0xffff6d00;
  number(pixels, 240, 25, x);
  number(pixels, 272, 25, y);
}

// $1b060 and $1bdb0: the recent landings list is distinct from the
// destroyed-planet list. Each holds 128 big-endian coordinate words on ST.
bool visited(void) {
  if (galaxy.ruined) return false;
  for (int i = 0; i < HistoryLength; i++)
    if (galaxy.visited[i] == galaxy.position) return true;
  return false;
}

void remember_landing(void) {
  if (galaxy.ruined || visited()) return;
  galaxy.visited[galaxy.visited_next] = galaxy.position;
  galaxy.visited_next = (galaxy.visited_next + 1) % HistoryLength;
}

// $16a82, relative to the first of five bits belonging to a site.
static void site_bit(int site, int index, bool value) {
  int bit = FirstSiteBit + BitsPerSite * site + index;
  if (value)
    story[bit / 8] |= 1u << (bit % 8);
  else
    story[bit / 8] &= ~(1u << (bit % 8));
}

bool rescued(void) { return (story[254] & 128) != 0; }

// $195f0 enables the transport button. $18aa0 moves the resident aboard.
bool can_board(void) {
  return galaxy.resident >= 0 && galaxy.passenger < 0 && (story[0] & 64) &&
         !rescued();
}

bool board(void) {
  if (!can_board()) return false;
  galaxy.passenger = galaxy.resident;
  site_bit(galaxy.passenger, 2, false);
  galaxy.bonus = (story[0] & 32) ? 60 * ClockMinute : 0;
  // $18af0 refreshes the site flags before clearing the resident.
  // The cockpit retains that word at $16b4e until the next arrival.
  galaxy.status = site_status(galaxy.passenger);
  galaxy.resident = -1;
  // $18b82 checks bit 999 after transport. $18980 loads the special
  // cockpit picture, frees the passenger slot and removes the deadline.
  if (story[124] & 128) {
    story[254] = story[255] = 255;
    galaxy.passenger = -1;
    galaxy.deadline = UINT16_MAX;
  }
  return true;
}

// $18bc2 updates the current coordinate only. Dialogue may still refer
// to the original location through the other word in the pair.
bool unload(void) {
  if (galaxy.ruined || galaxy.resident >= 0 || galaxy.passenger < 0)
    return false;
  int site = galaxy.passenger;
  galaxy.site[site][0] = galaxy.position;
  site_bit(site, 2, galaxy.position == galaxy.site[site][1]);
  galaxy.passenger = -1;
  galaxy.resident = site;
  galaxy.status = site_status(site);
  return true;
}

// $18908 removes the passenger and credits any time bonus from pickup.
bool disintegrate(void) {
  if (galaxy.passenger < 0) return false;
  site_bit(galaxy.passenger, 0, false);
  galaxy.passenger = -1;
  galaxy.deadline += galaxy.bonus;
  galaxy.bonus = 0;
  return true;
}

// $1ad90. Occupied sites have an in-place tombstone, other coordinates
// go in the separate list at $16c52. The first ten kills clear bits 40..49.
bool destroy_planet(void) {
  if (galaxy.ruined) return false;
  unsigned n = ++galaxy.destruction_count;
  if (n && n <= 10) story[(39 + n) / 8] &= ~(1u << ((39 + n) % 8));
  int site = galaxy.resident;
  if (site >= 0) {
    galaxy.site[site][0] |= RuinedFlag;
    site_bit(site, 0, false);
    site_bit(site, 1, false);
    site_bit(site, 4, false);
  } else {
    galaxy.destroyed[galaxy.destroyed_next] = galaxy.position | RuinedFlag;
    galaxy.destroyed_next = (galaxy.destroyed_next + 1) % HistoryLength;
  }
  galaxy.resident = -1;
  galaxy.ruined = true;
  galaxy.status = 0;
  return true;
}

static void test_site_status(int site, unsigned status) {
  unsigned bit = FirstSiteBit + BitsPerSite * site;
  for (unsigned i = 0; i < BitsPerSite; i++) {
    unsigned at = bit + i;
    Byte mask = 1u << (at % 8);
    if (status & (1u << i))
      story[at / 8] |= mask;
    else
      story[at / 8] &= (Byte)~mask;
  }
}

int world_test(void) {
  Galaxy saved = galaxy;
  Byte saved_story[StoryBytes];
  memcpy(saved_story, story, sizeof saved_story);
  Galaxy* g = &galaxy;
  *g = (Galaxy){.resident = -1,
                .passenger = -1,
                .first = 0,
                .position = 0x2000,
                .target = 0x2000,
                .deadline = 100};

  // The starting resident follows the first jump to an otherwise empty
  // intact site and updates both current and home coordinates.
  for (int i = 0; i < SiteCount; i++)
    g->site[i][0] = g->site[i][1] = 0x3000 + i * 4;
  g->site[0][0] = g->site[0][1] = g->position;
  g->target = 0x2222;
  if (!travel() || g->resident != 0 || g->site[0][0] != 0x2222 ||
      g->site[0][1] != 0x2222)
    goto fail;
  g->first = -1;  // The first conversation ends the special follow behavior.

  // Wanted-site state clears away from home and returns when unloaded home.
  g->resident = 2;
  g->passenger = -1;
  g->site[2][0] = 0x2345;
  g->site[2][1] = 0x3456;
  test_site_status(2, 0x1f);
  story[0] = 0x60;
  if (!board() || g->passenger != 2 || g->status != 0x1b || (site_status(2) & 4)) goto fail;
  g->target = 0x4567;
  if (!travel() || g->resident >= 0 || !unload() || g->site[2][0] != 0x4567 ||
      g->site[2][1] != 0x3456 || (site_status(2) & 4))
    goto fail;
  if (!board()) goto fail;
  g->target = g->site[2][1];
  if (!travel() || !unload() || g->site[2][0] != 0x3456 ||
      !(site_status(2) & 4))
    goto fail;

  // Each boarding consumes exactly one bonus. A second pickup earns a
  // second credit without retaining the first passenger or bonus.
  g->resident = 3;
  g->passenger = -1;
  g->deadline = 100;
  story[0] = 0x60;
  if (!board() || g->bonus != 6000 || !disintegrate() || g->deadline != 6100 ||
      g->bonus)
    goto fail;
  g->resident = 4;
  g->passenger = -1;
  story[0] = 0x60;
  if (!board() || !disintegrate() || g->deadline != 12100 || g->bonus)
    goto fail;

  // The 128-entry landing list overwrites the oldest coordinate on wrap.
  g->ruined = false;
  g->visited_next = 0;
  memset(g->visited, 0xff, sizeof g->visited);
  for (unsigned i = 1; i <= HistoryLength + 1; i++) {
    g->position = i;
    remember_landing();
  }
  g->position = 1;
  if (visited() || g->visited_next != 1) goto fail;
  g->position = HistoryLength + 1;
  if (!visited() || g->visited[0] != HistoryLength + 1) goto fail;

  // Empty-world destruction wraps its own history independently and
  // clears only the first ten destruction progress bits.
  g->resident = -1;
  g->destroyed_next = 0;
  g->destruction_count = 0;
  memset(g->destroyed, 0xff, sizeof g->destroyed);
  memset(story, 0xff, sizeof story);
  for (unsigned i = 1; i <= HistoryLength + 1; i++) {
    g->position = 0x1000 + i;
    g->ruined = false;
    if (!destroy_planet()) goto fail;
    if (i <= 10) {
      unsigned bit = 39 + i;
      if (story[bit / 8] & (1u << (bit % 8))) goto fail;
    }
  }
  if (g->destroyed_next != 1 ||
      g->destroyed[0] != (0x1000 + HistoryLength + 1 | RuinedFlag) ||
      g->destroyed[1] != (0x1002 | RuinedFlag) ||
      g->destruction_count != HistoryLength + 1)
    goto fail;

  galaxy = saved;
  memcpy(story, saved_story, sizeof saved_story);
  puts(
      "First resident, wanted coordinates, bonuses and wrapped histories "
      "passed");
  return 0;

fail:
  galaxy = saved;
  memcpy(story, saved_story, sizeof saved_story);
  return 1;
}
