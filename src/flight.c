#include "blood.h"
#include <string.h>

// The flight renderer uses successive 1024-byte sections, independent
// of the texture used for orbit. $1bc54 fills the initial height field.
// Sixteen terrain rows wrap in memory. Rendering uses the nearest ten,
// steering bends thirteen, and each crossing advances the ring by one.
enum {
  Rows = 16,
  Span = 1024,
  Centre = Span / 2,
  VisibleRows = 10,
  SteeringRows = 13,
  RowSpacing = 50,
  NearDepth = 2,
  NearPairs = 5,
  TerrainFloor = 28,
  WireHeight = ViewHeight - 1,
  MaxSpeed = 22,
  FatalDamage = 8,
  AlarmLimit = 128,
  DetectionAltitude = 160,
  AimLeft = 48,
  AimRight = 268,
  AimTop = 22,
  AimBottom = 134,
  NeutralX = (AimLeft + AimRight) / 2,
  NeutralY = (AimTop + AimBottom) / 2
};

static Byte heights[Rows][Span], view[WireHeight][PanelWidth];
// The terrain and landing routines share $1c6de across launches.
static uint16_t seed = 0x1234;
static int front, distance, speed, altitude, damage, progress;
static int modes[5], descent, width, goal;
static int canyon, bend, hold, slope, offset;
static int aim_x = AimLeft, aim_y, warning;
static unsigned frames, loss_frame;
static uint32_t loss_seed;
// $1c2f0 holds 16.16 sample addresses. Store just the lateral part
// for each row, in 1/512 units (the smallest steering increment).
static unsigned track[Rows], heading;
static int height_eighths;
static unsigned camera_track[Rows];
static int camera_eye;
static unsigned exposure;
static bool alarm;

static int turn(void) { return (int8_t)(heading >> 9); }

static int sample_at(int row) { return (track[row] >> 9) & (Span - 1); }

static int clamp(int n, int lo, int hi) {
  return n < lo ? lo : n > hi ? hi : n;
}

static const uint32_t HUD = 0xffff0000;

static unsigned random16(void) {
  seed = (uint16_t)(seed * 0x3171u - 1);
  return seed;
}

// $1c656-$1c6dc, selected by the five pointers at $1c722.
// $1ca1e folds both the last shifted-out bit and bit 15 into the
// low two bits. Constant functions retain the midpoint remainder.
static int perturb(int mode, int depth, int step, int sum) {
  int v, high;
  switch (mode) {
    case 0:
    case 5:
    case 6:
      if (mode == 0)
        random16();
      else if (mode == 5)
        seed++;
      else
        seed--;
      v = (int8_t)seed;
      high = seed >> 15;
      break;
    case 1:
      v = (int8_t)(random16() | 128);
      high = 1;
      break;
    case 2:
      v = random16() & 127;
      high = 0;
      break;
    case 3:
      return -15 + 2 * (sum & 1);
    case 4:
      return 12 + 2 * (sum & 1);
    case 7:
      v = step - (sum & ~1);
      high = v < 0;
      v = (int8_t)v;
      break;
    case 8:
      random16();
      return (int8_t)(seed * 4 + 2 * (seed == 65535) + (seed >> 15));
    default:
      return 2 * (sum & 1);
  }
  return (int8_t)((v >> depth) * 4 + 2 * ((v >> (depth - 1)) & 1) + high);
}

// Midpoint subdivision at $1ca00. The final pass only interpolates.
static void subdivide(Byte* base, int step, int count, int mode, int depth) {
  for (; step; step /= 2, count *= 2, depth++) {
    for (int i = 0; i < count; i++) {
      Byte* p = base + i * 2 * step;
      int sum = p[0] + p[2 * step], mean = sum / 2;
      int h = mean + (depth == 7 ? 0 : perturb(mode, depth, step, sum));
      p[step] = h < 0 ? 0 : h >= 255 ? mean : h;
    }
  }
}

