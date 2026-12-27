#include "blood.h"
#include <string.h>

// Static color ramps and longitude offsets from the supplied Pocketsoft
// engine at $1aa2a and $1ac78. Neither table contains instructions.
static const uint16_t ramps[] = {
    0x000, 0x000, 0x300, 0x400, 0x500, 0x400, 0x200, 0x000,  0x000, 0x030,
    0x050, 0x030, 0x020, 0x000, 0x000, 0x002, 0x003, 0x004,  0x013, 0x012,
    0x011, 0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666,  0x777, 0x770,
    0x660, 0x550, 0x440, 0x330, 0x320, 0x760, 0x650, 0x540,  0x430, 0x320,
    0x210, 0x110, 0x000, 0x223, 0x334, 0x441, 0x442, 0x552,  0x663, 0x777,
    0x467, 0x236, 0x006, 0x012, 0x033, 0x047, 0x000, 0x000,  0x500, 0x520,
    0x620, 0x630, 0x640, 0x650, 0x660, 0x750, 0x730, 0x620,  0x050, 0x040,
    0x000, 0x000, 0x001, 0x001, 0x011, 0x012, 0x022, 0x023,  0x033, 0x034,
    0x044, 0x045, 0x055, 0x066, 0x000, 0x727, 0x606, 0x506,  0x405, 0x305,
    0x114, 0x115, 0x114, 0x000, 0x003, 0x004, 0x000, 0x2000, 0x000, 0x000,
    0x001, 0x003, 0x023, 0x024, 0x034, 0x044, 0x045, 0x055,  0x056, 0x066,
    0x077, 0x067, 0x000, 0x777, 0x774, 0x770, 0x760, 0x660,  0x650, 0x550,
    0x540, 0x440, 0x430, 0x330, 0x320, 0x220, 0x000, 0x007,  0x005, 0x004,
    0x003, 0x002, 0x033, 0x342, 0x552, 0x452, 0x662, 0x562,  0x775, 0x573,
    0x000, 0x000, 0x223, 0x234, 0x334, 0x345, 0x455, 0x445,  0x444, 0x445,
    0x555, 0x556, 0x666, 0x667, 0x000, 0x000, 0x300, 0x400,  0x500, 0x400,
    0x200, 0x000, 0x320, 0x430, 0x540, 0x420, 0x210, 0x000,  0x000, 0x000,
    0x030, 0x050, 0x030, 0x020, 0x000, 0x000, 0x777, 0x760,  0x750, 0x760,
    0x640, 0x630, 0x520, 0x540, 0x440, 0x430, 0x330, 0x320,  0x220, 0x000,
    0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x000, 0x377,  0x174, 0x070,
    0x060, 0x060, 0x250, 0x050, 0x140, 0x440, 0x430, 0x330,  0x320, 0x000,
    0x000, 0x002, 0x005, 0x405, 0x505, 0x506, 0x606, 0x506,  0x405, 0x305,
    0x114, 0x115, 0x114, 0x000,
};
static const Byte longitude[48] = {
    64, 60, 56, 53, 50, 47, 45, 43, 40, 38, 36, 35, 33, 32, 31, 30,
    29, 28, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15, 14, 14,
    13, 12, 11, 10, 9,  8,  7,  7,  6,  5,  4,  3,  2,  1,  0,  0,
};

static Byte terrain[257 * 64 + 1];
static uint32_t colors[8], surface[16];

static uint32_t swap_words(uint32_t x) { return (x << 16) | (x >> 16); }

// $1a8b6 includes the high halves of both cross products after SWAP.
unsigned sample_noise(uint32_t* state) {
  unsigned lo = *state & 65535, hi = *state >> 16;
  *state =
      lo * 0xe62du + swap_words(hi * 0xe62du) + swap_words(lo * 0xbb40u) + 1;
  return (*state >> 2) & 65535;
}

static uint16_t noise, multiplier;

