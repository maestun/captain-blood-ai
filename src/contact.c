#include "blood.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The bit table at $62b30 is the writable copy of BLOOD.DIK + $1730.
// The five bits for each site share this table with encounter variables.
Byte story[StoryBytes];
static bool used[MaxRecords], pending, closing;
static int first, end, cursor;
static unsigned retries;
static uint32_t random_state;

// XBIOS Random ($16f66) returns the top 24 bits. The world and
// encounter events read its low word. The phrase gate at $19b74 first
// shifts the return value by eight. This stream is distinct from $1a8b6.
void game_seed(uint32_t seed) { random_state = seed; }

static unsigned xbios_random(void) {
  random_state = random_state * 0xbb40e62du + 1;
  return random_state >> 8;
}

int game_word(void) { return xbios_random() & UINT16_MAX; }

// Mode bits are interpreted by record kind. Bit zero allows a phrase
// to repeat, but limits an effect to its first execution.
enum {
  RepeatPhrase = 1,
  Unconditional = 2,
  ExactMatch = 4,
  RandomGate = 8,
  RunOnce = 1,
  GuardBoundary = 32,
  SkipToBoundary = 64,
  EndSearch = 128,
  ContactMask = 9,
  SearchRetries = 7
};

// The offline replay also checks the order of searches, random gates,
// time predicates and failed guard groups against the Atari trace.
#ifndef TRACE_DIALOGUE
#define TRACE_DIALOGUE(event) ((void)0)
#endif

// $18c3e-$18de6
bool contact_begin(void) {
  int site = galaxy.resident;
  // $18c4a branches to $18b96 before clearing session flags. Landing at
  // a passenger's departure site offers unloading instead of a second copy.
  if (site >= 0 && site == galaxy.passenger) {
    galaxy.resident = -1;
    return false;
  }
  if (site < 0 || site >= SiteCount) return false;
  // Even an unavailable resident reaches $18c54 before the two site tests.
  story[0] = 0;
  story[1] = 0;
  // $18c5c ANDI.W #$00c0,2(A4) keeps bits 30 and 31, not 22 and 23.
  story[2] = 0;
  story[3] &= 0xc0;
  story[124] &= 127;
  unsigned status = site_status(site);
  if ((status & ContactMask) != ContactMask) return false;
  galaxy.status = status;
  unsigned bank = site / SitesPerBank;
  for (first = 0; first < count && records[first].bank != bank; first++) {
  }
  if (first == count) return false;
  for (end = first; end < count && records[end].bank == bank; end++)
    if (records[end].kind == PhraseRecord) used[end] = false;
  story[0] = 2u << (site % SitesPerBank);
  galaxy.first = -1;
  pending = closing = false;
  retries = 0;
  cursor = first;
  return true;
}

static int operand(const Record* r, unsigned i) {
  return (int16_t)(r->body[i] * 256 + r->body[i + 1]);
}

// $1996a: all signed bit tests within a record must pass. Time limits
// compare against the clock's high decimal digits before testing bits.
static bool condition(const Record* r, unsigned clock) {
  for (unsigned i = 0; i + 1 < r->size; i += 2) {
    int v = operand(r, i);
    if (!i && r->kind != BitGuard) {
      TRACE_DIALOGUE(r->offset);
      // $1999e compares threshold (D0) to whole minutes (D2).
      // BHI rejects kind 5. At $19998 BHI accepts kind 6.
      bool before = clock / ClockMinute < (unsigned)v;
      if (before != (r->kind == TimeBeforeGuard)) return false;
    } else {
      unsigned bit = abs(v);
      if (bit >= sizeof story * 8 ||
          ((story[bit / 8] >> (bit % 8)) & 1) != (v >= 0))
        return false;
    }
  }
  return true;
}

// $199f6. Commands immediately after a selected line run before display.
static void effects(void) {
  while (cursor < end && records[cursor].kind == EffectRecord) {
    const Record* r = records + cursor;
    bool skip = used[cursor] && (r->mode & RunOnce);
    used[cursor++] = true;
    if (skip) continue;
    if (!r->size) {
      closing = true;
      break;
    }
    for (unsigned i = 0; i + 1 < r->size; i += 2) {
      int v = operand(r, i);
      unsigned bit = abs(v);
      if (bit >= sizeof story * 8) continue;
      if (v < 0)
        story[bit / 8] &= ~(1u << (bit % 8));
      else
        story[bit / 8] |= 1u << (bit % 8);
    }
    galaxy.status = site_status(galaxy.resident);
  }
}