// $1c866-$1c954. Each bend has two straight stretches, with their
// lengths selected by the same generator as the terrain samples.
static void canyon_row(int index) {
  static const int turn[] = {12,  8,  4,  0, -4, -8, -12, -14,
                             -12, -8, -4, 0, 4,  8,  12,  14};
  if (--hold < 0) {
    slope = turn[bend];
    offset += slope;
    bend = (bend + 1) & 15;
    if (!(bend & 7)) hold = random16() & 31;
  } else {
    // $1c8bc only tests the bounds during a held slope. Overshoot
    // survives the turn, with a two-sample correction on this row.
    offset += slope;
    if (offset < 0 || offset >= 640) {
      bend = offset < 0 ? 8 : 0;
      offset += offset < 0 ? 2 : -2;
      hold = 0;
    }
  }
  unsigned first = index * Span + offset + 128;
  Byte base[257];
  for (unsigned i = 0; i < sizeof base; i++) {
    unsigned addr = first + i;
    base[i] = addr < Rows * Span ? heights[addr / Span][addr % Span] : 0;
  }
  memset(base + 32, 255, 193);
  subdivide(base, 16, 1, modes[4], 3);
  subdivide(base + 224, 16, 1, modes[4], 3);
  base[128] = 0;
  base[144] = random16();
  base[112] = random16();
  subdivide(base + 96, 8, 4, modes[4], 3);
  // $1c9ba clamps a full 512 bytes, even beyond the carved opening.
  for (int i = 0; i < 512 && first + i < Rows * Span; i++) {
    unsigned address = first + i;
    Byte* v = &heights[address / Span][address % Span];
    if ((unsigned)i < sizeof base) *v = base[i];
    if (*v < TerrainFloor) *v = TerrainFloor;
  }
}

static void next_row(int index) {
  Byte* row = heights[index];
  if (canyon) {
    // $1bf6e checks the generator counter immediately. The remaining
    // visible sections become the landing terrain at $1cb6c.
    if (canyon <= 128) {
      canyon_row(index);
      canyon++;
      return;
    }
    // $1c956 falls through into ridge generation with the row address
    // already aligned. Its final random draws seed the landing backdrop.
    goal = 1;
    progress &= 32767;
  }
  if (progress < 32768) {
    int drift = turn();
    progress = (progress + (64 - (drift < 0 ? -drift : drift)) * 4) & 65535;
    // $1c78a replaces only the integer word of the 16.16 address.
    if (progress >= 32768) track[index] = Centre * 512 + (track[index] & 511);
  }
  if (progress >= 32768 && width > 32) {
    // $1c794 narrows the opening by eight samples each row.
    memset(row + 288, 240, 449);
    memset(row + 513 - width, TerrainFloor, 2 * width + 1);
    subdivide(row + 256, 16, 1, modes[4], 2);
    subdivide(row + 736, 16, 1, modes[4], 2);
    subdivide(row + 512 - width, 16, 1, modes[4], 2);
    subdivide(row + 512 + width, 16, 1, modes[4], 2);
    // $1c7fe shares the canyon floor pass, including the outer slopes.
    for (int i = 256; i < 768; i++)
      if (row[i] < TerrainFloor) row[i] = TerrainFloor;
    width -= 8;
  } else if (progress >= 32768) {
    heading = 0;
    canyon = 1;
    offset = 256;
    hold = 7;
    bend = 3;
    slope = 0;
    canyon_row(index);
    canyon++;
  } else {
    // $1c990 centres the next ridge on the predicted camera path.
    int start = (goal ? 0 : sample_at(index)) - 256 + (random16() & 63);
    // A turn can place a ridge across the next 1024-byte boundary.
    // Keep the original contiguous samples, wrapping the terrain ring.
    Byte ridge[512];
    unsigned origin = (index * Span + start) & (Rows * Span - 1);
    for (unsigned i = 0; i < 512; i++) {
      unsigned addr = (origin + i) & (Rows * Span - 1);
      ridge[i] = heights[addr / Span][addr % Span];
    }
    for (int i = 128; i <= 384; i += 64) ridge[i] = random16();
    subdivide(ridge, 32, 7, modes[(progress >> 13) & 3], 2);
    for (unsigned i = 0; i < 512; i++) {
      unsigned addr = (origin + i) & (Rows * Span - 1);
      heights[addr / Span][addr % Span] =
          ridge[i] < TerrainFloor ? TerrainFloor : ridge[i];
    }
  }
}