// $1b3ea and $1b420 traverse the same midpoint operation along two axes.
static void subdivide_grid(Byte* grid, int start, int stride, int count,
                           int pitch, int lines, int shift) {
  // The vertical pass at $1b3f6 only replaces the low byte. After
  // saturation ($1b40c), the next midpoint retains a high byte of FF.
  int high = 0;
  for (int i = 0; i < lines; i++) {
    int p = start + i * pitch;
    for (int j = 0; j < count; j++, p += stride) {
      int average = (grid[p] + grid[p + stride]) / 2;
      noise = (uint16_t)((uint32_t)noise * multiplier + 1);
      int delta = (int)(noise & 255);
      if (delta >= 128) delta -= 256;
      int value = average + (delta >> shift) + high;
      high = (stride >= 128 && value > 255) ? -256 : 0;
      grid[p + stride / 2] = value < 0 ? 0 : value > 255 ? 255 : value;
    }
  }
}

static void palette(unsigned index) {
  if (index > 0x1a6) index -= 256;
  int start = index / 2;
  colors[0] = 0xff000000;
  for (int i = 0; i < 13; i++) {
    int k = start + ((index & 1) ? 11 - i : i);
    unsigned v = k < 0 ? 0x675 : ramps[k];
    surface[3 + i] = 0xff000000u | (((v >> 8) & 7) * 255 / 7 << 16) |
                     (((v >> 4) & 7) * 255 / 7 << 8) | (v & 7) * 255 / 7;
    if (!(i & 1)) colors[i / 2 + 1] = surface[3 + i];
  }
}

const Byte* planet_generate(uint16_t position) {
  uint32_t state = position;
  unsigned style = sample_noise(&state) & 511;
  palette(style);
  unsigned twist = sample_noise(&state);
  for (int i = 0; i < 3; i++) sample_noise(&state);
  int level = sample_noise(&state) & 3;
  int step = 64 >> level;
  memset(terrain, 0, sizeof terrain);
  for (int y = 0; y <= 256; y += step)
    for (int x = 0; x <= 64; x += step)
      terrain[y * 64 + x] = sample_noise(&state) >> 6;
  noise = state >> 16;
  multiplier = position;
  for (int s = step, depth = 0; s > 1; s /= 2, depth++) {
    terrain[64] = terrain[0];
    subdivide_grid(terrain, 0, s, 64 / s, 0, 1, depth);
  }
  memcpy(terrain + 16384, terrain, 64);
  for (int s = step, depth = 0; s > 1; s /= 2, depth++)
    subdivide_grid(terrain, 0, 64 * s, 256 / s, 0, 1, depth);
  for (int s = step, depth = 0; s > 1; s /= 2) {
    subdivide_grid(terrain, 64 * s, s, 64 / s, 64 * s, 256 / s - 1, depth++);
    subdivide_grid(terrain, s / 2, 64 * s, 256 / s, s / 2, 128 / s - 1, depth);
  }
  if (twist & 0x1000) {
    if (twist & 0x800) {
      for (int i = 16383; i >= 0; i--)
        terrain[i + 64] = terrain[i + 63 - (16383 - i) / 256];
    } else {
      for (int i = 0; i < 16384; i++) terrain[i] = terrain[i + 1 + i / 256];
    }
  }
  // $1b3d2 adds the signed shift once per column. DBF at $1b3dc
  // returns to $1b3d4, so each row in that column uses the same shift.
  if ((twist & 255) <= 32) {
    int offset = (twist & 0x8000) ? -(int)(twist & 7) : (int)(twist & 7);
    Byte column[256];
    for (int x = 1; x < 64; x++) {
      for (int y = 0; y < 256; y++) column[y] = terrain[y * 64 + x];
      for (int y = 0; y < 256; y++)
        terrain[y * 64 + x] = column[(y + x * offset) & 255];
    }
  }
  return terrain;
}

// $1abea builds the half widths. $1b0c8 draws four mirrored samples
// for every pair of latitude and longitude offsets, outside to inside.

