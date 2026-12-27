#include "blood.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static Byte portraits[49610];
// Mods can move the flag planes and records after the fixed dictionary
// prefix. Bound the allocation even for malformed directory lengths.
enum { DictionaryPrefix = 0x1a30, MaxDictionary = 160 * 1024 };
static Byte dik[MaxDictionary];
static unsigned dik_size;
static Byte intro[64064], arche[32000], cockpit[20514], mouse[6434];
Byte icons[IconBytes], voice_data[VoiceBytes] = {0};
Record records[MaxRecords];
int count;
char names[Banks][15];

static unsigned be(const Byte* p) { return p[0] * 256u + p[1]; }
static unsigned longword(const Byte* p) { return be(p) * 65536u + be(p + 2); }

static bool read_asset(const char* dir, const char* name, Byte* data,
                       size_t size, unsigned* actual) {
  char path[4096];
  int n = snprintf(path, sizeof path, "%s/%s", dir, name);
  if (n < 0 || (size_t)n >= sizeof path) return false;
  FILE* f = fopen(path, "rb");
  size_t got = f ? fread(data, 1, size, f) : 0;
  bool ok = f && (actual ? got >= DictionaryPrefix : got == size) &&
            fgetc(f) == EOF && !ferror(f);
  if (f) fclose(f);
  if (!ok)
    fprintf(stderr, "Missing or wrong size: %s (expected %s%zu bytes)\n", path,
            actual ? "a dictionary of at most " : "", size);
  else if (actual)
    *actual = (unsigned)got;
  return ok;
}

const char* word(int lang, unsigned id) {
  static const unsigned base[] = {0, 0x790, 0xf30};
  if (id == SlashToken) return "/";
  if (id > Icons || !id) return "?";
  return (const char*)dik + base[lang] + 16 * id + 1;
}

// $17ac4 expands IKON.DTA to 128 records at $60100.
static Byte expanded[128][38], inverse[128], enabled[Banks][128];

static bool prepare_icons(void) {
  for (int i = 0; i < 128; i++) {
    expanded[i][0] = i < FirstIconSlot ? 0 : icons[i - FirstIconSlot];
    memcpy(expanded[i] + 2, icons + 128 + 36 * i, 36);
  }
  for (int i = FirstIconSlot + Icons - 1; i >= 0; i--) {
    unsigned id = expanded[i][0];
    if (id >= 128) return false;
    inverse[id] = i;
  }
  // $18d00 marks the first 111 slots unavailable and clears bit zero
  // for each token present in this alien's dialogue.
  for (int bank = 0; bank < Banks; bank++) {
    memset(enabled[bank], 0, SlashSlot);
    memset(enabled[bank] + SlashSlot, 1, sizeof enabled[bank] - SlashSlot);
  }
  for (int i = 0; i < count; i++) {
    const Record* r = records + i;
    for (unsigned j = 0; j < r->length; j++)
      enabled[r->bank][inverse[r->tokens[j].id]] = 1;
  }
  return true;
}

bool available(unsigned bank, int slot) {
  return bank < Banks && slot >= 0 && slot < Icons &&
         enabled[bank][slot + FirstIconSlot];
}

int icon_slot(unsigned token) {
  return token < 128 ? (int)inverse[token] - FirstIconSlot : -1;
}

void export_icons(void) {
  fwrite(inverse, 1, sizeof inverse, stdout);
  fwrite(icons, 1, 128, stdout);
  fwrite(expanded, 1, sizeof expanded, stdout);
}

unsigned site_status(int site) {
  unsigned bit = FirstSiteBit + BitsPerSite * site;
  const Byte* p = story + bit / 8;
  return ((p[0] + 256u * p[1]) >> (bit % 8)) & ((1u << BitsPerSite) - 1);
}

unsigned glyph(int slot, int row) {
  return be(expanded[slot + FirstIconSlot] + 2 + 2 * row);
}

