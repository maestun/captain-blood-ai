#include "blood.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

// The sample directory at $1cf0c stores pairs of addresses, end exclusive.
// Offsets here are relative to BLOOD_VX at $4b400.
typedef struct {
  unsigned start, end;
} Clip;
static const Clip clips[] = {
    {0, 0},           {0x99a4, 0xa6ef}, {0, 0xda0},       {0xda1, 0x17d9},
    {0x17da, 0x2579}, {0x257a, 0x31e8}, {0x31e9, 0x4057}, {0x4058, 0x49d1},
    {0x49d2, 0x58a0}, {0x58a1, 0x66a1}, {0x66a2, 0x7c1a}, {0x7c1b, 0x91a3},
    {0x91a4, 0x99a9}, {0xb0c8, 0xb739}, {0xb0c9, 0xb3f1}, {0xb424, 0xb6f9},
    {0xa6f2, 0xa999}, {0xa99b, 0xb0c8}};

enum {
  Rate = 48000,
  MaxParts = 256,
  SilentSlot = -2,
  PhasePerFrame = 64,
  PhasePerPeriod = 5
};
_Static_assert(Rate* PhasePerFrame == 614400 * PhasePerPeriod,
               "Timer A conversion");
typedef struct {
  Clip clip;
  unsigned period;
  bool reverse;
  int slot;
} Part;

// $1bc16 enables noise on PSG channel A and a square wave on B.
// The IKBD handler at $179ea updates both independently of sample playback.
enum {
  PsgClock = 2000000,
  AlertPeriod = 44,
  ImpactPeriod = 511,
  EnvelopePeriod = 0x1fff,
  NoiseMask = 31,
  MaxEngineVolume = 7
};
typedef struct {
  unsigned noisePhase, tonePhase, shift;
  unsigned volume, noisePeriod, envelope, envelopePhase;
  bool alert, high;
} ProbeSound;

static void set_engine(ProbeSound* p, unsigned speed, bool alert) {
  p->volume = speed < MaxEngineVolume ? speed : MaxEngineVolume;
  p->noisePeriod = (~speed) & NoiseMask;
  p->alert = alert;
}

// The one-shot shape at $1bc3a gates channel C with noise and tone.
// It runs alongside the collision samples and alone during probe loss.
static void impact(ProbeSound* p) {
  *p = (ProbeSound){.envelope = 31, .noisePeriod = NoiseMask};
}

// Advance at chip clock rates, keeping fractional cycles across SDL
// callbacks. Levels approximate the logarithmic PSG ladder in signed PCM.
static int probe_sample(ProbeSound* p) {
  if (!p->volume && !p->alert && !p->envelope) return 0;
  static const int amplitude[] = {0, 160, 226, 320, 453, 640, 905, 1280, 1810};
  unsigned period = p->envelope ? NoiseMask : p->noisePeriod;
  unsigned noiseTicks = 16 * Rate * (period ? period : 1);
  if (!p->shift) p->shift = 1;
  p->noisePhase += PsgClock;
  while (p->noisePhase >= noiseTicks) {
    p->noisePhase -= noiseTicks;
    unsigned feedback = (p->shift ^ (p->shift >> 3)) & 1;
    p->shift = (p->shift >> 1) | (feedback << 16);
  }
  unsigned halfCycle = 8 * Rate * (p->envelope ? ImpactPeriod : AlertPeriod);
  p->tonePhase += PsgClock;
  if (p->tonePhase >= halfCycle) {
    p->tonePhase -= halfCycle;
    p->high = !p->high;
  }
  bool noise = p->shift & 1;
  if (p->envelope) {
    int level = 8000 >> ((31 - p->envelope) / 4);
    p->envelopePhase += PsgClock;
    if (p->envelopePhase >= 8u * Rate * EnvelopePeriod) {
      p->envelopePhase -= 8u * Rate * EnvelopePeriod;
      if (!--p->envelope) {
        // Channel B resumes with a much shorter period than channel C.
        p->tonePhase = 0;
        p->high = false;
      }
    }
    return noise && p->high ? level : -level / 3;
  }
  int engine = amplitude[p->volume];
  int alert = p->alert ? amplitude[8] : 0;
  return (noise ? engine : -engine) + (p->high ? alert : -alert);
}