static void globe(uint32_t* dst, Byte phase, int radius) {
  int widths[MaxRadius + 1], width = 0;
  for (int y = radius + 1; y > 0; y--) {
    if (y <= radius) widths[y] = width * 5 / 4;
    while ((width + 1) * (width + 1) < (radius + 2) * (radius + 2) - y * y)
      width++;
  }
  // $1ac22 repeats the last half-width for the equator.
  widths[0] = widths[1];
  int scale = 0xfaca;
  for (int i = 0; scale >= 0; i++, scale -= 0x556) {
    for (int y = radius; y >= 0; y--) {
      int x = widths[y] * scale >> 16;
      for (int side = -1; side <= 1; side += 2) {
        int row = (Byte)(phase + side * longitude[i]);
        for (int sign = -1; sign <= 1; sign += 2) {
          int lat = 32 + sign * y;
          if (lat < 0) lat = -lat;
          if (lat > 62) lat = 124 - lat;
          unsigned c = terrain[64 * row + lat + 1] >> 5;
          dst[(88 + sign * y) * W + 128 + side * x] = colors[c ? c : 1];
        }
      }
    }
  }
}

// $1a5c6 expands different palettes into $1d234 for destruction and travel.
// Unused black runs in the destruction table are implicit.
enum { RasterColors = 512 };
static const uint16_t raster[RasterColors] = {
    [20] = 0x300,  0x700, 0x730, 0x770, 0x760,         0x760,
    0x750,         0x750, 0x740, 0x740, 0x730,         0x730,
    0x730,         0x720, 0x720, 0x710, 0x710,         0x700,
    0x700,         0x700, 0x710, 0x730, 0x750,         0x770,
    0x777,         0x766, 0x755, 0x744, 0x733,         0x722,
    0x711,         0x700, 0x700, 0x600, 0x600,         0x500,
    0x500,         0x400, 0x400, 0x300, 0x300,         0x300,
    0x200,         0x200, 0x100, 0x100, 0x000,         [77] = 0x300,
    0x700,         0x770, 0x700, 0x600, 0x500,         0x400,
    0x300,         0x200, 0x100, 0x000, 0x000,         0x000,
    0x000,         0x000, 0x000, 0x000, 0x000,         0x000,
    0x000,         0x300, 0x700, 0x770, 0x700,         0x600,
    0x500,         0x400, 0x300, 0x200, 0x100,         0x000,
    [119] = 0x001, 0x001, 0x002, 0x002, 0x003,         0x003,
    0x003,         0x004, 0x004, 0x005, 0x005,         0x006,
    0x006,         0x007, 0x107, 0x307, 0x507,         0x707,
    0x507,         0x407, 0x307, 0x207, 0x106,         0x106,
    0x105,         0x105, 0x104, 0x104, 0x103,         0x103,
    0x003,         0x002, 0x002, 0x001, 0x001,         [242] = 0x002,
    0x003,         0x004, 0x002, 0x000, [258] = 0x111, 0x222,
    0x333,         0x444, 0x555, 0x666, 0x777,         0x776,
    0x775,         0x774, 0x773, 0x772, 0x771,         0x770,
    0x770,         0x770, 0x771, 0x772, 0x773,         0x774,
    0x775,         0x776, 0x777, 0x666, 0x555,         0x444,
    0x333,         0x222, 0x111, 0x000, 0x000,         0x333,
    0x777,         0x555, 0x333, 0x111, 0x000,         0x000,
    0x111,         0x222, 0x333, 0x444, 0x555,         0x666,
    0x777,         0x666, 0x555, 0x555, 0x444,         0x333,
    0x333,         0x222, 0x111, 0x111, 0x000,         0x000,
    0x000,         0x111, 0x112, 0x223, 0x333,         0x334,
    0x445,         0x445, 0x445, 0x444, 0x334,         0x333,
    0x223,         0x223, 0x222, 0x112, 0x111,         0x001,
    0x000,         0x000, 0x000, 0x111, 0x111,         0x112,
    0x223,         0x223, 0x334, 0x334, 0x334,         0x334,
    0x333,         0x223, 0x223, 0x222, 0x112,         0x111,
    0x111,         0x001, 0x000, 0x000, 0x000,         0x000,
    0x001,         0x111, 0x112, 0x112, 0x222,         0x223,
    0x223,         0x223, 0x223, 0x223, 0x222,         0x112,
    0x112,         0x112, 0x111, 0x111, 0x001,         0x000,
    0x000,         0x000, 0x000, 0x000, 0x111,         0x112,
    0x223,         0x112, 0x112, 0x112, 0x112,         0x112,
    0x111,         0x111, 0x001, 0x001, 0x001,         0x000,
    0x000,         0x000, 0x000, 0x000, 0x000,         0x000,
    0x000,         0x000, 0x001, 0x001, 0x001,         0x001,
    0x001,         0x001, 0x001, 0x001, 0x001,         0x001,
    0x001,         0x001, 0x000,
};