// $19746. Digit slots after a numeric icon form its operand.
static unsigned number(const Byte* s, unsigned n, unsigned* i) {
  unsigned v = 0;
  while (*i < n && s[*i] >= ZeroToken && s[*i] < SlashToken)
    v = (10 * v + s[(*i)++] - ZeroToken) & UINT16_MAX;
  return v;
}

static unsigned decode(const Byte* s, unsigned n, Token input[LineTokens]) {
  unsigned len = 0;
  for (unsigned i = 0; i < n;) {
    Token t = {.id = s[i++]};
    if (t.id <= CoordinateToken) {
      unsigned v = number(s, n, &i);
      if (t.id == CoordinateToken) {
        t.a = v;
        if (i < n && s[i] == SlashToken) {
          i++;
          t.b = number(s, n, &i);
        }
      } else {
        t.a = v >> 8;
        t.b = v;
      }
    }
    input[len++] = t;
  }
  return len;
}

static bool same(Token a, Token b) {
  return a.id == b.id && a.a == b.a && a.b == b.b;
}

// $19a60: explicit exact, unconditional and keyword paths. Keyword
// matches require every plane-0 token and ignore plane-2 tokens.
static bool accepts(const Record* r, const Token* input, unsigned n) {
  if (!r->length || (used[cursor] && !(r->mode & RepeatPhrase))) return false;
  if (r->mode & RandomGate) {
    TRACE_DIALOGUE(0x19b74);
    if ((xbios_random() >> 8) > 0x8000) return false;
  }
  if (r->mode & ExactMatch) {
    if (n != r->length) return false;
    for (unsigned i = 0; i < n; i++)
      if (!same(input[i], r->tokens[i])) return false;
    return true;
  }
  if (r->mode & Unconditional) return true;
  bool any = false;
  for (unsigned i = 0; i < r->length; i++) {
    Token t = r->tokens[i];
    if (t.flags & IgnoreKeyword) continue;
    bool found = false;
    for (unsigned j = 0; j < n; j++)
      if (same(t, input[j])) found = true;
    if (!found && (t.flags & RequiredToken)) return false;
    any |= found;
  }
  return any;
}

// $199e0 tests the next guard only on success. After the first failure,
// $199cc still collects the remaining mode bits to determine where to resume.
static void guards(unsigned clock) {
  bool pass = true;
  unsigned mode = 0;
  while (cursor < end && records[cursor].kind >= BitGuard) {
    const Record* r = records + cursor++;
    mode |= r->mode;
    pass = pass && condition(r, clock);
  }
  if (pass) {
    effects();
    return;
  }
  TRACE_DIALOGUE(mode);
  if (mode & EndSearch) {
    cursor = end;
    return;
  }
  while (cursor < end) {
    const Record* r = records + cursor;
    if (r->kind >= BitGuard &&
        (!(mode & SkipToBoundary) || (r->mode & GuardBoundary)))
      break;
    cursor++;
  }
}

// $19846 takes two XBIOS random words at the start of a search.
// These are the same two story bits reflected by the panel indicators.
static void encounter_events(unsigned toggle, unsigned alert) {
  if (toggle < 0x800) story[1] ^= 2;
  if (alert >= 0xe800) story[0] |= 128;
}

// Each continuation resumes just after the selected line and its effects.
// A new question restarts the search at the bank directory entry.
bool contact_reply(const Byte* symbols, unsigned n, unsigned clock,
                   Record* line) {
  if (n > LineTokens || closing || !line || (n && !symbols)) return false;
  Token input[LineTokens];
  n = decode(symbols, n, input);
  bool continuation = pending;
  pending = false;
  for (;;) {
    if (!continuation) {
      TRACE_DIALOGUE(0x1984a);
      unsigned toggle = game_word();
      encounter_events(toggle, game_word());
      cursor = first;
      effects();
    }
    while (cursor < end && !closing) {
      const Record* r = records + cursor;
      if (r->kind >= BitGuard) {
        guards(clock);
        continue;
      }
      if (r->kind != PhraseRecord || !accepts(r, input, n)) {
        cursor++;
        continue;
      }
      used[cursor++] = true;
      effects();
      *line = *r;
      line->length = 0;
      for (unsigned i = 0; i < r->length; i++) {
        Token t = r->tokens[i];
        // $196f4 substitutes the current game minute for HOUR[0,0].
        if (t.id == HourToken && !t.a && !t.b) {
          t.a = (clock / ClockMinute) >> 8;
          t.b = clock / ClockMinute;
        }
        if (!(t.flags & HiddenToken)) line->tokens[line->length++] = t;
      }
      if (line->length) {
        pending = true;
        return true;
      }
    }
    // $19936 retries only when this question produced no visible
    // reply. A continuation reaching the end returns to composition.
    if (continuation || closing || !retries) break;
    retries--;
  }
  retries = SearchRetries;
  return false;
}

