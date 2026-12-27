// Exercise the same static SDL handlers and timers as the interactive build.
// Replace only SDL's wall clock, so ten minutes of inputs run in seconds.
#include <SDL.h>
static Uint32 now_ms;
#define SDL_GetTicks() now_ms
#ifdef main
#undef main
#endif
#define main game_main
#include "../src/main.c"
#undef main
// Read private flight fields for trace checks only, never for steering.
#include "../src/flight.c"
static unsigned branch_hash, branch_count, search_count;
static void trace_dialogue(unsigned event) {
  branch_hash = branch_hash * 31 + event;
  branch_count++;
  if (event == 0x1984a) search_count++;
}
#define TRACE_DIALOGUE trace_dialogue
// Read the stream position after a reply without drawing another word.
#include "../src/contact.c"

#define CHECK(expr)                                                           \
  do {                                                                        \
    if (!(expr)) {                                                            \
      fprintf(stderr,                                                         \
              "Route line %d: %s (page %d, position %04x, resident %d, last " \
              "line %04x, time %u)\n",                                        \
              __LINE__, #expr, page, galaxy.position, galaxy.resident,        \
              answer.offset, current_clock());                                \
      exit(1);                                                                \
    }                                                                         \
  } while (0)

// Read-only comparisons for tools/atari_route.py. The snapshots are
// never loaded into the Atari replay.
static void checkpoint(int leg, const char* event) {
  if (skip_flight) return;
  char name[80];
  snprintf(name, sizeof name, "build/route-%d-%s.cpt", leg, event);
  CHECK(save_game(name, (now_ms - game_start) / 1000));
}

static void wait_ms(unsigned ms) {
  now_ms += ms;
  advance_contact_idle(now_ms);
  if (transferring()) advance_transfer(now_ms);
  update_hand();
}

static void navigate(uint16_t target) {
  if (page == Orbit) pointer_click(64, 164, false);
  CHECK(page == Bridge);
  pointer_click(126, 184, false);
  CHECK(page == Map && target);
  pointer_click(32 + (target & 255), 145 - (target >> 8), false);
  CHECK(galaxy.target == target);
  pointer_click(160, 164, false);
  CHECK(page == Orbit && approaching() && galaxy.position == target);
  wait_ms(ArrivalMs);
  CHECK(!approaching());
}

static unsigned hash_bytes(const void* data, size_t size) {
  const Byte* bytes = data;
  unsigned h = 0;
  while (size--) h = h * 31 + *bytes++;
  return h;
}

// Headers hold position, touchdown tick and three Hatari hashes. The remaining
// lines are one-based mouse changes. The right button stays held throughout.
static void flight(FILE* inputs) {
  if (skip_flight) {
    CHECK(page == Orbit);
    pointer_click(188, 184, false);
    CHECK(visited());
    return;
  }
  // Each approach inherits terrain noise from the previous landing.
  unsigned pos, ticks, expected_trace, terrain, backdrop;
  unsigned trace = 0;
  int at, x, y;
  CHECK(fscanf(inputs, "%x%u%x%x%x", &pos, &ticks, &expected_trace, &terrain,
               &backdrop) == 5);
  CHECK(pos == galaxy.position);
  CHECK(page == Orbit);
  pointer_click(188, 184, false);
  CHECK(page == Flight && !flight_result);
  SDL_Event event = {
      .button = {.type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_RIGHT}};
  throttle_event(&event);
  CHECK(fscanf(inputs, "%d%d%d", &at, &x, &y) == 3);
  for (unsigned tick = 1; tick <= ticks; tick++) {
    CHECK(page == Flight && !flight_result);
    if ((int)tick == at) {
      CHECK(x >= 48 && x <= 268 && y >= 22 && y <= 134);
      steer_x = x;
      steer_y = y;
      CHECK(fscanf(inputs, "%d%d%d", &at, &x, &y) == 3);
    }
    wait_ms(FlightStepMs);
    advance_flight(now_ms, 0);
    // $1bf66 after each manual update, following 63 descent frames.
    if (tick > 63) {
      unsigned angle = heading * 128u;
      unsigned fields[] = {damage,      front,         distance, speed,
                           angle >> 16, angle & 65535, altitude};
      for (unsigned k = 0; k < sizeof fields / sizeof fields[0]; k++)
        trace = trace * 31 + fields[k];
    }
  }
  event.type = SDL_MOUSEBUTTONUP;
  throttle_event(&event);
  CHECK(!at && flight_result == 1 && visited());
  CHECK(trace == expected_trace);
  CHECK(hash_bytes(heights, sizeof heights) == terrain);
  CHECK(hash_bytes(ground, sizeof ground) == backdrop);
  printf("Landed at %u/%u in %u ticks, clock %04u\n", pos & 255, pos >> 8,
         ticks, current_clock());
}