// Pocketsoft jump palette, captured after expansion at $1d234.
static const uint16_t jump_raster[RasterColors] = {
    0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x001, 0x001, 0x002, 0x002, 0x003, 0x003, 0x003, 0x004, 0x004, 0x005, 0x005,
    0x006, 0x006, 0x007, 0x107, 0x307, 0x507, 0x707, 0x507, 0x307, 0x107, 0x007,
    0x006, 0x006, 0x005, 0x005, 0x004, 0x004, 0x003, 0x003, 0x003, 0x002, 0x002,
    0x001, 0x001, 0x000, 0x000, 0x000, 0x000, 0x000, 0x001, 0x001, 0x002, 0x002,
    0x003, 0x103, 0x103, 0x104, 0x104, 0x105, 0x105, 0x106, 0x106, 0x207, 0x106,
    0x106, 0x105, 0x105, 0x104, 0x104, 0x103, 0x103, 0x003, 0x002, 0x002, 0x001,
    0x001, 0x000, 0x000, 0x000, 0x000, 0x000, 0x001, 0x101, 0x102, 0x102, 0x103,
    0x203, 0x203, 0x204, 0x204, 0x305, 0x305, 0x306, 0x306, 0x407, 0x306, 0x306,
    0x305, 0x305, 0x204, 0x204, 0x203, 0x203, 0x103, 0x102, 0x102, 0x101, 0x001,
    0x000, 0x000, 0x000, 0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x777,
    0x666, 0x555, 0x444, 0x333, 0x222, 0x111, 0x000, 0x000, 0x000, 0x111, 0x222,
    0x333, 0x444, 0x555, 0x666, 0x777, 0x777, 0x777, 0x777, 0x777, 0x777, 0x777,
    0x777, 0x777, 0x666, 0x555, 0x444, 0x333, 0x222, 0x111, 0x000, 0x000, 0x000,
    0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x777, 0x666, 0x555, 0x444, 0x333,
    0x222, 0x111, 0x000, 0x000, 0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666,
    0x777, 0x776, 0x775, 0x774, 0x773, 0x772, 0x771, 0x770, 0x770, 0x660, 0x550,
    0x440, 0x330, 0x220, 0x110, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x000, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x600, 0x500, 0x400,
    0x300, 0x200, 0x100, 0x000, 0x000, 0x000, 0x110, 0x220, 0x330, 0x440, 0x550,
    0x660, 0x770, 0x660, 0x550, 0x440, 0x330, 0x220, 0x110, 0x000, 0x000, 0x000,
    0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x600, 0x500, 0x400, 0x300,
    0x200, 0x100, 0x000, 0x000, 0x000, 0x110, 0x220, 0x330, 0x440, 0x550, 0x660,
    0x770, 0x660, 0x550, 0x440, 0x330, 0x220, 0x110, 0x000, 0x000, 0x000, 0x100,
    0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x700, 0x710, 0x720, 0x730, 0x740,
    0x750, 0x760, 0x770, 0x760, 0x750, 0x740, 0x730, 0x720, 0x710, 0x700, 0x700,
    0x600, 0x500, 0x400, 0x300, 0x200, 0x100, 0x000, 0x000, 0x000, 0x110, 0x220,
    0x330, 0x440, 0x550, 0x660, 0x770, 0x660, 0x550, 0x440, 0x330, 0x220, 0x110,
    0x000, 0x000, 0x000, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x600,
    0x500, 0x400, 0x300, 0x200, 0x100, 0x000, 0x000, 0x000, 0x110, 0x220, 0x330,
    0x440, 0x550, 0x660, 0x770, 0x660, 0x550, 0x440, 0x330, 0x220, 0x110, 0x000,
    0x000, 0x000, 0x000, 0x001, 0x101, 0x102, 0x102, 0x103, 0x203, 0x203, 0x204,
    0x204, 0x305, 0x305, 0x306, 0x306, 0x407, 0x306, 0x306, 0x305, 0x305, 0x204,
    0x204, 0x203, 0x203, 0x103, 0x102, 0x102, 0x101, 0x001, 0x000, 0x000, 0x000,
    0x000, 0x000, 0x101, 0x101, 0x202, 0x202, 0x303, 0x303, 0x303, 0x404, 0x404,
    0x505, 0x505, 0x606, 0x606, 0x707, 0x606, 0x606, 0x505, 0x505, 0x404, 0x404,
    0x303, 0x303, 0x303, 0x202, 0x202, 0x101, 0x101, 0x000, 0x000, 0x000, 0x000,
    0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
    0x000, 0x000, 0x000, 0x000, 0x000, 0x101, 0x101, 0x202, 0x202, 0x303, 0x303,
    0x414, 0x414, 0x515, 0x515, 0x616, 0x616, 0x717, 0x616, 0x616, 0x515, 0x515,
    0x414, 0x414, 0x303, 0x303, 0x202, 0x202, 0x101, 0x101, 0x000, 0x000, 0x000,
    0x101, 0x101, 0x212, 0x212, 0x313, 0x424, 0x424, 0x525, 0x535, 0x636, 0x636,
    0x636, 0x535, 0x525, 0x424, 0x424, 0x313, 0x212, 0x212, 0x101, 0x101, 0x000,
    0x000, 0x111, 0x333, 0x555, 0x777, 0x666, 0x666, 0x555, 0x555, 0x444, 0x444,
    0x333, 0x333, 0x333, 0x222, 0x222, 0x111,
};