bool contact_finished(void) { return closing; }

// Exercise the actual timed guards, including their trailing bit tests.
// Keep the reference direction independent of the kind decoded above.
static bool timed_guards_test(void) {
  static const struct {
    unsigned offset, minute;
    bool before;
  } cases[] = {
      {0x23cf, 160, false}, {0x4154, 200, false}, {0x4a5e, 350, false},
      {0x4c6a, 125, true},  {0x4ca4, 125, true},  {0x4cb2, 125, true},
      {0x4cc0, 125, false}, {0x53c0, 320, true},  {0x53fc, 320, false}};
  Byte saved[sizeof story];
  memcpy(saved, story, sizeof story);
  unsigned n = 0;
  for (int i = 0; i < count; i++) {
    const Record* r = records + i;
    if (r->kind != TimeReachedGuard && r->kind != TimeBeforeGuard) continue;
    if (n >= sizeof cases / sizeof cases[0] || r->offset != cases[n].offset)
      return false;
    for (unsigned j = 2; j + 1 < r->size; j += 2) {
      int v = operand(r, j);
      unsigned bit = abs(v);
      if (bit >= sizeof story * 8) return false;
      if (v < 0)
        story[bit / 8] &= ~(1u << (bit % 8));
      else
        story[bit / 8] |= 1u << (bit % 8);
    }
    unsigned seconds = cases[n].minute * 60;
    bool before = cases[n].before;
    bool ok = condition(r, game_clock(seconds - 1)) == before &&
              condition(r, game_clock(seconds)) != before &&
              condition(r, game_clock(seconds + 60)) != before;
    memcpy(story, saved, sizeof story);
    if (!ok) return false;
    n++;
  }
  return n == sizeof cases / sizeof cases[0];
}

// Read a single coordinate clue from the same decimal slots shown in
// UPCOM. This keeps the route test independent of the site's table index.
static uint16_t displayed_position(const Record* line) {
  Byte slots[PhraseSlots];
  unsigned n = expand_phrase(line, slots);
  unsigned x = 0, y = 0;
  bool slash = false;
  for (unsigned i = 1; i < n; i++) {
    if (slots[i] == SlashSlot && !slash)
      slash = true;
    else if (slots[i] < ZeroSlot || slots[i] > ZeroSlot + 9)
      return 0;
    else if (slash)
      y = y * 10 + slots[i] - ZeroSlot;
    else
      x = x * 10 + slots[i] - ZeroSlot;
  }
  return slash && x < 256 && y < 128 ? (y << 8) | x : 0;
}

// Hash the selected dictionary offsets and the visible token bytes from
// $19800. Coordinate operands can contain zero, so include both bytes.
static bool check_opening(unsigned lines, uint32_t expected, uint16_t* clue) {
  Record line;
  uint32_t hash = 0;
  if (!contact_begin()) return false;
  while (contact_reply(NULL, 0, 151, &line)) {
    if (!lines) return false;
    lines--;
    if (clue && line.offset == 0x54e3) *clue = displayed_position(&line);
    hash = hash * 31 + line.offset;
    for (unsigned j = 0; j < line.length; j++) {
      Token t = line.tokens[j];
      hash = hash * 31 + t.id;
      if (t.id <= CoordinateToken) {
        hash = hash * 31 + t.a;
        hash = hash * 31 + t.b;
      }
    }
  }
  if (lines || hash != expected) {
    fprintf(stderr, "Site %d opening %08x, expected %08x\n", galaxy.resident,
            hash, expected);
    return false;
  }
  return true;
}

// Force the two contact-enable bits for one site without disturbing
// neighboring story flags. Site fields can cross a byte boundary.
static void assign_site_status(int site, unsigned value) {
  unsigned bit = FirstSiteBit + BitsPerSite * site;
  for (unsigned i = 0; i < BitsPerSite; i++) {
    unsigned at = bit + i;
    Byte mask = 1u << (at % 8);
    if (value & (1u << i))
      story[at / 8] |= mask;
    else
      story[at / 8] &= (Byte)~mask;
  }
}