static bool index_dialogue(void) {
  unsigned aux = longword(dik + 0xf24), bytes = longword(dik + 0xf28);
  if (aux > dik_size - DictionaryPrefix ||
      bytes != dik_size - DictionaryPrefix - aux)
    return false;
  unsigned pos = 0x1a30 + aux, end = pos, side = 0;
  count = 0;
  for (unsigned bank = 0; bank < Banks; bank++) {
    const Byte* entry = dik + 0x1830 + 32 * bank;
    memcpy(names[bank], entry, 14);
    if (longword(entry + 16) != end - pos || longword(entry + 20) != side)
      return false;
    unsigned consumed = 0, span = be(entry + 26);
    if (span > aux - side || span % 3) return false;
    const Byte* flags = dik + 0x1a30 + side;
    side += span;
    unsigned cursor = end;
    end += be(entry + 24);
    if (end <= cursor || end > dik_size || dik[end - 1] != 255) return false;
    while (cursor < end - 1) {
      if (cursor + 2 > end - 1 || count == MaxRecords) return false;
      unsigned len = dik[cursor] & 31;
      if (cursor + 2 + len > end - 1) return false;
      Record* r = &records[count++];
      *r = (Record){.offset = cursor,
                    .kind = dik[cursor] >> 5,
                    .mode = dik[cursor + 1],
                    .size = len,
                    .bank = bank,
                    .body = dik + cursor + 2};
      if (r->kind == PhraseRecord && r->mode <= 11) {
        for (unsigned k = 0; k < len;) {
          if (r->length == LineTokens || consumed / 8 >= span / 3) return false;
          Token* t = &r->tokens[r->length++];
          t->id = r->body[k++];
          if (!t->id || t->id > Icons) return false;
          if (t->id <= CoordinateToken) {
            if (k + 2 > len) return false;
            t->a = r->body[k++];
            t->b = r->body[k++];
          }
          for (unsigned plane = 0; plane < 3; plane++)
            if (flags[3 * (consumed / 8) + plane] & (128u >> (consumed % 8)))
              t->flags |= 1u << plane;
          consumed++;
        }
      }
      cursor += 2 + len;
    }
    if (3 * ((consumed + 7) / 8) != span) return false;
  }
  return end == dik_size && side == aux && count > 0;
}

bool load(const char* dir) {
  if (!read_asset(dir, "BLOOD_VX", voice_data, sizeof voice_data, NULL) ||
      !read_asset(dir, "BLOOD_M", mouse, sizeof mouse, NULL) ||
      !read_asset(dir, "BLOOD_P", portraits, sizeof portraits, NULL) ||
      !read_asset(dir, "BLOOD.DIK", dik, sizeof dik, &dik_size) ||
      !read_asset(dir, "IKON.DTA", icons, sizeof icons, NULL) ||
      !read_asset(dir, "BLOOD_I", intro, sizeof intro, NULL) ||
      !read_asset(dir, "BLOOD_K", cockpit, sizeof cockpit, NULL) ||
      !read_asset(dir, "ARCHE", arche, sizeof arche, NULL))
    return false;
  for (int l = 0; l < 3; l++)
    for (int i = 1; i <= Icons; i++)
      if (!memchr(word(l, i), 0, 15)) return false;
  memcpy(story, dik + 0x1730, sizeof story);
  return index_dialogue() && prepare_icons();
}

bool matches(const Record* r, const Byte* query, int length) {
  if (!r->length || length < 0 || (unsigned)length > r->length) return false;
  for (int i = 0; i + length <= (int)r->length; i++) {
    int j = 0;
    while (j < length && r->tokens[i + j].id == query[j]) j++;
    if (j == length) return true;
  }
  return false;
}

static uint32_t rgb(unsigned v) {
  return 0xff000000u | (((v >> 8) & 7) * 255 / 7 << 16) |
         (((v >> 4) & 7) * 255 / 7 << 8) | (v & 7) * 255 / 7;
}

static void masked(uint32_t* pixels, int x, int y, const Byte* p, int height,
                   bool game) {
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  for (int row = 0; row < height && y + row < H; row++, p += 16) {
    unsigned mask = longword(p);
    for (int col = 0; col < 32 && x + col < W; col++) {
      unsigned bit = 0x80000000u >> col;
      if (!(mask & bit)) continue;
      unsigned color = 8;
      for (int plane = 0; plane < 3; plane++)
        if (longword(p + 4 + 4 * plane) & bit) color |= 1u << plane;
      pixels[(y + row) * W + x + col] =
          rgb(game && color == 8 ? 0x730 : be(cockpit + 2 + color * 2));
    }
  }
}

void hand(uint32_t* pixels, int x, int y) {
  masked(pixels, x, y, mouse + 64 * 16, 117, false);
}

// $186e0 paints a cover over each disabled button using BLOOD_M row 188.
// $17e06 supplies the destinations in bytes on the planar screen.
void cockpit_buttons(uint32_t* pixels, unsigned enabled) {
  static const unsigned dst[] = {0x60e0, 0x4d98, 0x6238, 0x69c8, 0x6f78,
                                 0x6128, 0x6f98, 0x6a08, 0x6298, 0x4df8};
  for (int i = 0; i < 10; i++)
    if (!(enabled & (1u << i)))
      masked(pixels, dst[i] % 160 * 2, dst[i] / 160, mouse + 188 * 16, 20,
             true);
}

static void planar(uint32_t* pixels, const Byte* src, const uint32_t* colors,
                   unsigned groups, unsigned rows) {
  for (unsigned y = 0; y < rows; y++, pixels += W) {
    uint32_t* out = pixels;
    for (unsigned g = 0; g < groups; g++, src += 8) {
      for (unsigned bit = 0x8000; bit; bit >>= 1) {
        unsigned index = 0;
        for (int plane = 0; plane < 4; plane++)
          if (be(src + 2 * plane) & bit) index |= 1u << plane;
        *out++ = colors[index];
      }
    }
  }
}