// $1a328 and $1a392 sweep 16 consecutive palette entries in opposite
// directions around the horizon. $172c4 advances once every other VBL.
static uint32_t raster_color(const uint16_t* palette, int row, unsigned phase,
                             unsigned ink) {
  static const Byte bands[] = {8, 7, 6, 5, 4, 4, 3, 3, 3,
                               3, 3, 2, 2, 2, 2, 2, 2, 2};
  int y = row < ViewHeight / 2 ? row : ViewHeight - 1 - row;
  unsigned offset = 0;
  while (offset < sizeof bands && y >= bands[offset]) {
    y -= bands[offset++];
  }
  unsigned v = palette[(phase + offset + ink) % RasterColors];
  return 0xff000000u | ((v >> 8) * 255 / 7 << 16) |
         (((v >> 4) & 7) * 255 / 7 << 8) | (v & 7) * 255 / 7;
}

enum {
  FirstStrokeVbl = 202,
  DoubleSpeedVbl = 884,
  NormalSpeedVbl = 1420,
  ReverseVbl = 1460,
  JumpDurationVbl = 1780
};

// $19c02 stores the origin, starting radius, number of strokes and
// color increment for each sweep. End times approximate the observed
// VBL boundaries, rescaled to the native jump duration.
static const struct {
  unsigned end, origin, radius, count, delta;
} sweeps[] = {{210, 0, 20, 10, 8},
              {228, 0, 40, 10, 8},
              {261, 0, 80, 10, 8},
              {315, 0, 120, 10, 16},
              {380, 0, 159, 10, 32},
              {548, 2, 208, 64, 8},
              {738, 3, 110, 40, 4},
              {DoubleSpeedVbl, 1, 200, 50, 32},
              {NormalSpeedVbl, 0, 140, 130, 4},
              {ReverseVbl, 2, 150, 10, 0},
              {1500, 2, 170, 10, 0},
              {1590, 2, 200, 20, 0}};
static Byte rings[ViewHeight][W];
static unsigned strokes;

// $19d14 mirrors each point horizontally and vertically. The ST uses
// half the vertical displacement and clips before mirroring.
static void ring_point(unsigned origin, int dx, int dy, Byte ink) {
  if (dx >= 160 || dy > 125) return;
  int x = origin == 1 || origin == 2 ? dx : 160 + dx;
  int y = (origin >= 2 ? 19 : 81) - 18 + dy / 2;
  rings[y][x] = rings[y][W - 1 - x] = ink;
  rings[ViewHeight - 2 - y][x] = rings[ViewHeight - 2 - y][W - 1 - x] = ink;
}

