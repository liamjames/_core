// AMEN and BREAK by the phrase (Ectocore fork, 0.31.0, a test): the main
// loop's part. See lib/groove_plan.h and lib/groove.h. Included by
// break_knob.h, whose effects it switches.
//
// The jumps are the timer's; the effects that are switched on and off over a
// fill, a held note or a stop are switched here.

#ifndef GROOVE_FX_LIB
#define GROOVE_FX_LIB 1
#ifdef INCLUDE_ECTOCORE

static void groove_tone(uint8_t slot, uint8_t steps) {
  if (groove.tone != 255) {
    break_fx_beat_activated[groove.tone] = 0;
    break_fx_toggle(groove.tone, false);
    // the filter opens on the one, not over a slice
    if (groove.tone == 3)
      break_sweep_request((int16_t)global_filter_index, 2, -1, true);
  }
  groove.tone = slot;
  if (slot == 255) return;
  break_fx_len = steps < 1 ? 1 : steps;
  if (slot == 3) break_mod_force = BREAK_MOD_UP;  // closes over the fill
  break_fx_toggle(slot, true);
  break_fx_len = 0;
  break_mod_force = 255;
}

static void groove_hold(uint8_t slot, int32_t end, int32_t ticks) {
  if (groove.hold == 4) {
    if (sf->fx_active[FX_TIMESTRETCH] || break_stretch_slices > 0)
      break_fx_toggle(4, false);
    break_fx_beat_activated[4] = 0;
    groove.stretch_to = -1;
  } else if (groove.hold == 15) {
    if (groove.stop_to >= 0) groove_tape_off();
  }
  groove.hold = slot;
  if (slot == 4) {
    break_fx_len = 1;
    break_mod_force = BREAK_MOD_HOLD;
    break_fx_toggle(4, true);
    break_fx_len = 0;
    break_mod_force = 255;
    // Groove_tick ends it, not break_stretch_tick
    break_stretch_end = INT64_MAX;
    groove.stretch_to = end;
  } else if (slot == 15) {
    float s = (float)ticks * 60.0f / (192.0f * (float)sf->bpm_tempo);
    sf->fx_param[FX_TAPE_STOP][0] = break_tape_param(s);
    sf->fx_active[FX_TAPE_STOP] = true;
    update_fx(FX_TAPE_STOP);
    groove.stop_to = end;
  }
}

// Main loop. True: AMEN and BREAK go by the phrase now. `depth`: BREAK's
// intensity, -1 when it is off.
static bool groove_service(int32_t depth) {
  bool ready = (amen_turing_level > 0 || depth >= 0) && Groove_ready();
  int32_t t;
  if (!ready || !groove_now(&t)) {
    if (groove_on) {
      groove_on = false;
      groove_tone(255, 0);
      groove_hold(255, 0, 0);
    }
    return false;
  }
  uint16_t slots = 0;
  for (uint8_t i = 0; i < 16; i++)
    if (grimoire_rune_effect[grimoire_rune][i]) slots |= 1u << i;
  bool here = groove_same_sample();
  // (also while another loop answers: the bar it comes back to has to be there)
  if (here || (groove_on && groove.mapped && groove_away()))
    Groove_plan_ahead(t, depth, slots);
  if (!groove_on) {
    // the old BREAK's effects end, and the pattern is joined on the next 1/16
    break_fx_clear_queued_effects();
    if (break_rhythm.state != BREAK_RHYTHM_IDLE || retrig_x.on) return true;
    int32_t loop = groove_map.len * GROOVE_16TH;
    int32_t st = groove_map.st;
    int32_t s = (int32_t)(((int64_t)(beat_current > 0 ? beat_current : 0) * st -
                           t / st * st) % loop);
    groove.shift = s < 0 ? s + loop : s;
    groove.shift_at = t;
    groove.done = t;
    groove.dirty = true;
    groove.last_t = -1;
    groove_on = true;
    return true;
  }
  // what is switched on at this tick. 0.34.1 (BS-35): the hits of the next
  // `lead` ticks are on their way already (a jump is published that early), so
  // the colour effects go by the place that is being rendered, over the barline
  // too. On the tick itself they missed the first hit of a fill, and were still
  // on in the first 30 ms of the next one.
  const int32_t lead = groove_lead();
  int32_t bar = break_bar_ticks(), in = t % bar;
  int32_t soon = (t + lead) % bar;
  uint8_t tone = 255, hold = 255;
  int32_t tone_from = 0, tone_to = 0, from = 0, to = 0;
  GroovePlan *pl = here ? groove_plan(t / bar) : NULL;
  GroovePlan *next = here ? groove_plan((t + lead) / bar) : NULL;
  for (uint8_t i = 0; next != NULL && i < GROOVE_FX; i++) {
    const GrooveFx *f = &next->fx[i];
    if (f->slot == 255 || f->slot == 8 || f->slot == 4 || f->slot == 15 ||
        soon < f->from || soon >= f->to)
      continue;
    tone = f->slot;
    tone_from = f->from;
    tone_to = f->to;
  }
  bool free = !groove_away() && slice_tunnel_state == SLICE_TUNNEL_IDLE;
  for (uint8_t i = 0; pl != NULL && i < GROOVE_FX; i++) {
    const GrooveFx *f = &pl->fx[i];
    if (f->slot == 255) continue;
    if (f->slot == 8) {
      // asked for in the 1/4 before it starts; Groove_tick goes and comes back
      // (0.34.0: early enough for a whole first hit)
      if (free && groove.visit_to < 0 && in < f->from - lead &&
          in >= f->from - 192) {
        groove.visit_from = t - in + f->from;
        groove.visit_to = t - in + f->to;
      }
      continue;
    }
    // held notes start with their hit and stops let go a block early
    int32_t end = f->to;
    if (f->slot != 4 && f->slot != 15) continue;
    if (f->slot == 15) end -= lead;
    if (in < f->from || in >= end) continue;
    hold = f->slot;
    from = f->from;
    to = f->to;
  }
  if (retrig_beat_num > 0 || planned_retrig_beat_num > 0 || groove_away())
    hold = 255;
  if (tone != groove.tone) {
    groove_tone(tone, (uint8_t)((tone_to - tone_from) / 96));
    groove.tone_step = soon / 96;
  } else if (tone != 255 && soon / 96 != groove.tone_step) {
    // the setting moves on every 1/8
    groove.tone_step = soon / 96;
    if (break_fx_beat_activated[tone] > 1) {
      break_fx_beat_activated[tone]--;
      break_fx_modulate(tone);
    }
  }
  if (hold == groove.hold && (hold == 4 || hold == 15)) {
    // (the timer has let it go already, or will)
  } else if (hold != groove.hold) {
    // too late to begin: leave it out
    if (hold != 255 && in - from > GROOVE_16TH / 2) hold = 255;
    if (hold != groove.hold) groove_hold(hold, t - in + to, to - in);
  }
  return true;
}

#endif  // INCLUDE_ECTOCORE
#endif  // GROOVE_FX_LIB