void screen(uint32_t* pixels, int page) {
  if (page < 0 || page > 3) return;
  if (page == 3) screen(pixels, 2);
  const Byte* src = page == 3   ? cockpit + 34
                    : page == 2 ? arche
                                : intro + page * 32000;
  const Byte* pal = page >= 2 ? cockpit + 2 : intro + 64000 + 32 * page;
  uint32_t colors[16];
  for (int i = 0; i < 16; i++) {
    unsigned v = be(pal + 2 * i);
    colors[i] = rgb(v);
  }
  int rows = page == 3 ? 128 : 200;
  planar(pixels, src, colors, 20, rows);
}

// BLOOD_P sprites store one coverage mask and three color planes per row.
// The destination is a byte offset into an ST low-resolution screen.
static bool blit(uint32_t* pixels, const Byte* bank, unsigned size,
                 unsigned image, const Byte* descriptor, const Byte* placement,
                 const bool* flip, bool indexed) {
  unsigned offset = be(descriptor), rows = be(descriptor + 2) + 1;
  unsigned dst = be(placement), shift = be(placement + 2);
  if (offset > size - image || rows > (size - image - offset) / 16 ||
      shift > 15 || dst % 8 || dst >= 32000)
    return false;
  unsigned x0 = dst % 160 * 2 + shift, y0 = dst / 160;
  const Byte* src = bank + image + offset;
  for (unsigned y = 0; y < rows && y0 + y < H; y++, src += 16) {
    uint32_t mask = longword(src);
    for (unsigned x = 0; x < 32 && x0 + x < W; x++) {
      uint32_t bit = flip && flip[offset / 16 + y] ? 1u << x : 0x80000000u >> x;
      if (!(mask & bit)) continue;
      unsigned color = 0;
      for (int plane = 0; plane < 3; plane++)
        if (longword(src + 4 + 4 * plane) & bit) color |= 1u << plane;
      unsigned v = be(bank + color * 2);
      pixels[(y0 + y) * W + x0 + x] = indexed ? color + 1 : rgb(v);
    }
  }
  return true;
}

typedef struct {
  unsigned key, x, y, w, h;
  uint32_t data[64 * 64];
} Patch;

// The original keeps its command pointer, loop counters and modified
// sprite rows in a private copy of the active bank. Keep the disk data
// immutable and store the mutable fields separately.
typedef struct {
  const Byte* bank;
  unsigned size, image, pc, seed, used, list_offset;
  bool indexed, live, flip[4096];
  Patch saved[2];
  struct {
    unsigned addr, left;
  } loop[3];
} Actor;

