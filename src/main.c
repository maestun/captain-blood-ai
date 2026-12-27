#include "blood.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>

static uint32_t pixels[W * H];
static Byte query[16];
static int actor, mouse_x = 135, mouse_y = 81;
static bool alternate, speaking, paused, preview;
static Record reply;
static unsigned frame;
static Uint32 jump_start, destruction_start;
static bool jumping;

// Stretch only the raster sweep. The globe grows and spins at 50 Hz.
enum {
  WarpTickMs = 25,
  OrbitTickMs = 20,
  WarpMs = WarpTicks * WarpTickMs,
  ArrivalMs = WarpMs + (ArrivalTicks - WarpTicks) * OrbitTickMs
};

static unsigned orbit_ticks(Uint32 age, bool jump) {
  if (!jump) return WarpTicks + age / OrbitTickMs;
  if (age < WarpMs) return age / WarpTickMs;
  return WarpTicks + (age - WarpMs) / OrbitTickMs;
}

static int length, current = -1, lang = 2, hover = -1;
enum Page {
  Title,
  Languages,
  Orbit,
  Vocabulary,
  Portraits,
  Map,
  Scanner,
  Flight,
  Contact,
  Bridge,
  Destruction,
  Boarding,
  Unloading,
  Disintegrating
};
static enum Page page = Title;
static bool tools_mode, skip_intro, skip_flight, god_mode;

static bool detail;
static Uint32 scan_start;
static Byte scan_phase;

// Hatari measured 98 manual flight iterations over 500 VBLs, and
// six or seven VBLs between noise frames after losing the probe.
enum { NoiseStepMs = 125 };
static Uint32 flight_tick;
static int flight_result, steer_x, steer_y;

static void finish_landing(void);

// $1799c latches the IKBD buttons. Buffer short taps between physics ticks.
static unsigned throttle_held, throttle_taps;

static void throttle_event(const SDL_Event* event) {
  if (event->type == SDL_WINDOWEVENT &&
      event->window.event == SDL_WINDOWEVENT_FOCUS_LOST)
    throttle_held = throttle_taps = 0;
  if (event->type != SDL_MOUSEBUTTONDOWN && event->type != SDL_MOUSEBUTTONUP)
    return;
  if (event->button.button != SDL_BUTTON_LEFT &&
      event->button.button != SDL_BUTTON_RIGHT)
    return;
  unsigned bit = SDL_BUTTON(event->button.button);
  if (event->type == SDL_MOUSEBUTTONDOWN) {
    throttle_held |= bit;
    throttle_taps |= bit;
  } else
    throttle_held &= ~bit;
}

static int mouse_throttle(void) {
  unsigned buttons = throttle_held | throttle_taps;
  throttle_taps = 0;
  return !!(buttons & SDL_BUTTON_RMASK) - !!(buttons & SDL_BUTTON_LMASK);
}

static void skip_probe(void) {
  skip_to_landing();
  finish_landing();
}

static void start_flight(bool revisit) {
  Uint32 now = SDL_GetTicks();
  if (galaxy.ruined || (jumping && now - jump_start < ArrivalMs)) return;
  sound_play(revisit ? SoundRevisit : SoundLaunch);
  launch_probe();
  if (revisit) revisit_probe();
  throttle_held = throttle_taps = 0;
  steer_x = 158;
  steer_y = 78;
  flight_tick = now;
  flight_result = 0;
  page = Flight;
  if (skip_flight) skip_probe();
}

static void scanner(void) {
  Uint32 now = SDL_GetTicks();
  if (galaxy.ruined) return;
  if (page == Scanner) {
    scan_phase -= 2 * ((now - scan_start) / 100);
    detail = !detail;
  } else {
    unsigned ticks = orbit_ticks(now - jump_start, jumping);
    if (jumping && ticks < ArrivalTicks) return;
    scan_phase = (Byte)(-2 * (ticks - WarpTicks));
    detail = false;
    sound_play(SoundScan);
    page = Scanner;
  }
  scan_start = now;
}

static void seek(int direction) {
  int i = current;
  for (int n = 0; n < count; n++) {
    i = (i + direction + count) % count;
    bool found = preview ? records[i].bank == (unsigned)actor &&
                               exchange(records + i, query, length, &reply)
                         : matches(records + i, query, length);
    if (found) {
      current = i;
      return;
    }
  }
  current = -1;
}

static void icon(int slot, int x, int y, bool hot) {
  for (int row = 0; row < 18; row++) {
    unsigned bits = glyph(slot, row);
    for (int col = 0; col < 16; col++) {
      bool ink = (bits & (0x8000 >> col)) != 0;
      if (slot < 109) ink = !ink && col != 0;
      pixels[(y + row) * W + x + col] = ink ? (hot ? 0xff120d21 : 0xff9ce4ed)
                                            : (hot ? 0xffffba67 : 0xff162740);
    }
  }
}

static void phrase(const Record* r, char* out, size_t cap, bool flags) {
  size_t used = 0;
  *out = 0;
  for (unsigned i = 0; i < r->length; i++) {
    Token t = r->tokens[i];
    char args[16] = "", tag[8] = "";
    if (t.id == CoordinateToken && !flags && (t.a | t.b) > 0 &&
        (t.a | t.b) <= SiteCount) {
      unsigned coord = galaxy.site[(t.a | t.b) - 1][t.a != 0];
      snprintf(args, sizeof args, "[%u,%u]", coord & 255, (coord >> 8) & 127);
    } else if (t.id <= CoordinateToken)
      snprintf(args, sizeof args, "[%u,%u]", t.a, t.b);
    if (flags && t.flags) snprintf(tag, sizeof tag, "{%u}", t.flags);
    int n = snprintf(out + used, cap - used, " %s%s%s", word(lang, t.id), args,
                     tag);
    if (n < 0 || (size_t)n >= cap - used) break;
    used += n;
  }
}

static Upcom ui;
static bool dragging;
static int scroll_direction;
static Uint32 scroll_tick, contact_start;
static Record answer;
static bool answered;
static Uint32 game_start, idle_at, panel_start;
static int last_spoken;
static Tremor motion;
static int strength;
static Uint32 motion_tick;

static unsigned current_clock(void) {
  return game_clock((SDL_GetTicks() - game_start) / 1000);
}

static bool approaching(void);

// $17942 is the maximum reach measured upwards from the bottom.
static int arm_limit(void) {
  switch (page) {
    case Map:
      return 12;
    case Scanner:
      return 146;
    case Contact:
      return 111;
    case Flight:
      return 100;
    case Languages:
      return 85;
    case Orbit:
      if (approaching())
        return 150;  // $1a1e6 limits the hand to the lower panel.
      return galaxy.ruined ? 96 : 91;
    default:
      return 91;
  }
}

// $19282 keeps the animated tip active for a spoken line. Track that
// separately so ending speech cannot cancel a real button hold.
enum { SpeechPress = 1u << 8 };
static unsigned arm_inputs, arm_phase;
static Uint32 arm_tick;

static void arm_input(unsigned bit, bool down, Uint32 now) {
  if (down) {
    if (!arm_inputs) arm_tick = now;
    arm_inputs |= bit;
  } else if (arm_inputs & bit) {
    arm_inputs &= ~bit;
    if (!arm_inputs) arm_phase += 96 * (1 + (now - arm_tick) / 20);
  }
}

static void arm_event(const SDL_Event* event) {
  if (event->type == SDL_WINDOWEVENT &&
      event->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
    arm_inputs = 0;
    return;
  }
  if (event->type != SDL_MOUSEBUTTONDOWN && event->type != SDL_MOUSEBUTTONUP)
    return;
  if (event->button.button != SDL_BUTTON_LEFT &&
      event->button.button != SDL_BUTTON_RIGHT)
    return;
  arm_input(SDL_BUTTON(event->button.button),
            event->type == SDL_MOUSEBUTTONDOWN, SDL_GetTicks());
}

static int arm_y(void) {
  int y = mouse_y + motion.y;
  return y < arm_limit() ? arm_limit() : y > H ? H : y;
}

static void draw_pointer(void) {
  unsigned phase = arm_phase;
  if (arm_inputs) phase += 96 * (1 + (SDL_GetTicks() - arm_tick) / 20);
  arm_draw(pixels, mouse_x + motion.x, arm_y(), arm_limit(), page == Map,
           arm_inputs != 0, phase);
}

static void update_hand(void) {
  Uint32 now = SDL_GetTicks();
  strength = god_mode ? 0 : tremor_strength(current_clock(), galaxy.deadline);
  if (page != Bridge && page != Orbit && page != Map && page != Scanner &&
      page != Contact && !(page == Flight && flight_result > 0))
    strength = 0;
  if (!strength) {
    motion = (Tremor){0};
    motion_tick = now;
    return;
  }
  if (now - motion_tick > 200) motion_tick = now - 200;
  while (now - motion_tick >= 20) {
    tremor_step(&motion, strength, mouse_x, mouse_y, arm_limit());
    motion_tick += 20;
  }
}

// $1936e steps once per audible icon. $193b8 performs one final
// step even for the empty reply that returns control to the editor.
static Byte speech_slots[PhraseSlots];
static unsigned speech_next, speech_length;
static bool speech_pending;

static void start_speech(bool greeting) {
  speech_length = answered ? expand_phrase(&answer, speech_slots) : 0;
  if (speech_length > LineTokens) speech_length = LineTokens;
  speech_next = 0;
  speech_pending = true;
  last_spoken = -1;
  speak(answered ? &answer : NULL, greeting);
}

static void advance_speech(int slot) {
  if (!speech_pending || slot < -1) return;
  while (speech_next < speech_length &&
         (slot < 0 || speech_next <= (unsigned)slot)) {
    unsigned icon = speech_slots[speech_next++];
    if (icon >= FirstIconSlot && icon < FirstIconSlot + Icons)
      contact_portrait_step(true);
  }
  last_spoken = slot;
  if (slot < 0) {
    contact_portrait_step(true);
    speech_pending = false;
  }
}

static void respond(bool greeting) {
  if (!greeting) advance_speech(-1);
  if (contact_finished()) {
    page = Orbit;
    return;
  }
  answered = contact_reply(ui.message, ui.length, current_clock(), &answer);
  if (!answered && contact_finished()) {
    page = Orbit;
    return;
  }
  start_speech(greeting);
  if (!answered) {
    ui.length = ui.cursor = 0;
    memset(ui.message, 0, sizeof ui.message);
  }
}

