// How AMEN and BREAK write a phrase (Ectocore fork, 0.33.0, a test): the way the
// owner's Long Break composes, in integers. Included by lib/groove_plan.h.
//
// A bar is a row of cells, one for each 1/16: the hit that is struck there, or
// nothing (then what was struck before rings on). It starts as the loop's own
// bar; its one and its backbeat hold; an idea is laid over the rest, and the
// loop's hats go on underneath.
//   - An idea is a rhythm of 5 to 12 1/16s in kicks, snares and ghost notes: a
//     piece of the loop's own rhythm with one to three changes, the best of many
//     (groove_write). Each note gets a hit of the loop that suits it: the right
//     drum, room to ring as long as the note is, a like place in the bar, and
//     where it can, hits that follow each other in the loop (groove_dress). So a
//     cut always lands on a marked hit.
//   - It is developed one change at a time (groove_grow).
//   - Four bars take one of seven courses: the idea, the idea with an echo, an
//     answer with the drums changed round, a figure across the beat, the loop.
//     A dozen versions are written and the best one is played (groove_judge).
//   - A phrase ends with one of five fills, written from the one it lands on.
//   - An effect phrase (GrooveLine) is said once in every eight bars or so, and
//     may be answered with its pitches turned round.
//   - Chapters of 64 bars with an energy line of their own hold two themes that
//     take turns, meet where the energy is high, and come back as they were.
// Everything is drawn from a seed, so a bar can be written again just the same.

#ifndef GROOVE_COMPOSE_LIB
#define GROOVE_COMPOSE_LIB 1

#define GROOVE_SOFT 4     // a ghost note (the map has four kinds: 0-3)
#define GROOVE_NOTES 10   // the most notes an idea has
#define GROOVE_DRAFTS 12  // versions of a phrase
#define GROOVE_TRIES 120  // and of an idea

typedef struct {
  uint8_t at, v;  // place in the idea, drum
  uint8_t s;      // the hit that plays it, a 1/16 of the loop
} GrooveNote;
typedef struct {
  uint8_t n, len;
  uint8_t move, turn;  // the change last made to it, and how many
  GrooveNote note[GROOVE_NOTES];
} GrooveIdea;

// An effect phrase: a line of moves, each a note with a length, a speed and a
// pitch, that leads into what follows it.
enum {
  GROOVE_KEEP,   // the bar as it is, perhaps with a ghost note
  GROOVE_ROLL,   // 5, 13, 14
  GROOVE_PULL,   // 12, into the next hit
  GROOVE_STAB,   // 10, 11: toms
  GROOVE_BALL,   // 13: a ball that falls, faster and faster
  GROOVE_DRAW,   // 4
  GROOVE_DIVE,   // 15
  GROOVE_ACTS
};
#define GROOVE_MOVES 7
typedef struct {
  uint8_t act, len;  // 1/16s
  uint8_t draw;      // its own dice
  uint8_t shape;     // a roll: 0 even, 1 faster, 2 slower
  int8_t bend;       // semitones
  bool up;           // it gets louder
} GrooveMove;
typedef struct {
  GrooveMove m[GROOVE_MOVES];
  uint8_t n;
  uint8_t line;  // of pitches
  uint8_t change, turn;
  bool early;    // it comes in the middle of the bar
  bool one;      // its rolls are one roll
} GrooveLine;

typedef struct {
  uint8_t amen;    // 0-32
  int16_t depth;   // BREAK's intensity 0-256, or -1: off
  uint16_t slots;  // the effects there are
} GrooveKnobs;

enum { GROOVE_NOFILL, GROOVE_DRIVE, GROOVE_THRICE, GROOVE_DESCENT, GROOVE_OPEN, GROOVE_STOP };

typedef struct {
  uint8_t s, v;  // the hit that is struck, its drum (0: nothing is)
  uint8_t lvl;   // 0-32
  int8_t bend;
  uint8_t how;
} GrooveCell;
#define GROOVE_HELD 1  // it stays whatever is written
#define GROOVE_OWN 2   // the loop's own, in its place
#define GROOVE_IDEA 4

// a phrase as it was written: what it began with and which version won
typedef struct {
  int32_t at;     // phrases since the bars began, or -1
  uint32_t seed;
  uint16_t e0, e1, after;  // the energy it begins and ends with, and what comes
  uint8_t home, span;      // the loop's bars under it
  char theme;              // A, B, or M: both
  bool end;                // of its eight bars
  uint8_t breaks;          // the bar where the pattern is broken, or 255
  uint8_t mask, reply;     // bars with an effect phrase, and which one answers
  uint8_t course, draft, fill, was, before;  // (the last phrase's)
  GrooveIdea q, other, q2;  // the idea, the other theme's, the idea at its end
  GrooveLine g, g2;
  GrooveHits say[4], said[4];
} GroovePhrase;

// The bar being written. One of each, in the main loop.
static struct {
  GrooveCell c[GROOVE_BAR_MAX];
  uint16_t own[GROOVE_BAR_MAX];
  GrooveIdea q, h;
  GrooveLine g;
  uint8_t stated, told;
  uint8_t gest, fill, kind;  // where its effect phrase or its fill begins, or 255
  bool answers;
  uint8_t twist;  // the slot that changed the bar's own pattern from `turned` on, or 0
  uint8_t turned;
  uint8_t roll, ball, pull, hold, dive;  // how the fill ends: from there on
  GrooveLine tail;
  int32_t e;
} groove_work;

static uint8_t groove_count(uint32_t x) {
  uint8_t n = 0;
  for (; x; x &= x - 1) n++;
  return n;
}
static inline uint8_t groove_differ(GrooveHits a, GrooveHits b) {
  return groove_count((a.kick ^ b.kick) | (a.snare ^ b.snare));
}
static inline bool groove_odds(int32_t q8) { return (int32_t)groove_rand(256) < q8; }
static inline uint8_t groove_mid(void) { return groove_map.at[(groove_map.groups + 1) / 2]; }
static inline bool groove_drumlike(uint8_t v) {
  return v == GROOVE_KICK || v == GROOVE_SNARE || v == GROOVE_SOFT;
}
static inline bool groove_main(uint8_t v) { return v == GROOVE_KICK || v == GROOVE_SNARE; }

// How long the hit in 1/16 `s` rings: until the loop's next kick or snare.
static uint8_t groove_ring(uint32_t s) {
  uint8_t n = 1;
  while (n < 16 && !groove_strong(s + n)) n++;
  return n;
}
// how heavy the place is where the loop has it
static uint8_t groove_heavy(uint32_t s) {
  if (groove_map.native) return groove_weight((uint8_t)(s % groove_map.bar));
  return s % 16 == 0 ? 5 : s % 4 == 0 ? 4 : s % 2 == 0 ? 2 : 0;
}

// --- effect phrases ----------------------------------------------------------
// which moves the runes allow
static uint8_t groove_acts(uint16_t slots) {
  return (uint8_t)(1 << GROOVE_KEEP | ((slots >> 5 | slots >> 13 | slots >> 14) & 1) << GROOVE_ROLL |
                   (slots >> 12 & 1) << GROOVE_PULL |
                   ((slots >> 10 | slots >> 11) & 1) << GROOVE_STAB |
                   (slots >> 13 & 1) << GROOVE_BALL | (slots >> 4 & 1) << GROOVE_DRAW |
                   (slots >> 15 & 1) << GROOVE_DIVE);
}
static inline bool groove_repeats(uint8_t act) {
  return act == GROOVE_ROLL || act == GROOVE_BALL;
}

// The pitches of a line, note by note: down, up, there and back, or two drums
// in turn.
static int8_t groove_pitch(uint8_t line, uint8_t i, uint8_t n) {
  static const int8_t lines[3][6] = {{7, 5, 3, 0, -2, -5}, {-5, -2, 0, 3, 5, 7}, {0, 5, 7, 3, 0, -5}};
  if (line == 3) return i & 1 ? -5 : 0;
  return lines[line][n > 1 ? (i * 5 + (n - 1) / 2) / (n - 1) : 2];
}
static void groove_tune(GrooveLine *g) {
  uint8_t n = 0, k = 0;
  for (uint8_t i = 0; i < g->n; i++)
    n += g->m[i].act == GROOVE_ROLL || g->m[i].act == GROOVE_STAB;
  for (uint8_t i = 0; i < g->n; i++)
    if (g->m[i].act == GROOVE_ROLL || g->m[i].act == GROOVE_STAB)
      g->m[i].bend = groove_pitch(g->line, k++, n);
}