static bool all_banks_test(void) {
  unsigned total = 0;
  for (unsigned bank = 0; bank < Banks; bank++) {
    int site = bank * SitesPerBank;
    galaxy.resident = site;
    galaxy.passenger = -1;
    galaxy.site[site][0] = galaxy.site[site][1] = (uint16_t)(0x2200 + bank * 4);
    assign_site_status(site, ContactMask);
    game_seed(0x12340000u + bank);
    if (!contact_begin()) return false;
    unsigned lines = 0;
    Record line;
    while (contact_reply(NULL, 0, 151, &line)) {
      if (++lines > 128 || line.bank != bank || !line.length ||
          line.length > LineTokens)
        return false;
      for (unsigned i = 0; i < line.length; i++)
        if (!line.tokens[i].id || line.tokens[i].id > Icons) return false;
    }
    total += lines;
  }
  printf("All %u dialogue banks opened and returned %u valid lines\n", Banks,
         total);
  return true;
}

static bool matcher_test(void) {
  Record candidate = {.kind = PhraseRecord,
                      .length = 3,
                      .tokens = {{.id = 10, .flags = RequiredToken},
                                 {.id = 11},
                                 {.id = 12, .flags = IgnoreKeyword}}};
  cursor = 0;
  used[0] = false;
  if (!accepts(&candidate, (Token[]){{.id = 10}}, 1) ||
      accepts(&candidate, (Token[]){{.id = 11}}, 1) ||
      !accepts(&candidate, (Token[]){{.id = 10}, {.id = 11}}, 2))
    return false;

  candidate.mode = ExactMatch;
  candidate.length = 2;
  candidate.tokens[0] = (Token){.id = 10, .a = 1};
  candidate.tokens[1] = (Token){.id = 11, .b = 2};
  if (!accepts(&candidate, candidate.tokens, 2) ||
      accepts(&candidate, (Token[]){{.id = 11, .b = 2}, {.id = 10, .a = 1}},
              2) ||
      accepts(&candidate, candidate.tokens, 1))
    return false;

  candidate.mode = Unconditional;
  candidate.length = 1;
  if (!accepts(&candidate, NULL, 0)) return false;
  candidate.mode = Unconditional | RandomGate;
  game_seed(1);
  if (accepts(&candidate, NULL, 0)) return false;
  game_seed(2);
  if (!accepts(&candidate, NULL, 0)) return false;
  candidate.mode = 0;
  candidate.tokens[0].flags = RequiredToken;
  used[0] = true;
  if (accepts(&candidate, (Token[]){{.id = 10, .a = 1}}, 1)) return false;
  candidate.mode = RepeatPhrase;
  if (!accepts(&candidate, (Token[]){{.id = 10, .a = 1}}, 1)) return false;
  used[0] = false;

  // Retry one impossible exact phrase. One initial search uses two random
  // words. The next request exhausts all seven retries plus its first pass.
  Record saved_record = records[0];
  int saved_count = count;
  records[0] = (Record){.kind = PhraseRecord,
                        .mode = ExactMatch,
                        .size = 1,
                        .bank = 0,
                        .length = 1,
                        .tokens = {{.id = 10}}};
  count = 1;
  galaxy.resident = 0;
  galaxy.passenger = -1;
  assign_site_status(0, ContactMask);
  galaxy.site[0][0] = galaxy.site[0][1] = 0x2200;
  Byte impossible = 11;
  Record line;
  game_seed(0);
  if (!contact_begin() || contact_reply(&impossible, 1, 151, &line) ||
      retries != 7)
    goto fail;
  if (contact_reply(&impossible, 1, 151, &line) || retries != 7) goto fail;
  // Eighteen draws from seed zero, including both words of each retry.
  if (random_state != 0x1b37ba5eu) goto fail;
  count = saved_count;
  records[0] = saved_record;
  printf(
      "Keyword, exact, unconditional, random and repeat modes passed, seven "
      "retries consumed\n");
  return true;
fail:
  count = saved_count;
  records[0] = saved_record;
  return false;
}