static int commands(Actor* a, uint32_t* pixels) {
  static const unsigned words[] = {0, 1, 1, 4, 2, 2, 1, 3, 0, 0};
  const Byte* bank = a->bank;
  unsigned image = a->image, pc = a->pc;
  int drawn = 0;
  // $1702e dispatches one command, then all following high-bit words.
  // Bound a single update in case an invalid bank branches to itself.
  for (unsigned budget = 4096; budget; budget--) {
    if (pc + 2 > image) return -1;
    unsigned op = be(bank + pc) & 0x7fff;
    pc += 2;
    if (op >= 10 || pc + 2 * words[op] > image) return -1;
    unsigned arg = words[op] ? be(bank + pc) : 0;
    unsigned second = words[op] > 1 ? be(bank + pc + 2) : 0;
    pc += 2 * words[op];
    if (op == 0 || op == 9) {
      unsigned target = longword(bank + (op ? 36 : 20));
      if (target >= image - 16) return -1;
      pc = 16 + target;
    } else if (op == 1 || op == 5) {
      unsigned desc = 48 + arg;
      if (op == 5) {
        // $16e5a calls XBIOS Random before masking the low word. Keep
        // standalone previews reproducible without changing the game.
        unsigned word;
        if (a->live)
          word = game_word();
        else {
          a->seed = a->seed * 1664525u + 1013904223u;
          word = a->seed >> 16;
        }
        desc = 48 + second + (word & arg);
      }
      if (desc + 8 > image || !blit(pixels, bank, a->size, image, bank + desc,
                                    bank + desc + 4, a->flip, a->indexed))
        return -1;
      drawn++;
    } else if (op == 4) {
      if (arg % 16 || arg / 16 + second + 1 > 4096) return -1;
      for (unsigned i = arg / 16; i <= arg / 16 + second; i++)
        a->flip[i] = !a->flip[i];
    } else if (op == 3) {
      unsigned h = be(bank + pc - 4) + 1, w = (be(bank + pc - 2) + 1) * 16;
      unsigned x = arg % 160 * 2, y = arg / 160;
      unsigned slot = 0;
      while (slot < a->used && a->saved[slot].key != second) slot++;
      if (slot >= 2 || w > 64 || h > 64 || x + w > W || y + h > H) return -1;
      if (slot == a->used) a->used++;
      Patch* p = &a->saved[slot];
      p->key = second;
      p->x = x;
      p->y = y;
      p->w = w;
      p->h = h;
      for (unsigned r = 0; r < h; r++)
        memcpy(p->data + r * w, pixels + (y + r) * W + x, w * sizeof *pixels);
    } else if (op == 2) {
      unsigned i = 0;
      while (i < a->used && a->saved[i].key != arg) i++;
      if (i == a->used) return -1;
      Patch* p = &a->saved[i];
      for (unsigned r = 0; r < p->h; r++)
        memcpy(pixels + (p->y + r) * W + p->x, p->data + r * p->w,
               p->w * sizeof *pixels);
    } else if (op == 6) {
      // $16f70 visits one placement per call, leaving the cursor
      // on this command until the signed list terminator.
      unsigned list = 18 + arg + a->list_offset;
      if (list + 2 > image) return -1;
      unsigned desc = be(bank + list);
      if (desc & 0x8000)
        a->list_offset = 0;
      else {
        desc += 48;
        if (list + 6 > image || desc + 8 > image ||
            !blit(pixels, bank, a->size, image, bank + desc, bank + list + 2,
                  NULL, a->indexed))
          return -1;
        a->list_offset += 6;
        pc -= 4;
        drawn++;
      }
    } else if (op == 7) {
      // $17012 decrements the word after the displacement. At -1
      // reload from the third operand and continue past all three.
      unsigned addr = pc - 6, i = 0;
      while (i < 3 && a->loop[i].addr && a->loop[i].addr != addr) i++;
      if (i == 3) return -1;
      if (!a->loop[i].addr) {
        a->loop[i].addr = addr;
        a->loop[i].left = second;
      }
      if (a->loop[i].left) {
        a->loop[i].left--;
        int dest = (int)addr + (int16_t)arg;
        if (dest < 16 || dest + 2 > (int)image || (dest & 1)) return -1;
        pc = (unsigned)dest;
      } else
        a->loop[i].left = be(bank + pc - 2);
    } else if (op != 8)
      return -1;
    a->pc = pc;
    if (pc == image) return drawn;
    if (pc + 2 > image) return -1;
    if (!(be(bank + pc) & 0x8000)) return drawn;
  }
  return -1;
}

static int compose(Actor* a, uint32_t* pixels, unsigned id, bool alternate,
                   bool indexed, bool live) {
  if (id >= Banks) return -1;
  const Byte* entry = portraits + 8 * (id + 1);
  unsigned offset = longword(entry), size = longword(entry + 4);
  if (offset > sizeof portraits - 136 ||
      size > sizeof portraits - 136 - offset || size < 48)
    return -1;
  const Byte* bank = portraits + 136 + offset;
  unsigned pc = longword(bank + (alternate ? 28 : 24)),
           image = longword(bank + 32);
  if (image > size - 16 || pc >= image) return -1;
  memset(a, 0, sizeof *a);
  a->indexed = indexed;
  a->live = live;
  a->bank = bank;
  a->size = size;
  a->image = image + 16;
  a->pc = pc + 16;
  a->seed = 0x514f;
  return commands(a, pixels);
}

int portrait(uint32_t* pixels, unsigned id, bool alternate) {
  Actor a;
  int n = compose(&a, pixels, id, alternate, false, false);
  if (n < 0 || id != 1 || alternate) return n;
  // A still preview of BUGGOL includes the entire first placement list.
  unsigned start = a.pc;
  do {
    int drawn = commands(&a, pixels);
    if (drawn < 0) return -1;
    n += drawn;
  } while (a.pc == start && a.list_offset);
  return n;
}

// The player holds the composed picture between updates. Repeated SDL
// redraws do not change the sprite choices or advance the command cursor.
static Actor player;
static uint32_t canvas[W * H];
static unsigned sequence_frame, bank_id;
static bool valid, talking;
static int parts;

void reset_animation(void) { valid = false; }

