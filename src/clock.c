#include "blood.h"
#include <stdio.h>

// $1783c converts the IKBD clock into a word of minutes * 100 + seconds.
unsigned game_clock(unsigned seconds) {
  seconds %= SecondsPerDay;
  return (uint16_t)(seconds / 60 * ClockMinute + seconds % 60);
}

// $178d8. The first 15 minutes after the deadline have quiet intervals.
// Over 20 minutes late the increments increase to three and two pixels.
int tremor_strength(unsigned clock, uint16_t deadline) {
  if (clock <= deadline) return 0;
  unsigned late = clock - deadline;
  if (late <= 15 * ClockMinute && (late & 8)) return 0;
  return late > 20 * ClockMinute ? 3 : 1;
}

// $1744e reverses X every 12 VBLs and Y every four. The ST uses a
// bottom-origin Y coordinate, so positive dy moves upwards on SDL.
void tremor_step(Tremor* t, int strength, int x, int y, int min_y) {
  if (!strength) {
    *t = (Tremor){0};
    return;
  }
  if (!t->dx) *t = (Tremor){.dx = 1, .dy = 1, .x_count = 11, .y_count = 3};
  if (--t->x_count < 0) {
    t->x_count = 11;
    t->dx = -t->dx;
  }
  if (--t->y_count < 0) {
    t->y_count = 3;
    t->dy = -t->dy;
  }
  int next = x + t->x + t->dx * strength;
  if (next >= 0 && next <= 288) t->x = next - x;
  next = y + t->y - t->dy * (strength == 3 ? 2 : 1);
  if (next >= min_y && next <= 200) t->y = next - y;
}

int clock_test(void) {
  if (game_clock(7199) != 11959 || game_clock(7200) != 12000 ||
      tremor_strength(12000, 12000) || tremor_strength(12001, 12000) != 1 ||
      tremor_strength(12008, 12000) || tremor_strength(13501, 12000) != 1 ||
      tremor_strength(14000, 12000) != 1 ||
      tremor_strength(14001, 12000) != 3 || tremor_strength(14001, 65535))
    return 1;
  // Hatari, VBL 10975..11000 with the clock at 21:13 and deadline zero.
  static const int x[] = {13, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 40, 37,
                          34, 31, 28, 25, 22, 19, 16, 13, 10, 7,  10, 13, 16};
  static const int y[] = {18, 20, 22, 20, 18, 16, 14, 16};
  Tremor t = {.dx = 1, .dy = 1, .x_count = 10, .y_count = 2};
  for (int i = 1; i < 26; i++) {
    tremor_step(&t, 3, 13, 182, 91);
    if (13 + t.x != x[i] || 18 - t.y != y[i % 8]) return 1;
  }
  puts("Clock and hand motion passed");
  return 0;
}