typedef struct {
  Part parts[MaxParts];
  unsigned count, current, phase;
  int filtered;
  bool title;
  ProbeSound probe;
} Playback;

static Playback active, title_track;
static Byte recording[185187];
static SDL_AudioDeviceID device;
static bool muted;

static void append(Playback* p, Clip c, unsigned period, bool reverse,
                   int slot) {
  if (p->count >= MaxParts || !period ||
      c.end > (p->title ? sizeof recording : VoiceBytes) || c.start >= c.end)
    return;
  p->parts[p->count++] = (Part){c, period, reverse, slot};
}

// $16766 loads ETHNICOL.JAR at $1e080. The matching sample directory
// and playback list are data at the end of BLOOD_H. Read both from disk.
static uint32_t address(const Byte* b) {
  return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | b[2] << 8 | b[3];
}

bool load_title_audio(const char* dir) {
  char path[4096];
  Byte table[324];
  title_track = (Playback){0};
  int n = snprintf(path, sizeof path, "%s/BLOOD_H", dir);
  if (n < 0 || (size_t)n >= sizeof path) return false;
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  bool ok = !fseek(f, -(long)sizeof table, SEEK_END) &&
            fread(table, 1, sizeof table, f) == sizeof table;
  fclose(f);
  if (!ok || address(table + 8) != 0x1e080) return false;
  n = snprintf(path, sizeof path, "%s/ETHNICOL.JAR", dir);
  if (n < 0 || (size_t)n >= sizeof path) return false;
  f = fopen(path, "rb");
  if (!f) return false;
  ok = fread(recording, 1, sizeof recording, f) == sizeof recording &&
       fgetc(f) == EOF && !ferror(f);
  fclose(f);
  if (!ok) return false;

  Playback p = {.title = true};
  unsigned period = 0;
  for (unsigned i = 80; i + 1 < sizeof table; i += 2) {
    unsigned cmd = table[i] * 256u + table[i + 1];
    if (!cmd) {
      if (!p.count) return false;
      title_track = p;
      return true;
    }
    if (cmd < 0x8000) return false;
    if (cmd < 0xff00) {
      period = cmd & 255;
      if (period < 16) return false;
      continue;
    }
    unsigned offset = 65536 - (cmd & ~1u);
    if (!period || offset % 8 || offset > 72) return false;
    const Byte* entry = table + offset;
    Clip clip = {address(entry) - 0x1e080, address(entry + 4) - 0x1e080};
    if (clip.start >= clip.end || clip.end > sizeof recording) return false;
    append(&p, clip, period, cmd & 1, -1);
  }
  return false;
}

static void sample(Playback* p, int id, unsigned period) {
  append(p, clips[id < 0 ? -id : id], period, id < 0, -1);
}