static int animate_bank(uint32_t* pixels, unsigned id, unsigned frame,
                        bool speaking, bool live) {
  if (!valid || bank_id != id || frame < sequence_frame ||
      player.live != live) {
    if (!pixels) return -1;
    memcpy(canvas, pixels, sizeof canvas);
    parts = compose(&player, canvas, id, false, false, live);
    if (parts < 0) {
      valid = false;
      return -1;
    }
    bank_id = id;
    sequence_frame = 0;
    valid = true;
    talking = false;
    unsigned start = longword(player.bank + 20);
    if (start >= player.image - 16) {
      valid = false;
      return -1;
    }
    player.pc = 16 + start;
  }
  if (longword(player.bank + 20) != longword(player.bank + 36) &&
      speaking != talking) {
    unsigned start = longword(player.bank + (speaking ? 36 : 20));
    if (start >= player.image - 16) {
      valid = false;
      return -1;
    }
    player.pc = 16 + start;
    talking = speaking;
  }
  while (sequence_frame < frame) {
    sequence_frame++;
    int n = commands(&player, canvas);
    if (n < 0) {
      valid = false;
      return -1;
    }
    parts = n;
  }
  if (pixels) memcpy(pixels, canvas, sizeof canvas);
  return parts;
}

int animate(uint32_t* pixels, unsigned id, bool alternate, unsigned frame,
            bool speaking) {
  if (alternate) return portrait(pixels, id, true);
  return animate_bank(pixels, id, frame, speaking, false);
}

// Only the simulation advances the live command stream. Repainting an
// unchanged portrait must never consume another dialogue random word.
void contact_portrait_start(uint32_t* pixels, unsigned bank) {
  reset_animation();
  animate_bank(pixels, bank, 0, false, true);
}

void contact_portrait_step(bool speech) {
  animate_bank(NULL, bank_id, sequence_frame + 1, speech, true);
}

void contact_portrait_draw(uint32_t* pixels) {
  if (valid && player.live) memcpy(pixels, canvas, sizeof canvas);
}
// $192ae takes the voice period from byte 46 in the loaded portrait.
unsigned voice_period(unsigned bank) {
  if (bank >= Banks) return 50;
  unsigned offset = longword(portraits + 8 * (bank + 1));
  if (offset > sizeof portraits - 136 - 47) return 50;
  unsigned period = portraits[136 + offset + 46];
  return period < 32 ? 50 : period;
}

// $16ede slides a masked 32-pixel strip across a fixed planar backing.
// The second mask clips it to the opening at screen address $7a4a8.
static void panel(uint32_t* pixels, const uint32_t* colors, unsigned step) {
  if (step > 62) return;
  uint32_t* dst = pixels + 58 * W + 208;
  planar(dst, mouse + 0x1582, colors, 2, 58);
  const Byte* src = mouse + 0x10a0 + (62 - step) * 16;
  for (unsigned y = 0; y <= step && y < 58; y++, src += 16, dst += W) {
    unsigned mask = longword(src) & ~longword(mouse + 0x1490 + 4 * y);
    for (unsigned x = 0; x < 32; x++) {
      unsigned bit = 0x80000000u >> x;
      if (!(mask & bit)) continue;
      unsigned index = 8;
      for (int plane = 0; plane < 3; plane++)
        if (longword(src + 4 + 4 * plane) & bit) index |= 1u << plane;
      dst[x] = colors[index];
    }
  }
}

// $189ae selects directory entry zero. Its command $8002 restores a
// prebuilt four-plane rectangle with the same header used by $16fba.
bool rescue_scene(uint32_t* pixels, unsigned step) {
  unsigned offset = longword(portraits), size = longword(portraits + 4);
  if (offset > sizeof portraits - 136 ||
      size > sizeof portraits - 136 - offset || size < 48)
    return false;
  const Byte* bank = portraits + 136 + offset;
  unsigned image = longword(bank + 32), cmd = longword(bank + 24);
  if (image > size - 26 || cmd > size - 20 || be(bank + 16 + cmd) != 0x8002)
    return false;
  unsigned saved = be(bank + 18 + cmd);
  if (saved > size - 26 - image) return false;
  const Byte* p = bank + 16 + image + saved;
  unsigned dst = longword(p) - 0x78000u, rows = be(p + 4) + 1,
           groups = be(p + 6) + 1;
  if (dst >= 32000 || dst % 8 || rows > H - dst / 160 ||
      groups > 20 - dst % 160 / 8 ||
      rows * groups * 8 > size - 26 - image - saved)
    return false;
  uint32_t colors[16];
  for (int i = 0; i < 16; i++)
    colors[i] = rgb(i < 8    ? be(bank + 2 * i)
                    : i == 8 ? 0x730
                             : be(cockpit + 2 + 2 * i));
  planar(pixels, arche, colors, 20, H);
  planar(pixels + dst / 160 * W + dst % 160 * 2, p + 10, colors, groups, rows);
  cockpit_buttons(pixels, 0x1c);
  panel(pixels, colors, step);
  return true;
}