// $19ce4 visits the full interval between consecutive octant samples.
static void stroke(unsigned origin, int radius, Byte ink) {
  int y = 0;
  for (int x = radius - 1; x > y; x--) {
    do {
      ring_point(origin, x, y, ink);
      ring_point(origin, y, x, ink);
      y++;
    } while (y * y < radius * radius - x * x);
    y--;
  }
}

static unsigned warp_frame(uint32_t* dst, unsigned ticks) {
  unsigned vbl = ticks * JumpDurationVbl / WarpTicks;
  // Integrate the palette speed across each boundary before converting
  // to half-rate palette steps. This keeps the color continuous at reversal.
  unsigned phase = vbl;
  if (vbl > DoubleSpeedVbl) phase += vbl - DoubleSpeedVbl;
  if (vbl > NormalSpeedVbl) phase -= vbl - NormalSpeedVbl;
  if (vbl > ReverseVbl) phase -= 2 * (vbl - ReverseVbl);
  phase /= 2;
  unsigned start = FirstStrokeVbl, total = 0;
  int color = 0;
  for (unsigned i = 0; i < sizeof sweeps / sizeof sweeps[0] && vbl >= start;
       i++) {
    unsigned end = sweeps[i].end, count = sweeps[i].count;
    unsigned n = vbl >= end ? count : (vbl - start) * count / (end - start);
    int delta = -(int)sweeps[i].delta;
    for (unsigned j = 0; j < n; j++) {
      if (total++ >= strokes)
        stroke(sweeps[i].origin, sweeps[i].radius - j, color >> 4);
      if (delta) {
        color = (color + delta) & 255;
        if (color < 16) {
          delta = -delta;
          color = (color + 2 * delta) & 255;
        }
      }
    }
    start = end;
  }
  strokes = total;
  blank_position(dst);
  for (int y = 0; y < ViewHeight; y++) {
    uint32_t colors[16];
    for (int i = 0; i < 16; i++)
      colors[i] = raster_color(jump_raster, y, phase, i);
    for (int x = 0; x < W; x++)
      dst[(y + ViewTop) * W + x] = colors[rings[y][x]];
  }
  return phase;
}

// $1a920 and $1a9dc. Stars use signed lateral offsets and a 12-bit
// initial depth. A star crossing the near plane returns at the far end.
typedef struct {
  int x, y, z;
} Star;
static Star stars[256];
static unsigned star_count, elapsed;
static uint32_t star_seed;

static void spawn(Star* s) {
  s->x = (int16_t)sample_noise(&star_seed);
  s->y = (int16_t)sample_noise(&star_seed) >> 2;
  s->z = sample_noise(&star_seed) & 4095;
}

void begin_approach(uint16_t position, bool jump) {
  planet_generate(position);
  star_seed = position;
  star_count = ((sample_noise(&star_seed) >> 8) | 64) + 1;
  for (unsigned i = 0; i < star_count; i++) spawn(stars + i);
  strokes = 0;
  memset(rings, 0, sizeof rings);
  elapsed = jump ? 0 : WarpTicks;
}

static bool project_star(Star s, int* x, int* y) {
  if (s.z < 0) return false;
  int scale = 0xfffff / (s.z + 16);
  *x = 160 + ((s.x * scale) >> 16);
  *y = 80 + ((s.y * scale) >> 16);
  return *x >= 0 && *x < 319 && *y > 18 && *y <= 143;
}

