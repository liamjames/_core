// The chapters of lib/groove.h without the clock, for the model and the tests
// of the plan: every theme is written in time.
static GrooveTheme form_all[64];
static unsigned form_seed;
static int form_n;
static const GrooveTheme *form_theme(int n) {
  for (; form_n <= n; form_n++) {
    GrooveTheme *t = &form_all[form_n];
    for (uint8_t s = 0; !GroovePlan_theme(t, form_n ? t - 1 : NULL, form_seed + (unsigned)form_n * 40503u, s); s++) {
    }
    t->id = (uint8_t)form_n;
  }
  return &form_all[n];
}
static void form_start(unsigned seed) { form_seed = seed, form_n = 0;
  for (int i = 0; i < 3; i++) groove_kept[i].key = 0;
}
static GrooveBar form_bar(int bar, uint8_t level) {
  int phrase = bar / 4, c = phrase / 8;
  GrooveChapter ch = {0, 1, 8, (uint8_t)(form_seed + (unsigned)c), c * 8};
  groove_theme[0] = *form_theme(c);
  groove_theme[1] = *form_theme(c + 1);
  return GroovePlan_form(&ch, phrase, (uint8_t)(bar & 3), level);
}