// $1cfac-$1d1dc. Negative clip numbers read backwards. Jump playback
// is interrupted by the arrival routine once the visual transition ends.
static void effect(Playback* p, Sound event) {
  switch (event) {
    case SoundLoss:
      impact(&p->probe);
      return;
    case SoundHit:
      impact(&p->probe);
      sample(p, 7, 200);
      sample(p, 5, 33);
      sample(p, -16, 40);
      sample(p, -5, 53);
      sample(p, -16, 53);
      sample(p, -16, 40);
      sample(p, -16, 33);
      sample(p, -5, 50);
      sample(p, -16, 50);
      sample(p, -1, 40);
      return;
    case SoundMap:
      sample(p, 4, 110);
      sample(p, 5, 110);
      break;
    case SoundScan:
      sample(p, 2, 110);
      sample(p, 3, 110);
      break;
    case SoundOrbit:
      sample(p, 2, 110);
      sample(p, 1, 110);
      break;
    case SoundLaunch:
      sample(p, 7, 110);
      sample(p, 8, 110);
      break;
    case SoundRevisit:
      sample(p, 2, 110);
      sample(p, 7, 110);
      break;
    case SoundTransfer:
      sample(p, 9, 110);
      break;
    case SoundDisintegrate:
      sample(p, 10, 110);
      break;
    case SoundDestroy:
      sample(p, 6, 110);
      sample(p, 3, 110);
      break;
    case SoundContact:
      sample(p, 16, 100);
      append(p, (Clip){0, 1001}, 100, false, SilentSlot);
      break;
    // $1a280 switches to the decelerating sequence at $1d176.
    case SoundApproach:
      for (unsigned i = 0; i < 10; i++) {
        unsigned period = i ? 168 + 8 * i : 110;
        sample(p, 14, period);
        sample(p, 14, period);
      }
      for (int i = 0; i < 7; i++) {
        sample(p, 14, 255);
        sample(p, 13, 255);
        sample(p, 15, 255);
      }
      return;
    case SoundJump:
      sample(p, 12, 110);
      sample(p, 1, 110);
      sample(p, 11, 110);
      for (unsigned i = 0; i < 11; i++)
        for (int j = 0; j < 6; j++) sample(p, 14, i ? 256 - 8 * i : 255);
      for (int i = 0; i < 4; i++) sample(p, 14, 152);
      for (int i = 0; i < 30; i++) {
        sample(p, 13, 152);
        sample(p, 15, 152);
        sample(p, 14, 152);
      }
      return;
  }
  sample(p, 11, 110);
}

// $192ec-$1937c. The low two bits independently reverse each fragment.
// The second index is the five-bit complement of the first.
static void voice(Playback* p, const Record* line) {
  Byte slots[PhraseSlots];
  unsigned n = expand_phrase(line, slots), period = voice_period(line->bank);
  for (unsigned i = 0; i < n && i < LineTokens; i++) {
    if (slots[i] < FirstIconSlot || slots[i] >= FirstIconSlot + Icons) continue;
    unsigned symbol = slots[i] - FirstIconSlot;
    for (unsigned half = 0; half < 2; half++) {
      unsigned index = (symbol >> 2) ^ (half ? 31 : 0);
      unsigned start = index * 0x59d;
      append(p, (Clip){start, start + 1024}, period, (symbol >> half) & 1, i);
    }
  }
}

// Timer A runs at 614400 / period. At 48 kHz one source sample spans
// period * 5/64 output frames. Keep the fractional remainder across clips.
// $174f2 discards two bits. Approximate the PSG DAC with a linear scale
// and smooth the steps between successive levels.
static unsigned lookup(const Byte* samples, Part part, unsigned pos) {
  unsigned index =
      part.reverse ? part.clip.end - 1 - pos : part.clip.start + pos;
  return samples[index] & 252u;
}

static void render(Playback* p, int16_t* out, unsigned frames) {
  for (unsigned i = 0; i < frames; i++) {
    int level = 0;
    bool playing = p->current < p->count;
    if (playing) {
      Part part = p->parts[p->current];
      unsigned duration = PhasePerPeriod * part.period;
      unsigned pos = p->phase / duration;
      if (part.slot != SilentSlot)
        level = ((int)lookup(p->title ? recording : voice_data, part, pos) / 2 -
                 63) *
                300;
      p->phase += PhasePerFrame;
      unsigned limit = (part.clip.end - part.clip.start) * duration;
      if (p->phase >= limit) {
        p->phase -= limit;
        p->current++;
        if (p->title && p->current == p->count) p->current = 0;
      }
    }
    // Launch and revisit wait for the voice cue. A hit owns A/B until
    // the sample sequence ends, while its channel C envelope keeps running.
    if (!playing || p->probe.envelope) level += probe_sample(&p->probe);
    p->filtered += (level - p->filtered) / 4;
    if (!level && p->filtered > -4 && p->filtered < 4) p->filtered = 0;
    out[i] = (int16_t)p->filtered;
  }
}