static void send_icons(const Byte* tokens, unsigned n) {
  CHECK(page == Contact && !answered && !ui.length);
  for (unsigned i = 0; i < n; i++) {
    int slot = icon_slot(tokens[i]);
    int col = slot / 2 < LastKeyColumn ? slot / 2 : LastKeyColumn;
    click_contact(80 + 3 * col, 195);
    click_contact(56 + 16 * (slot / 2 - col), slot % 2 ? 164 : 144);
    CHECK(ui.length == i + 1 && ui.message[i] == tokens[i]);
    wait_ms(200);
  }
  click_contact(164, 122);
}

static uint16_t destinations[6];
static int clues;
static unsigned last_line;
static void replies(void) {
  for (int i = 0; page == Contact && answered; i++) {
    CHECK(i < 128);
    last_line = answer.offset;
    if ((last_line >= 0x2e97 && last_line <= 0x2ea9) || last_line == 0x533c ||
        last_line == 0x54e3) {
      Byte slots[PhraseSlots];
      unsigned n = expand_phrase(&answer, slots), coords[2] = {0}, side = 0;
      for (unsigned j = 1; j < n; j++) {
        if (slots[j] == SlashSlot) {
          CHECK(!side);
          side++;
          continue;
        }
        CHECK(slots[j] >= ZeroSlot && slots[j] < ZeroSlot + 10);
        coords[side] = coords[side] * 10 + slots[j] - ZeroSlot;
      }
      CHECK(side == 1 && coords[0] < 256 && coords[1] < 128 && clues < 6);
      destinations[clues++] = (coords[1] << 8) | coords[0];
    }
    wait_ms(1000);
    if (contact_finished() && can_board()) break;
    click_contact(164, 122);
  }
}

// Replay recorded idle expiries and key slots. Expected offsets, symbols,
// flags and random states are observations only, never interpreter inputs.
static void replay_idle(unsigned count) {
  while (count--) advance_contact_idle(idle_at);
}

static int replay_dialogue(FILE* inputs) {
  char event[12];
  int visits = 0, replies = 0;
  while (fscanf(inputs, "%11s", event) == 1) {
    if (!strcmp(event, "visit")) {
      unsigned pos;
      CHECK(fscanf(inputs, "%x", &pos) == 1);
      if (visits > 1) CHECK(board() && disintegrate());
      if (visits) {
        galaxy.target = pos;
        CHECK(travel());
      }
      CHECK(galaxy.position == pos);
      visits++;
      page = Flight;
      start_contact();
      continue;
    }
    unsigned before, offset, flags, after, state;
    Byte keys[LineTokens], slots[LineTokens], actual[PhraseSlots] = {0};
    CHECK(!strcmp(event, "line") && fscanf(inputs, "%u", &before) == 1);
    for (int j = 0; j < LineTokens; j++)
      CHECK(fscanf(inputs, "%2hhx", keys + j) == 1);
    CHECK(fscanf(inputs, "%x", &offset) == 1);
    for (int j = 0; j < LineTokens; j++)
      CHECK(fscanf(inputs, "%2hhx", slots + j) == 1);
    CHECK(fscanf(inputs, "%x%u%x", &flags, &after, &state) == 3);
    replay_idle(before);
    if (!speech_pending) {
      for (int j = 0; j < LineTokens && keys[j]; j++) {
        CHECK(keys[j] >= FirstIconSlot && keys[j] < FirstIconSlot + Icons);
        insert_symbol(keys[j] - FirstIconSlot);
      }
      send_message();
    }
    CHECK(answered == (offset != 0));
    if (answered) {
      CHECK(answer.offset == offset);
      expand_phrase(&answer, actual);
      CHECK(!memcmp(actual, slots, LineTokens));
      CHECK((unsigned)(story[0] * 256 + story[1]) == flags);
      replies++;
    }
    // Vary polling frequency. Repeated polls, a late first frame and a
    // missed last slot must consume exactly the same random draws.
    if (answered && replies % 2) {
      advance_speech(0);
      advance_speech(0);
      if (speech_length > 2) advance_speech(2);
      contact_portrait_draw(pixels);
      contact_portrait_draw(pixels);
    }
    advance_speech(-1);
    replay_idle(after);
    if (random_state != state)
      fprintf(stderr, "After %04x got %08x expected %08x\n", offset,
              random_state, state);
    CHECK(random_state == state);
  }
  CHECK(visits == 7 && replies && board() && rescued());
  printf(
      "Matched %d visible replies, panel bits and random stream through "
      "rescue\n",
      replies);
  return 0;
}