static void start_contact(void) {
  if (!contact_begin()) return;
  if (page != Flight) landing_prepare(false);
  page = Contact;
  navigation(pixels, false, 59);
  landing_draw(pixels);
  contact_portrait_start(pixels, galaxy.resident / SitesPerBank);
  contact_start = SDL_GetTicks();
  idle_at = contact_start + 120;
  ui = (Upcom){0};
  dragging = false;
  scroll_direction = 0;
  mouse_x = 160;
  mouse_y = 122;
  respond(true);
}

static void finish_landing(void) {
  audio_stop();
  flight_result = 1;
  remember_landing();
  landing_prepare(true);
  start_contact();
}

static void advance_flight(Uint32 now, int throttle) {
  if (now - flight_tick > 200) flight_tick = now - 200;
  while (!flight_result && now - flight_tick >= FlightStepMs) {
    flight_tick += FlightStepMs;
    int mouse = mouse_throttle();
    flight_result = fly_probe(steer_x, steer_y, mouse ? mouse : throttle);
    if (flight_result > 0)
      finish_landing();
    else if (flight_result < 0) {
      flight_tick = now;
      probe_loss(0);
    }
  }
}

static void advance_contact_idle(Uint32 now) {
  if (page != Contact) return;
  advance_speech(speaking_slot());
  // $18e5a tests the timer only after the blocking speech routine
  // returns. A long utterance causes one expiry, not a backlog.
  if (!speech_pending && !contact_finished() && (Sint32)(now - idle_at) >= 0) {
    idle_at = now + 20 * (6 + (game_word() & 15));
    contact_portrait_step(false);
  }
}

static const char* notice;
static Uint32 notice_start;
static int confirm_key;
static Uint32 transfer_start;
static unsigned transfer_bank, transfer_clock;

static bool transferring(void) {
  return page == Boarding || page == Disintegrating || page == Unloading;
}

static void notify(const char* text) {
  notice = text;
  notice_start = SDL_GetTicks();
  confirm_key = 0;
}

static void begin_transfer(enum Page action, int site) {
  transfer_start = SDL_GetTicks();
  transfer_clock = current_clock();
  transfer_bank = site / SitesPerBank;
  page = action;
  notify(NULL);
  sound_play(action == Disintegrating ? SoundDisintegrate : SoundTransfer);
}

static void pickup(void) {
  int site = galaxy.resident;  // Rescue frees the passenger slot immediately.
  if (board()) begin_transfer(Boarding, site);
}

enum { BoardingTicks = 107, UnloadingTicks = 99, BurnTicks = 194 };

static void advance_transfer(Uint32 now) {
  unsigned tick = (now - transfer_start) / 20;
  if (page == Unloading && tick >= UnloadingTicks) {
    page = Flight;
    flight_result = 1;
    start_contact();
  } else if (page == Boarding && tick >= BoardingTicks) {
    panel_start = transfer_start + BoardingTicks * 20;
    page = Bridge;
    notify(rescued() ? "Torka rescued"
                     : "Passenger aboard | T unload at an empty planet   X "
                       "disintegrate");
  } else if (page == Disintegrating && tick >= BurnTicks) {
    panel_start = now - 59 * 20;
    page = Bridge;
    notify("Passenger disintegrated");
  }
}

// $18624 disables the transfer button, then lights each bridge button
// in descending order. Each newly enabled button flashes for seven VBLs.
static unsigned boarding_controls(unsigned tick) {
  if (tick < 10) return tick < 5 || !(tick & 1);
  unsigned mask = 0;
  for (unsigned i = 0; i < 4; i++) {
    unsigned start = 10 + 7 * i;
    if (tick >= start && (tick - start >= 7 || !((tick - start) & 1)))
      mask |= 16u >> i;
  }
  if (tick >= 99 && (tick & 1) && visited()) mask |= 512;
  return mask;
}

static void draw_transfer(unsigned tick) {
  if (page == Unloading) {
    navigation(pixels, false, 59);
    cockpit_buttons(pixels, 1);
    landing_draw(pixels);
  } else {
    bool burn = page == Disintegrating;
    unsigned mask = burn ? (visited() ? 0x21e : 0x1e) : boarding_controls(tick);
    bridge_screen(pixels, mask, burn ? 59 : 0);
    draw_position(pixels);
    if (burn) draw_clock(pixels, transfer_clock);
    // $18b38 alternates a blank frame with two more visible rows.
    unsigned height = burn || tick >= 98         ? 31
                      : tick > 36 && !(tick & 1) ? (tick - 36) / 2
                                                 : 0;
    unsigned phase = burn && tick > 1 ? tick - 1 : 0;
    passenger_draw(pixels, transfer_bank, height, phase > 192 ? 192 : phase);
  }
}

static void restore_game(const char* path, Uint32 now) {
  unsigned seconds;
  if (!load_game(path, &seconds)) {
    notify("Cannot load BLOOD.CPT");
    return;
  }
  page = Bridge;
  panel_start = now;
  game_start = now - seconds * 1000u;
  jump_start = now;
  jumping = false;
  begin_approach(galaxy.position, false);
  actor = galaxy.resident >= 0 ? galaxy.resident / SitesPerBank : 0;
  frame = length = 0;
  current = -1;
  seek(1);
  notify("Loaded BLOOD.CPT");
}

static void cockpit(int key) {
  Uint32 now = SDL_GetTicks();
  unsigned seconds = (now - game_start) / 1000;
  bool confirmed = key == confirm_key && now - notice_start < 4000;
  confirm_key = 0;
  if (key == SDLK_F9) {
    restore_game("BLOOD.CPT", now);
    return;
  }
  if (jumping && now - jump_start < ArrivalMs) return;
  if (key == SDLK_F5) {
    notify(save_game("BLOOD.CPT", seconds) ? "Saved BLOOD.CPT"
                                           : "Cannot save BLOOD.CPT");
  } else if (key == SDLK_t) {
    if (!unload()) {
      notify("Unloading requires a passenger and an empty planet");
      return;
    }
    actor = galaxy.resident / SitesPerBank;
    if (page != Flight) landing_prepare(false);
    begin_transfer(Unloading, galaxy.resident);
  } else if (key == SDLK_x && galaxy.passenger >= 0) {
    if (!confirmed) {
      notify("Click disintegrate or press X again to confirm");
      confirm_key = key;
      return;
    }
    int site = galaxy.passenger;
    if (disintegrate()) begin_transfer(Disintegrating, site);
  } else if (key == SDLK_d && !galaxy.ruined) {
    if (!confirmed) {
      notify("Click destroy or press D again to confirm");
      confirm_key = key;
      return;
    }
    if (destroy_planet()) {
      begin_destruction();
      sound_play(SoundDestroy);
      destruction_start = now;
      page = Destruction;
      notify(NULL);
    }
  } else if (key == SDLK_c || key == SDLK_v) {
    if (galaxy.ruined || (key == SDLK_v && !visited())) {
      notify("No landing recorded");
      return;
    }
    if (key == SDLK_v) {
      start_flight(true);
      return;
    }
    start_contact();
    if (page != Contact) notify("No contact");
  }
}

static bool approaching(void) {
  return jumping && SDL_GetTicks() - jump_start < ArrivalMs;
}

// Consume repeats so holding S through arrival cannot open the scanner.
static bool sequence_key(SDL_Keycode key, bool repeat) {
  if (key != SDLK_s) return false;
  if (page == Orbit && approaching()) {
    if (!repeat) jump_start = SDL_GetTicks() - ArrivalMs;
  } else if (page == Destruction) {
    if (!repeat) page = Orbit;
  } else if (page == Flight && !flight_result) {
    if (!repeat) skip_probe();
  } else if (page == Orbit || page == Scanner) {
    if (!repeat) scanner();
  } else
    return false;
  return true;
}

static void map_key(SDL_Keycode key) {
  switch (key) {
    case SDLK_LEFT:
      map_move(-1, 0);
      break;
    case SDLK_RIGHT:
      map_move(1, 0);
      break;
    case SDLK_UP:
      map_move(0, 1);
      break;
    case SDLK_DOWN:
      map_move(0, -1);
      break;
    default:
      return;
  }
  notify(NULL);
}

static void jump(void) {
  if (!travel()) {
    notify("Choose a different destination");
    return;
  }
  notify(NULL);
  begin_approach(galaxy.position, true);
  jumping = true;
  jump_start = SDL_GetTicks();
  page = Orbit;
  if (galaxy.resident >= 0) actor = galaxy.resident / SitesPerBank;
}

// $187e2. The original dispatcher compares inclusive bounds in half
// pixels and bottom-origin scan lines. The mask is the word at $17e02.
enum Control {
  Transfer,
  Disintegrate,
  Disk,
  Planet,
  MapButton,
  Drive,
  Probe,
  Destroy,
  Scan,
  Revisit
};
static const Byte bounds[][4] = {{3, 13, 30, 42},    {27, 37, 62, 74},
                                 {27, 37, 30, 42},   {43, 53, 18, 30},
                                 {59, 68, 10, 22},   {74, 86, 22, 44},
                                 {91, 100, 10, 22},  {108, 117, 18, 30},
                                 {124, 133, 30, 42}, {124, 133, 62, 74}};

static unsigned enabled_controls(void) {
  if (page == Flight && flight_result > 0 && galaxy.resident < 0 &&
      galaxy.passenger >= 0)
    return 1;
  if (page == Bridge)
    return 0x1c | (galaxy.passenger >= 0 ? 2 : 0) | (visited() ? 512 : 0);
  if (page == Map) return 1u << Drive;
  if (page == Scanner) return 0x108;
  if (page == Orbit && !galaxy.ruined && !approaching()) return 0x1c0;
  return 0;
}

static int control_at(int x, int y) {
  unsigned mask = enabled_controls();
  for (int i = 0; i < 10; i++) {
    const Byte* b = bounds[i];
    if ((mask & (1u << i)) && x / 2 >= b[0] && x / 2 <= b[1] &&
        200 - y >= b[2] && 200 - y <= b[3])
      return i;
  }
  return -1;
}

static void show_bridge(void) {
  page = Bridge;
  panel_start = SDL_GetTicks();
  notify(NULL);
}

