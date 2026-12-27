#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef uint8_t Byte;

enum {
  W = 320,
  H = 200,
  ViewTop = 18,
  ViewHeight = 128,
  ViewBottom = ViewTop + ViewHeight - 1,
  PanelWidth = 256,
  PanelLeft = (W - PanelWidth) / 2
};

// A bank contains four possible residents. Each site has two packed
// coordinates, current then home. Only the current word can be marked ruined.
enum {
  Banks = 16,
  SitesPerBank = 4,
  SiteCount = Banks * SitesPerBank,
  HistoryLength = 128,
  RuinedFlag = 0x8000,
  PositionMask = RuinedFlag - 1,
  StoryBytes = 256,
  FirstSiteBit = 100,
  BitsPerSite = 5,
  GuardedSite = 1 << 4
};

// The game compares times as decimal MMSS, including deadlines and bonuses.
enum { ClockMinute = 100, SecondsPerDay = 24 * 60 * 60 };

// An eight-token line can expand to more glyphs when numbers are printed.
// Token IDs in BLOOD.DIK differ from display slots in IKON.DTA.
enum {
  MaxRecords = 4096,
  LineTokens = 8,
  PhraseSlots = 16,
  Icons = 120,
  IconBytes = 5528,
  IconWidth = 16,
  FirstIconSlot = 2,
  KeyRows = 2,
  VisibleColumns = 14,
  KeyboardLeft = 48,
  KeyboardWidth = VisibleColumns * IconWidth,
  HourToken = 1,
  CoordinateToken = 3,
  ZeroToken = 111,
  SlashToken = 121,
  SlashSlot = 0x6f,
  ZeroSlot = 0x70
};

enum {
  PhraseRecord = 0,
  EffectRecord = 2,
  BitGuard = 4,
  TimeReachedGuard = 5,
  TimeBeforeGuard = 6
};
// Token flags occupy three separate bit planes in the dictionary.
enum { RequiredToken = 1, HiddenToken = 2, IgnoreKeyword = 4 };

typedef struct {
  Byte id, flags, a, b;
} Token;
typedef struct {
  unsigned offset, kind, mode, size, bank;
  const Byte* body;
  unsigned length;
  Token tokens[LineTokens];
} Record;
extern Record records[MaxRecords];
extern int count;
extern Byte icons[IconBytes];
extern char names[Banks][15];
bool load(const char* dir);
void screen(uint32_t* pixels, int page);
const char* word(int lang, unsigned id);
unsigned glyph(int slot, int row);
bool matches(const Record* r, const Byte* query, int length);
int portrait(uint32_t* pixels, unsigned bank, bool alternate);
int animate(uint32_t* pixels, unsigned id, bool alternate, unsigned frame,
            bool speaking);
bool exchange(const Record* source, const Byte* input, unsigned n,
              Record* reply);
int dialogue_test(void);
void hand(uint32_t* pixels, int x, int y);

typedef struct {
  uint16_t site[SiteCount][2], position, target;
  int resident, first, passenger;
  uint16_t destroyed[HistoryLength], visited[HistoryLength], destruction_count;
  unsigned destroyed_next, visited_next;
  uint16_t bonus, deadline;
  bool ruined;
  unsigned status;
} Galaxy;
extern Galaxy galaxy;
bool generate_world(int (*random_word)(void));
bool travel(void);
void arrive(void);
bool visited(void);
void remember_landing(void);
bool can_board(void);
bool board(void);
bool unload(void);
bool disintegrate(void);
bool destroy_planet(void);
bool save_game(const char* path, unsigned seconds);
bool load_game(const char* path, unsigned* seconds);
int state_test(void);
int world_test(void);
void map_select(int x, int y);
void map_move(int dx, int dy);
void navigation(uint32_t* pixels, bool map, unsigned step);
unsigned site_status(int site);
bool available(unsigned bank, int slot);
int icon_slot(unsigned token);
void export_icons(void);
unsigned expand_phrase(const Record* record, Byte slots[PhraseSlots]);
const Byte* planet_generate(uint16_t position);
enum {
  WarpTicks = 255,
  MaxRadius = 38,
  ArrivalTicks = WarpTicks + MaxRadius - 2
};
void begin_approach(uint16_t position, bool jump);
void orbit(uint32_t* dst, unsigned ticks);
void scan_surface(uint32_t* dst, Byte phase, bool detail);
unsigned sample_noise(uint32_t* state);
void launch_probe(void);
int flight_test(void);
void revisit_probe(void);
int fly_probe(int x, int y, int throttle);
enum { FlightStepMs = 100 };
void flight_draw(uint32_t* dst, unsigned elapsed, int pointer_x, int pointer_y);
void probe_loss(unsigned frame);