// Controlled encounters start before $18c54. Reset the scenario bits between
// visits but leave the interpreter's one-shot effect markers intact.
static int replay_banks(FILE* inputs) {
  Byte initial[StoryBytes];
  memcpy(initial, story, sizeof story);
  char event[12];
  unsigned banks = 0, visits = 0, turns = 0, lines = 0, clock = 0;
  for (;;) {
    CHECK(fscanf(inputs, "%11s", event) == 1);
    if (!strcmp(event, "end")) break;
    if (!strcmp(event, "visit")) {
      int site, bit;
      CHECK(fscanf(inputs, "%d%u", &site, &clock) == 2);
      CHECK(site >= 0 && site < SiteCount);
      memcpy(story, initial, sizeof story);
      assign_site_status(site, site_status(site) | ContactMask);
      for (;;) {
        CHECK(fscanf(inputs, "%d", &bit) == 1);
        if (!bit) break;
        CHECK(bit > -StoryBytes * 8 && bit < StoryBytes * 8);
        Byte mask = 1u << (abs(bit) % 8);
        if (bit < 0)
          story[-bit / 8] &= ~mask;
        else
          story[bit / 8] |= mask;
      }
      galaxy.resident = site;
      CHECK(contact_begin());
      CHECK(!(story[2] & 0xc0));
      banks |= 1u << (site / SitesPerBank);
      visits++;
      continue;
    }
    Byte tokens[LineTokens];
    unsigned n = 0, seed, searches, state, status, flags, count;
    CHECK(visits && !strcmp(event, "ask") && fscanf(inputs, "%x", &seed) == 1);
    for (;;) {
      unsigned token;
      CHECK(fscanf(inputs, "%u", &token) == 1);
      if (!token) break;
      CHECK(n < LineTokens && token <= Icons);
      tokens[n++] = token;
    }
    unsigned events, digest;
    CHECK(fscanf(inputs, "%u%u%x%x%x%x%u", &searches, &events, &digest, &state,
                 &status, &flags, &count) == 7);
    branch_hash = branch_count = search_count = 0;
    CHECK(searches && searches <= SearchRetries + 1);
    game_seed(seed);
    turns++;
    for (unsigned i = 0; i < count; i++) {
      Byte slots[PhraseSlots] = {0}, expected[LineTokens];
      unsigned offset;
      CHECK(fscanf(inputs, "%4x", &offset) == 1);
      for (int j = 0; j < LineTokens; j++)
        CHECK(fscanf(inputs, "%2hhx", expected + j) == 1);
      CHECK(contact_reply(tokens, n, clock, &answer));
      if (answer.offset != offset)
        fprintf(stderr, "Visit %u turn %u expected %04x got %04x\n", visits,
                turns, offset, answer.offset);
      CHECK(answer.offset == offset);
      expand_phrase(&answer, slots);
      CHECK(!memcmp(slots, expected, LineTokens));
      lines++;
    }
    CHECK(!contact_reply(tokens, n, clock, &answer));
    CHECK(search_count == searches);
    if (events != branch_count || digest != branch_hash)
      fprintf(stderr, "Visit %u turn %u expected %u/%08x events got %u/%08x\n",
              visits, turns, events, digest, branch_count, branch_hash);
    CHECK(branch_count == events && branch_hash == digest);
    CHECK(contact_finished() == !!(status & 128));
    CHECK(random_state == state);
    CHECK(hash_bytes(story, sizeof story) == flags);
  }
  CHECK(fscanf(inputs, "%11s", event) == EOF && !ferror(inputs));
  CHECK(banks == (1u << Banks) - 1);
  printf(
      "%u visits, %u exchanges and %u visible lines across all %d banks "
      "passed\n",
      visits, turns, lines, Banks);
  return 0;
}

