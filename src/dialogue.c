#include "blood.h"
#include <stdio.h>
#include <string.h>

// Conservative preview of explicitly marked phrases. No implicit matches,
// state changes or assumptions about which encounter enables a record.
bool exchange(const Record* source, const Byte* input, unsigned n,
              Record* reply) {
  if (!n || n > LineTokens || !source->length) return false;
  Record result = *source;
  result.length = 0;
  unsigned matched = 0;
  for (unsigned i = 0; i < source->length; i++) {
    Token t = source->tokens[i];
    if (t.flags & (RequiredToken | HiddenToken)) {
      if (matched >= n || input[matched++] != t.id) return false;
    }
    if (!(t.flags & HiddenToken)) result.tokens[result.length++] = t;
  }
  if (matched != n || !result.length) return false;
  *reply = result;
  return true;
}

int dialogue_test(void) {
  unsigned total = 0, hours = 0, coords = 0, sites[SiteCount + 1] = {0},
           flags[8] = {0};
  for (int i = 0; i < count; i++) {
    const Record* r = &records[i];
    for (unsigned j = 0; j < r->length; j++) {
      Token t = r->tokens[j];
      total++;
      flags[t.flags]++;
      if (t.id == HourToken) hours++;
      if (t.id == CoordinateToken) {
        coords++;
        if ((!t.a) == (!t.b) || t.a > SiteCount || t.b > SiteCount) return 1;
        sites[t.a + t.b]++;
      }
    }
  }
  unsigned distinct = 0;
  for (int i = 1; i <= SiteCount; i++) distinct += sites[i] != 0;
  printf("%u tokens, %u hours, %u coordinate references to %u sites\n", total,
         hours, coords, distinct);
  const unsigned expected[] = {4943, 238, 207, 112, 945, 0, 1, 0};
  if (total != 6446 || hours != 12 || coords != 218 || distinct != 51 ||
      memcmp(flags, expected, sizeof flags))
    return 1;
  Record reply;
  Byte code[] = {77, 83, 112};
  if (!exchange(records, code, 3, &reply) || reply.length != 1 ||
      reply.tokens[0].id != 3 || reply.tokens[0].a != 5 || reply.tokens[0].b ||
      exchange(records, code, 2, &reply) || matches(records, (Byte[]){5}, 1) ||
      !matches(records, (Byte[]){112, 3}, 2))
    return 1;
  return 0;
}

// $19708-44. Numeric slots are consecutive from $70, with $6f for '/'.
static unsigned decimal_slots(Byte* slots, unsigned n, unsigned value,
                              unsigned divisor) {
  bool started = false;
  for (; divisor && n < PhraseSlots; divisor /= 10) {
    unsigned digit = value / divisor;
    value %= divisor;
    if (started || digit || divisor == 1) {
      slots[n++] = ZeroSlot + digit;
      started = true;
    }
  }
  return n;
}

// $19692. The second word in a site is its original position. A zero
// first operand requests the current position from the first word.
unsigned expand_phrase(const Record* record, Byte slots[PhraseSlots]) {
  unsigned n = 0;
  for (unsigned i = 0; i < record->length && n < PhraseSlots; i++) {
    Token t = record->tokens[i];
    slots[n++] = icon_slot(t.id) + FirstIconSlot;
    if (t.id == CoordinateToken) {
      unsigned index = t.a ? t.a : t.b;
      if (index > SiteCount) continue;
      uint16_t pos = galaxy.site[index ? index - 1 : 0][t.a != 0];
      n = decimal_slots(slots, n, pos & 255, 100);
      if (n < PhraseSlots) slots[n++] = SlashSlot;
      n = decimal_slots(slots, n, (pos >> 8) & 127, 100);
    } else if (t.id == HourToken) {
      n = decimal_slots(slots, n, t.a * 256 + t.b, 10000);
    }
  }
  return n;
}