// A theme's effect phrase: the best of a few. Some of it is the bar as it is, a
// bit less than half of it rolls, its parts differ in kind and in length, and
// its end leads on. `heat`: energy, 0-256.
static void groove_invent(GrooveLine *out, int32_t heat, uint8_t can) {
  static const uint8_t weights[GROOVE_ACTS] = {12, 14, 8, 8, 6, 4, 0};
  static const uint8_t sizes[6] = {1, 2, 2, 3, 3, 4};
  int32_t top = INT32_MIN;
  uint8_t bar = groove_map.bar, quarter = groove_map.at[groove_map.groups / 4 ? groove_map.groups / 4 : 1];
  uint8_t len = bar - (groove_map.groups > 1 && groove_odds(64 + heat / 2) ? quarter : groove_mid());
  if (groove_mid() >= bar && len < 4) len = bar / 2;
  if (len > 12) len = 12;
  if (len > 6) len -= (uint8_t)groove_rand(2);
  if (len < 3) len = 3;
  out->n = 0;
  for (uint8_t t = 0; t < 48; t++) {
    GrooveLine g = {.n = 0};
    uint8_t at = 0, seen = 0, long_ = 0;
    int32_t plain = 0, rolls = 0, score = 0;
    while (at < len && g.n < 5) {
      GrooveMove m = {0, 0, 0, 0, 0, false};
      uint8_t was = g.n ? g.m[g.n - 1].act : 255, w[GROOVE_ACTS];
      uint16_t sum = 0;
      m.len = sizes[groove_rand(6)];
      if (m.len > len - at) m.len = len - at;
      for (uint8_t a = 0; a < GROOVE_ACTS; a++) {
        w[a] = can >> a & 1 ? weights[a] : 0;
        if (a == GROOVE_DIVE && can == (1 << GROOVE_KEEP | 1 << GROOVE_DIVE)) w[a] = 8;  // (else in fills)
        if (a == was && a != GROOVE_STAB) w[a] = 0;
        if (groove_repeats(a) && groove_repeats(was)) w[a] = 0;
        sum += w[a];
      }
      if (m.len > 3) sum -= w[GROOVE_PULL], w[GROOVE_PULL] = 0;
      if (m.len < 3) sum -= w[GROOVE_BALL] + w[GROOVE_DRAW], w[GROOVE_BALL] = w[GROOVE_DRAW] = 0;
      if (sum == 0) break;
      uint32_t x = groove_rand(sum);
      while (x >= w[m.act]) x -= w[m.act++];
      m.draw = (uint8_t)groove_rand(256);
      m.shape = m.len >= 2 ? (uint8_t)groove_rand(3) : 0;
      m.up = groove_rand(2);
      if (m.act == GROOVE_KEEP) plain += m.len;
      if (groove_repeats(m.act)) rolls += m.len;
      if (!(seen >> m.act & 1)) score += 50;
      seen |= (uint8_t)(1 << m.act);
      long_ |= (uint8_t)(1 << m.len);
      g.m[g.n++] = m;
      at += m.len;
    }
    if (at < len || g.n < 2) continue;
    uint8_t last = g.m[g.n - 1].act;
    if (score > 200) score = 200;
    if (long_ & (long_ - 1)) score += 40;
    if (last == GROOVE_PULL || last == GROOVE_ROLL || last == GROOVE_BALL) score += 40;
    int32_t d = plain * 256 / len - 77;
    score -= (d < 0 ? -d : d) * 200 / 256;
    d = rolls * 256 / len - 115;
    score -= (d < 0 ? -d : d) * 150 / 256;
    score += (int32_t)groove_rand(60);
    if (score > top) top = score, *out = g;
  }
  out->change = 255, out->turn = 0;
  out->early = len <= bar / 2 && groove_odds(102);
  out->line = (uint8_t)groove_rand(4);
  groove_tune(out);
}

// One change, the kind a listener can follow.
static void groove_develop(GrooveLine *g) {
  for (uint8_t t = 0; t < 12 && g->n; t++) {
    uint8_t i = (uint8_t)groove_rand(g->n), k = (uint8_t)groove_rand(4);
    GrooveMove *m = &g->m[i];
    if (k == g->change) continue;
    if (k == 0) {  // as fast as the knob lets it
      if (m->act != GROOVE_ROLL || m->draw < 60) continue;
      m->draw = (uint8_t)(m->draw & 3);
    } else if (k == 1) {  // even, faster or slower
      if (m->act != GROOVE_ROLL || m->len < 2) continue;
      m->shape = (uint8_t)((m->shape + 1 + groove_rand(2)) % 3);
    } else if (k == 2) {  // a part gives a 1/16 to the next
      if (i == 0 || m[-1].len < 2 || m->act == GROOVE_PULL || (m[-1].act == GROOVE_BALL && m[-1].len < 4)) continue;
      m[-1].len--, m->len++;
    } else {
      g->line = (uint8_t)((g->line + 1 + groove_rand(3)) % 4);
      groove_tune(g);
    }
    g->change = k, g->turn++;
    return;
  }
}

// --- hits for notes ---------------------------------------------------------
#define GROOVE_CHOICES 8
typedef struct {  // for each note the hits that suit it best, and what led to them
  int16_t best[GROOVE_NOTES][GROOVE_CHOICES];
  uint8_t pick[GROOVE_NOTES][GROOVE_CHOICES], back[GROOVE_NOTES][GROOVE_CHOICES];
} GrooveChoice;
static GrooveChoice *groove_choice(void);  // lib/groove_plan.h
// The run of hits that says `n` notes best; the last one rings until `len`.
// `place`: where the idea begins in the bar.
static void groove_dress(GrooveNote *v, uint8_t n, uint8_t len, uint8_t place) {
  GrooveChoice *const x_ = groove_choice();
  uint8_t (*const pick)[GROOVE_CHOICES] = x_->pick, (*const back)[GROOVE_CHOICES] = x_->back;
  int16_t (*const best)[GROOVE_CHOICES] = x_->best;
  uint8_t m[GROOVE_NOTES];
  uint16_t loop = groove_map.len;
  for (uint8_t i = 0; i < n; i++) {
    int32_t gap = (i + 1 < n ? v[i + 1].at : len) - v[i].at;
    if (gap < 1) gap = 1;
    int32_t w = groove_weight((uint8_t)((place + v[i].at) % groove_map.bar));
    uint8_t want = v[i].v == GROOVE_SOFT ? GROOVE_SNARE : v[i].v;
    m[i] = 0;
    for (uint16_t h = 0; h < loop; h++) {
      if (groove_kind(h) != want) continue;
      int32_t d = w - groove_heavy(h), r = groove_ring(h);
      int32_t c = (d < 0 ? -d : d) * 12 + (r < gap ? 240 * (gap - r) / gap : 0) +
                  (groove_tied(h) ? 400 : 0) + (int32_t)groove_rand(35);
      uint8_t x = m[i];
      if (x == GROOVE_CHOICES && c >= best[i][x - 1]) continue;
      if (x < GROOVE_CHOICES) m[i]++;
      else x--;
      for (; x > 0 && best[i][x - 1] > c; x--) best[i][x] = best[i][x - 1], pick[i][x] = pick[i][x - 1];
      best[i][x] = (int16_t)c, pick[i][x] = (uint8_t)h;
    }
    if (i == 0) continue;
    for (uint8_t a = 0; a < m[i]; a++) {
      int32_t low = INT32_MAX;
      uint16_t y = pick[i][a], apart = v[i].at - v[i - 1].at;
      for (uint8_t b = 0; b < m[i - 1]; b++) {
        uint16_t x = pick[i - 1][b];
        int32_t j = best[i - 1][b];
        if ((uint16_t)((y + loop - x) % loop) == apart)
          j -= groove_ring(x) < apart ? 50 : groove_fast ? 160 : 110;
        else if (x == y)
          j += 80;
        if (j < low) low = j, back[i][a] = b;
      }
      best[i][a] = (int16_t)(best[i][a] + low);
    }
  }
  uint8_t k = 0;
  for (uint8_t a = 1; n && a < m[n - 1]; a++)
    if (best[n - 1][a] < best[n - 1][k]) k = a;
  for (uint8_t i = n; i-- > 0;) v[i].s = pick[i][k], k = i ? back[i][k] : 0;
}
static GrooveNote groove_find(uint8_t v, uint8_t gap, uint8_t place) {
  GrooveNote n = {0, v, 0};
  groove_dress(&n, 1, gap < 1 ? 1 : gap, place);
  return n;
}

