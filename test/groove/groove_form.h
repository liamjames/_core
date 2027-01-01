// The chapters of lib/groove.h without the clock, for the model and the tests of
// the plan: every phrase is written in time, and all of them are kept.
#define FORM_PHRASES 128
static GroovePhrase form_all[FORM_PHRASES];
static int form_n;
static unsigned form_seed;
static uint8_t form_pace = 16;
static const GrooveKnobs *form_knobs;
static void form_new(const GrooveKnobs *k) { form_knobs = k; form_n = 0; GrooveForm_start(form_seed, 0, form_pace); }
static void form_start(unsigned seed, uint8_t pace) { form_seed = seed, form_pace = pace; form_n = 0; GrooveForm_start(seed, 0, pace); }
static const GroovePhrase *form_phrase(int f) {
  for (; form_n <= f; form_n++) {
    while (!GrooveForm_step(form_n, form_n - 1, form_knobs)) {}
    form_all[form_n] = *GrooveForm_phrase(form_n);
  }
  return &form_all[f];
}
static void form_bar(int bar, int from) {
  const GroovePhrase *ph = form_phrase(bar >> 2);
  groove_start(ph);
  for (int i = 0; i <= (bar & 3); i++)
    groove_bar(ph, form_knobs, ph->draft, (uint8_t)i, (uint16_t)(bar % groove_map.bars), form_knobs->amen ? -1 : from, i == (bar & 3));
}