void launch_probe(void) {
  static const int types[] = {0, 1, 2, 3, 5, 7, 9, 8, 0, 1, 3, 4, 5, 6, 7, 9};
  static const Byte fill[] = {1, 52, 66, 36};
  uint32_t state = 0x70000u + galaxy.position;
  for (int i = 0; i < 5; i++)
    modes[i] = types[(sample_noise(&state) >> 2) & 15];
  loss_seed = state;
  loss_frame = 0;
  for (int r = 0; r < Rows; r++)
    for (int x = 0; x < Span; x++) heights[r][x] = fill[x & 3];
  front = progress = damage = goal = 0;
  for (int r = 0; r < Rows; r++) track[r] = Centre * 512;
  // $1bcae and $1bd54 clear only the integer word of the turn.
  heading &= 511;
  // $1ca6c clears the count, but $17a46 toggles a separate byte at
  // $17a80. An odd prior count delays the ninth pulse by one packet.
  exposure = (exposure & 1) ? 17 : 0;
  alarm = false;
  frames = warning = 0;
  memset(view, 0, sizeof view);
  // $1cb1a steers once with the previous packet at $1c2c8 before
  // the IKBD replies. At cold boot its zero byte means AimLeft.
  aim_y = NeutralY;
  canyon = 0;
  descent = 1;
  width = 112;
  distance = NearDepth;
  speed = MaxSpeed;
  altitude = 1008;
  height_eighths = altitude * 8;
}

// The upper-right bridge button enters $1bddc instead of $1be5a.
// Pre-fill ten terrain sections and start under manual control.
void revisit_probe(void) {
  descent = 0;
  altitude = 34;
  height_eighths = altitude * 8;
  speed = 1;
  progress = 32768;
  width = 32;
  for (int i = 0; i < VisibleRows; i++) next_row(i);
}

// Generate the same ring of final terrain sections without simulating
// steering, collisions or the descent. Use the canyon centre for landing.
void skip_to_landing(void) {
  // At full turn (abs(turn()) == 64), forward progress can stall.
  // Straighten the remaining approach when skipping mid-flight.
  heading = 0;
  descent = 0;
  // A skipped descent has no pilot altitude. Use a mid-height view and
  // follow each bend, rather than placing all ten rows at the last offset.
  altitude = 128;
  distance = NearDepth;
  while (!goal) {
    int row = (front + VisibleRows) % Rows;
    next_row(row);
    if (goal) break;
    if (canyon) track[row] = (offset + 256) * 512;
    front = (front + 1) % Rows;
  }
}

void probe_throttle(int delta) {
  if (descent) return;
  speed = clamp(speed + delta, 0, MaxSpeed);
}

// $1c274 adds a progressively larger offset to each of thirteen
// consecutive rows. At speed one the steering rate is quartered.
static void steer(void) {
  if (!speed) return;
  int delta = (aim_x - NeutralX) * (speed == 1 ? 1 : 4);
  for (int i = 0; i < SteeringRows; i++)
    track[(front + i) % Rows] += delta * (i + 1);
  heading += delta * 2;
}

// $1799c reads a 220 by 112 IKBD packet. Keep the fractional altitude
// through the limit check and apply the three-unit lift afterwards.
static void controls(int x, int y, int throttle) {
  probe_throttle(throttle);
  aim_x = clamp(x, AimLeft, AimRight);
  aim_y = clamp(y, AimTop, AimBottom);
  int ceiling = canyon ? 240 : 252;
  height_eighths =
      clamp(height_eighths + NeutralY - aim_y, 32 * 8, ceiling * 8) + 24;
  altitude = height_eighths / 8;
}

// $1c09a processes the previous mouse packet. An alarm armed by the
// next IKBD interrupt first changes the width on the following frame.
static void update_warning(void) {
  if (alarm) {
    warning += altitude > 240 || speed > 6 + altitude / 8 ? 1 : -1;
    if (warning < 0) {
      warning = 0;
      alarm = false;
    }
    if (warning >= AlarmLimit) damage = FatalDamage;
  }
}