// $1680e first changes panels when the title playlist reaches $1dfc8.
// Use elapsed time so a muted or unavailable audio device still animates.
// $16648 subtracts one level per RGB component every other refresh.
void title_screen(uint32_t* dst, uint32_t elapsed_ms) {
  enum { FirstChange = 1800, PanelPeriod = 1534, SwitchAt = 17 };
  uint64_t ticks = (uint64_t)elapsed_ms * 60 / 1000;
  unsigned page = 1, dim = 0;
  if (ticks >= FirstChange) {
    uint64_t age = ticks - FirstChange;
    unsigned phase = age % PanelPeriod;
    page = (age / PanelPeriod) & 1;
    if (phase < SwitchAt) {
      page ^= 1;
      dim = phase / 2;
      if (dim > 7) dim = 7;
    } else if (phase < SwitchAt + 16) {
      dim = 7 - (phase - SwitchAt) / 2;
    }
  }

  uint32_t colors[16];
  const Byte* palette = intro + 2 * 32000 + 32 * page;
  for (int i = 0; i < 16; i++) {
    unsigned color = be(palette + 2 * i), faded = 0;
    for (int shift = 0; shift <= 8; shift += 4) {
      unsigned value = (color >> shift) & 7;
      if (value > dim) faded |= (value - dim) << shift;
    }
    colors[i] = rgb(faded);
  }
  // The prompt and its border occupy their own ink on the credits page.
  if (page == 1) colors[1] = colors[0];
  planar(dst, intro + page * 32000, colors, W / 16, H);
}

void bridge_screen(uint32_t* dst, unsigned enabled, unsigned step) {
  static const unsigned palette[] = {0,     0x027, 0x777, 0x710, 0x770,
                                     0x004, 0,     0,     0x730};
  uint32_t colors[16];
  for (int i = 0; i < 16; i++)
    colors[i] = rgb(i < 9 ? palette[i] : be(cockpit + 2 + i * 2));
  planar(dst, arche, colors, 20, H);
  cockpit_buttons(dst, enabled);
  if (step) panel(dst, colors, step);
}

// The three choices share a 160 by 32 black backing in the ST screen.
int language_at(int x, int y) {
  if (y < 86 || y > 115) return -1;
  if (x >= 82 && x <= 130) return 1;
  if (x >= 136 && x <= 184) return 2;
  if (x >= 189 && x <= 237) return 0;
  return -1;
}

void language_screen(uint32_t* dst) {
  bridge_screen(dst, 0, 0);
  static const unsigned palette[] = {0, 0x027, 0x777, 0x710, 0x770, 0x004};
  for (int y = 85; y <= 116; y++)
    for (int x = 80; x < 240; x++) {
      int flag = language_at(x, y), c = 0;
      if (flag >= 0) {
        int u = x - (flag == 1 ? 85 : flag == 2 ? 139 : 192), v = y - 89;
        c = 5;
        if (u >= 0 && u < 43 && v >= 0 && v < (flag == 2 ? 25 : 24)) {
          if (flag == 0) c = v < 8 ? 0 : v < 16 ? 3 : 4;
          if (flag == 1) c = u < 14 ? 1 : u < 29 ? 2 : 3;
          if (flag == 2) {
            int dx = abs(u - 21), dy = abs(v - 12), d = abs(dx - 2 * dy + 2);
            c = dx < 2 || dy < 2     ? 3
                : dx == 2 || dy == 2 ? 2
                : d <= 2             ? 3
                : d <= 4             ? 2
                                     : 1;
          }
        }
      }
      dst[y * W + x] = rgb(palette[c]);
    }
}

// $17374 raises the pressed hand six scan lines. $17422 cycles the
// four 16-row tips preceding the resting hand in BLOOD_M. $18590 then
// restarts at row 80 for the common wrist, regardless of the tip pose.
void arm_draw(uint32_t* dst, int x, int y, int min_y, bool map, bool pressed,
              unsigned phase) {
  if (x < 0) x = 0;
  if (x > 288) x = 288;
  if (y > H) y = H;
  if (pressed) y -= 6;
  if (y < min_y) y = min_y;
  unsigned tip = pressed ? 48 - 16 * ((phase >> 8) & 3) : 64;
  masked(dst, x, y, mouse + tip * 16, 16, true);
  masked(dst, x, y + 16, mouse + 80 * 16, map ? 24 : 95, true);
}

void game_hand(uint32_t* dst, int x, int y) {
  arm_draw(dst, x, y, 91, false, false, 0);
}

// $194f6 copies plane zero and duplicates it into plane three for
// vocabulary the resident cannot use. $1941a always uses plane zero.
static void symbol(uint32_t* dst, int x, int y, unsigned slot, bool hot) {
  if (slot >= 128) return;
  uint32_t ink = rgb(hot ? 0x777 : 0x555);
  for (int r = 0; r < 18; r++) {
    unsigned bits = be(expanded[slot] + 2 + r * 2);
    for (int c = 0; c < 16; c++)
      dst[(y + r) * W + x + c] = (bits & (0x8000 >> c)) ? ink : rgb(0);
  }
}

