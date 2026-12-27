#include "blood.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void set_site(int site, unsigned status) {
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
int main(int argc, char** argv) {
  if (argc == 4 && !strcmp(argv[1], "copy")) {
    unsigned seconds = 0;
    return load_game(argv[2], &seconds) && save_game(argv[3], seconds) ? 0 : 1;
  }
  if (argc < 3) return 1;
  int rescue = atoi(argv[2]);
  Galaxy g = {0};
  g.position = g.target = rescue ? 0x1e61 : 0x4000;
  g.first = 0;
  g.resident = rescue ? -1 : 6;
  g.passenger = rescue ? -1 : 5;
  g.bonus = rescue ? 0 : 6000;
  g.deadline = rescue ? UINT16_MAX : 7200;
  g.ruined = false;
  g.destruction_count = rescue ? 11 : 10;
  g.destroyed_next = 127;
  g.visited_next = 126;
  for (unsigned i = 0; i < SiteCount; i++)
    g.site[i][0] = g.site[i][1] = 0x1000 + i * 4;
  g.site[0][0] = g.site[0][1] = g.position;
  g.site[6][0] = g.position;
  g.site[6][1] = 0x1234;
  g.site[5][0] = 0x4567;
  g.site[5][1] = 0x2345;
  g.site[9][0] |= RuinedFlag;
  for (unsigned i = 0; i < HistoryLength; i++)
    g.destroyed[i] = g.visited[i] = UINT16_MAX;
  g.destroyed[127] = g.position | RuinedFlag;
  g.visited[126] = g.position;
  for (int i = 0; i < SiteCount; i++) set_site(i, 0x1f);
  if (!rescue) {
    set_site(6, 0x1f);
    set_site(5, 0x1f);
    set_site(9, 0x0f);
  } else {
    story[254] = story[255] = 255;
  }
  galaxy = g;
  return save_game(argv[1], rescue ? 7201 : 3723) ? 0 : 2;
}