static bool detect_probe(void) {
  // $1bd36 and $17a40. Bit four lowers the detection threshold
  // from 4088 to 160. Only alternate high samples count.
  if ((galaxy.status & GuardedSite) && altitude >= DetectionAltitude) {
    exposure = (exposure + 1) % 18;
    if (exposure == 17) alarm = true;
    return (exposure & 1) != 0;
  }
  return false;
}

// $1c3f0 draws from front to back into two bitplanes. Each terrain
// column keeps the highest visible point. Slopes always use plane zero.

static int horizon[PanelWidth];

static void point(int* profile, int x, int y, int plane, bool slope) {
  if (x < 0 || x >= PanelWidth || y > profile[x] || (!slope && y == profile[x]))
    return;
  profile[x] = y;
  if (profile == horizon && y >= 0 && y < WireHeight) view[y][x] |= plane;
}

static int terrain_sample(int row, int u) {
  unsigned address = (row * Span + u) & (Rows * Span - 1);
  return heights[address / Span][address % Span];
}

// $1c40e projects both the wireframe ring and interpolated landing slices.
static void project_row(int* profile, const Byte* samples, int base, int mask,
                        unsigned lateral, int eye, int scale) {
  for (int dir = 1; dir >= -1; dir -= 2) {
    int u = lateral >> 9;
    if (scale > 255) {
      // $1c428 shifts the origin by the projected fractional
      // offset and interpolates each segment in both directions.
      int x = 127 - ((int)(lateral & 511) * scale >> 17);
      int h = samples[(base + u) & mask];
      int y = 0x400000 + (eye - 32 * h) * scale;
      int phase = -256;
      while (x >= 0 && x < 255) {
        int next = samples[(base + (u += dir)) & mask];
        int dy = h - next;
        int plane = !dy && h <= TerrainFloor ? 2 : 1;
        phase += scale;
        for (int t = y; phase >= 0; phase -= 256, t += dy * 8192) {
          point(profile, x, t >> 16, plane, dy != 0);
          x += dir;
          if (x < 0 || x >= 255) break;
        }
        y += dy * 32 * scale;
        h = next;
      }
    } else {
      // $1c552 skips samples until the next screen column.
      int phase = scale, x = 127;
      // Both paths through $1c602 decrement the source budget,
      // including samples that don't reach the next column.
      for (int n = 119; n >= (dir > 0 ? 1 : 0); n--, u += dir, phase += scale) {
        if (n != 119 && phase <= 255) continue;
        if (n != 119 || dir < 0) {
          int h = samples[(base + u) & mask];
          int y = 64 + (((eye - h * 32) * scale) >> 16);
          point(profile, x, y, h <= TerrainFloor ? 2 : 1, false);
        }
        x += dir;
        phase -= 256;
      }
    }
  }
}

// Interpolate the camera between flight updates. Project the original
// terrain again at the intermediate depth without advancing the generator.
static void project(int elapsed) {
  memset(view, 0, sizeof view);
  for (int i = 0; i < PanelWidth; i++) horizon[i] = WireHeight;
  int target = descent ? altitude * 32 : height_eighths * 4;
  int eye = camera_eye + (target - camera_eye) * elapsed / FlightStepMs;
  int depth = distance * FlightStepMs - speed * elapsed;
  for (int r = 0; r < VisibleRows; r++, depth += RowSpacing * FlightStepMs) {
    if (depth < NearDepth * FlightStepMs ||
        depth > VisibleRows * RowSpacing * FlightStepMs)
      continue;
    int row = (front + r) % Rows;
    int scale = 0xff00 * FlightStepMs / depth;
    int delta = (int32_t)(track[row] - camera_track[row]);
    unsigned lateral = camera_track[row] + delta * elapsed / FlightStepMs;
    project_row(horizon, (const Byte*)heights, row * Span, Rows * Span - 1,
                lateral & ((Span << 9) - 1), eye, scale);
  }
}