void orbit(uint32_t* dst, unsigned ticks) {
  static const uint32_t sky[8] = {0xff480048, 0xff24246d, 0xff244891,
                                  0xff2448da, 0xff6d6dda, 0xff6d91b6,
                                  0xff6db6da, 0xffffffff};
  if (ticks >= WarpTicks) {
    for (int y = ViewTop; y <= ViewBottom; y++)
      for (int x = 0; x < W; x++) dst[y * W + x] = 0xff000000;
  }
  while (elapsed < ticks && elapsed < WarpTicks) {
    int dz = -128 + (int)(elapsed + 1) / 2;
    for (unsigned i = 0; i < star_count; i++) {
      Star* s = stars + i;
      // Each skipped refresh can retire a star. Keep respawns and the
      // random sequence independent of which frames SDL presents.
      int x, y;
      if (!project_star(*s, &x, &y)) {
        spawn(s);
        s->z |= 0x1800;
      } else
        s->z += dz;
    }
    elapsed++;
  }
  unsigned phase = ticks < WarpTicks ? warp_frame(dst, ticks) : 0;
  for (unsigned i = 0; i < star_count; i++) {
    Star s = stars[i];
    int x, y;
    if (!project_star(s, &x, &y)) continue;
    if (ticks < WarpTicks && rings[y - ViewTop][x]) continue;
    unsigned color = (255 - (s.z >> 6)) >> 4;
    dst[y * W + x] = ticks < WarpTicks
                         ? raster_color(jump_raster, y - ViewTop, phase, color)
                         : sky[color < 9 ? 1 : color - 8];
  }
  if (ticks >= WarpTicks && !galaxy.ruined) {
    unsigned age = ticks - WarpTicks;
    globe(dst, (Byte)(0 - 2 * age),
          age >= MaxRadius - 2 ? MaxRadius : 2 + (int)age);
  }
}

// Surface scanner, $1b5f6 and $1b65c. Samples progress in longitude
// across the display and in latitude down each column.
static unsigned interpolate(unsigned a, unsigned b, unsigned fraction,
                            int zoom) {
  if (!fraction) return a;
  unsigned mid = (a + b) / 2;
  if (zoom == 2 || fraction == 2) return mid;
  return ((fraction == 1 ? a : b) + mid) / 2;
}

static unsigned latitude(int row, int y, int zoom) {
  const Byte* src = terrain + 64 * (row & 255) + (zoom == 2 ? 1 : 17);
  unsigned offset = y + (zoom == 2 ? 1 : 2);
  return interpolate(src[offset / zoom], src[offset / zoom + 1], offset % zoom,
                     zoom);
}

// $1b518 builds two interleaved sets of sixteen marker latitudes.
// $1b780 draws the part of each diamond inside the current 16-pixel strip.
static void scan_markers(uint32_t* dst, Byte phase, bool detail) {
  static const unsigned ink[] = {0, 0, 0, 0x280, 0x6c0, 0xc60, 0x1930};
  static const unsigned core[] = {0, 0, 0x100, 0x100, 0x100, 0x380, 0x6c0};
  static const uint32_t pulse[] = {0xffffff00, 0xffff0000, 0xffb60000,
                                   0xff6d0000, 0xff000000, 0xff6d0000,
                                   0xffb60000, 0xffff0000};
  int lat[32];
  uint32_t state = galaxy.position;
  for (int i = 31; i >= 0; i--) {
    int v = sample_noise(&state) & 127;
    lat[i] = v <= 56 ? v - 28 : 0;
  }
  int radius = detail ? 6 : 4, zoom = detail ? 4 : 2;
  for (int x = 0; x < W; x += 16) {
    for (int bank = 0; bank < 2; bank++) {
      int u = (2 * (phase + (x - 160) / zoom) + 16 * bank) & 511;
      int dy = lat[16 * bank + u / 32];
      if (!dy) continue;
      int shift = (u % 32) * (zoom / 2);
      if (detail && (shift < 16 || shift >= 48)) continue;
      for (int y = -radius; y <= radius; y++) {
        int depth = radius - (y < 0 ? -y : y);
        int pattern = detail ? depth : depth + (depth != 0);
        for (int j = 0; j < 16; j++) {
          int bit = (31 - j - shift) & 31;
          if (bit < 8 - depth || bit > 8 + depth) continue;
          int color =
              (ink[pattern] >> bit & 1) + 2 * (core[pattern] >> bit & 1);
          dst[(83 + dy * zoom / 2 + y) * W + x + j] =
              color ? pulse[((phase / 2) + (color == 2 ? 4 : 0)) & 7]
                    : 0xff000000;
        }
      }
    }
  }
}