// --- ideas ------------------------------------------------------------------
// Syncopation of a row of drums, Q8 (after Longuet-Higgins and Lee): hits with
// nothing on the heavier place that follows them.
static int32_t groove_pulls(const uint8_t *v) {
  int32_t t = 0, n = 0;
  uint8_t bar = groove_map.bar;
  for (uint8_t p = 0; p < bar; p++) {
    if (!groove_drumlike(v[p])) continue;
    n++;
    uint8_t w = groove_weight(p);
    for (uint8_t q = p + 1; q < bar && !groove_drumlike(v[q]); q++)
      if (groove_weight(q) > w) {
        t += (groove_weight(q) - w) * (v[p] == GROOVE_SOFT ? 2 : 5);
        break;
      }
  }
  return n ? t * 512 / (n * 25) : 0;
}

// A new idea over bar `home` of the loop. `e`: energy, 0-256; `inv`: how far from
// the loop it may be, 0-256.
static void groove_write(GrooveIdea *out, uint8_t home, int32_t e, int32_t inv) {
  static const uint8_t sizes[8] = {8, 6, 10, 7, 12, 5, 4, 3};
  uint8_t lens[4], ln = 0, bar = groove_map.bar;
  for (uint8_t i = 0; i < 8 && ln < 4; i++)
    if (sizes[i] <= (bar * 3 / 4 < 3 ? 3 : bar * 3 / 4)) lens[ln++] = sizes[i];
  uint16_t *own = groove_work.own;
  uint8_t base[GROOVE_BAR_MAX], v[GROOVE_BAR_MAX];
  groove_own(home, own);
  for (uint8_t p = 0; p < bar; p++) {
    base[p] = groove_kind(own[p]);
    if (base[p] == GROOVE_OTHER) base[p] = GROOVE_NONE;
  }
  int32_t top = INT32_MIN, sync = groove_map.sync * 3 / 5 + 31 + e * 77 / 256;
  out->n = 0;
  for (uint16_t t = 0; t < GROOVE_TRIES; t++) {
    uint8_t len = lens[groove_rand(ln)];
    uint16_t from = (uint16_t)groove_rand(groove_map.len);
    for (uint8_t i = 0; i < bar; i++) v[i] = base[i];
    for (uint8_t i = 0; i < len; i++) {
      v[i] = groove_kind((uint32_t)from + i);
      if (v[i] == GROOVE_OTHER) v[i] = GROOVE_NONE;
    }
    for (uint32_t k = 1 + groove_rand(2 + (uint32_t)inv * 2 / 256); k-- > 0;) {
      uint8_t i = (uint8_t)groove_rand(len), what = (uint8_t)groove_rand(5), j = (uint8_t)((i + 1) % len);
      static const uint8_t to[4] = {GROOVE_KICK, GROOVE_SOFT, GROOVE_SNARE, GROOVE_NONE};
      if (what < 4) v[i] = to[what];
      else what = v[i], v[i] = v[j], v[j] = what;
    }
    v[0] = GROOVE_KICK;
    uint8_t n = 0, strong = 0, soft = 0, has = 0, space = 0, run = 0, last = 0;
    uint16_t gaps = 0;
    int32_t same = 0, differ = 0;
    for (uint8_t i = 0; i < len; i++) {
      differ += v[i] != base[i];
      if (v[i] == GROOVE_NONE) {
        if (++run > space) space = run;
        continue;
      }
      run = 0;
      if (i) gaps |= (uint16_t)(1u << (i - last)), same += v[i] == v[last];
      last = i;
      n++;
      strong += groove_main(v[i]);
      soft += v[i] == GROOVE_SOFT;
      has |= (uint8_t)(1 << v[i]);
    }
    if (n < 3 || n > (len * 3 + 2) / 4 + (len < 5) || n >= GROOVE_NOTES || strong < 2 ||
        !(has >> GROOVE_SNARE & 1))
      continue;
    int32_t score = 100 + (has >> GROOVE_SOFT & 1 ? 35 : 0) + (gaps & (gaps - 1) ? 70 : 0) +
                    (space >= 1 && space <= 3 ? 40 : 0) - 35 * same - (soft > 2 ? 25 * (soft - 2) : 0);
    int32_t d = differ * 256 / len - 64 - inv * 102 / 256;
    score -= (d < 0 ? -d : d) * 160 / 256;
    d = groove_pulls(v) - sync;
    score -= (d < 0 ? -d : d) * 150 / 256;
    d = len - 8;
    score -= (d < 0 ? -d : d) * 5;
    score += (int32_t)groove_rand(50);
    if (len < bar && base[len] && v[len - 1]) score += 35;  // leads into the loop's next
    if (score <= top) continue;
    top = score;
    *out = (GrooveIdea){.n = 0, .len = len, .move = 255, .turn = 0};
    for (uint8_t i = 0; i < len; i++)
      if (v[i]) out->note[out->n++] = (GrooveNote){i, v[i], 0};
  }
  if (out->n == 0)
    *out = (GrooveIdea){3, 4, 255, 0, {{0, GROOVE_KICK, 0}, {2, GROOVE_SNARE, 0}, {3, GROOVE_SOFT, 0}}};
  groove_dress(out->note, out->n, out->len, 0);
}

static bool groove_taken(const GrooveIdea *q, uint8_t at) {
  for (uint8_t i = 0; i < q->n; i++)
    if (q->note[i].at == at) return true;
  return false;
}

// One change, the kind a listener can follow, never the same kind twice running.
static void groove_grow(GrooveIdea *q) {
  for (uint8_t t = 0; t < 12; t++) {
    uint8_t k = (uint8_t)groove_rand(6), n = q->n;
    GrooveNote *v = q->note;
    bool fresh = false, any = false;
    if (k == q->move) continue;
    if (k == 0) {  // it loses its tail
      if (n < 4) continue;
      q->n--;
    } else if (k == 1) {  // it gains a pick-up
      if (groove_taken(q, q->len - 1) || n >= GROOVE_NOTES) continue;
      v[q->n++] = (GrooveNote){(uint8_t)(q->len - 1), groove_rand(2) ? GROOVE_SOFT : GROOVE_KICK, 0};
      fresh = true;
    } else if (k == 2) {  // its last strong note goes to the other drum
      for (uint8_t i = n; i-- > 1 && !any;)
        if (groove_main(v[i].v)) v[i].v = v[i].v == GROOVE_KICK ? GROOVE_SNARE : GROOVE_KICK, any = true;
      if (!any) continue;
      fresh = true;
    } else if (k == 3) {  // one note is echoed softly
      uint8_t i = (uint8_t)groove_rand(n), to = v[i].at + 1;
      if (to >= q->len || groove_taken(q, to) || n >= GROOVE_NOTES) continue;
      for (uint8_t j = q->n++; j > i + 1; j--) v[j] = v[j - 1];
      v[i + 1] = (GrooveNote){to, GROOVE_SOFT, 0};
      fresh = true;
    } else if (k == 4) {  // one accent comes late
      for (uint8_t i = 1; i < n && !any; i++)
        if (groove_main(v[i].v) && v[i].at + 1 < q->len && !groove_taken(q, v[i].at + 1)) v[i].at++, any = true;
      if (!any) continue;
    } else {  // its first half, twice
      uint8_t half = q->len / 2, m = 0;
      if (q->len < 6 || n > 4) continue;
      while (m < n && v[m].at < half) m++;
      if (m < 2) continue;
      for (uint8_t i = 0; i < m; i++) v[m + i] = v[i], v[m + i].at = (uint8_t)(v[i].at + half);
      q->n = 2 * m, q->len = 2 * half;
    }
    q->move = k;
    q->turn++;
    if (fresh) groove_dress(v, q->n, q->len, 0);
    return;
  }
}

// `len` 1/16s of an idea from its `first` note on.
static void groove_head(GrooveIdea *h, const GrooveIdea *q, uint8_t len, uint8_t first) {
  h->n = 0, h->len = len, h->turn = q->turn, h->move = q->move;
  if (q->n == 0) return;
  uint8_t a = q->note[first < q->n ? first : q->n - 1].at;
  for (uint8_t i = 0; i < q->n; i++) {
    GrooveNote x = q->note[i];
    if (x.at < a || x.at >= a + len) continue;
    x.at -= a;
    h->note[h->n++] = x;
  }
}
// kicks for snares and snares for kicks
static void groove_swap(GrooveIdea *q) {
  for (uint8_t i = 0; i < q->n; i++)
    if (groove_main(q->note[i].v)) q->note[i].v = q->note[i].v == GROOVE_KICK ? GROOVE_SNARE : GROOVE_KICK;
}