// $17e76 gives three shutter positions. $181e2 is the last frame.
static void shutter(uint32_t* dst, int x, int y, int width) {
  static const unsigned edge[] = {0, 0x126, 0x345, 0x126, 0};
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < width; c++) dst[(y + r) * W + x + c] = rgb(edge[r]);
}

void upcom_draw(uint32_t* dst, const Upcom* ui, unsigned bank,
                const Record* reply, int spoken, bool alternate_globe) {
  // $18c94 restores the lower part of ARCHE after the landing.
  uint32_t colors[16];
  for (int i = 0; i < 16; i++)
    colors[i] = rgb(i == 0   ? 0
                    : i == 1 ? 0x555
                    : i <= 8 ? 0x730
                             : be(cockpit + 2 + 2 * i));
  planar(dst + 106 * W, arche + 106 * 160, colors, 20, 94);
  cockpit_buttons(dst, can_board() ? 1 : 0);
  shutter(dst, 48, 174, 224);
  shutter(dst, 16, 131, 288);
  shutter(dst, 16, 106, 288);
  for (int x = 16; x < 304; x++)
    if (x < 144 || x >= 176) dst[111 * W + x] = dst[130 * W + x] = rgb(0);
  for (int x = 48; x < 272; x++) dst[136 * W + x] = dst[155 * W + x] = rgb(0);
  Byte slots[PhraseSlots] = {0};
  if (reply) expand_phrase(reply, slots);
  for (int i = 0; i < 8; i++) {
    symbol(dst, 16 + 16 * i, 112, slots[i], i == spoken);
    unsigned id = i < (int)ui->length ? inverse[ui->message[i]] : 0;
    symbol(dst, 176 + 16 * i, 112, id, false);
  }
  for (unsigned x = 0; x < KeyboardWidth; x++) {
    unsigned column = (x + ui->scroll) / IconWidth;
    unsigned bit = 0x8000 >> ((x + ui->scroll) % IconWidth);
    for (unsigned row = 0; row < KeyRows; row++) {
      unsigned slot = column * KeyRows + row;
      uint32_t ink = rgb(available(bank, slot) ? 0x555 : 0x113);
      for (int r = 0; r < 18; r++) {
        uint32_t* p = dst + (137 + row * 19 + r) * W + KeyboardLeft + x;
        *p = slot < Icons && (glyph(slot, r) & bit) ? ink : rgb(0);
      }
    }
  }
  // $188f6 and $19846 toggle plane three in the two indicator lamps.
  if (story[0] & 128) dst[149 * W + 39] = rgb(0x730);
  if (story[1] & 2) dst[153 * W + 39] = rgb(0x730);
  // $1924c insertion marker and $18550 two states of the transmitter.
  masked(dst, 144, 107, mouse + 0xd00, 29, true);
  if (alternate_globe) masked(dst, 144, 107, mouse + 0xed0, 26, true);
  masked(dst, 160 + 16 * (ui->cursor > 7 ? 7 : ui->cursor), 130, mouse + 0xb50,
         7, true);
  // $19538 toggles bitplane three over a 42-pixel slider.
  int start = 71 + ui->scroll * 3 / IconWidth;
  for (int y = 192; y < 197; y++)
    for (int x = start; x < start + 42; x++) dst[y * W + x] = rgb(0x730);
}

// $18b06 draws the alternate portrait once. Cache its plane indices so
// that palette changes affect distinct inks even if their RGB values match.
void passenger_draw(uint32_t* dst, unsigned bank, unsigned half_height,
                    unsigned burn) {
  static unsigned cached = Banks;
  static uint32_t image[W * H], colors[8];
  if (bank >= Banks || !half_height || half_height > 32 || burn > 192) return;
  if (cached != bank) {
    Actor a;
    cached = Banks;
    memset(image, 0, sizeof image);
    if (compose(&a, image, bank, true, true, false) < 0) return;
    for (int i = 0; i < 8; i++) colors[i] = rgb(be(a.bank + 2 * i));
    cached = bank;
  }
  uint32_t palette[8];
  memcpy(palette, colors, sizeof palette);
  if (burn) {
    // $17f24 rotates entries 1..7 through an eight-word window at
    // $17f6c. The window advances by one word after every eighth VBL.
    static const unsigned heat[] = {
        0,     0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700,
        0x710, 0x720, 0x730, 0x740, 0x750, 0x760, 0x770, 0x777,
        0x770, 0x750, 0x730, 0x720, 0x700, 0x600, 0x500, 0x400,
        0x300, 0x200, 0x100, 0,     0,     0,     0};
    for (unsigned i = 1; i < 8; i++)
      palette[i] = rgb(heat[(burn - 1) / 8 + ((burn + i - 1) & 7)]);
  }
  // $18f06..$18f26: reveal the middle two rows first, then grow
  // outwards within the 64 x 64 chamber at $79af8.
  for (unsigned y = 75 - half_height; y < 75 + half_height; y++)
    for (int x = 48; x < 112; x++) {
      unsigned index = image[y * W + x];
      if (index) dst[y * W + x] = palette[index - 1];
    }
}