static bool branch_test(void) {
  // Seed 6 sets indicator bit 7 on the first search. With code 603
  // accepted, site 37 passes $47d0 but fails the selector at $47d4.
  galaxy.resident = 37;
  story[75] = 8;
  game_seed(6);
  if (!check_opening(8, 0xc072c750, NULL) || story[75] != 0x28) {
    fprintf(stderr, "first SINOX branch failed story=%x\n", story[75]);
    return false;
  }

  // Mirror the sinox-return fixture. The four Antennas are away from
  // home, bits 600 and 420 are set, and bit 103 is clear.
  galaxy.resident = 36;
  story[75] = 9;
  story[52] |= 16;
  story[12] &= ~128;
  for (int site = 40; site < 44; site++) {
    unsigned home = FirstSiteBit + site * BitsPerSite + 2;
    story[home / 8] &= ~(1u << (home % 8));
  }
  if (!check_opening(33, 0xee9e1dae, NULL) || !contact_finished() ||
      !(story[75] & 4)) {
    fprintf(stderr, "SINOX return first failed story=%x close=%d\n", story[75],
            contact_finished());
    return false;
  }
  if (!check_opening(24, 0x7cafe6f3, NULL) || contact_finished() ||
      !can_board()) {
    fprintf(stderr, "SINOX return second failed story=%x close=%d board=%d\n",
            story[75], contact_finished(), can_board());
    return false;
  }

  // The unmarked TROMPS branch skips the malformed record. Bit 7
  // selects one extra line followed by the empty close action instead.
  galaxy.resident = 48;
  game_seed(12345);
  if (!check_opening(3, 0xaeb50f54, NULL) || contact_finished()) {
    fprintf(stderr, "TROMPS first failed\n");
    return false;
  }
  game_seed(6);
  bool ok = check_opening(4, 0x47c9120a, NULL) && contact_finished();
  if (!ok)
    fprintf(stderr, "TROMPS second failed close=%d\n", contact_finished());
  return ok;
}

// Start at BUGGOL and use only visible UPCOM coordinates for navigation.
// This exercises the story and transport without the map UI or canyon.
static bool duplicate_test(void) {
  enum { FirstDuplicate = 60, Torka = 27 };
  game_seed(0x53575357);
  if (!generate_world(game_word) || galaxy.resident != 4 || !contact_begin())
    return false;
  Record reply;
  Byte help[] = {77, 50, 73}, duplicate = 88;
  while (contact_reply(NULL, 0, 151, &reply)) {
  }
  while (contact_reply(help, 3, 151, &reply)) {
  }
  uint16_t destinations[4] = {0};
  int clues = 0;
  while (contact_reply(&duplicate, 1, 151, &reply)) {
    if (reply.offset >= 0x2e97 && reply.offset <= 0x2ea9) {
      if (clues == 4) return false;
      destinations[clues++] = displayed_position(&reply);
    }
  }
  if (clues != 4) return false;
  const uint16_t home = destinations[0];
  uint16_t fifth = 0, torka = 0;
  for (int i = 0; i < 5; i++) {
    int site = FirstDuplicate + i % SitesPerBank;
    galaxy.target = i == 4 ? fifth : destinations[i];
    if (!travel() || galaxy.resident != site) return false;
    if (i < 3) {
      Record line;
      Byte yes = 57;
      if (!contact_begin()) return false;
      while (contact_reply(NULL, 0, 151, &line)) {
      }
      // #2's final line is random. Ask again if it was omitted.
      for (int attempt = 0; attempt < 8 && !can_board(); attempt++)
        while (contact_reply(&yes, 1, 151, &line)) {
          if (line.offset == 0x533c) fifth = displayed_position(&line);
        }
    } else if (i == 3) {
      if ((site_status(FirstDuplicate) & 1) || !(story[123] & 64) ||
          (story[124] & 64))
        return false;
      if (!check_opening(10, 0x25bacd4f, NULL) || !(story[124] & 64) ||
          (site_status(FirstDuplicate) & 15) != 15 ||
          galaxy.site[FirstDuplicate][0] != home ||
          galaxy.site[FirstDuplicate][1] != home)
        return false;
    } else if (!check_opening(16, 0xc0394a13, &torka))
      return false;
    if (!board() || !disintegrate()) return false;
  }
  // The coordinate returned at $54e3 is Torka's home.
  galaxy.target = torka;
  if (!travel() || galaxy.resident != Torka || !contact_begin()) return false;
  Record invitation;
  unsigned last = 0;
  while (contact_reply(NULL, 0, 151, &invitation)) last = invitation.offset;
  return last == 0x442f && board() && rescued() && galaxy.passenger < 0;
}

