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

// Keep dialogue choices reproducible independently of rendering and
// world generation. Hatari uses XBIOS Random, so seeds are native only.
void contact_seed(uint32_t seed) { random_state = seed; }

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

// $18c3e-$18de6
bool contact_begin(void) {
  int site = galaxy.resident;
  if (site < 0 || site >= SiteCount ||
      (site_status(site) & ContactMask) != ContactMask)
    return false;
  unsigned bank = site / SitesPerBank;
  for (first = 0; first < count && records[first].bank != bank; first++) {
  }
  if (first == count) return false;
  for (end = first; end < count && records[end].bank == bank; end++)
    if (records[end].kind == PhraseRecord) used[end] = false;
  story[0] = 2u << (site % SitesPerBank);
  story[1] = 0;
  // $18c5c ANDI.W #$00c0,2(A4) keeps bits 30 and 31, not 22 and 23.
  story[2] = 0;
  story[3] &= 0xc0;
  story[124] &= 127;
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
  if ((r->mode & RandomGate) && sample_noise(&random_state) > 0x8000)
    return false;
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

// $19898. Consecutive guards are alternatives. A failed group skips
// its body, optionally up to the next guard carrying the boundary flag.
static void guards(unsigned clock) {
  bool pass = false;
  unsigned mode = 0;
  while (cursor < end && records[cursor].kind >= BitGuard) {
    const Record* r = records + cursor++;
    mode |= r->mode;
    pass |= condition(r, clock);
  }
  if (pass) {
    effects();
    return;
  }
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
      unsigned toggle = sample_noise(&random_state);
      encounter_events(toggle, sample_noise(&random_state));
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

int contact_test(void) {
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
  contact_seed(12345);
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