void scan_surface(uint32_t* dst, Byte phase, bool detail) {
  for (int y = ViewTop; y <= ViewBottom; y++)
    for (int x = 0; x < W; x++) dst[y * W + x] = 0xff000000;
  int zoom = detail ? 4 : 2;
  for (int x = 0; x < W; x++) {
    int row = phase + (x - W / 2) / zoom;
    if (x % zoom && x < W / 2) row--;
    for (int y = 0; y < 124; y++) {
      unsigned a = latitude(row, y, zoom), b = latitude(row + 1, y, zoom);
      unsigned value = interpolate(a, b, x % zoom, zoom);
      // $1b70e applies an alternating half-step before quantization.
      if (!((x + y) & 1)) value += 8;
      unsigned color = value >> 4;
      dst[(20 + y) * W + x] = surface[color < 3 ? 3 : color > 15 ? 15 : color];
    }
  }
  if (galaxy.status & GuardedSite) scan_markers(dst, phase, detail);
}

// $1acf0 builds twenty adjacent 16-column strips. $1baf4 seeds a
// coarse field, $1bb34 interpolates each strip, and $1bbba dithers
// the central 124 samples to four bitplanes. Keep indices for the
// subsequent VBL palette animation rather than caching RGB frames.
static Byte waves[2][124][W];

static void wave_field(Byte out[124][W]) {
  Byte field[9 * 24 + 1] = {0}, strip[17 * 128 + 1] = {0};
  field[8] = field[104] = field[200] = 240;
  field[100] = field[108] = 120;
  for (int s = 4, depth = 1; s; s /= 2, depth++) {
    subdivide_grid(field, 0, 24 * s, 8 / s, s, 20 / s, depth);
    subdivide_grid(field, 12 * s, s, 20 / s, 12 * s, 16 / s - 1, depth);
  }
  field[0] = field[1] = 0;
  for (int group = 0; group < 20; group++) {
    memcpy(strip, strip + 16 * 128, 128);
    for (int k = 0; k <= 8; k++)
      strip[16 * 128 + 128 - 16 * k] = field[k * 24 + group];
    for (int i = 1; i < 16; i++) strip[i * 128] = strip[16 * 128];
    for (int s = 16, depth = 1; s > 1; s /= 2, depth++)
      subdivide_grid(strip, 16 * 128, s, 128 / s, 0, 1, depth);
    for (int s = 16, depth = 1; s > 1; s /= 2, depth++) {
      subdivide_grid(strip, 0, 128 * s, 16 / s, s, 128 / s, depth);
      subdivide_grid(strip, 64 * s, s, 128 / s, 64 * s, 32 / s - 1, depth);
    }
    for (int x = 0; x < 16; x++)
      for (int y = 0; y < 124; y++)
        out[y][group * 16 + x] =
            ((strip[x * 128 + y + 4] + (((x + y) & 1) ? 0 : 8)) >> 4) & 15;
  }
}

void begin_destruction(void) {
  // The ST uses the shared noise state. Seed locally for repeatability.
  noise = galaxy.position;
  multiplier = 0xc45;
  wave_field(waves[0]);
  wave_field(waves[1]);
}

void destruction_frame(uint32_t* dst, unsigned ticks) {
  // $1ae2c resets the sweep twice, starts the cooling pass at $1e0
  // and finally reverses it from $200. The planet flash is approximate.
  unsigned t = ticks / 2;
  if (t < 32) {
    globe(dst, 0, MaxRadius);
    for (int y = 48; y <= 128; y++)
      for (int x = 76; x <= 180; x++) {
        uint32_t* p = dst + y * W + x;
        if (*p != 0xff000000u)
          *p = raster_color(raster, y - ViewTop, 240 + t, (*p >> 4) & 15);
      }
    return;
  }
  t -= 32;
  unsigned phase = t < 200   ? t % 100
                   : t < 360 ? 240 + t - 200
                             : 256 - (t - 360);
  for (int y = 0; y < ViewHeight; y++) {
    uint32_t palette[16];
    for (unsigned i = 0; i < 16; i++)
      palette[i] = raster_color(raster, y, phase, i);
    for (int x = 0; x < W; x++) {
      int ink = y >= 2 && y < 126 ? waves[t >= 200][y - 2][x] : 0;
      dst[(y + ViewTop) * W + x] = palette[ink];
    }
  }
}