// $1be6a uses a spacing of 50 and checks the next two samples at crossing.
int fly_probe(int x, int y, int throttle) {
  if (goal || damage >= FatalDamage) return goal ? 1 : -1;
  frames++;
  distance -= speed;
  if (distance < NearDepth) {
    int p = sample_at(front);
    int h = (heights[front][p] + terrain_sample(front, p + 1)) / 2;
    if (!descent && h + 1 > altitude) {
      damage++;
      sound_play(SoundHit);
      speed = 0;
      distance = 8;
    } else {
      // The descent adds a row beyond the projected set ($1cac4).
      int tail = descent && frames == 1
                     ? 1
                     : (front + VisibleRows + (descent ? 1 : 0)) % Rows;
      track[tail] = track[(tail + Rows - 1) % Rows];
      next_row(tail);
      front = (front + 1) % Rows;
      distance += RowSpacing;
    }
  }
  memcpy(camera_track, track, sizeof track);
  camera_eye = descent ? altitude * 32 : height_eighths * 4;
  project(0);
  steer();
  update_warning();
  if (descent) {
    aim_x = NeutralX;
    altitude -= 12;
    if (altitude <= 256) {
      descent = 0;
      progress = 0;
      // Last visible row used the pre-decrement ceiling, then lift.
      altitude += 15;
      height_eighths = altitude * 8;
    }
  } else
    controls(x, y, throttle);
  bool pulse = detect_probe();
  if (damage >= FatalDamage)
    sound_play(SoundLoss);
  else if (!goal)
    probe_audio(speed, pulse);
  return damage >= FatalDamage ? -1 : goal;
}

// $1bfd2 fills 2017 pairs of words per frame, duplicating each
// pseudo-random word into both planes. The unfilled tail stays black.
void probe_loss(unsigned frame) {
  while (loss_frame < 10 && loss_frame <= frame) {
    memset(view, 0, sizeof view);
    for (unsigned i = 0; i < 2017; i++) {
      unsigned bits = sample_noise(&loss_seed);
      for (unsigned x = 0; x < 16; x++)
        if (bits & (0x8000u >> x)) view[i / 16][(i % 16) * 16 + x] = 3;
    }
    loss_frame++;
  }
}

// $17e8e and $1bcda. The vertical rails continue through the lower
// shutter. The last scanline is outside the 127-row wireframe buffer.
static void probe_frame(uint32_t* dst) {
  for (int x = PanelLeft; x < PanelLeft + PanelWidth; x++) {
    dst[16 * W + x] = dst[146 * W + x] = dst[148 * W + x] = 0xff2448da;
    dst[17 * W + x] = dst[147 * W + x] = 0xff6d91b6;
    dst[145 * W + x] = dst[149 * W + x] = 0xff000000;
  }
  for (int y = 17; y <= 147; y++) {
    uint32_t* row = dst + y * W;
    row[29] = row[290] = 0xff000000;
    row[30] = row[31] = row[288] = row[289] = 0xff6d6dda;
  }
}