int main(int argc, char** argv) {
  CHECK((argc == 3 || argc == 4) && load(argv[1]));
  skip_flight = !strcmp(argv[2], "--skip-flight");
  FILE* inputs = skip_flight ? NULL : fopen(argv[2], "r");
  CHECK(skip_flight || inputs);
  game_seed(0x53575357);
  CHECK(generate_world(game_word));
  if (argc == 4) {
    bool banks = !strcmp(argv[3], "--banks");
    CHECK(inputs && (banks || !strcmp(argv[3], "--dialogue")));
    int status = banks ? replay_banks(inputs) : replay_dialogue(inputs);
    fclose(inputs);
    return status;
  }
  begin_approach(galaxy.position, false);
  page = Languages;
  pointer_click(160, 100, false);
  flight(inputs);
  CHECK(page == Contact && galaxy.resident == 4);
  replies();
  send_icons((Byte[]){77, 50, 73}, 3);
  replies();
  send_icons((Byte[]){88}, 1);
  replies();
  CHECK(clues == 4);
  if (page == Contact) click_contact(284, 162);
  for (int i = 0; i < 6; i++) {
    CHECK(clues > i);
    navigate(destinations[i]);
    flight(inputs);
    CHECK(page == Contact && galaxy.resident == (i == 5 ? 27 : 60 + i % 4));
    replies();
    for (int tries = 0; tries < 8 && !can_board(); tries++) {
      send_icons((Byte[]){57}, 1);
      replies();
    }
    CHECK(can_board());
    checkpoint(i, "consent");
    if (i == 5)
      CHECK(last_line == 0x442f && (story[124] & 128) && (story[0] & 64));
    click_contact(16, 164);
    CHECK(page == Boarding);
    wait_ms(BoardingTicks * 20);
    CHECK(page == Bridge);
    checkpoint(i, "board");
    if (i == 5) break;
    CHECK(galaxy.passenger == 60 + i % 4);
    if (!skip_flight && i == 0)
      CHECK(
          save_game("build/route-passenger.cpt", (now_ms - game_start) / 1000));
    pointer_click(64, 132, false);
    pointer_click(64, 132, false);
    CHECK(page == Disintegrating);
    wait_ms(BurnTicks * 20);
    CHECK(page == Bridge && galaxy.passenger < 0);
    checkpoint(i, "burn");
  }
  CHECK(rescued() && galaxy.passenger < 0 && galaxy.deadline == UINT16_MAX);
  CHECK(rescue_scene(pixels, 59));
  if (skip_flight) {
    puts("Walkthrough with --skip-flight reached Torka");
    return 0;
  }
  uint32_t rescue_hash = frame_hash();
  unsigned rescue_clock = current_clock();
  CHECK(save_game("build/route-rescue.cpt", (now_ms - game_start) / 1000));
  navigate(0x432d);
  CHECK(galaxy.resident < 0);
  flight(inputs);
  CHECK(page == Flight);
  pointer_click(64, 164, false);
  CHECK(page == Bridge && (enabled_controls() & (1u << Revisit)));
  // Branch from the real first pickup. At an empty landing the transfer
  // control should light up, then hand the conversation to the passenger.
  restore_game("build/route-passenger.cpt", now_ms);
  CHECK(galaxy.passenger == 60 && !rescued() &&
        galaxy.position == destinations[0]);
  CHECK(galaxy.resident == 60 && galaxy.status == 0x1b);
  pointer_click(96, 176, false);
  CHECK(page == Orbit);
  flight(inputs);
  CHECK(page == Flight && galaxy.resident < 0 && galaxy.passenger == 60 &&
        enabled_controls() == 1);
  pointer_click(64, 164, false);
  navigate(0x432d);
  CHECK(!visited() && galaxy.resident < 0);
  flight(inputs);
  CHECK(page == Flight && enabled_controls() == 1);
  pointer_click(16, 164, false);
  CHECK(page == Unloading && galaxy.passenger < 0 && galaxy.resident == 60);
  wait_ms(UnloadingTicks * 20);
  CHECK(page == Contact && galaxy.site[60][0] == 0x432d &&
        galaxy.site[60][1] == destinations[0]);
  click_contact(284, 162);
  CHECK(page == Orbit);
  restore_game("build/route-rescue.cpt", now_ms);
  CHECK(page == Bridge && rescued() && galaxy.passenger < 0 &&
        current_clock() == rescue_clock);
  CHECK(galaxy.position == destinations[5] && galaxy.deadline == UINT16_MAX &&
        visited());
  CHECK(rescue_scene(pixels, 59) && frame_hash() == rescue_hash);
  CHECK(galaxy.resident == 27 && galaxy.status == 0x1b);
  wait_ms(12 * 3600000);
  CHECK(!strength && !can_board());
  pointer_click(252, 132, false);
  CHECK(page == Flight && !flight_result);
  fclose(inputs);
  puts(
      "Native map, full flights, UPCOM, five disintegrations, Torka and empty "
      "landing passed");
  return 0;
}