// --- cells ------------------------------------------------------------------
static void groove_put(uint8_t p, const GrooveNote *n, int32_t lvl, uint8_t how) {
  GrooveCell *c = &groove_work.c[p];
  if (p >= groove_map.bar || (c->how & GROOVE_HELD)) return;
  if (n->v == GROOVE_SOFT) lvl = lvl * 11 / 32;
  *c = (GrooveCell){n->s, n->v, (uint8_t)(lvl > 32 ? 32 : lvl), 0, how};
  if (n->s == groove_work.own[p] && lvl == 32) c->how |= GROOVE_OWN;
}
// Writes an idea into the bar between `from` and `to`: what holds stays, and the
// loop's hats go on underneath.
static void groove_lay(const GrooveIdea *q, uint8_t at, uint8_t from, uint8_t to, uint8_t lvl) {
  GrooveCell *c = groove_work.c;
  if (to > groove_map.bar) to = groove_map.bar;
  for (uint8_t p = at > from ? at : from; p < at + q->len && p < to; p++)
    if (!(c[p].how & GROOVE_HELD) && groove_drumlike(c[p].v)) c[p] = (GrooveCell){0, 0, 32, 0, 0};
  for (uint8_t i = 0; i < q->n; i++) {
    uint8_t p = (uint8_t)(at + q->note[i].at);
    if (p >= from && p < to) groove_put(p, &q->note[i], lvl, GROOVE_IDEA);
  }
}

// --- fills ------------------------------------------------------------------
// From place `a` to the end of the bar; whatever it plays aims at the next one.
// `fx`: how ready it is with effects, 0-256 (0: none).
static void groove_fill(uint8_t kind, uint8_t a, bool end, int32_t fx, uint16_t slots) {
  GrooveCell *c = groove_work.c;
  const GrooveIdea *q = &groove_work.q;
  GrooveIdea *h = &groove_work.h;
  uint8_t bar = groove_map.bar, L = bar - a, breath = 0, mid;
  int32_t e = groove_work.e;
#define GROOVE_ON(mask, odds) ((slots & (mask)) && fx > 0 && groove_odds((odds) * (128 + fx) / 256))
  for (uint8_t p = a; p < bar; p++)
    if (!(c[p].how & GROOVE_HELD)) c[p] = (GrooveCell){0, 0, 32, 0, 0};
  if (kind == GROOVE_THRICE && L / 3 + 1 > (L - 1) / 2) kind = GROOVE_DRIVE;
  if (kind == GROOVE_DRIVE || kind == GROOVE_DESCENT) breath = (uint8_t)(L >= 6 ? groove_rand(3) : L >= 4 ? groove_rand(2) : 0);
  bool ball = kind < GROOVE_OPEN && L >= 4 && GROOVE_ON(1 << 13, 77);
  if (ball) breath = 0;
  uint8_t D = L - breath, strong[2] = {0, 0}, sn = 0;
  GrooveNote n;
  for (uint8_t i = 0; i < q->n && sn < 2; i++)
    if (groove_main(q->note[i].v)) strong[sn++] = i;
  if (sn == 0) sn = 1;
  if (kind == GROOVE_DRIVE) {  // pieces of the idea, shorter and shorter, louder and louder
    uint8_t size = D >= 12 ? 4 : D >= 6 ? 3 + groove_rand(2) : D >= 4 ? 2 : 1, ones = 0;
    for (uint8_t left = D, p = a, i = 0; left > 0; i++) {
      uint8_t z = size < left ? size : left;
      groove_head(h, q, z, strong[i % sn]);
      groove_lay(h, p, a, bar, (uint8_t)(24 + 8 * (p - a) / D));
      p += z, left -= z;
      if (z <= 2) ones += z;
      if (left <= D / 2 && size > 1) size = (uint8_t)((size + 1) / 2);
    }
    if (ones >= 2 && GROOVE_ON(1 << 5 | 1 << 13 | 1 << 14, 141)) groove_work.roll = bar - (ones < 4 ? ones : 4);
  } else if (kind == GROOVE_THRICE) {  // a figure three times; the third one's end is the one
    uint8_t low = L / 3 + 1, most = (L - 1) / 2, step = (uint8_t)(low + groove_rand(most - low + 1u));
    uint8_t last = L - 2 * step;
    GrooveNote close = groove_find(GROOVE_SNARE, step - last, a + last);
    groove_head(h, q, last, 0);
    for (uint8_t k = 0; k < 3; k++) {
      groove_lay(h, (uint8_t)(a + k * step), a, bar, 26 + 3 * k);
      if (k < 2) groove_put((uint8_t)(a + k * step + last), &close, 29 + 2 * k, GROOVE_IDEA);
    }
  } else if (kind == GROOVE_DESCENT) {  // from the snares down to the kicks, or up again
    bool up = groove_rand(4) == 0, tuned = GROOVE_ON(1 << 10 | 1 << 11, 141);
    uint8_t each = D > 8 || e < 128 ? 2 : 1, k = (uint8_t)((D + each - 1) / each), was = 255;
    static const int8_t fall[6] = {7, 5, 3, 0, -2, -5};
    for (uint8_t i = 0; i < k; i++) {
      bool high = (2 * i < k) != up;
      n = groove_find(high ? GROOVE_SNARE : GROOVE_KICK, each, a + i * each);
      for (uint8_t t = 0; n.s == was && t < 3; t++) n = groove_find(n.v, each, a + i * each);
      was = n.s;
      uint8_t p = (uint8_t)(a + i * each);
      bool free = !(c[p].how & GROOVE_HELD);
      groove_put(p, &n, (i % 3 == 0 ? 30 : 22) + 4 * i / k, GROOVE_IDEA);
      if (tuned && free) c[p].bend = fall[up ? 5 - i * 5 / (k > 1 ? k - 1 : 1) : i * 5 / (k > 1 ? k - 1 : 1)];
      if (i % 3 == 1 && groove_odds(e * 3 / 10)) i++;
    }
    if (D >= 4 && GROOVE_ON(1 << 5 | 1 << 13 | 1 << 14, 77)) groove_work.roll = bar - 2;
  } else if (kind == GROOVE_OPEN) {  // what is left of the idea, then room, then a pick-up
    groove_head(h, q, L / 2 < 2 ? 2 : L / 2, groove_rand(2));
    if (L < 6 || h->n == 0) n = groove_find(GROOVE_SNARE, L - 2, a), groove_put(a, &n, 32, GROOVE_IDEA);
    else groove_lay(h, a, a, bar, 30);
    n = groove_find(L > 3 ? GROOVE_KICK : GROOVE_SOFT, 1, bar - 1);
    if (L > 1) groove_put(bar - 1, &n, 28, GROOVE_IDEA);
    if (L > 3 && groove_rand(2)) n = groove_find(GROOVE_SOFT, 1, bar - 2), groove_put(bar - 2, &n, 32, GROOVE_IDEA);
    else if (L > 5) n = groove_find(GROOVE_KICK, 2, bar - 3), groove_put(bar - 3, &n, 28, GROOVE_IDEA);
    if (GROOVE_ON(1 << 4, 90)) {
      uint8_t p = bar;  // a held note, where there is room for it
      while (p-- > a) {
        uint8_t z = p + 1;
        while (z < bar && !c[z].v) z++;
        if (groove_main(c[p].v) && z - p >= 3 && z - p <= 6) { groove_work.hold = p; break; }
      }
    }
  } else {  // STOP: an impact, then a swell, a tape stop or the loop's own tail
    mid = L > 5 ? (L / 2 < 5 ? L / 2 : 5) : 2;
    groove_head(h, q, mid, groove_rand(3));
    if (h->n == 0 || groove_rand(4) == 0) n = groove_find(groove_rand(2) ? GROOVE_SNARE : GROOVE_KICK, 2, a), groove_put(a, &n, 32, GROOVE_IDEA);
    else groove_lay(h, a, a, bar, 32);
    if (L > 5) n = groove_find(groove_odds(179) ? GROOVE_SNARE : GROOVE_KICK, L - mid, a + mid), groove_put(a + mid, &n, 32, GROOVE_IDEA);
    breath = (uint8_t)(L - (L > 5 ? mid + 2 : 2));
    if (breath > 4) breath = 4;
    if (breath < 1) breath = 1;
    if (GROOVE_ON(1 << 15, end ? 179 : 115)) {
      uint8_t p = bar - 1;
      while (p > a && !c[p].v) p--;
      if (bar - p >= 2 && bar - p <= 6) groove_work.dive = p, breath = 0;
    }
  }
  if (ball) {
    uint8_t x = bar - (L / 2 < 3 ? 3 : L / 2);
    for (uint8_t p = x; p + 3 <= bar; p++)  // from the last hit that stays
      if ((c[p].how & GROOVE_HELD) && groove_main(c[p].v)) x = p;
    groove_work.roll = 255, groove_work.ball = x;
  }
  // a roll or a ball is on one drum, the last that was struck
  uint8_t x = groove_work.ball != 255 ? groove_work.ball : groove_work.roll;
  if (x != 255) {
    uint8_t last = x + 1;
    while (last-- > a && !groove_main(c[last].v)) {
    }
    n = last >= a && last < bar ? (GrooveNote){0, c[last].v, c[last].s} : groove_find(GROOVE_SNARE, 1, x);
    groove_put(x, &n, 32, GROOVE_IDEA);
    for (uint8_t p = x + 1; p < bar; p++)
      if (!(c[p].how & GROOVE_HELD)) c[p] = (GrooveCell){0, 0, 32, 0, 0};
  }
  if (groove_work.roll != 255) breath = 0;
  if (breath > 0 && GROOVE_ON(1 << 12, kind == GROOVE_STOP ? 218 : 154)) {
    bool room = true;
    for (uint8_t p = bar - breath; p < bar; p++) room &= !c[p].v;
    if (room) groove_work.pull = bar - breath;
  }
#undef GROOVE_ON
}