void flight_draw(uint32_t* dst, unsigned elapsed, int pointer_x,
                 int pointer_y) {
  if (!loss_frame && frames)
    project(elapsed < FlightStepMs ? (int)elapsed : FlightStepMs);
  int sight_x = descent ? aim_x : clamp(pointer_x, AimLeft, AimRight);
  int sight_y = descent ? aim_y : clamp(pointer_y, AimTop, AimBottom);
  static const uint32_t palette[] = {0xff000000, 0xff0048ff, 0xff0091ff,
                                     0xffff0000};
  navigation(dst, false, 59);
  cockpit_buttons(dst, 0);
  probe_frame(dst);
  for (int y = 0; y < WireHeight; y++)
    for (int x = 0; x < PanelWidth; x++)
      dst[(ViewTop + y) * W + x + PanelLeft] = palette[view[y][x]];
  if (loss_frame) return;
  int marker = 26 + clamp(255 - altitude, 0, 254) / 2;
  if (marker > 143) marker = 143;
  for (int y = marker; y <= marker + 1; y++)
    for (int i = 0; i < 6; i++)
      dst[y * W + 34 + i] = dst[y * W + 280 + i] = HUD;
  if (alarm) {
    int y = sight_y - 2;
    for (int i = 1; i < warning; i += 2)
      dst[y * W + 32 + i] = dst[y * W + 287 - i] = HUD;
    for (int j = -2; j <= 2; j++) {
      int inset = warning + 2 - (j < 0 ? -j : j);
      for (int k = 0; k < 2; k++) {
        dst[(y + j) * W + 32 + inset + k] = HUD;
        dst[(y + j) * W + 287 - inset - k] = HUD;
      }
    }
  }

  // Nine-row reticles from $1c212. The direction cue blinks.
  static const uint16_t sight[4][9] = {
      {128, 128, 128, 0, 0xe38, 0, 128, 128, 128},
      {128, 128, 0x3080, 0x6000, 0xfe38, 0x6000, 0x3080, 128, 128},
      {128, 128, 0x8c, 6, 0xe3f, 6, 0x8c, 128, 128},
      {128, 0x1c0, 0x220, 0x410, 0xc18, 0x410, 0x220, 0x1c0, 128}};
  int shape = !(frames & 4) ? 0 : turn() > 9 ? 1 : turn() < -9 ? 2 : 3;
  for (int y = 0; y < 9; y++)
    for (int x = 0; x < 16; x++)
      if (sight[shape][y] & (0x8000 >> x))
        dst[(sight_y + y - 4) * W + sight_x + x - 8] = HUD;
  for (int i = 0; i < speed; i++)
    for (int k = 0; k < 6; k++)
      dst[140 * W + 72 + 8 * i + k] = dst[141 * W + 72 + 8 * i + k] = HUD;
  for (int i = 0; i < damage; i++)
    for (int k = 0; k < 6; k++) dst[21 * W + 36 + 8 * i + k] = HUD;
}

// $1cb6c-$1cd52: freeze the approach, then interpolate nine pairs of
// adjacent sections. The last four use twice the depth stride. Cache the
// resulting backdrop so portrait animation does not advance terrain noise.
static Byte ground[ViewHeight][PanelWidth];

// $1cd58 scans from right to left. Each of six light rays remembers
// the lowest screen Y it reached and rises by a different fixed slope.
// $1ce94 counts unblocked rays. Only newly visible spans are painted.
static int shade_row(const int* profile, int* skyline, int water,
                     int fraction) {
  static const int slope[] = {11, 9, 7, 6, 4, 47};
  // $1cd96 writes at +18 rather than +20. Ray six starts at
  // height zero and retains its fractional part between slices.
  enum { RayCount = sizeof slope / sizeof slope[0], LastRay = RayCount - 1 };
  int ray[RayCount];
  for (int i = 0; i < LastRay; i++) ray[i] = (ViewHeight - 1) * 16;
  ray[LastRay] = fraction;
  int previous = LastRay;
  for (int x = PanelWidth - 2; x >= 0; x--) {
    int y = profile[x], shade = RayCount;
    for (int k = 0; k < RayCount; k++) {
      if (y > (ray[k] >> 4))
        shade--;
      else
        ray[k] = 16 * y + (ray[k] & 15);
      ray[k] += slope[k];
    }
    if (y >= skyline[x]) continue;
    if (y >= water) shade = -1;
    if (shade >= 0 && previous >= 0) shade = (shade + previous) / 2;
    previous = shade;
    int left = shade;
    for (int row = y < 0 ? 0 : y; row < skyline[x]; row++) {
      ground[row][x] = shade < 0 ? 8 : shade ? 8 + shade : 0;
      if (--left < 0 && shade > 0) left = --shade;
    }
    skyline[x] = y;
  }
  return ray[LastRay] & 15;
}