static void advance_loss(Uint32 now) {
  unsigned frame = (now - flight_tick) / NoiseStepMs;
  if (frame >= 10)
    show_bridge();
  else
    probe_loss(frame);
}

static void pointer_click(int x, int y, bool right) {
  if (approaching()) return;
  if (page == Flight && flight_result > 0) {
    if (!right && control_at(x, y) == Transfer)
      cockpit(SDLK_t);
    else
      show_bridge();
    return;
  }
  if (page == Languages) {
    int choice = language_at(x, y);
    if (choice < 0) return;
    lang = choice;
    page = Orbit;
    game_start = jump_start = SDL_GetTicks();
    return;
  }
  if (page == Map) {
    notify(NULL);
    // $188a8: the central drive launches, the rest of the lower
    // strip closes the map. A right click on the drive cancels.
    if (right || (x >= 298 && y >= 18 && y < 38)) {
      show_bridge();
      return;
    }
    if (control_at(x, y) == Drive) {
      jump();
      return;
    }
    if (y >= 150) {
      show_bridge();
      return;
    }
    map_select(x, y);
    return;
  }
  if (page == Scanner && (right || x <= 220)) {
    page = Orbit;
    return;
  }
  if (page == Orbit && (right || x <= 174 || galaxy.ruined)) {
    show_bridge();
    return;
  }
  if (page == Bridge && right) {
    page = Orbit;
    return;
  }
  int button = control_at(x, y);
  switch (button) {
    case Transfer:
      cockpit(SDLK_t);
      break;
    case Disk:
      cockpit(current_clock() < 500 ? SDLK_F9 : SDLK_F5);
      break;
    case Disintegrate:
      cockpit(SDLK_x);
      break;
    case Planet:
      page = Orbit;
      break;
    case MapButton:
      notify(NULL);
      page = Map;
      break;
    case Probe:
      start_flight(false);
      break;
    case Destroy:
      cockpit(SDLK_d);
      break;
    case Scan:
      scanner();
      break;
    case Revisit:
      cockpit(SDLK_v);
      break;
  }
}

enum {
  LastKeyColumn = Icons / KeyRows - VisibleColumns,
  MaxKeyScroll = LastKeyColumn * IconWidth
};

// IKON.DTA interleaves the two rows. Include the partial column at
// the left edge while a held scroll button moves the strip pixel by pixel.
static int key_at(int x, int y) {
  if (x < KeyboardLeft || x >= KeyboardLeft + KeyboardWidth || y < 138 ||
      y > 173)
    return -1;
  int column = (x - KeyboardLeft + (int)ui.scroll) / IconWidth;
  return KeyRows * column + (y > 155);
}

static void scroll_keys(int delta) {
  int next = (int)ui.scroll + delta;
  ui.scroll = next < 0 ? 0 : next > MaxKeyScroll ? MaxKeyScroll : next;
}

// $19474 maps each three screen pixels to a pair of icon records.
static void seek_keys(int x) {
  int col = (x - 80) / 3;
  ui.scroll = IconWidth * (col < 0               ? 0
                           : col > LastKeyColumn ? LastKeyColumn
                                                 : col);
}

static void insert_symbol(int slot) {
  if (answered || !available(galaxy.resident / SitesPerBank, slot)) return;
  // $191ca shifts the suffix right and discards overflow at slot 8.
  unsigned pos = ui.cursor < LineTokens ? ui.cursor : LineTokens - 1;
  memmove(ui.message + pos + 1, ui.message + pos, LineTokens - 1 - pos);
  ui.message[pos] = icons[slot];
  ui.cursor = pos + 1;
  if (ui.length < LineTokens) ui.length++;
}

static void erase_symbol(void) {
  if (answered || !ui.length) return;
  if (ui.cursor) ui.cursor--;
  memmove(ui.message + ui.cursor, ui.message + ui.cursor + 1,
          LineTokens - 1 - ui.cursor);
  ui.message[--ui.length] = 0;
}

static void send_message(void) {
  if (answered || ui.length || contact_finished()) respond(false);
}

static void contact_input(const SDL_Event* e) {
  if (e->type == SDL_KEYDOWN) {
    int key = e->key.keysym.sym;
    if (key == SDLK_r && answered && !e->key.repeat) {
      advance_speech(-1);
      start_speech(false);
    }
    if (key == SDLK_t) {
      pickup();
      return;
    }
    if (key == SDLK_SPACE) {
      page = Orbit;
      return;
    }
    if (key == SDLK_l) lang = (lang + 1) % 3;
    if (key == SDLK_LEFT || key == SDLK_RIGHT)
      scroll_keys(key == SDLK_LEFT ? -IconWidth : IconWidth);
    if (key == SDLK_BACKSPACE) erase_symbol();
    if (key == SDLK_RETURN && !e->key.repeat) send_message();
    return;
  }
  if (e->type == SDL_MOUSEWHEEL) {
    if (e->wheel.y) scroll_keys(e->wheel.y > 0 ? -48 : 48);
    return;
  }
  if (e->type == SDL_MOUSEBUTTONUP) {
    dragging = false;
    scroll_direction = 0;
    return;
  }
  bool click = e->type == SDL_MOUSEBUTTONDOWN;
  if (!click && e->type != SDL_MOUSEMOTION) return;
  mouse_x = (click ? e->button.x : e->motion.x) - 4;
  mouse_y = click ? e->button.y : e->motion.y;
  if (mouse_x < 0) mouse_x = 0;
  if (mouse_y < 111) mouse_y = 111;
  int x = mouse_x + 4 + motion.x, y = arm_y();
  if (!click) {
    if (dragging && (e->motion.state & SDL_BUTTON_LMASK)) seek_keys(x);
    return;
  }
  if (e->button.button == SDL_BUTTON_RIGHT) {
    page = Orbit;
    return;
  }
  if (e->button.button != SDL_BUTTON_LEFT) return;
  if (x >= 152 && x < 170 && y >= 113 && y <= 130)
    send_message();
  else if (x >= 276 && x < 294 && y >= 138 && y <= 154)
    erase_symbol();
  else if (x >= 176 && x < 304 && y >= 113 && y <= 130) {
    unsigned index = (x - 176) / 16;
    ui.cursor = index < ui.length ? index : ui.length;
  } else if (x >= 64 && x < 258 && y >= 186) {
    dragging = true;
    seek_keys(x);
  } else if (y >= 186 && ((x >= 36 && x < 62) || (x >= 260 && x < 286))) {
    scroll_direction = x < 62 ? -1 : 1;
    scroll_keys(scroll_direction);
    scroll_tick = SDL_GetTicks();
  } else if (x >= 280 && x < 294 && y >= 156 && y <= 168)
    page = Orbit;
  else if (x >= 6 && x < 28 && y >= 158 && y <= 170 && can_board())
    pickup();
  else if (x >= 28 && x < 46 && y >= 146 && y <= 153)
    story[0] ^= 128;
  else
    insert_symbol(key_at(x, y));
}

static const char* contact_hint(int x, int y) {
  int slot = key_at(x, y);
  if (slot >= 0 && slot < Icons) return word(lang, icons[slot]);
  if (y >= 112 && y <= 130) {
    if (x >= 16 && x < 144 && answered) {
      Byte slots[PhraseSlots];
      unsigned n = expand_phrase(&answer, slots), i = (x - 16) / 16;
      if (i < n && slots[i] >= 2 && slots[i] < 122)
        return word(lang, icons[slots[i] - 2]);
    }
    if (x >= 176 && x < 304) {
      unsigned i = (x - 176) / 16;
      return i < ui.length ? word(lang, ui.message[i]) : "Insertion point";
    }
    if (x >= 152 && x < 170)
      return contact_finished() ? "Leave" : answered ? "Next" : "Send";
  }
  if (y >= 186) return "Scroll vocabulary";
  if (can_board() && x >= 6 && x < 28 && y >= 158 && y <= 170)
    return "Teleport aboard";
  if (x >= 276 && y >= 138 && y <= 154) return "Erase";
  if (x >= 280 && y >= 156 && y <= 168) return "Leave";
  return "";
}

static void draw_contact(char* title, size_t capacity) {
  unsigned bank = galaxy.resident / SitesPerBank;
  navigation(pixels, false, 59);
  landing_draw(pixels);
  int spoken = last_spoken;
  Uint32 now = SDL_GetTicks();
  if (scroll_direction) {
    Uint32 steps = (now - scroll_tick) / 20;
    if (steps) {
      scroll_keys(scroll_direction *
                  (int)(steps > MaxKeyScroll ? MaxKeyScroll : steps));
      scroll_tick += steps * 20;
    }
  }
  contact_portrait_draw(pixels);
  // $18dfc starts at 8 and $18e1c reloads 16 after underflow.
  // The transmitter alternates only while a continuation is pending.
  unsigned vbl = (now - contact_start) / 20;
  bool blink = answered && vbl >= 9 && ((vbl - 9) / 17) % 2 == 0;
  upcom_draw(pixels, &ui, bank, answered ? &answer : NULL, spoken, !blink);
  const char* hint = contact_hint(mouse_x + 4 + motion.x, arm_y());
  contact_text(pixels, lang, answered ? &answer : NULL, &ui, spoken, hint);
  char line[512] = "";
  if (answered) phrase(&answer, line, sizeof line, false);
  snprintf(title, capacity, "%.14s | %s%s | Globe to %s | %s", names[bank],
           can_board() ? "Teleport available | " : "",
           answered ? line : "Select symbols",
           contact_finished() ? "leave"
           : answered         ? "advance"
                              : "send",
           hint);
}

// Cache the last presented background, before painting the live pointer.
// A second action mid-transition starts from the actual displayed image.
enum Reveal { Instant, Fade, OpenIris, CloseIris, Shutter };
static struct {
  uint32_t previous[W * H], source[W * H];
  Uint32 start, duration;
  enum Page page;
  enum Reveal effect;
  bool valid, zoom, landed;
} transition;