int contact_test(void) {
  Galaxy saved = galaxy;
  Byte flags[StoryBytes];
  memcpy(flags, story, sizeof flags);
  galaxy.resident = -1;
  story[0] = story[1] = story[2] = story[3] = 255;
  story[124] |= 128;
  if (contact_begin() || story[0] != 255) return 1;
  galaxy.resident = galaxy.passenger = 0;
  if (contact_begin() || galaxy.resident != -1 || story[0] != 255) return 1;
  galaxy.resident = 0;
  galaxy.passenger = -1;
  galaxy.status = ContactMask;
  for (int mask = 1; mask <= 8; mask += 7) {
    assign_site_status(0, mask);
    story[0] = story[1] = story[2] = story[3] = 255;
    story[124] |= 128;
    if (contact_begin() || story[0] || story[1] || story[2] ||
        story[3] != 0xc0 || (story[124] & 128) || galaxy.status != ContactMask)
      return 1;
  }
  galaxy = saved;
  memcpy(story, flags, sizeof flags);
  if (!matcher_test()) return 1;
  galaxy = saved;
  memcpy(story, flags, sizeof flags);
  if (!all_banks_test()) return 1;
  galaxy = saved;
  memcpy(story, flags, sizeof flags);
  if (!branch_test()) return 1;
  puts("SINOX guards, return visit and both TROMPS branches passed");
  galaxy = saved;
  memcpy(story, flags, sizeof flags);
  if (!duplicate_test()) return 1;
  puts("BUGGOL clues, five duplicate disintegrations and Torka rescue passed");
  galaxy = saved;
  memcpy(story, flags, sizeof flags);
  if (!timed_guards_test()) return 1;
  puts("Nine timed dialogue guards passed");
  // Pocketsoft snapshot: site 8, clock 0151, selected record $6495e
  // (BLOOD.DIK + $355e), reply buffer $19800 = 40 40 40 00.
  galaxy.resident = 8;
  story[0] = story[1] = 0;
  encounter_events(0x800, 0xe7ff);
  if (story[0] || story[1]) return 1;
  encounter_events(0x7ff, 0xe800);
  if (story[0] != 128 || story[1] != 2) return 1;
  game_seed(12345);
  Record line;
  Byte original = story[3];
  story[2] = story[3] = 255;
  if (!contact_begin() || story[2] || story[3] != 0xc0) return 1;
  story[3] = original & 0xc0;
  if (galaxy.first != -1 || !contact_reply(NULL, 0, 151, &line)) return 1;
  printf("MIGRAX opening %04x\n", line.offset);
  if (line.offset != 0x355e || line.length != 3) return 1;
  for (unsigned i = 0; i < 3; i++)
    if (line.tokens[i].id != 64) return 1;
  // $197ca and $18fee at VBL 13600 through 16000, 600 VBL apart.
  static const unsigned offsets[] = {0x3563, 0x356b, 0x3575, 0x357c, 0x3584};
  static const Byte replies[][8] = {{6, 63, 37, 6, 63, 81},
                                    {6, 3, 14, 7, 16, 55, 113, 116},
                                    {55, 113, 116, 99, 81},
                                    {6, 15, 38, 81, 44, 66},
                                    {44, 66, 29, 7, 24, 71}};
  for (unsigned i = 0; i < 5; i++) {
    Byte slots[PhraseSlots] = {0};
    if (!contact_reply(NULL, 0, 151, &line) || line.offset != offsets[i])
      return 1;
    expand_phrase(&line, slots);
    if (memcmp(slots, replies[i], 8)) return 1;
  }
  if (contact_reply(NULL, 0, 151, &line) || retries != 7 || contact_finished())
    return 1;
  puts("MIGRAX six-line sequence passed");
  Byte request[] = {13};
  while (contact_reply(request, 1, 151, &line)) {
  }
  if (!can_board() || line.offset != 0x360a) return 1;
  Byte code[] = {112, 86, 77};
  if (!contact_begin() || !contact_reply(code, 3, 151, &line) ||
      line.offset != 0x33a7 || line.length != 1 || line.tokens[0].id != 3)
    return 1;
  Byte friend_code[] = {77, 19};
  if (!contact_begin() || !contact_reply(friend_code, 2, 151, &line) ||
      line.offset != 0x33bf || !(story[2] & 16))
    return 1;
  return 0;
}