static void callback(void* userdata, Uint8* stream, int bytes) {
  render(userdata, (int16_t*)stream, bytes / sizeof(int16_t));
}

void audio_open(void) {
  SDL_AudioSpec spec = {0};
  spec.freq = Rate;
  spec.format = AUDIO_S16SYS;
  spec.channels = 1;
  spec.samples = 512;
  spec.callback = callback;
  spec.userdata = &active;
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
    device = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
  if (device)
    SDL_PauseAudioDevice(device, 0);
  else
    fprintf(stderr, "Audio unavailable, continuing silently: %s\n",
            SDL_GetError());
}

void audio_close(void) {
  if (device) SDL_CloseAudioDevice(device);
  device = 0;
}

static void submit(const Playback* p) {
  if (!device) return;
  SDL_LockAudioDevice(device);
  active = *p;
  SDL_UnlockAudioDevice(device);
}

void title_play(void) {
  if (!muted) submit(&title_track);
}
void audio_stop(void) { submit(&(Playback){0}); }
bool audio_muted(void) { return muted; }
void audio_mute(void) {
  muted = !muted;
  audio_stop();
}

void probe_audio(unsigned speed, bool alert) {
  if (!device || muted) return;
  SDL_LockAudioDevice(device);
  set_engine(&active.probe, speed, alert);
  SDL_UnlockAudioDevice(device);
}

void sound_play(Sound event) {
  if (!device || muted) return;
  Playback p = {0};
  effect(&p, event);
  submit(&p);
}

void speak(const Record* line, bool greeting) {
  if (!device || muted) return;
  Playback p = {0};
  if (greeting) effect(&p, SoundContact);
  if (line) voice(&p, line);
  submit(&p);
}

int speaking_slot(void) {
  if (!device) return -1;
  SDL_LockAudioDevice(device);
  // A greeting or its pause precedes the first spoken symbol.
  int slot = -1;
  if (active.current < active.count) {
    slot = active.parts[active.current].slot;
    if (slot < 0) slot = SilentSlot;
  }
  SDL_UnlockAudioDevice(device);
  return slot;
}

// The reference sweep covers every throttle value. Keep the expected PSG
// bytes independent of the oscillator so a tuning change cannot hide a mapping
// error.
static bool probe_audio_test(void) {
  Playback flight = {0};
  int16_t block[1024], split[1024];
  for (unsigned speed = 0; speed <= 22; speed++) {
    set_engine(&flight.probe, speed, false);
    if (flight.probe.volume != (speed < 7 ? speed : 7) ||
        flight.probe.noisePeriod != 31 - speed)
      return false;
    Playback other = flight;
    render(&flight, block, 1024);
    render(&other, split, 301);
    render(&other, split + 301, 723);
    if (memcmp(block, split, sizeof block)) return false;
    int peak = 0;
    for (int i = 0; i < 1024; i++)
      if (block[i] > peak) peak = block[i];
    if (!!speed != !!peak) return false;
  }
  // With the engine stopped, B toggles twice per period of 44.
  ProbeSound alert = {0};
  set_engine(&alert, 0, true);
  unsigned edges = 0;
  for (int i = 0; i < Rate; i++) {
    bool high = alert.high;
    probe_sample(&alert);
    edges += high != alert.high;
  }
  if (edges != 5681) return false;

  Playback launch = {0};
  effect(&launch, SoundLaunch);
  Playback voice_only = launch;
  set_engine(&launch.probe, 22, true);
  render(&launch, block, 1024);
  render(&voice_only, split, 1024);
  if (memcmp(block, split, sizeof block)) return false;
  Playback hit = {0};
  effect(&hit, SoundHit);
  set_engine(&hit.probe, 6, false);
  if (!hit.probe.envelope || !hit.count) return false;
  for (int i = 0; i < 160; i++) render(&hit, block, 1024);
  if (hit.current != hit.count || hit.probe.envelope || !hit.probe.volume)
    return false;
  unsigned phase = hit.probe.noisePhase;
  render(&hit, block, 1024);
  if (hit.probe.noisePhase == phase) return false;
  Playback loss = {0};
  effect(&loss, SoundLoss);
  render(&loss, block, 1024);
  if (!block[0] || !loss.probe.envelope) return false;
  for (int i = 0; i < 55; i++) render(&loss, block, 1024);
  if (loss.probe.envelope || block[1023]) return false;
  puts(
      "Probe noise, alert, launch priority, collision recovery and loss "
      "passed");
  return true;
}