static uint32_t mix_color(uint32_t a, uint32_t b, unsigned t) {
  if (!t) return a;
  if (t >= 256) return b;
  unsigned rb = ((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8;
  unsigned g = ((a & 0xff00) * (256 - t) + (b & 0xff00) * t) >> 8;
  return 0xff000000 | (rb & 0xff00ff) | (g & 0xff00);
}

static enum Reveal scene_effect(enum Page from, enum Page to) {
  if (from == Title || from == Languages) return Fade;
  if (from == Vocabulary || from == Portraits || to == Vocabulary ||
      to == Portraits || transferring() || from == Boarding ||
      from == Disintegrating || to == Destruction)
    return Instant;
  if (from == Scanner || to == Scanner || to == Contact || from == Contact ||
      to == Flight || from == Flight || from == Unloading)
    return Shutter;
  if (to == Bridge) return CloseIris;
  if (to == Map || to == Orbit) return OpenIris;
  return Instant;
}

static void present_scene(Uint32 now) {
  bool landed = page == Flight && flight_result > 0;
  bool zoom = page == Scanner && detail;
  if (!transition.valid || transition.page != page || transition.zoom != zoom ||
      transition.landed != landed) {
    enum Reveal effect =
        transition.valid ? scene_effect(transition.page, page) : Instant;
    transition.effect = effect;
    transition.duration = effect == Instant   ? 0
                          : effect == Fade    ? 200
                          : effect == Shutter ? 240
                                              : 360;
    transition.start = now;
    transition.valid = true;
    transition.page = page;
    transition.zoom = zoom;
    transition.landed = landed;
    if (transition.duration)
      memcpy(transition.source, transition.previous, sizeof pixels);
  }
  unsigned age = now - transition.start;
  if (age < transition.duration) {
    unsigned t = age * 256 / transition.duration;
    // $19b80 expands a white ellipse around (159.5,81), with
    // radii 2,3,6,11,...,123. Continue through the corners of the
    // viewport so switching screens doesn't end with a hard cut.
    int radius = 2 + (int)(t * t * 210 / 65536);
    if (transition.effect == CloseIris)
      radius = 2 + (int)((256 - t) * (256 - t) * 210 / 65536);
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        int pos = y * W + x;
        uint32_t a = transition.source[pos], b = pixels[pos];
        if (transition.effect == Fade || y < 15 || y > 148) {
          pixels[pos] = mix_color(a, b, t);
        } else if (transition.effect == Shutter) {
          int edge = (int)t * 72 / 256 - abs(y - 81);
          unsigned weight = edge < 0 ? 0 : edge >= 4 ? 256 : edge * 64;
          pixels[pos] = mix_color(a, b, weight);
        } else {
          int dx = 2 * x - 319, dy = 4 * (y - 81);
          int d = dx * dx + dy * dy - 4 * radius * radius;
          bool reveal = transition.effect == OpenIris ? d < 0 : d >= 0;
          pixels[pos] = reveal ? b : a;
          if (abs(d) < 4 * radius && age) pixels[pos] = 0xffffffff;
        }
      }
    }
  } else
    transition.duration = 0;
  memcpy(transition.previous, pixels, sizeof pixels);
}

// Paint button covers before the viewport. The two high bridge controls
// overlap the starfield and should be hidden when the window opens.
static void draw_orbit(unsigned ticks, unsigned controls) {
  cockpit_buttons(pixels, ticks < WarpTicks ? 0x20 : controls);
  orbit(pixels, ticks);
}

static void draw(SDL_Window* window, SDL_Renderer* renderer,
                 SDL_Texture* texture) {
  char title[1024] = "Captain Blood";
  static int cursor = -1;
  int visible = page == Title || page == Vocabulary || page == Portraits;
  if (visible != cursor) {
    SDL_ShowCursor(visible ? SDL_ENABLE : SDL_DISABLE);
    cursor = visible;
  }
  if (page == Title) {
    title_screen(pixels, SDL_GetTicks() - game_start);
  } else if (page == Languages) {
    language_screen(pixels);
    snprintf(title, sizeof title,
             "Captain Blood | Français   English   Deutsch");
  } else if (page == Contact) {
    draw_contact(title, sizeof title);
    draw_clock(pixels, current_clock());
  } else if (transferring()) {
    draw_transfer((SDL_GetTicks() - transfer_start) / 20);
    snprintf(title, sizeof title, "Captain Blood | %s",
             page == Boarding    ? "Teleporting aboard"
             : page == Unloading ? "Teleporting to surface"
                                 : "Disintegrating passenger");
  } else if (page == Flight) {
    if (flight_result > 0) {
      navigation(pixels, false, 59);
      cockpit_buttons(pixels, enabled_controls());
      landing_draw(pixels);
    } else
      flight_draw(pixels, SDL_GetTicks() - flight_tick, steer_x, steer_y);
    snprintf(title, sizeof title, "Probe | %s | F restart   Space to return",
             flight_result < 0 ? "Probe lost"
             : flight_result
                 ? (enabled_controls() ? "Click transfer to unload passenger"
                                       : "No contact")
                 : "Mouse to steer   Left brake   Right accelerate   S skip");
  } else if (page == Destruction) {
    navigation(pixels, false, 59);
    draw_orbit(ArrivalTicks, 0x1c0);
    destruction_frame(pixels, (SDL_GetTicks() - destruction_start) / 20);
    snprintf(title, sizeof title,
             "Planet destroyed | S or right click to skip");
  } else if (page == Scanner) {
    navigation(pixels, false, 59);
    cockpit_buttons(pixels, enabled_controls());
    scan_surface(pixels, scan_phase - 2 * ((SDL_GetTicks() - scan_start) / 100),
                 detail);
    snprintf(title, sizeof title,
             "Surface scanner %dx | S zoom   Right click to return",
             detail ? 4 : 2);
  } else if (page == Bridge || page == Orbit || page == Map) {
    unsigned step = (SDL_GetTicks() - panel_start) / 20;
    if (page == Bridge) {
      if (rescued())
        navigation(pixels, false, step < 59 ? step : 59);
      else {
        unsigned limit = galaxy.passenger >= 0 ? 59 : 58;
        bridge_screen(pixels, enabled_controls(), step < limit ? step : limit);
        draw_position(pixels);
      }
      draw_clock(pixels, current_clock());
      if (galaxy.passenger >= 0)
        passenger_draw(pixels, galaxy.passenger / SitesPerBank, 31, 0);
    } else {
      navigation(pixels, page == Map, 59);
      if (page == Orbit) {
        unsigned ticks = orbit_ticks(SDL_GetTicks() - jump_start, jumping);
        draw_orbit(ticks, enabled_controls());
      } else {
        map_cursor(pixels, mouse_x + 4 + motion.x, arm_y());
      }
    }
    char info[256];
    unsigned seconds = (SDL_GetTicks() - game_start) / 1000;
    snprintf(
        info, sizeof info, "%02u:%02u:%02u | %s%.14s%s%s%s", seconds / 3600,
        seconds / 60 % 60, seconds % 60, galaxy.passenger >= 0 ? "Aboard " : "",
        galaxy.passenger >= 0 ? names[galaxy.passenger / SitesPerBank] : "",
        galaxy.passenger >= 0 ? " T unload   X disintegrate | " : "",
        rescued()       ? "Torka rescued | "
        : galaxy.ruined ? "Destroyed | "
        : visited()     ? "V revisit | "
                        : "",
        "M map   F5 save   F9 load");
    if (notice && SDL_GetTicks() - notice_start >= 4000) notify(NULL);
    snprintf(title, sizeof title,
             "Position %03u / %03u | Destination %03u / %03u | %s",
             galaxy.position & 255, galaxy.position >> 8, galaxy.target & 255,
             galaxy.target >> 8,
             notice        ? notice
             : page == Map ? "Click or use arrows to aim | Enter to jump"
                           : info);
    if (page == Orbit && approaching()) {
      snprintf(title, sizeof title, "Travelling to %03u / %03u | S to skip",
               galaxy.position & 255, galaxy.position >> 8);
    } else if (!notice && (page == Orbit || page == Bridge)) {
      static const char* labels[] = {
          "Unload",     "Disintegrate", "Save or load", "Planet view",
          "Galaxy map", "Jump",         "Launch probe", "Destroy planet",
          "Scan",       "Revisit"};
      int hot = control_at(mouse_x + 4 + motion.x, arm_y());
      const char* hint = hot >= 0        ? labels[hot]
                         : page == Orbit ? "Click left half for bridge"
                                         : "Right click for orbit";
      snprintf(title, sizeof title, "Position %03u / %03u | %s | %s",
               galaxy.position & 255, galaxy.position >> 8, hint, info);
    }
  } else if (page == Portraits) {
    screen(pixels, 2);
    int parts = animate(pixels, actor, alternate, frame, speaking);
    snprintf(title, sizeof title,
             "BLOOD_P %02d | %d parts | %s %u | A pose   S sequence   F pause  "
             " N step",
             actor, parts, speaking ? "B" : "A", frame);
  } else {
    for (int i = 0; i < W * H; i++) pixels[i] = 0xff080e1b;
    for (int s = 0; s < Icons; s++)
      if (!preview || available(actor, s))
        icon(s, 10 + 20 * (s % 15), 40 + 20 * (s / 15), s == hover);
    for (int i = 0; i < length; i++)
      for (int s = 0; s < Icons; s++)
        if (icons[s] == query[i]) icon(s, 2 + 20 * i, 20, true);
    const char* label = hover < 0 ? "UPCOM" : word(lang, icons[hover]);
    if (preview)
      snprintf(title, sizeof title,
               "%.14s | %s | No marked reply | Up/down bank, Enter search",
               names[actor], label);
    else
      snprintf(title, sizeof title, "%s | No matching line", label);
    if (current >= 0) {
      Record r = preview ? reply : records[current];
      snprintf(title, sizeof title, "%s%s | %.14s %04X |",
               preview ? "Preview " : "", label, names[r.bank], r.offset);
      size_t used = strlen(title);
      phrase(&r, title + used, sizeof title - used, false);
      Byte slots[PhraseSlots];
      unsigned n = expand_phrase(&r, slots);
      for (unsigned i = 0; i < n; i++)
        if (slots[i] >= 2 && slots[i] < 122)
          icon(slots[i] - 2, 2 + 20 * i, 0, false);
    }
  }
  Uint32 now = SDL_GetTicks();
  arm_input(SpeechPress, page == Contact && last_spoken >= 0, now);
  present_scene(now);
  if (page == Languages || page == Bridge || page == Orbit || page == Map ||
      page == Scanner || page == Contact || transferring() ||
      (page == Flight && flight_result > 0)) {
    draw_pointer();
  }
  if (strength)
    strncat(title, "   [hand tremor]", sizeof title - strlen(title) - 1);
  if (audio_muted())
    strncat(title, "   [muted]", sizeof title - strlen(title) - 1);
  if (strcmp(title, SDL_GetWindowTitle(window)))
    SDL_SetWindowTitle(window, title);
  SDL_UpdateTexture(texture, NULL, pixels, W * 4);
  SDL_RenderClear(renderer);
  SDL_RenderCopy(renderer, texture, NULL, NULL);
  SDL_RenderPresent(renderer);
}