extern Byte story[StoryBytes];
void game_seed(uint32_t seed);
int game_word(void);
bool contact_begin(void);
bool contact_reply(const Byte* symbols, unsigned n, unsigned clock,
                   Record* line);
int contact_test(void);
bool contact_finished(void);
void landing_prepare(bool from_flight);
void landing_draw(uint32_t* dst);

enum { VoiceBytes = 46905 };
extern Byte voice_data[VoiceBytes];
unsigned voice_period(unsigned bank);
typedef enum {
  SoundMap,
  SoundScan,
  SoundJump,
  SoundApproach,
  SoundOrbit,
  SoundLaunch,
  SoundHit,
  SoundTransfer,
  SoundDisintegrate,
  SoundDestroy,
  SoundRevisit,
  SoundContact,
  SoundLoss
} Sound;
bool load_title_audio(const char* dir);
void title_play(void);
void audio_open(void);
void audio_close(void);
void audio_stop(void);
void audio_mute(void);
bool audio_muted(void);
void sound_play(Sound event);
void probe_audio(unsigned speed, bool alert);
void speak(const Record* line, bool greeting);
int speaking_slot(void);
int audio_test(void);
void reset_animation(void);
void contact_portrait_start(uint32_t* pixels, unsigned bank);
void contact_portrait_step(bool speech);
void contact_portrait_draw(uint32_t* pixels);

bool rescued(void);
bool rescue_scene(uint32_t* pixels, unsigned step);
unsigned game_clock(unsigned seconds);
void draw_clock(uint32_t* pixels, unsigned clock);
typedef struct {
  int x, y, dx, dy, x_count, y_count;
} Tremor;
int tremor_strength(unsigned clock, uint16_t deadline);
void tremor_step(Tremor* t, int strength, int x, int y, int min_y);
int clock_test(void);
void title_screen(uint32_t* dst, uint32_t elapsed_ms);
void bridge_screen(uint32_t* dst, unsigned enabled, unsigned step);
int language_at(int x, int y);
void language_screen(uint32_t* dst);
void cockpit_buttons(uint32_t* dst, unsigned enabled);
void blank_position(uint32_t* pixels);
void map_cursor(uint32_t* pixels, int x, int y);
void draw_position(uint32_t* dst);
void arm_draw(uint32_t* dst, int x, int y, int min_y, bool map, bool pressed,
              unsigned phase);
void game_hand(uint32_t* dst, int x, int y);
void skip_to_landing(void);
void begin_destruction(void);
void destruction_frame(uint32_t* dst, unsigned ticks);
void probe_throttle(int delta);

typedef struct {
  Byte message[LineTokens];
  unsigned length, cursor, scroll;
} Upcom;
void upcom_draw(uint32_t* dst, const Upcom* ui, unsigned bank,
                const Record* reply, int spoken, bool alternate_globe);
void passenger_draw(uint32_t* dst, unsigned bank, unsigned half_height,
                    unsigned burn);

void contact_text(uint32_t* dst, int language, const Record* line,
                  const Upcom* ui, int spoken, const char* hint);