void landing_prepare(bool from_flight) {
  if (!from_flight) {
    launch_probe();
    descent = 0;
    for (int i = 0; i < Rows; i++) next_row(i);
    altitude = 224;
  }
  int eye = heights[front][sample_at(front)];
  if (eye < altitude) eye = altitude;
  eye += 4;
  if (eye < 64) eye = 64;
  int skyline[PanelWidth];
  memset(ground, 0, sizeof ground);
  // $1cbaa closes the remaining distance one unit at a time. The last
  // wireframe at depth two survives wherever neither the land nor the
  // offset sky mask overwrites it. Earlier frames need no reconstruction.
  if (from_flight && distance > NearDepth) {
    memset(view, 0, sizeof view);
    for (int x = 0; x < PanelWidth; x++) horizon[x] = WireHeight;
    for (int i = 0; i < VisibleRows; i++) {
      int row = (front + i) % Rows;
      project_row(horizon, (const Byte*)heights, row * Span, Rows * Span - 1,
                  track[row] & ((Span << 9) - 1), eye * 32,
                  0xff00 / (NearDepth + i * RowSpacing));
    }
    memcpy(ground, view, sizeof view);
  }
  for (int x = 0; x < PanelWidth; x++) skyline[x] = ViewHeight - 1;
  // $1cd96 leaves $1ce8a intact, even between landings.
  static int fraction;
  int z = NearDepth;
  for (int r = 0; r < VisibleRows - 1; r++) {
    Byte slices[RowSpacing][PanelWidth];
    // $1cb44 doubles the stride for distant pairs. Each pair still
    // spans one row spacing, so the projection scale remains continuous.
    int step = r < NearPairs ? 1 : 2, n = RowSpacing / step;
    int a = (front + r) % Rows, b = (a + 1) % Rows;

    for (int x = 0; x < PanelWidth; x++) {
      int near = terrain_sample(a, sample_at(a) - 128 + x);
      int far = terrain_sample(b, sample_at(b) - 128 + x);
      int h = far < TerrainFloor ? TerrainFloor : far;
      int delta = (far - near) * 256 / (n - 1), frac = 0;
      for (int j = n - 1; j >= 0; j--) {
        slices[j][x] = h;
        if (h == TerrainFloor) continue;
        frac -= delta;
        h += frac >> 8;
        frac &= 255;
        // $1cd28 subtracts noise from the low byte only.
        h = (h & ~255) + (Byte)(h + 2 - (int)((random16() >> 5) & 7));
        if (h < TerrainFloor || h >= 255) {
          h = clamp(h, TerrainFloor, 255);
          frac = 0;
        }
      }
    }
    for (int j = 0; j < n && z < (VisibleRows - 1) * RowSpacing;
         j++, z += step) {
      int scale = 0xff00 / z;
      int profile[PanelWidth];
      for (int x = 0; x < PanelWidth; x++) profile[x] = ViewHeight - 1;
      project_row(profile, slices[j], 0, PanelWidth - 1, (PanelWidth / 2) * 512,
                  eye * 32, scale);
      int level = galaxy.status & GuardedSite ? 32 : 24;
      fraction = shade_row(profile, skyline,
                           64 + (((eye - level) * 32 * scale) >> 16), fraction);
    }
  }
  // $1cc64 starts clearing at $1d734, one column before the first
  // projected height. Preserve that alignment at the silhouette.
  for (int x = 0; x < PanelWidth; x++) {
    int edge = x ? skyline[x - 1] : ViewHeight - 1;
    for (int y = 0; y < edge; y++) ground[y][x] = 0;
  }
}

void landing_draw(uint32_t* dst) {
  static const uint32_t ink[16] = {0xff000000, 0xff0048ff,       0xff0091ff,
                                   0xffff0000, [8] = 0xffff6d00, 0xff24246d,
                                   0xff244891, 0xff2448da,       0xff6d6dda,
                                   0xff6d91b6, 0xff6db6da,       0xffffffff};
  probe_frame(dst);
  for (int y = 0; y < ViewHeight; y++)
    for (int x = 0; x < PanelWidth; x++)
      dst[(ViewTop + y) * W + x + PanelLeft] = ink[ground[y][x]];
}