static uint32_t frame_hash(void) {
  uint32_t h = 0;
  for (int i = 0; i < W * H; i++) h = h * 31 + pixels[i];
  return h;
}

static void click_contact(int x, int y) {
  SDL_Event event = {.button = {.type = SDL_MOUSEBUTTONDOWN,
                                .button = SDL_BUTTON_LEFT,
                                .x = x,
                                .y = y}};
  contact_input(&event);
  event.type = SDL_MOUSEBUTTONUP;
  contact_input(&event);
}

static uint32_t panel_hash(bool alternate_globe) {
  upcom_draw(pixels, &ui, 2, answered ? &answer : NULL, -1, alternate_globe);
  game_hand(pixels, mouse_x, mouse_y);
  uint32_t h = 0;
  for (int p = 106 * W; p < H * W; p++) h = h * 31 + pixels[p];
  return h;
}

static int upcom_test(void) {
  // Hatari voice and upcom scenes. The ST stores slot numbers, the
  // editor stores vocabulary IDs. Include the hand in all three frames.
  galaxy.resident = 8;
  game_seed(12345);
  if (!contact_begin()) return 1;
  page = Contact;
  ui = (Upcom){0};
  game_start = SDL_GetTicks() - 111000;
  mouse_x = 160;
  mouse_y = 122;
  respond(true);
  if (!answered || panel_hash(false) != 0x7828aaf7u ||
      panel_hash(true) != 0xc92f4acfu)
    return 1;
  contact_text(pixels, lang, &answer, &ui, 0, "Next");
  if (pixels[32 * W + 133] != 0xffff9224 ||
      pixels[32 * W + 181] != 0xffffffff || pixels[97 * W + 130] != 0xffff9224)
    return 1;
  for (int i = 0; i < 6; i++) click_contact(164, 122);
  if (page != Contact || answered || ui.length) return 1;
  click_contact(274, 195);
  if (ui.scroll != 1 || key_at(63, 144) != 2) return 1;
  click_contact(48, 195);
  if (ui.scroll) return 1;
  click_contact(220, 195);
  click_contact(56, 144);
  click_contact(72, 164);
  if (ui.scroll != 736 || ui.cursor != 2 || ui.length != 2 ||
      ui.message[0] != icons[92] || ui.message[1] != icons[95])
    return 1;
  click_contact(180, 122);
  click_contact(200, 144);
  if (ui.cursor != 1 || ui.length != 3 || ui.message[0] != icons[110]) return 1;
  click_contact(284, 146);
  if (ui.cursor || ui.length != 2 || panel_hash(true) != 0x4102a53au) return 1;
  click_contact(284, 146);
  click_contact(284, 146);
  click_contact(80, 195);
  click_contact(136, 144);
  if (ui.length != 1 || ui.message[0] != 13) return 1;
  for (int language = 0; language < 3; language++) {
    contact_text(pixels, language, NULL, &ui, -1, "");
    bool ink = false;
    for (int y = 32; y < 39; y++)
      for (int x = 130; x < 136; x++) ink |= pixels[y * W + x] == 0xff91dbff;
    if (!ink) return 1;
  }
  for (int i = 0; i < 16 && !can_board(); i++) click_contact(164, 122);
  if (!can_board()) return 1;
  click_contact(16, 164);
  if (page != Boarding || galaxy.passenger != 8) return 1;
  galaxy.position = 0x4360;
  remember_landing();
  mouse_x = 12;
  mouse_y = 164;
  // Hatari transfer and disintegrate scenes, measured from each click.
  static const struct {
    unsigned tick;
    uint32_t hash;
  } pickup_frames[] = {{5, 0xffae52a0},  {10, 0x9bef1824},  {15, 0xffae52a0},
                       {20, 0x9bef1824}, {25, 0xd2807de1},  {30, 0x7374836d},
                       {35, 0x4e7af7ca}, {100, 0x723cf5ca}, {40, 0xb20e410b},
                       {45, 0x4e7af7ca}, {50, 0xa2e46f62},  {70, 0x6261ee59},
                       {90, 0x460b4259}},
    burn_frames[] = {
        {2, 0x6a25bd49}, {50, 0x5aca7649}, {95, 0xe835eda7}, {191, 0x6fbfbd49}};
  for (unsigned i = 0; i < sizeof pickup_frames / sizeof *pickup_frames; i++) {
    draw_transfer(pickup_frames[i].tick);
    draw_pointer();
    if (frame_hash() != pickup_frames[i].hash) return 1;
  }
  advance_transfer(transfer_start + 107 * 20);
  if (page != Bridge || enabled_controls() != 0x21e) return 1;
  bridge_screen(pixels, enabled_controls(), 59);
  draw_position(pixels);
  draw_clock(pixels, 412);
  passenger_draw(pixels, 2, 31, 0);
  game_hand(pixels, 12, 164);
  if (frame_hash() != 0x3d078a9e) return 1;
  bool skip = skip_flight;
  skip_flight = false;
  pointer_click(252, 132, false);
  if (page != Flight || flight_result != 0) return 1;
  show_bridge();
  skip_flight = true;
  pointer_click(252, 132, false);
  skip_flight = skip;
  if (page != Flight || flight_result != 1 || enabled_controls() != 1) return 1;
  pointer_click(16, 164, false);
  if (page != Unloading || galaxy.passenger != -1 || galaxy.resident != 8)
    return 1;
  draw_transfer(30);
  advance_transfer(transfer_start + 98 * 20);
  if (page != Unloading) return 1;
  advance_transfer(transfer_start + 99 * 20);
  if (page != Contact) return 1;
  story[0] |= 64;
  pickup();
  advance_transfer(transfer_start + 107 * 20);
  pointer_click(64, 132, false);
  if (page != Bridge || galaxy.passenger != 8) return 1;
  pointer_click(64, 132, false);
  if (page != Disintegrating || galaxy.passenger != -1) return 1;
  mouse_x = 60;
  mouse_y = 134;
  transfer_clock = 420;
  for (unsigned i = 0; i < sizeof burn_frames / sizeof *burn_frames; i++) {
    draw_transfer(burn_frames[i].tick);
    draw_pointer();
    if (frame_hash() != burn_frames[i].hash) return 1;
  }
  advance_transfer(transfer_start + 194 * 20);
  if (page != Bridge || enabled_controls() != 0x21c) return 1;
  puts("UPCOM, MIGRAX pickup, revisit, unloading and disintegration passed");
  return 0;
}

static int presentation_test(void) {
  // The prompt stays hidden across the entire cycle. The first BLOOD_I
  // image is the unmodified gray alien panel at full brightness.
  title_screen(pixels, 0);
  uint32_t credits = frame_hash();
  for (int i = 0; i < W * H; i++)
    if (pixels[i] == 0xffb60000) return 1;
  title_screen(pixels, 30280);
  for (int i = 0; i < W * H; i++)
    if (pixels[i] != 0xff000000) return 1;
  title_screen(pixels, 31000);
  if (frame_hash() != 0xdb241fb3u) return 1;
  title_screen(pixels, 57000);
  if (frame_hash() != credits) return 1;
  title_screen(pixels, 82000);
  if (frame_hash() != 0xdb241fb3u) return 1;
  puts("Title credits, palette fade and returning alien panel passed");

  // VBL 10600. The saved screen address $7f338 and shift 14 locate
  // the last rendered hand at (126,184), before the next IKBD packet.
  Galaxy previous = galaxy;
  galaxy.position = galaxy.target = 0x26e0;
  navigation(pixels, true, 59);
  arm_draw(pixels, 126, 184, 12, true, false, 0);
  galaxy = previous;
  if (frame_hash() != 0x83d30723) return 1;
  puts("Complete map and hand frame passed");

  // Hatari arm scene, VBL 9510..9522. The bottom two scan lines
  // of the orbital viewport under the raised fingertip are black.
  static const uint32_t expected[] = {
      0x7ad87d1c, 0xb8bf01e5, 0x9825d03e, 0x9825d03e, 0x9825d03e,
      0x9d8c9d35, 0x9d8c9d35, 0x9d8c9d35, 0x987a8877, 0x987a8877,
      0xb8bf01e5, 0xb8bf01e5, 0xb8bf01e5};
  for (unsigned i = 0; i < sizeof expected / sizeof *expected; i++) {
    bridge_screen(pixels, 0x1c0, 0);
    for (int p = 144 * W; p < 146 * W; p++) pixels[p] = 0xff000000;
    arm_draw(pixels, 160, 150, 91, false, i != 0, 0x240 + 96 * i);
    uint32_t h = 0;
    for (int y = i ? 144 : 150; y < H; y++)
      for (int x = 160; x < 192; x++) h = h * 31 + pixels[y * W + x];
    if (h != expected[i]) return 1;
  }
  const struct {
    enum Page mode;
    int top;
  } limits[] = {
      {Bridge, 91}, {Contact, 111}, {Map, 12}, {Scanner, 146}, {Flight, 100}};
  for (unsigned i = 0; i < sizeof limits / sizeof *limits; i++) {
    page = limits[i].mode;
    mouse_x = 160;
    mouse_y = 0;
    if (arm_y() != limits[i].top) return 1;
    memset(pixels, 0, sizeof pixels);
    draw_pointer();
    int first = H, last = 0;
    for (int p = 0; p < W * H; p++)
      if (pixels[p]) {
        if (first > p / W) first = p / W;
        last = p / W;
      }
    if (first != limits[i].top || (page == Map && last >= first + 40)) return 1;
  }
  arm_input(SpeechPress, true, 100);
  arm_input(SpeechPress, true, 140);
  arm_input(SDL_BUTTON_LMASK, true, 150);
  arm_input(SpeechPress, false, 180);
  if (arm_inputs != SDL_BUTTON_LMASK || arm_tick != 100) return 1;
  arm_input(SDL_BUTTON_LMASK, false, 200);
  if (arm_inputs || arm_phase != 6 * 96) return 1;
  arm_phase = 0;
  SDL_Event e = {
      .button = {.type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_LEFT}};
  arm_event(&e);
  if (!arm_inputs) return 1;
  e.window.type = SDL_WINDOWEVENT;
  e.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
  arm_event(&e);
  if (arm_inputs) return 1;

  // Change direction during the reveal, including across tick wrap.
  page = Bridge;
  bridge_screen(pixels, 0x1c, 58);
  present_scene(0xffffff00u);
  page = Map;
  navigation(pixels, true, 59);
  uint32_t target = frame_hash();
  present_scene(0xffffff80u);
  navigation(pixels, true, 59);
  present_scene(52);
  uint32_t partial = frame_hash();
  if (partial == target) return 1;
  draw_pointer();
  page = Bridge;
  bridge_screen(pixels, 0x1c, 58);
  target = frame_hash();
  present_scene(53);
  if (frame_hash() != partial || partial == target) return 1;
  bridge_screen(pixels, 0x1c, 58);
  present_scene(413);
  if (frame_hash() != target || transition.duration) return 1;
  transition.valid = false;
  page = Title;
  puts("Arm poses, reach, focus loss and interrupted screen changes passed");
  return 0;
}