// Compare with the Pocketsoft MIGRAX capture at VBL 13000: $18fee
// contains 18 18 18, $1cf9c contains the two fragment windows and
// $1cfd4 contains period 110 followed by forward and reverse commands.
int audio_test(void) {
  if (!title_track.count || !probe_audio_test()) return 1;
  Playback intro = title_track;
  int16_t test_buffer[1024];
  uint64_t duration = 0;
  for (unsigned i = 0; i < intro.count; i++) {
    Part part = intro.parts[i];
    duration += (part.clip.end - part.clip.start) * part.period * 5;
  }
  // Exercise every sample range, including reverse reads and the
  // fractional phase carried across the end of the playlist.
  int peak = 0;
  uint64_t remaining = (duration + 63) / 64;
  while (remaining) {
    unsigned n = remaining > 1024 ? 1024 : (unsigned)remaining;
    render(&intro, test_buffer, n);
    for (unsigned j = 0; j < n; j++)
      if (test_buffer[j] > peak) peak = test_buffer[j];
    remaining -= n;
  }
  if (peak < 100 || intro.current || intro.phase != (64 - duration % 64) % 64)
    return 1;
  puts("Title audio playback and loop passed");
  Record laugh = {
      .bank = 2, .length = 3, .tokens = {{.id = 64}, {.id = 64}, {.id = 64}}};
  Playback p = {0};
  voice(&p, &laugh);
  if (p.count != 6) return 1;
  uint32_t indices = 0;
  for (unsigned i = 0; i < 6; i++) {
    Part* a = p.parts + i;
    unsigned addr = (i & 1) ? 0x545f2 : 0x4d011;
    if (a->clip.start + 0x4b400 != addr ||
        a->clip.end - a->clip.start != 1024 || a->reverse != (bool)(i & 1) ||
        a->period != 110 || a->slot != (int)i / 2)
      return 1;
    for (unsigned j = 0; j < 1024; j++)
      indices = indices * 31 + lookup(voice_data, *a, j);
  }
  if (indices != 0x6015d8dcu) return 1;
  int16_t block[1024];
  unsigned frames = 0;
  uint32_t sum = 0;
  while (p.current < p.count) {
    render(&p, block, 100);
    for (int i = 0; i < 100; i++) sum = sum * 31 + (uint16_t)block[i];
    frames += 100;
    if (frames > 52800) return 1;
  }
  printf("MIGRAX voice %u frames %08x\n", frames, sum);
  if (frames != 52800 || sum != 0xea64c557u) return 1;
  // Check bounds for every phrase, including coordinate expansions.
  for (int i = 0; i < count; i++) {
    Playback line = {0};
    voice(&line, records + i);
    if (line.count > 16 || (line.count & 1)) return 1;
    for (unsigned j = 0; j < line.count; j++) {
      Part* part = line.parts + j;
      if (part->clip.end > VoiceBytes || part->period < 32) return 1;
    }
  }
  for (int id = SoundMap; id <= SoundContact; id++) {
    Playback cue = {0};
    effect(&cue, id);
    if (!cue.count) return 1;
    for (int n = 0; cue.current < cue.count; n++) {
      if (n >= 5000) return 1;
      render(&cue, block, 1024);
    }
    render(&cue, block, 1024);
    if (block[1023]) return 1;
  }
  return 0;
}