// --- the bar's own pattern, turned (slots 7 and 9) ----------------------------
// From place `a` to the end of the bar, what came before it is said again (7), or
// at another speed or in threes (9). What holds stays where it is, so the beat
// does too.
static void groove_turn(uint8_t slot, uint8_t a, int32_t depth) {
  GrooveCell *c = groove_work.c;
  uint8_t bar = groove_map.bar, L = bar - a, from = 0, way = 0, z;
  if (a < 2 || L < 2) return;
  if (slot == 7) {  // from the last strong hit, a beat of it at most
    for (z = 2; z < a && z < 6 && !groove_main(c[a - z].v);) z++;
    if (!groove_main(c[a - z].v)) z = a < 4 ? a : 4;
    from = a - z;
    if (z > 4) z = 4;
    if (z > L) z = L;
    if (z > 2 && L >= 2 * z && depth >= GROOVE_EXTREME && groove_rand(2)) way = 1;  // shorter at its end
  } else {
    way = (uint8_t)(1 + groove_rand(3));  // in threes, twice as fast, half as fast
    if (way == 1 && a < 3) way = 2;
    if (way == 3 && (L < 6 || depth < 73)) way = a < 3 ? 2 : 1;
    z = way == 1 ? 3 : a;
  }
  for (uint8_t i = 0; i < L; i++) {
    GrooveCell x = {0, 0, 32, 0, 0};
    uint8_t s;
    if (slot == 7) s = way && i >= L - L / 2 ? (uint8_t)((i - (L - L / 2)) % 2) : i % z;
    else s = way == 1 ? i % 3 : way == 2 ? (uint8_t)(2 * i % (a & ~1)) : i / 2;
    if (slot != 9 || way != 3 || i % 2 == 0) x = c[from + s];
    if (c[a + i].how & GROOVE_HELD) continue;
    x.how = GROOVE_IDEA;
    c[a + i] = x;
  }
  groove_work.twist = slot, groove_work.turned = a;
}
static uint8_t groove_turns(uint16_t slots) {  // one of the two, or 0
  bool b = slots >> 7 & 1, r = slots >> 9 & 1;
  return b && (!r || groove_rand(2)) ? 7 : r ? 9 : 0;
}

// --- a phrase ---------------------------------------------------------------
static const char groove_courses[7][5] = {"GSGS", "SGSA", "SASA", "SsXA", "SSSG", "ASXs", "sASX"};

// BREAK is the energy of it all: how dense and how far off the beat the bars are,
// how large the fills. With BREAK off AMEN still has a little of its own.
static int32_t groove_heat(const GrooveKnobs *k, int32_t e) {
  int32_t x = k->amen * 4;
  if (k->depth > x) x = k->depth;
  return e * (112 + x * 9 / 16) / 256;
}