// Native regression frames at the destination in ref/captain_blood_10.gif.
// These fix the phase and camera explicitly, independent of SDL timing.
static bool graphics_test(void) {
  // $1b3e8, immediately after the optional longitude and latitude warps.
  static const struct {
    uint16_t position;
    uint32_t hash;
  } grids[] = {{0x1522, 0x6e7ba65e}, {0x1523, 0xd589d43b}, {0x1526, 0x17b503d5},
               {0x1530, 0xf43f8aee}, {0x1544, 0x369ebc31}, {0x154c, 0xd6a6d6d7},
               {0x29ba, 0x64d53d7d}};
  for (unsigned i = 0; i < sizeof grids / sizeof grids[0]; i++) {
    const Byte* grid = planet_generate(grids[i].position);
    uint32_t hash = 0;
    for (int j = 0; j < 256 * 64; j++) hash = hash * 31 + grid[j];
    if (hash != grids[i].hash) return false;
  }
  puts("Seven Pocketsoft planet grids passed");
  Galaxy saved = galaxy;
  galaxy = (Galaxy){
      .position = 0x432d, .target = 0x432d, .resident = -1, .passenger = -1};
  navigation(pixels, true, 59);
  map_cursor(pixels, 154, 76);
  if (frame_hash() != 0xb3519e4c) return false;
  begin_approach(galaxy.position, true);
  static const uint32_t expected[ArrivalTicks + 1] = {
      [15] = 0xb6c4e7e2,  [38] = 0xaebe531a,  [64] = 0x3ac229fa,
      [100] = 0xa4f237e2, [200] = 0x43a4dd25, [ArrivalTicks] = 0x842b5190};
  for (unsigned t = 0; t <= ArrivalTicks; t++) {
    navigation(pixels, false, 59);
    draw_orbit(t, 0x1c0);
    if (expected[t] && frame_hash() != expected[t]) return false;
  }
  begin_approach(galaxy.position, true);
  navigation(pixels, false, 59);
  draw_orbit(ArrivalTicks, 0x1c0);
  if (frame_hash() != expected[ArrivalTicks]) return false;
  puts("Jump starfield matches after dropped frames");
  launch_probe();
  skip_to_landing();
  landing_prepare(true);
  navigation(pixels, false, 59);
  cockpit_buttons(pixels, 0);
  landing_draw(pixels);
  galaxy = saved;
  return frame_hash() == 0x3d1a90d4;
}

// Replay the same EmuTOS timer seed as the arm capture. Compare all
// 256 bytes of the site table, then verify the next XBIOS result.
static bool world_sequence_test(void) {
  Galaxy saved = galaxy;
  game_seed(0x535f535f);
  if (!generate_world(game_word)) return false;
  uint32_t hash = 0;
  for (int i = 0; i < SiteCount; i++)
    for (int j = 0; j < 2; j++) {
      uint16_t p = galaxy.site[i][j];
      hash = hash * 31 + (p >> 8);
      hash = hash * 31 + (p & 255);
    }
  bool ok =
      hash == 0xc94b79ba && galaxy.position == 0x26e0 && game_word() == 0x096d;
  galaxy = saved;
  return ok;
}

static int test(void) {
  if (!world_sequence_test()) {
    fprintf(stderr, "XBIOS world replay failed\n");
    return 1;
  }
  puts("XBIOS world and next random word passed");
  if (!graphics_test()) {
    fprintf(stderr, "Map, jump, orbit or landing frame mismatch\n");
    return 1;
  }
  puts("Map, jump, orbit and landing frames passed");
  if (presentation_test()) {
    fprintf(stderr, "Presentation test failed\n");
    return 1;
  }
  if (clock_test() || audio_test() || dialogue_test() || state_test() ||
      world_test() || contact_test())
    return 1;
  if (flight_test()) {
    fprintf(stderr, "Flight replay failed\n");
    return 1;
  }
  puts("Flight terrain, 120 steering updates, collision and detection passed");
  language_screen(pixels);
  game_hand(pixels, 160, 150);
  if (frame_hash() != 0x31edbb0au || language_at(85, 90) != 1 ||
      language_at(160, 100) != 2 || language_at(230, 110) != 0 ||
      language_at(135, 99) != -1)
    return 1;
  // Bridge capture with the first orbit closed at VBL 9600.
  uint16_t start = galaxy.position;
  galaxy.position = 0x4360;
  bridge_screen(pixels, 0x1c, 58);
  draw_position(pixels);
  draw_clock(pixels, 101);
  game_hand(pixels, 64, 164);
  galaxy.position = start;
  if (frame_hash() != 0xf259d06au) return 1;
  puts("Language selection and bridge frames passed");
  // Restored rescue, Hatari VBL 11000, displayed time 1:15.
  uint16_t position = galaxy.position;
  Byte status = story[254];
  galaxy.position = 0x29ba;
  story[254] = 255;
  for (unsigned step = 0; step <= 59; step++) navigation(pixels, false, step);
  draw_clock(pixels, 115);
  hand(pixels, 88, 164);
  uint32_t ending = 0;
  for (int p = 0; p < W * H; p++) ending = ending * 31 + pixels[p];
  galaxy.position = position;
  story[254] = status;
  printf("Rescue screen %08x\n", ending);
  if (ending != 0xf6774943u) return 1;
  if (upcom_test()) {
    fprintf(stderr, "UPCOM interaction failed\n");
    return 1;
  }
  int lines = 0;
  for (int i = 0; i < count; i++) lines += matches(records + i, query, 0);
  printf("%d records, %d candidate lines\n", count, lines);
  if (count != 2167 || lines != 1649 || records[4].offset != 0x23d5 ||
      records[3].kind != 5 || records[3].size != 4 ||
      !matches(records + 4, (Byte[]){47, 88}, 2) ||
      matches(records + 4, (Byte[]){88, 47}, 2))
    return 1;
  const uint32_t expected[] = {0xdb241fb3u, 0x6c3c2c8fu, 0x23f5392du};
  for (int i = 0; i < 3; i++) {
    screen(pixels, i);
    uint32_t sum = 0;
    for (int p = 0; p < W * H; p++) sum = sum * 31 + pixels[p];
    printf("page %d %08x\n", i, sum);
    if (sum != expected[i] && !(i == 1 && sum == 0x07222c8fu)) return 1;
  }
  screen(pixels, 3);
  hand(pixels, 135, 81);
  uint32_t map_sum = 0;
  for (int p = 0; p < W * H; p++) map_sum = map_sum * 31 + pixels[p];
  printf("map and hand %08x\n", map_sum);
  if (map_sum != 0x2cd744b1u) return 1;
  hand(pixels, W - 1, H - 1);
  hand(pixels, -1, -1);
  uint32_t checksum = 0;
  for (int i = 0; i < 16; i++) {
    int a = portrait(pixels, i, false), b = portrait(pixels, i, true);
    printf("bank %d: %d / %d parts\n", i, a, b);
    if (a <= 0 || b <= 0) return 1;
    for (int seq = 0; seq < 2; seq++)
      for (int f = 1; f <= 16; f++) {
        memset(pixels, 0, sizeof pixels);
        if (animate(pixels, i, false, f, seq) < 0) {
          printf("error bank %d sequence %d frame %d\n", i, seq, f);
          return 1;
        }
        for (int p = 0; p < W * H; p++) checksum = checksum * 31 + pixels[p];
      }
  }
  // After 141 updates the ST BUGGOL capture has finished six lists.
  // The 2740 covered pixels agree with the captured planar display.
  reset_animation();
  memset(pixels, 0, sizeof pixels);
  if (animate(pixels, 1, false, 141, false) < 0) return 1;
  unsigned covered = 0;
  uint32_t buggol = 0;
  for (int p = 0; p < W * H; p++) {
    covered += pixels[p] != 0;
    buggol = buggol * 31 + pixels[p];
  }
  printf("BUGGOL %u pixels %08x\n", covered, buggol);
  if (covered != 2740 || buggol != 0x26e3b185u) return 1;
  // Exercise the long and nested loops beyond the 16-frame sample.
  for (int i = 0; i < 16; i++) {
    for (int seq = 0; seq < 2; seq++) {
      reset_animation();
      memset(pixels, 0, sizeof pixels);
      if (animate(pixels, i, false, 420, seq) < 0) return 1;
    }
  }
  printf("animation %08x\n", checksum);
  return checksum != 0x47c4a99fu || strcmp(word(2, 68), "ME") ||
         strcmp(word(2, 69), "YOU") || icons[0] != 62 ||
         !matches(records, (Byte[]){77, 83}, 2);
}

static int trace_word(void) {
  unsigned n;
  return scanf("%x", &n) == 1 ? (int)(n & 65535) : -1;
}