// Hatari steering scene. Compare every terrain byte and the state at
// $1bf66 on each of the first 120 manual updates, including a collision.
static bool flight_replay(void) {
  seed = 0x1234;
  exposure = 0;
  heading = 0;
  aim_x = AimLeft;
  galaxy.position = 0x29ba;
  galaxy.status = 16;
  launch_probe();
  for (int i = 0; i < 63; i++)
    if (fly_probe(158, 78, 0)) return false;
  uint32_t terrain = 0, trace = 0;
  for (int r = 0; r < Rows; r++)
    for (int x = 0; x < Span; x++) terrain = terrain * 31 + heights[r][x];
  if (terrain != 0x6ec081b2 || descent) return false;
  for (int i = 1; i <= 120; i++) {
    if (fly_probe(190, 110, 0)) return false;
    uint32_t angle = heading * 128u;
    unsigned data[] = {damage,        front,    distance, speed, angle >> 16,
                       angle & 65535, altitude, progress, alarm, warning};
    for (unsigned j = 0; j < sizeof data / sizeof *data; j++)
      trace = trace * 31 + data[j];
    static const uint32_t projection[95] = {
        [1] = 0x23b9e67d,  [5] = 0xe7e19862,  [12] = 0x9c9ec8e0,
        [32] = 0x16c1f205, [64] = 0xb3ba1de2, [90] = 0x7a23bcbf,
        [94] = 0xd44fa03e};
    if (i <= 94 && projection[i]) {
      uint32_t h = 0;
      for (int y = 0; y < WireHeight; y++)
        for (int x = 0; x < PanelWidth; x++) h = h * 31 + view[y][x];
      if (h != projection[i]) return false;
    }
    if (i == 32) {
      // A render between ticks changes the image but must not
      // disturb the next step or the exact ST frame at this tick.
      Byte original[sizeof view];
      memcpy(original, view, sizeof view);
      project(FlightStepMs / 2);
      if (!memcmp(original, view, sizeof view)) return false;
      project(0);
      if (memcmp(original, view, sizeof view)) return false;
    }
    if (i == 94 && (speed || damage != 1 || distance != 8)) return false;
  }
  if (trace != 0x3b5b1480 || speed || damage != 1) return false;
  for (int i = 0; i < 16; i++) fly_probe(158, 22, 0);
  if (speed || distance != 8) return false;
  probe_throttle(1);
  fly_probe(158, 78, 0);
  if (speed != 1 || distance != 7) return false;

  // The original 101/30 recording ended at $ffd41000. The next
  // launch at 196/26 kept $1000 through the first descent turn.
  galaxy.position = 0x1ac4;
  aim_x = AimLeft;
  heading = 0xffd41000u >> 7;
  launch_probe();
  for (int i = 0; i < 64; i++)
    if (fly_probe(158, 134, 0)) return false;
  if (heading * 128u != 0xfffe5800u) return false;
  aim_x = 108;
  exposure = 5;
  heading = 0;
  launch_probe();
  fly_probe(158, 134, 0);
  if (heading * 128u != 0xffff3800u) return false;
  for (int i = 1; i < 63; i++) fly_probe(158, 134, 0);
  if (warning != 45) return false;

  galaxy.position = 0x29ba;
  launch_probe();
  heading = 64u << 9;
  skip_to_landing();
  if (!goal || !canyon) return false;

  // At altitude 255, sustained exposure only destroys probes on
  // planets where the status bit enables detection.
  for (int guarded = 0; guarded < 2; guarded++) {
    galaxy.status = guarded ? 16 : 0;
    launch_probe();
    int result = 0;
    for (int i = 0; i < 220 && !result; i++) result = fly_probe(158, 78, 0);
    if (result != -guarded || (!guarded && warning)) return false;
  }
  probe_loss(9);
  uint32_t noise = 0;
  for (int y = 0; y < WireHeight; y++)
    for (int x = 0; x < PanelWidth; x++) noise = noise * 31 + view[y][x];
  return loss_seed == 0x9cbeb198 && noise == 0x56310c4c;
}

int flight_test(void) {
  Galaxy saved = galaxy;
  bool ok = flight_replay();
  galaxy = saved;
  return ok ? 0 : 1;
}