// Bar `i` of version `t` of a phrase, into groove_work. `own`: the loop's bar
// under it as it goes on by itself; `from`: the 1/16 of the loop it begins with
// when AMEN is off. Bars before it must have been written. `cells` false: only
// what the bars after it need.
static void groove_bar(const GroovePhrase *ph, const GrooveKnobs *k, uint8_t t, uint8_t i,
                       uint16_t own, int32_t from, bool cells) {
  GrooveCell *c = groove_work.c;
  GrooveIdea *q = &groove_work.q, *h = &groove_work.h;
  uint8_t bar = groove_map.bar, half = groove_mid(), d[6];
  int32_t inv = k->amen * 16 < 410 ? k->amen * 16 : 410;  // (256: as Long Break comes)
  int32_t e = groove_heat(k, ph->e0 + (ph->e1 - ph->e0) * i / 3);
  if (half >= bar) half = bar / 2;
  groove_work.e = e;
  groove_work.gest = groove_work.fill = 255, groove_work.kind = GROOVE_NOFILL;
  groove_work.roll = groove_work.ball = groove_work.pull = groove_work.hold = groove_work.dive = 255;
  groove_work.answers = false;
  groove_work.twist = 0;
  groove_seed(ph->seed ^ (t * 4u + i + 1u) * 2654435761u);
  for (uint8_t x = 0; x < 6; x++) d[x] = (uint8_t)groove_rand(256);
  char what = k->amen ? groove_courses[ph->course][i] : 'G';
  // what is said once is said again; on the left of the knob less is said
  if (what != 'G' && ((groove_work.stated > 1 && d[0] >= 77 + inv / 2) || d[1] >= 80 + inv)) what = 'G';
  if (what == 'X' && d[2] >= 205) what = 's';
  bool breaks = i == ph->breaks && inv >= 200;  // one bar that nobody expects
  uint8_t way = d[3] % 3;
  if (breaks) what = way == 0 ? 'X' : 'S';
  if (what != 'G' && groove_work.stated > (what != 'X') && d[4] < 64 + inv * 9 / 26 && !(ph->course == 4 && i < 3))
    groove_grow(q);
  if (what != 'G') groove_work.stated++;
  if ((ph->mask >> i & 1) && i < 3) {
    groove_work.answers = ph->reply >> i & 1;
    groove_seed(ph->seed + 77u * i);
    if (groove_work.told && !groove_work.answers && groove_odds(192)) groove_develop(&groove_work.g);
    groove_work.told++;
  }
  if (!cells) return;
  groove_seed(ph->seed ^ (t * 4u + i + 101u) * 2654435761u);
  // the loop's own bar
  if (from >= 0) {
    for (uint8_t p = 0; p < bar; p++) groove_work.own[p] = (uint16_t)((from + p) % groove_map.len);
  } else {
    groove_own(k->amen < 8 ? own : (uint16_t)((ph->home + i % ph->span) % groove_map.bars), groove_work.own);
  }
  for (uint8_t p = 0; p < bar; p++) {
    uint8_t v = groove_kind(groove_work.own[p]);
    c[p] = (GrooveCell){(uint8_t)groove_work.own[p], v, 32, 0, GROOVE_OWN};
    int32_t r = (int32_t)groove_rand(256);
    if (!groove_main(v)) continue;
    // the one and the backbeat hold, another strong hit now and then
    bool anchor = p == 0 ? v == GROOVE_KICK : v == GROOVE_SNARE && groove_weight(p) >= 4;
    if (anchor ? k->amen < 20 || r < 236 : r < (v == GROOVE_KICK ? 81 : 104) * (256 - k->amen * 5) / 256) c[p].how |= GROOVE_HELD;
    if (breaks && p && groove_rand(256) < 179) c[p].how &= (uint8_t)~GROOVE_HELD;
  }
  bool late = k->amen < 12;  // on the left an idea only takes the second half
  if (breaks && way == 1 && groove_map.native) {  // the bar begins with its second half
    for (uint8_t p = 0; p < bar; p++) {
      uint8_t s = (uint8_t)groove_work.own[(p + half) % bar], v = groove_kind(s);
      c[p] = (GrooveCell){s, v, 32, 0, GROOVE_IDEA};
    }
    if (!groove_main(c[0].v)) {
      GrooveNote n = groove_find(GROOVE_KICK, 2, 0);
      groove_put(0, &n, 32, GROOVE_IDEA);
    }
  } else if (breaks && way == 2) {  // the idea comes in late, on the other drums
    uint8_t at = (uint8_t)(2 + groove_rand(2));
    *h = *q;
    groove_swap(h);
    groove_dress(h->note, h->n, h->len, at);
    groove_lay(h, at, 1, bar, 32);
  } else if (what == 'S' || what == 's') {
    if (late) {
      groove_head(h, q, bar - half, 0);
      groove_lay(h, half, half, bar, 32);
    } else {
      groove_lay(q, 0, 0, bar, 32);
      if (what == 's' && half + 2 < bar) {  // and a short echo
        groove_head(h, q, q->len < bar - half ? q->len : bar - half, 0);
        if (h->n > 2) h->n--;
        groove_lay(h, half, half > q->len ? half : q->len, bar, 32);
      }
    }
  } else if (what == 'A') {  // the answer: the drums changed round, or the other theme
    if (ph->theme == 'M') {
      groove_head(h, &ph->other, ph->other.len < bar - half ? ph->other.len : bar - half, 0);
    } else {
      *h = *q;
      groove_swap(h);
      if (h->n) h->note[0].v = GROOVE_KICK;
    }
    uint8_t at = bar - h->len > half ? bar - h->len : half;
    groove_dress(h->note, h->n, h->len, at);
    groove_lay(h, at, half, bar, 32);
  } else if (what == 'X') {  // a figure of three (or five) across the beat
    uint8_t z = bar > 9 && groove_rand(4) == 0 ? 5 : 3, stop = (uint8_t)((bar - 1) / z * z);
    groove_head(h, q, z, 0);
    if (h->n < 2) groove_head(h, q, z, 1);
    if (bar - stop < 2) stop -= z;
    for (uint8_t p = late ? (uint8_t)((half + z - 1) / z * z) : 0, n = 0; p < stop; p += z, n++) groove_lay(h, p, 0, stop, n & 1 ? 27 : 32);
  }
  // an effect phrase
  if ((ph->mask >> i & 1) && i < 3 && k->depth >= 0) {
    uint8_t len = 0, a = 0;
    for (uint8_t x = 0; x < groove_work.g.n; x++) len += groove_work.g.m[x].len;
    for (uint8_t g = 1; g < groove_map.groups; g++)
      if (a == 0 || bar - groove_map.at[g] >= len) a = groove_map.at[g];
    if (a == 0) a = bar / 2;
    if (groove_work.g.early && groove_map.groups > 2 && groove_map.at[1] < a) a = groove_map.at[1];
    groove_seed(ph->seed + 909u * i);
    // or the bar's own pattern is the phrase: always where the rune has no more
    if ((k->slots & (1 << 7 | 1 << 9)) && (groove_work.g.n == 0 || groove_odds(64))) {
      a = groove_map.at[groove_map.groups - 1];
      if (bar - a < 3 || (k->depth >= 73 && groove_rand(2))) a = half;
      groove_turn(groove_turns(k->slots), a, k->depth);
    } else {
      groove_work.gest = a;
    }
  }
  // a fill, as long as what follows asks for
  int32_t ready = k->depth, big = 0;
  if (ready < k->amen * 8 - 100) ready = k->amen * 8 - 100;  // (AMEN has its own, without effects)
  if (i == 3 && ready >= 0) {
    groove_seed(ph->seed + 313u);
    ready = 88 + ready * 2 / 3;
    big = 2 * ready * (90 + 192 * e / 256 + (ph->end ? 64 : 13)) / 256;
    uint8_t G = groove_map.groups, take = big > 320 && groove_odds(154) ? G : big > 218 ? G / 2 : 1;
    if (take == G && bar > 16) take = G / 2;
    if (take < 1) take = 1;
    uint8_t a = groove_map.at[G - take];
    if (bar - a < 3 && G > take) a = groove_map.at[G - take - 1];
    if (groove_odds(big < 248 ? big : 248)) {
      uint8_t L = bar - a, kind = 1;
      int32_t w[6] = {0, 77 + 307 * e / 256 + (ph->after > ph->e1 ? 102 : 0), L >= 7 ? 90 + 154 * e / 256 : 0,
                      L >= 4 ? 38 + 179 * e / 256 : 0, 230 - 205 * e / 256, 64 + (ph->after + 25 < ph->e1 ? 179 : 0)};
      w[ph->was] = w[ph->was] * 3 / 20;
      int32_t sum = w[1] + w[2] + w[3] + w[4] + w[5], x = (int32_t)groove_rand((uint32_t)sum);
      while (kind < 5 && x >= w[kind]) x -= w[kind++];
      groove_work.fill = a, groove_work.kind = kind;
      // now and then the fill is the last beat, said again
      if (k->depth >= 0 && (k->slots >> 7 & 1) && a >= 2 && groove_odds(groove_acts(k->slots) == 1 << GROOVE_KEEP ? 160 : 40))
        groove_turn(7, a, k->depth);
      else
        groove_fill(kind, a, ph->end, k->depth < 0 ? 0 : 64 + k->depth * 3 / 4, k->slots);
    }
  }
  // a small turn at the end of a bar: a ghost note, or a hit at another pitch
  if (i && i < 3 && groove_work.gest == 255 && !groove_work.twist && k->amen && d[5] < k->amen * 8 * e / 256) {
    uint8_t a = groove_map.at[groove_map.groups - 1];
    for (uint8_t p = bar; p-- > a;) {
      if (k->depth >= 0 && (k->slots >> 10 & 3) && (d[3] & 1) && groove_main(c[p].v) && !(c[p].how & GROOVE_HELD)) {
        c[p].bend = d[3] & 2 ? -3 : 4;
        break;
      }
      if ((d[3] & 1) || c[p].v || (p + 1 < bar && groove_drumlike(c[p + 1].v) && groove_weight(p + 1) < 4)) continue;
      GrooveNote n = groove_find(GROOVE_SOFT, 1, p);
      groove_put(p, &n, 32, GROOVE_IDEA);
      break;
    }
  }
  // of two strikes on the same drum the second is the lighter one
  for (uint8_t p = bar - 1; p > 0; p--)
    if (groove_drumlike(c[p].v) && c[p].v == c[p - 1].v && !(c[p].how & (GROOVE_OWN | GROOVE_HELD)))
      c[p].lvl = (uint8_t)(c[p].lvl * 23 / 32);
}

static void groove_start(const GroovePhrase *ph) {
  groove_work.q = ph->q;
  groove_work.g = ph->g;
  groove_work.stated = groove_work.told = 0;
}
static GrooveHits groove_masks(void) {
  GrooveHits h = {0, 0};
  for (uint8_t p = 0; p < groove_map.bar && p < 32; p++) {
    if (groove_work.c[p].v == GROOVE_KICK) h.kick |= 1u << p;
    if (groove_work.c[p].v == GROOVE_SNARE) h.snare |= 1u << p;
  }
  return h;
}

// Lower is better: does a bar pull as much as its place in the phrase asks for,
// does it keep moving, is it neither too plain nor too busy?
static int32_t groove_judge(uint8_t i, int32_t inv, bool across) {
  static const int8_t rise[4] = {-13, 0, 31, 13};
  const GrooveCell *c = groove_work.c;
  uint8_t bar = groove_map.bar, v[GROOVE_BAR_MAX], gap = 0, most = 0, n = 0, joins = 0, lined = 0, last = 255;
  int32_t e = groove_work.e, cost = 0;
  for (uint8_t p = 0; p < bar; p++) {
    v[p] = c[p].v;
    if (!v[p]) {
      if (++gap > most) most = gap;
      continue;
    }
    gap = 0;
    n += groove_drumlike(v[p]);
    if (last != 255) joins++, lined += (uint32_t)(c[p].s + groove_map.len - c[last].s) % groove_map.len == (uint32_t)(p - last);
    last = p;
  }
  if (inv > 384) inv = 384;
  int32_t d = groove_pulls(v) - groove_map.sync - inv * (5 + 56 * e / 256 + rise[i]) / 256;
  cost += across ? 10 : (d < 0 ? -d : d) * 160 / 256;
  if (most > 3) cost += 25 * (most - 3);
  d = n * 256 / bar;
  if (d > 107 + e / 4) cost += (d - 107 - e / 4) * 150 / 256;
  if (d < 41 + e / 10) cost += (41 + e / 10 - d) * 150 / 256;
  if (joins) cost += (groove_fast ? 100 : 50) * (joins - lined) / joins;
  if (groove_fast && joins - lined > 5) cost += 8 * (joins - lined - 5);
  return cost;
}