int main(int argc, char** argv) {
  const char *mode = NULL, *dir = NULL;
  uint32_t seed = (uint16_t)time(NULL);
  for (int i = 1; i < argc; i++) {
    const char* arg = argv[i];
    if (!strcmp(arg, "--skip-intro"))
      skip_intro = true;
    else if (!strcmp(arg, "--skip-flight"))
      skip_flight = true;
    else if (!strcmp(arg, "--god-mode"))
      god_mode = true;
    else if (!strcmp(arg, "--seed")) {
      const char* value = argv[++i];
      char* end;
      unsigned long word = value ? strtoul(value, &end, 16) : 0;
      if (!value || !*value || *end || word > UINT16_MAX ||
          strspn(value, "0123456789abcdefABCDEF") != strlen(value)) {
        fprintf(stderr,
                "--seed expects a hexadecimal timer word (0000-ffff)\n");
        return 2;
      }
      seed = word;
    } else if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) {
      puts(
          "Usage: blood [options] [mode] [data-directory]\n"
          "  --seed HEX     Set the galaxy timer word (0000-ffff)\n"
          "  --skip-intro   Start in orbit with English selected\n"
          "  --skip-flight  Land immediately when launching a probe\n"
          "  --god-mode     Disable hand tremor without changing game time\n"
          "Modes: --run (default), --tools, --dump, --world, --terrain,\n"
          "       --icons, --portrait, --test, --smoke");
      return 0;
    } else if (*arg != '-' && !dir)
      dir = arg;
    else if (!mode && (!strcmp(arg, "--run") || !strcmp(arg, "--tools") ||
                       !strcmp(arg, "--dump") || !strcmp(arg, "--world") ||
                       !strcmp(arg, "--terrain") || !strcmp(arg, "--icons") ||
                       !strcmp(arg, "--portrait") || !strcmp(arg, "--test") ||
                       !strcmp(arg, "--smoke")))
      mode = arg;
    else {
      fprintf(stderr, "Unexpected argument '%s'. Try --help.\n", arg);
      return 2;
    }
  }
  if (!mode) mode = "--run";
  if (!load(dir ? dir : "data")) {
    fprintf(stderr, "Cannot load this data set\n");
    return 1;
  }
  if (!strcmp(mode, "--portrait")) {
    unsigned bank, ticks, seq;
    if (scanf("%u%u%u", &bank, &ticks, &seq) != 3 || bank >= Banks ||
        ticks > 10000 || seq > 1)
      return 1;
    if (animate(pixels, bank, false, ticks, seq) < 0) return 1;
    return fwrite(pixels, sizeof *pixels, W * H, stdout) != W * H;
  }
  if (!strcmp(mode, "--terrain")) {
    unsigned position;
    if (scanf("%x", &position) != 1 || position > PositionMask) return 1;
    fwrite(planet_generate(position), 1, 16384, stdout);
    return 0;
  }
  if (!strcmp(mode, "--icons")) {
    export_icons();
    return 0;
  }
  if (!strcmp(mode, "--world")) {
    if (!generate_world(trace_word)) return 1;
    printf("%04x %04x %04x\n", galaxy.position, galaxy.resident * 4,
           galaxy.status);
    for (int i = 0; i < SiteCount; i++)
      printf("%04x %04x\n", galaxy.site[i][0], galaxy.site[i][1]);
    return 0;
  }
  // EmuTOS initializes Random from two copies of a timer word.
  game_seed(seed * 0x10001u);
  if (!generate_world(game_word)) return 1;
  actor = galaxy.resident / SitesPerBank;
  begin_approach(galaxy.position, false);
  if (!strcmp(mode, "--test")) {
    if (!load_title_audio(dir ? dir : "data")) return 1;
    return test();
  }
  if (!strcmp(mode, "--dump")) {
    for (int i = 0; i < count; i++) {
      Record r = records[i];
      printf("%04x %.14s %u %02x", r.offset, names[r.bank], r.kind, r.mode);
      for (unsigned j = 0; j < r.size; j++) printf(" %02x", r.body[j]);
      if (matches(&r, query, 0)) {
        char line[512];
        phrase(&r, line, sizeof line, true);
        printf(" |%s", line);
      }
      puts("");
    }
    return 0;
  }
  SDL_Window* w = NULL;
  SDL_Renderer* renderer = NULL;
  SDL_Texture* texture = NULL;
  int status = 1;
  if (SDL_Init(SDL_INIT_VIDEO) < 0) goto done;
  w = SDL_CreateWindow("Captain Blood", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, W * 3, H * 3,
                       SDL_WINDOW_RESIZABLE);
  if (!w || !(renderer = SDL_CreateRenderer(w, -1, 0))) goto done;
  if (SDL_RenderSetLogicalSize(renderer, W, H) < 0) goto done;
  texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                              SDL_TEXTUREACCESS_STREAMING, W, H);
  if (!texture) goto done;
  audio_open();
  tools_mode = !strcmp(mode, "--tools");
  if (tools_mode)
    page = Vocabulary;
  else if (skip_intro)
    page = Orbit;
  if (page == Title) {
    if (!load_title_audio(dir ? dir : "data"))
      fprintf(stderr,
              "Title audio unavailable. Check BLOOD_H and ETHNICOL.JAR.\n");
    else
      title_play();
  }
  int last_page = page == Title ? (int)Title : -1;
  int jump_audio = 0;
  seek(1);
  Uint32 last = game_start = SDL_GetTicks();
  if (!strcmp(mode, "--smoke")) {
    if (skip_intro) {
      if (page != Orbit || lang != 2) goto done;
    } else {
      if (page != Title) goto done;
      draw(w, renderer, texture);
      audio_stop();
      page = Languages;
      draw(w, renderer, texture);
      pointer_click(160, 100, false);
      if (page != Orbit || lang != 2) goto done;
    }
    // Check a late game without modifying the saved deadline.
    game_start = SDL_GetTicks() - 8500000u;
    update_hand();
    if (strength != (god_mode ? 0 : 3)) goto done;
    game_start = SDL_GetTicks();
    update_hand();
    pointer_click(64, 164, false);
    if (page != Bridge) goto done;
    draw(w, renderer, texture);
    pointer_click(126, 184, false);
    if (page != Map) goto done;
    draw(w, renderer, texture);
    pointer_click(33, 144, false);
    map_key(SDLK_LEFT);
    map_key(SDLK_DOWN);
    if (galaxy.target != 0) goto done;
    map_key(SDLK_LEFT);
    map_key(SDLK_DOWN);
    if (galaxy.target != 0x7fff) goto done;
    for (int i = 0; i < 2; i++) {
      map_key(SDLK_RIGHT);
      map_key(SDLK_UP);
    }
    if (galaxy.target != 0x0101) goto done;
    pointer_click(160, 164, false);
    if (page != Orbit || galaxy.position != 0x0101 || !jumping) goto done;
    if (orbit_ticks(OrbitTickMs, false) != WarpTicks + 1 ||
        orbit_ticks(WarpMs - 1, true) != WarpTicks - 1 ||
        orbit_ticks(WarpMs, true) != WarpTicks ||
        orbit_ticks(ArrivalMs - 1, true) != ArrivalTicks - 1 ||
        orbit_ticks(ArrivalMs, true) != ArrivalTicks)
      goto done;
    for (unsigned t = 0; t <= ArrivalTicks; t += t < WarpTicks ? 51 : 1) {
      Uint32 age = t < WarpTicks ? t * WarpTickMs
                                 : WarpMs + (t - WarpTicks) * OrbitTickMs;
      jump_start = SDL_GetTicks() - age;
      draw(w, renderer, texture);
    }
    jump_start = SDL_GetTicks();
    if (!sequence_key(SDLK_s, false) || approaching() || page != Orbit)
      goto done;
    if (!sequence_key(SDLK_s, true) || page != Orbit) goto done;
    if (!sequence_key(SDLK_s, false) || page != Scanner) goto done;
    draw(w, renderer, texture);
    pointer_click(252, 164, false);
    draw(w, renderer, texture);
    pointer_click(100, 100, false);
    pointer_click(188, 184, false);
    if (skip_flight) {
      if (page != Contact || !visited()) goto done;
    } else {
      if (page != Flight || flight_result) goto done;
      SDL_Event button = {
          .button = {.type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_RIGHT}};
      throttle_event(&button);
      if (mouse_throttle() != 1 || mouse_throttle() != 1 || page != Flight)
        goto done;
      button.type = SDL_MOUSEBUTTONUP;
      throttle_event(&button);
      if (mouse_throttle()) goto done;
      button.button.button = SDL_BUTTON_LEFT;
      button.type = SDL_MOUSEBUTTONDOWN;
      throttle_event(&button);
      button.type = SDL_MOUSEBUTTONUP;
      throttle_event(&button);
      if (mouse_throttle() != -1 || mouse_throttle()) goto done;
      for (int i = 0; i < 800; i++) {
        int result = fly_probe(160, i == 64 ? 121 : 81, 0);
        if (!(i % 8)) draw(w, renderer, texture);
        if (result) break;
      }
      unsigned previous = galaxy.status;
      galaxy.status |= GuardedSite;
      launch_probe();
      for (int i = 0; i < 220 && !flight_result; i++)
        flight_result = fly_probe(158, 78, 0);
      galaxy.status = previous;
      if (flight_result != -1) goto done;
      for (unsigned i = 0; i < 10; i++) {
        advance_loss(flight_tick + i * NoiseStepMs);
        draw(w, renderer, texture);
      }
      advance_loss(flight_tick + 10 * NoiseStepMs);
      if (page != Bridge) goto done;
      start_flight(false);
      if (!sequence_key(SDLK_s, false)) goto done;
    }
    if (page != Contact || !visited()) goto done;
    for (int k = 0; k <= 46; k++) {
      SDL_Event event = {.button = {.type = SDL_MOUSEBUTTONDOWN,
                                    .button = SDL_BUTTON_LEFT,
                                    .x = 80 + 3 * k,
                                    .y = 195}};
      contact_input(&event);
      if (ui.scroll != (unsigned)k * 16) goto done;
      draw(w, renderer, texture);
    }
    {
      // After the first encounter the resident no longer follows
      // the ship. A second launch at an empty site ends on terrain.
      page = Orbit;
      pointer_click(64, 164, false);
      pointer_click(126, 184, false);
      pointer_click(34, 144, false);
      pointer_click(160, 164, false);
      if (galaxy.position != 0x102 || galaxy.resident != -1) goto done;
      if (!sequence_key(SDLK_s, false)) goto done;
      pointer_click(188, 184, false);
      if (!skip_flight) {
        if (page != Flight || flight_result || visited()) goto done;
        for (int i = 0; i < 70; i++)
          if (fly_probe(158, 102, 0)) goto done;
        if (!sequence_key(SDLK_s, false)) goto done;
      }
      if (page != Flight || flight_result != 1 || !visited()) goto done;
      draw(w, renderer, texture);
      page = Orbit;
      pointer_click(224, 176, false);
      if (galaxy.ruined) goto done;
      pointer_click(224, 176, false);
      if (page != Destruction || !galaxy.ruined) goto done;
      for (int t = 0; t < 904; t += 31) {
        destruction_start = SDL_GetTicks() - 20 * t;
        draw(w, renderer, texture);
      }
      if (!sequence_key(SDLK_s, false) || page != Orbit || !galaxy.ruined)
        goto done;
    }
  } else
    for (;;) {
      advance_contact_idle(SDL_GetTicks());
      if (transferring()) advance_transfer(SDL_GetTicks());
      if (page == Destruction && SDL_GetTicks() - destruction_start >= 904 * 20)
        page = Orbit;
      Uint32 jump_age = SDL_GetTicks() - jump_start;
      if (last_page != (int)page) {
        jump_audio = 0;
        if (page == Portraits) {
          reset_animation();
          frame = 0;
        }
        if (page == Map)
          sound_play(SoundMap);
        else if (page == Orbit || page == Bridge) {
          if (jumping && jump_age < WarpMs) {
            jump_audio = jump_age < WarpMs / 2 ? 1 : 2;
            sound_play(jump_audio == 1 ? SoundJump : SoundApproach);
          } else if (last_page != Boarding && last_page != Disintegrating)
            sound_play(SoundOrbit);
        } else if (!transferring() && page != Scanner && page != Flight &&
                   page != Contact && page != Destruction)
          audio_stop();
        last_page = page;
      }
      if (jump_audio && (!jumping || jump_age >= WarpMs)) {
        sound_play(SoundOrbit);
        jump_audio = 0;
      } else if (jump_audio == 1 && jump_age >= WarpMs / 2) {
        sound_play(SoundApproach);
        jump_audio = 2;
      }
      bool playing = page == Portraits && !paused && !alternate;
      if (page == Flight && flight_result < 0) advance_loss(SDL_GetTicks());
      if (page == Flight && !flight_result) {
        Uint32 now = SDL_GetTicks();
        const Uint8* keys = SDL_GetKeyboardState(NULL);
        int throttle = keys[SDL_SCANCODE_UP] - keys[SDL_SCANCODE_DOWN];
        advance_flight(now, throttle);
      }
      if (playing) {
        Uint32 now = SDL_GetTicks();
        if (now - last >= 120) {
          last = now;
          frame++;
        }
      }
      Uint32 render_start = SDL_GetTicks();
      update_hand();
      draw(w, renderer, texture);
      SDL_Event e;
      if (playing) {
        Uint32 elapsed = SDL_GetTicks() - last;
        if (elapsed >= 120 || !SDL_WaitEventTimeout(&e, 120 - elapsed))
          continue;
      } else if (transition.duration || arm_inputs ||
                 (page == Flight && !flight_result)) {
        Uint32 elapsed = SDL_GetTicks() - render_start;
        if (!SDL_WaitEventTimeout(&e, elapsed < 16 ? 16 - elapsed : 0))
          continue;
      } else if (transferring() || page == Destruction || page == Title ||
                 page == Bridge || page == Orbit || page == Map ||
                 page == Scanner || page == Contact || page == Flight) {
        if (!SDL_WaitEventTimeout(&e, 20)) continue;
      } else if (!SDL_WaitEvent(&e))
        goto done;
      if (e.type == SDL_QUIT ||
          (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
        break;
      arm_event(&e);
      if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_q) {
        if (!e.key.repeat) {
          audio_mute();
          if (page == Title && !audio_muted()) title_play();
        }
        continue;
      }
      if (page == Title) {
        if ((e.type == SDL_KEYDOWN && !e.key.repeat) ||
            e.type == SDL_MOUSEBUTTONDOWN) {
          mouse_x = 160;
          mouse_y = 150;
          page = Languages;
        }
        continue;
      }
      if (page == Languages && e.type == SDL_KEYDOWN) {
        if (!e.key.repeat) {
          switch (e.key.keysym.sym) {
            case SDLK_f:
              pointer_click(106, 100, false);
              break;
            case SDLK_d:
              pointer_click(214, 100, false);
              break;
            case SDLK_e:
            case SDLK_RETURN:
            case SDLK_SPACE:
              pointer_click(160, 100, false);
              break;
          }
        }
        continue;
      }
      if (transferring()) continue;
      if (e.type == SDL_KEYDOWN && sequence_key(e.key.keysym.sym, e.key.repeat))
        continue;
      if (page == Destruction) {
        if (e.type == SDL_MOUSEBUTTONDOWN &&
            e.button.button == SDL_BUTTON_RIGHT)
          page = Orbit;
        continue;
      }
      if (page == Contact) {
        if (e.type == SDL_WINDOWEVENT &&
            e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
          scroll_direction = 0;
          dragging = false;
        }
        contact_input(&e);
        continue;
      }
      if (page == Flight && !flight_result) throttle_event(&e);
      if (page == Flight && !flight_result && e.type == SDL_MOUSEWHEEL) {
        // A wheel step has the same effect as one throttle key tick.
        if (e.wheel.y) probe_throttle(e.wheel.y > 0 ? 1 : -1);
      }
      if (page == Flight && flight_result > 0 &&
          (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN)) {
        bool click = e.type == SDL_MOUSEBUTTONDOWN;
        mouse_x = (click ? e.button.x : e.motion.x) - 4;
        if (mouse_x < 0) mouse_x = 0;
        mouse_y = click ? e.button.y : e.motion.y;
        if (click)
          pointer_click(mouse_x + 4 + motion.x, arm_y(),
                        e.button.button == SDL_BUTTON_RIGHT);
        continue;
      }
      if (page == Flight && e.type == SDL_MOUSEMOTION) {
        steer_x = e.motion.x;
        steer_y = e.motion.y;
      }
      if (page == Flight && flight_result < 0 &&
          e.type == SDL_MOUSEBUTTONDOWN) {
        page = Orbit;
        continue;
      }
      if (e.type == SDL_KEYDOWN) {
        int key = e.key.keysym.sym;
        if (key != confirm_key) confirm_key = 0;
        if ((page == Orbit || page == Bridge) &&
            (key == SDLK_c || key == SDLK_v || key == SDLK_d || key == SDLK_t ||
             key == SDLK_x || key == SDLK_F5 || key == SDLK_F9)) {
          if (!e.key.repeat) cockpit(key);
          continue;
        }
        if ((page == Orbit || page == Flight) && key == SDLK_f &&
            !e.key.repeat) {
          start_flight(false);
          continue;
        }
        if (page == Flight) {
          if (key == SDLK_t && flight_result > 0 && !e.key.repeat) cockpit(key);
          if (key == SDLK_SPACE) page = Orbit;
          continue;
        }
        if (approaching()) continue;
        if (key == SDLK_SPACE) {
          if (page == Orbit || page == Map)
            show_bridge();
          else if (page == Scanner || page == Bridge)
            page = Orbit;
          continue;
        }
        if (key == SDLK_m && (page == Bridge || page == Orbit || page == Map)) {
          if (page == Map)
            show_bridge();
          else
            page = Map;
          continue;
        }
        if (tools_mode && key == SDLK_TAB) page = Vocabulary;
        if (key == SDLK_l) lang = (lang + 1) % 3;
        if (tools_mode && key == SDLK_p) page = Portraits;
        if (page == Map) {
          map_key(key);
          if (key == SDLK_RETURN && !e.key.repeat) jump();
          continue;
        }
        if (page == Portraits) {
          if (key == SDLK_RIGHT || key == SDLK_LEFT) frame = 0;
          if (key == SDLK_RIGHT) actor = (actor + 1) % Banks;
          if (key == SDLK_LEFT) actor = (actor + Banks - 1) % Banks;
          if (key == SDLK_s) {
            speaking = !speaking;
            frame = 0;
          }
          if (key == SDLK_f) paused = !paused;
          if (key == SDLK_n) {
            paused = true;
            frame++;
          }
          if (key == SDLK_a) alternate = !alternate;
          continue;
        }
        if (page != Vocabulary) continue;
        if (key == SDLK_r && !e.key.repeat && current >= 0)
          speak(preview ? &reply : records + current, false);
        if (key == SDLK_RETURN) {
          preview = !preview;
          current = -1;
          seek(1);
        }
        if (preview && (key == SDLK_UP || key == SDLK_DOWN)) {
          actor = (actor + (key == SDLK_UP ? Banks - 1 : 1)) % Banks;
          current = -1;
          seek(1);
        }
        if (key == SDLK_RIGHT) seek(1);
        if (key == SDLK_LEFT) seek(-1);
        if (key == SDLK_BACKSPACE && length) {
          length--;
          current = -1;
          seek(1);
        }
      }
      if ((page == Languages || page == Bridge || page == Orbit ||
           page == Map || page == Scanner) &&
          (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN)) {
        bool click = e.type == SDL_MOUSEBUTTONDOWN;
        mouse_x = (click ? e.button.x : e.motion.x) - 4;
        mouse_y = click ? e.button.y : e.motion.y;
        if (mouse_x < 0) mouse_x = 0;
        int x = mouse_x + 4 + motion.x, y = arm_y();
        if (click) pointer_click(x, y, e.button.button == SDL_BUTTON_RIGHT);
      }
      if (page == Vocabulary &&
          (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN)) {
        bool click = e.type == SDL_MOUSEBUTTONDOWN;
        int x = (click ? e.button.x : e.motion.x) - 10;
        int y = (click ? e.button.y : e.motion.y) - 40;
        hover =
            x >= 0 && x < 300 && y >= 0 && y < 160 ? y / 20 * 15 + x / 20 : -1;
        if (preview && !available(actor, hover)) hover = -1;
        if (click) {
          if (e.button.button == SDL_BUTTON_RIGHT)
            length = 0;
          else if (hover >= 0 && length < 8 &&
                   (!preview || available(actor, hover)))
            query[length++] = icons[hover];
          current = -1;
          seek(1);
        }
      }
    }
  status = 0;
done:
  if (status) fprintf(stderr, "%s\n", SDL_GetError());
  audio_close();
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return status;
}