// Five columns, top pixel in bit zero. BLOOD.DIK uses uppercase labels.
static const Byte letters[128][5] = {
    ['A'] = {126, 9, 9, 9, 126},    ['B'] = {127, 73, 73, 73, 54},
    ['C'] = {62, 65, 65, 65, 34},   ['D'] = {127, 65, 65, 34, 28},
    ['E'] = {127, 73, 73, 73, 65},  ['F'] = {127, 9, 9, 9, 1},
    ['G'] = {62, 65, 73, 73, 122},  ['H'] = {127, 8, 8, 8, 127},
    ['I'] = {0, 65, 127, 65, 0},    ['J'] = {32, 64, 65, 63, 1},
    ['K'] = {127, 8, 20, 34, 65},   ['L'] = {127, 64, 64, 64, 64},
    ['M'] = {127, 2, 12, 2, 127},   ['N'] = {127, 4, 8, 16, 127},
    ['O'] = {62, 65, 65, 65, 62},   ['P'] = {127, 9, 9, 9, 6},
    ['Q'] = {62, 65, 81, 33, 94},   ['R'] = {127, 9, 25, 41, 70},
    ['S'] = {38, 73, 73, 73, 50},   ['T'] = {1, 1, 127, 1, 1},
    ['U'] = {63, 64, 64, 64, 63},   ['V'] = {31, 32, 64, 32, 31},
    ['W'] = {127, 32, 24, 32, 127}, ['X'] = {99, 20, 8, 20, 99},
    ['Y'] = {3, 4, 120, 4, 3},      ['Z'] = {97, 81, 73, 69, 67},
    ['0'] = {62, 81, 73, 69, 62},   ['1'] = {0, 66, 127, 64, 0},
    ['2'] = {98, 81, 73, 73, 70},   ['3'] = {34, 65, 73, 73, 54},
    ['4'] = {24, 20, 18, 127, 16},  ['5'] = {39, 69, 69, 69, 57},
    ['6'] = {62, 73, 73, 73, 50},   ['7'] = {1, 113, 9, 5, 3},
    ['8'] = {54, 73, 73, 73, 54},   ['9'] = {38, 73, 73, 73, 62},
    ['('] = {0, 28, 34, 65, 0},     [')'] = {0, 65, 34, 28, 0},
    ['?'] = {2, 1, 89, 9, 6},       ['-'] = {8, 8, 8, 8, 8},
    ['='] = {20, 20, 20, 20, 20},   ['/'] = {64, 48, 8, 6, 1}};

static void label(uint32_t* dst, int x, int y, const char* s, uint32_t color) {
  for (; *s && x + 5 <= 288; s++, x += 6) {
    unsigned c = (Byte)*s;
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (c >= 128) c = '?';
    for (int i = 0; i < 5; i++)
      for (int j = 0; j < 7; j++)
        if (letters[c][i] & (1 << j)) dst[(y + j) * W + x + i] = color;
  }
}

// Use the same expanded slots as speech so coordinates and times stay
// aligned with the highlighted icon. Leave the original controls intact.
void contact_text(uint32_t* dst, int language, const Record* line,
                  const Upcom* ui, int spoken, const char* hint) {
  Byte slots[PhraseSlots];
  unsigned count = line ? expand_phrase(line, slots) : ui->length;
  enum { Left = 130, Columns = 26 };
  int col = 0, y = 32;
  bool digits = false;
  for (unsigned i = 0; i < count; i++) {
    unsigned id =
        line ? (slots[i] >= FirstIconSlot && slots[i] < FirstIconSlot + Icons
                    ? icons[slots[i] - FirstIconSlot]
                    : 0)
             : ui->message[i];
    const char* s = word(language, id);
    bool digit = id >= ZeroToken && id <= SlashToken;
    if (col && !(digit && digits)) col++;
    int len = (int)strlen(s);
    if (col + len > Columns) {
      y += 8;
      col = 0;
    }
    if (y > 88) break;
    int x = Left + 6 * col;
    for (int j = -1; j < 8; j++)
      for (int k = -1; k < len * 6; k++) dst[(y + j) * W + x + k] = 0xff060819;
    label(dst, x, y, s,
          (int)i == spoken ? 0xffff9224
          : line           ? 0xffffffff
                           : 0xff91dbff);
    col += len;
    digits = digit;
  }
  if (*hint) {
    for (int j = 95; j < 105; j++)
      for (int x = Left - 2; x < 288; x++) dst[j * W + x] = 0xff060819;
    label(dst, Left, 97, hint, 0xffff9224);
  }
}