// Writes version `t` of the phrase and keeps it if it is the best so far.
static void groove_try(GroovePhrase *ph, const GrooveKnobs *k, uint8_t t, int32_t *low) {
  int32_t e = groove_heat(k, (ph->e0 + ph->e1) / 2), cost = 0;
  int32_t inv = k->amen * 16 < 410 ? k->amen * 16 : 410;
  uint8_t was = ph->course, course = 0;
  groove_seed(ph->seed + t * 7919u + 1);
  int32_t w[7] = {e < 77 ? 160 : 2, 110 - e * 100 / 256, 70 + e * 60 / 256, 10 + e * 150 / 256, 40,
                  160 * e / 256 - 40, 180 * e / 256 - 50}, sum = 0;
  for (uint8_t i = 0; i < 7; i++) {
    if (w[i] < 5) w[i] = 5;
    if (ph->theme == 'M') w[i] = i == 0 || i == 4 ? 1 : w[i] * 2;
    if (ph->breaks != 255 && i != 1 && i != 2 && i != 4) w[i] /= 10;
    sum += w[i];
  }
  int32_t x = (int32_t)groove_rand((uint32_t)sum);
  while (course < 6 && x >= w[course]) x -= w[course++];
  ph->course = course;
  GrooveHits say[4];
  groove_start(ph);
  int32_t same = 0, all = 0;
  for (uint8_t i = 0; i < 4; i++) {
    groove_bar(ph, k, t, i, (uint16_t)(((uint32_t)ph->at * 4 + i) % groove_map.bars), -1, true);
    say[i] = groove_masks();
    if (groove_work.fill == 255 && groove_work.gest == 255 && !groove_work.twist)
      cost += groove_judge(i, inv, groove_courses[course][i] == 'X');
    all += groove_map.bar;
    same += groove_map.bar - groove_differ(say[i], ph->said[i]);
  }
  if (ph->before == course) cost += 90;
  same = same * 256 / all;
  if (ph->before != 255 && same > 230) cost += (same - 230) * 200 / 256;
  if (ph->before != 255 && same < 141) cost += (141 - same) * 80 / 256;
  cost += (int32_t)groove_rand(15);
  if (cost >= *low) {
    ph->course = was;
    return;
  }
  *low = cost;
  ph->draft = t;
  ph->fill = groove_work.kind;
  ph->q2 = groove_work.q;
  ph->g2 = groove_work.g;
  for (uint8_t i = 0; i < 4; i++) ph->say[i] = say[i];
}

// --- the form ---------------------------------------------------------------
// Chapters of 16 phrases (64 bars), fewer when the Amen attenuverter asks for
// more that is new. The second theme of one is the first of the next; now and
// then an old one comes back.
#define GROOVE_THEMES 4
typedef struct {
  int32_t at;     // its first phrase
  uint16_t n;     // its number
  uint8_t size;   // phrases: 16, 8, 4 or 2
} GrooveChapter;
typedef struct {
  uint16_t n;     // its number plus one, or 0
  uint8_t tries;  // how many were written so far; 255: done
  uint8_t home;
  int16_t far;
  GrooveIdea q;
} GrooveTheme;
static struct {
  uint32_t seed;
  uint8_t pace;  // phrases in the next chapter, 0: this one again
  GrooveChapter now, was;
  GrooveTheme theme[GROOVE_THEMES];
  GroovePhrase phrase[3];  // one is being written
  uint8_t writing;         // which, or 255
  uint8_t draft;
  uint8_t most;            // versions it gets: GROOVE_DRAFTS, or fewer in a hurry
  int32_t low;
} groove_form;

static uint32_t groove_hash(uint32_t a, uint32_t b) {
  a ^= b * 2654435761u;
  a = (a ^ (a >> 15)) * 2246822519u;
  return a ^ (a >> 13);
}
static void GrooveForm_start(uint32_t seed, int32_t phrase, uint8_t pace) {
  groove_form.seed = seed;
  groove_form.pace = pace;
  groove_form.now = groove_form.was = (GrooveChapter){phrase, 0, pace ? pace : 16};
  for (uint8_t i = 0; i < GROOVE_THEMES; i++) groove_form.theme[i].n = 0;
  for (uint8_t i = 0; i < 3; i++) groove_form.phrase[i].at = -1;
  groove_form.writing = 255;
  groove_form.most = GROOVE_DRAFTS;
}

// the themes a chapter tells
static uint16_t groove_first(uint16_t n) {
  groove_seed(groove_hash(groove_form.seed + 11, n));
  return n > 2 && groove_odds(102) ? (uint16_t)groove_rand(n - 1u) : n;
}

// Theme `n`, or NULL while it is being written. A theme is the one of five that
// is farthest from the one before.
static const GrooveTheme *groove_theme(uint16_t n) {
  for (uint8_t i = 0; i < GROOVE_THEMES; i++)
    if (groove_form.theme[i].n == n + 1 && groove_form.theme[i].tries == 255) return &groove_form.theme[i];
  return NULL;
}
// how many of the loop's bars a theme is laid over
static uint8_t groove_span(uint16_t n) {
  return groove_map.bars >= 4 && (groove_hash(groove_form.seed + 61, n) & 64) ? 4 : groove_map.bars > 1 ? 2 : 1;
}
static void groove_theme_one(GrooveTheme *t, uint16_t n, uint8_t k) {
  groove_seed(groove_hash(groove_form.seed + k * 101u, n + 1u));
  uint8_t span = groove_span(n);
  t->home = (uint8_t)(groove_rand(groove_map.bars / span) * span);
  groove_write(&t->q, t->home, 128, 160);
}
static void groove_theme_step(uint16_t n, uint16_t keep) {  // (`keep`: not that one's slot)
  GrooveTheme *t = NULL;
  for (uint8_t i = 0; i < GROOVE_THEMES && !t; i++)
    if (groove_form.theme[i].n == n + 1) t = &groove_form.theme[i];
  if (!t) {
    uint8_t w = 0;
    uint16_t far = 0;  // the slot that is free, or farthest from what is needed
    for (uint8_t i = 0; i < GROOVE_THEMES; i++) {
      uint16_t x = groove_form.theme[i].n;
      uint16_t d = x == 0 ? 65535 : x == keep + 1 ? 0 : (uint16_t)(x > n ? x - n : n + 1 - x);
      if (d > far) far = d, w = i;
    }
    t = &groove_form.theme[w];
    t->n = n + 1, t->tries = 0, t->far = -1;
  }
  static GrooveTheme x, y;
  groove_theme_one(&x, n, t->tries);
  int16_t far = 0;
  if (n > 0) {
    groove_theme_one(&y, n - 1, 0);
    for (uint8_t p = 0; p < 12; p++) {
      uint8_t a = 0, b = 0;
      for (uint8_t i = 0; i < x.q.n; i++) if (x.q.note[i].at == p) a = x.q.note[i].v;
      for (uint8_t i = 0; i < y.q.n; i++) if (y.q.note[i].at == p) b = y.q.note[i].v;
      far += p < x.q.len && p < y.q.len && a != b ? 10 : 0;
    }
    far = (int16_t)(far * 10 / (x.q.len < y.q.len ? x.q.len : y.q.len) + (x.q.len != y.q.len ? 30 : 0));
  }
  if (far > t->far) t->far = far, t->q = x.q, t->home = x.home;
  if (++t->tries >= (n > 0 ? 5 : 1)) t->tries = 255;
}

// The sections (two phrases each) of a chapter: what each tells, and the energy
// at their edges, 0-256. Returns how many there are.
static uint8_t groove_sections(const GrooveChapter *c, char *tell, uint16_t *arc) {
  uint8_t n = c->size / 2;
  if (n < 1) n = 1;
  uint8_t at[5] = {0}, pts = 1;
  int32_t y[5];
  uint32_t seed = groove_hash(groove_form.seed + 23, c->n);
  for (uint8_t i = 0; i < 2; i++) {
    groove_seed(groove_hash(groove_form.seed + 31, c->n + i));
    y[i ? 4 : 0] = (c->n + i) == 0 ? (int32_t)groove_rand(52) : (int32_t)(13 + groove_rand(115));
  }
  groove_seed(seed);
  int32_t high = 205 + (int32_t)groove_rand(52), other = 128 + (int32_t)groove_rand(77), dip = 38 + (int32_t)groove_rand(77);
  if (n == 8 && groove_odds(102)) {
    bool last = groove_odds(179);
    at[1] = 2, at[2] = 4, at[3] = 6, pts = 4;
    y[1] = last ? other : high, y[2] = dip, y[3] = last ? high : other;
  } else {
    at[1] = n == 8 ? (uint8_t)(3 + groove_rand(4)) : n > 1 ? n - 1 : 1, pts = 2;
    y[1] = high;
  }
  if (at[pts - 1] < n) at[pts] = n, y[pts] = y[4], pts++;
  for (uint8_t i = 0, k = 1; i <= n; i++) {
    while (k + 1 < pts && at[k] < i) k++;
    int32_t w = (i - at[k - 1]) * 256 / (at[k] - at[k - 1]);
    w = w * w / 256 * (768 - 2 * w) / 256;
    // (never so low that a turned knob is not heard)
    arc[i] = (uint16_t)(80 + (y[k - 1] + (y[k] - y[k - 1]) * w / 256) * 176 / 256);
  }
  uint8_t peak = n - 1, second = n > 3 ? 1 + (arc[1] + arc[2] < arc[2] + arc[3]) : 1, run = 0;
  for (uint8_t i = n / 2; i < n; i++) if (arc[i] + arc[i + 1] >= arc[peak] + arc[peak + 1]) peak = i;
  char was = 'A';
  for (uint8_t i = 0; i < n; i++) {
    int32_t x = (int32_t)groove_rand(256);
    char f = i == 0                  ? 'A'
             : i == peak && n > 2    ? 'M'
             : i == n - 1            ? 'A'
             : i == second           ? 'B'
             : i < second            ? 'A'
             : arc[i] > 177 && x < (was == 'M' ? 26 : 90) ? 'M'
             : x < 166 || run > 1    ? (was == 'A' ? 'B' : 'A')
             : was == 'M'            ? 'A'
                                     : was;
    run = f == was ? run + 1 : 1;
    tell[i] = was = f;
  }
  return n;
}

static const GroovePhrase *GrooveForm_phrase(int32_t f) {
  for (uint8_t i = 0; i < 3; i++)
    if (groove_form.phrase[i].at == f && groove_form.writing != i) return &groove_form.phrase[i];
  return NULL;
}

// Work towards phrase `f`, a few ms at a time. True: it is there. `keep`: the
// phrase that is playing.
static bool GrooveForm_step(int32_t f, int32_t keep, const GrooveKnobs *k) {
  if (f < 0) return true;
  if (GrooveForm_phrase(f)) return true;
  GrooveChapter *c = &groove_form.now;
  if (f < groove_form.was.at) c->at = groove_form.was.at = f;  // the bars were counted again
  while (f >= c->at + (groove_form.pace && groove_form.pace < c->size ? groove_form.pace : c->size) &&
         (f - c->at) % 2 == 0) {
    groove_form.was = *c;
    if (groove_form.pace) c->n++;
    c->at += f - c->at < c->size ? f - c->at : c->size;
    if (groove_form.pace) c->size = groove_form.pace;
    if (f - c->at > 64) c->at = f & ~1;  // (far away)
  }
  if (f < c->at) c = &groove_form.was;
  uint16_t a = groove_first(c->n), b = c->n + 1;
  if (!groove_theme(a)) return groove_theme_step(a, b), false;
  if (!groove_theme(b) && f > 1) return groove_theme_step(b, a), false;
  const GrooveTheme *A = groove_theme(a), *B = groove_theme(b);
  GroovePhrase *ph;
  if (groove_form.writing == 255 || groove_form.phrase[groove_form.writing].at != f) {
    uint8_t w = 0;  // a place that holds neither the phrase that plays nor the one before `f`
    while (w < 2 && groove_form.phrase[w].at >= 0 && (groove_form.phrase[w].at == keep || groove_form.phrase[w].at == f - 1)) w++;
    ph = &groove_form.phrase[w];
    groove_form.writing = w, groove_form.draft = 0, groove_form.low = INT32_MAX;
    char tell[8];
    uint16_t arc[9];
    uint8_t n = groove_sections(c, tell, arc), x = (uint8_t)(f - c->at), s = x / 2, times = 0;
    if (s >= n) s = n - 1;
    bool odd = x & 1, back = s == n - 1;
    if (!B) tell[s] = 'A';
    for (uint8_t i = 0; i < s; i++) times += tell[i] == tell[s];
    if (tell[s] == 'M') {
      back = true;
      for (uint8_t i = s + 1; i < n; i++) back &= tell[i] != 'M';
    }
    const GrooveTheme *T = tell[s] == 'B' ? B : A;
    const GroovePhrase *was = NULL;
    for (uint8_t i = 0; i < 3; i++)
      if (i != w && groove_form.phrase[i].at == f - 1 && f > 0) was = &groove_form.phrase[i];
    uint32_t seed = groove_hash(groove_hash(groove_form.seed, c->n + 1u), x + 1u);
    uint16_t mid = (arc[s] + arc[s + 1]) / 2;
    *ph = (GroovePhrase){.at = f, .seed = seed, .e0 = odd ? mid : arc[s], .e1 = odd ? arc[s + 1] : mid,
                         .after = s + 1 < n ? (arc[s + 1] + arc[s + 2]) / 2 : arc[s + 1], .home = T->home,
                         .span = groove_span(T->n - 1u), .theme = tell[s], .end = odd, .breaks = 255,
                         .before = was ? was->course : 255, .was = was ? was->fill : 0};
    ph->q = T->q;
    for (uint8_t i = 0; i < (back ? 0 : times % 3); i++) {
      groove_seed(groove_hash(groove_form.seed + i + 41, T->n));
      groove_grow(&ph->q);
    }
    uint8_t turn = ph->q.turn;
    // its effect phrase
    groove_seed(groove_hash(groove_form.seed + 53, T->n));
    groove_invent(&ph->g, mid, groove_acts(k->slots));
    for (uint8_t i = 0; i < times % 4; i++) groove_develop(&ph->g);
    if (odd && was) {  // the section goes on from where it was
      ph->q = was->q2.turn > turn + 2 ? ph->q : was->q2;
      if (was->g2.turn <= ph->g.turn + 2) ph->g = was->g2;
    }
    if (ph->theme == 'M') {
      ph->other = B->q;
      if (odd) ph->other = A->q, ph->q = B->q;
    }
    if (was) for (uint8_t i = 0; i < 4; i++) ph->said[i] = was->say[i];
    // where its effect phrase is: once in eight bars, more often as BREAK goes up
    groove_seed(groove_hash(seed, 71));
    int32_t depth = k->depth < 0 ? 128 : k->depth, ask = (72 + depth * 3 / 2) * (38 + mid * 205 / 256) / 256;
    uint32_t aside = groove_hash(groove_hash(groove_form.seed, c->n + 1u), (x | 1u) + 500u);
    bool room = ((aside & 255) < 179 || (aside >> 8 & 1)) == odd || groove_odds(2 * depth - 256);
    // (0x3CF: what needs no line of notes: the colours, 7, 8 and 9)
    if ((ph->g.n || (k->slots & 0x3CF)) && room && groove_odds(ask * 4 / 3)) {
      bool pair = groove_odds(mid * 9 / 26 + (ask > 256 ? (ask - 256) / 2 : 0));
      ph->mask = pair ? (groove_rand(2) ? 6 : 5) : groove_odds(154) ? 4 : 2;
      ph->reply = pair ? 4 : 0;
    }
    // and when all has been as expected for a while, one bar that is not
    if (x > 1 && s + 1 < n && groove_odds(80)) ph->breaks = 1 + groove_odds(odd ? 166 : 77);
    return false;
  }
  ph = &groove_form.phrase[groove_form.writing];
  if (groove_form.draft < groove_form.most) groove_try(ph, k, groove_form.draft++, &groove_form.low);
  if (groove_form.draft < groove_form.most) return false;
  groove_form.writing = 255;
  return true;
}

// Bar `b` of the phrases (from the same count) into groove_work; false: its phrase
// is not there yet.
static bool GrooveForm_bar(int32_t b, const GrooveKnobs *k, uint16_t own, int32_t from) {
  const GroovePhrase *ph = GrooveForm_phrase(b >> 2);
  if (!ph) return false;
  groove_start(ph);
  for (uint8_t i = 0; i <= (b & 3); i++) groove_bar(ph, k, ph->draft, i, own, from, i == (b & 3));
  return true;
}

#endif  // GROOVE_COMPOSE_LIB
