#include "power_fsm.h"
#include "board_config.h"

#define EV(a, v) ((power_event_t){ (a), (uint8_t)(v) })

void power_fsm_init(power_fsm_t *f, uint32_t now_ms, bool key_pressed)
{
    f->state          = PWR_ST_BOOT_HOLD;
    f->key_raw_prev   = key_pressed;
    f->key_stable     = key_pressed;
    f->key_change_ms  = now_ms;
    f->press_start_ms = now_ms;
    f->progress_shown = false;
    f->press_consumed = false;
}

void power_fsm_shutdown_done(power_fsm_t *f)
{
    if (f->state == PWR_ST_SHUTTING_DOWN) f->state = PWR_ST_WAIT_RELEASE;
}

/* Debounce: ham seviye DEBOUNCE_MS sabit kalırsa stabil sayılır. */
static void debounce(power_fsm_t *f, uint32_t now, bool raw, bool *pressed_edge, bool *released_edge)
{
    *pressed_edge = *released_edge = false;
    if (raw != f->key_raw_prev) { f->key_raw_prev = raw; f->key_change_ms = now; }
    if (raw != f->key_stable && (now - f->key_change_ms) >= BOARD_PWR_DEBOUNCE_MS) {
        f->key_stable = raw;
        if (raw) { *pressed_edge = true; f->press_start_ms = now; f->press_consumed = false; }
        else     { *released_edge = true; }
    }
}

power_event_t power_fsm_tick(power_fsm_t *f, uint32_t now, bool raw)
{
    bool pe, re;

    switch (f->state) {

    case PWR_ST_BOOT_HOLD:
        /* Açılış basışı init()'te başladı; debounce yok sayılır, ham seviye izlenir. */
        if (!raw) {
            f->state = PWR_ST_OFF_PENDING;
            return EV(PWR_ACT_ABORT_BOOT, 0);              /* erken bırakıldı */
        }
        if ((now - f->press_start_ms) >= BOARD_PWR_BOOT_HOLD_MS) {
            f->state = PWR_ST_ON_SCREEN_ON;
            f->key_stable = true; f->key_raw_prev = true; f->key_change_ms = now;
            f->press_consumed = true;      /* bu basış açma içindi; bırakınca ekran oynamaz */
            return EV(PWR_ACT_LATCH_ON, 0);
        }
        return EV(PWR_ACT_NONE, 0);

    case PWR_ST_ON_SCREEN_ON:
    case PWR_ST_ON_SCREEN_OFF:
        debounce(f, now, raw, &pe, &re);
        if (f->key_stable && !f->press_consumed) {
            uint32_t held = now - f->press_start_ms;
            if (held >= BOARD_PWR_OFF_HOLD_MS) {
                f->press_consumed = true;
                f->progress_shown = false;
                f->state = PWR_ST_SHUTTING_DOWN;
                return EV(PWR_ACT_BEGIN_SHUTDOWN, 0);
            }
            /* Ekran kapalıyken uzun basış kapatma için ekranı uyandırıp ilerlemeyi göstermeli */
            if (held >= BOARD_PWR_OFF_PROGRESS_FROM_MS) {
                uint32_t span = BOARD_PWR_OFF_HOLD_MS - BOARD_PWR_OFF_PROGRESS_FROM_MS;
                uint8_t pct = (uint8_t)(((held - BOARD_PWR_OFF_PROGRESS_FROM_MS) * 100u) / span);
                f->progress_shown = true;
                return EV(PWR_ACT_SHOW_OFF_PROGRESS, pct > 99 ? 99 : pct);
            }
        }
        if (re) {
            bool had_progress = f->progress_shown;
            f->progress_shown = false;
            if (f->press_consumed) return EV(PWR_ACT_NONE, 0);       /* açılış/uzun basış artığı */
            if (had_progress) return EV(PWR_ACT_HIDE_OFF_PROGRESS, 0); /* kapatma iptal, kısa basış sayılmaz */
            if (f->state == PWR_ST_ON_SCREEN_OFF) { f->state = PWR_ST_ON_SCREEN_ON;  return EV(PWR_ACT_SCREEN_ON, 0); }
            else                                  { f->state = PWR_ST_ON_SCREEN_OFF; return EV(PWR_ACT_SCREEN_OFF, 0); }
        }
        return EV(PWR_ACT_NONE, 0);

    case PWR_ST_SHUTTING_DOWN:
        return EV(PWR_ACT_NONE, 0);                 /* shutdown_done() bekleniyor */

    case PWR_ST_WAIT_RELEASE:
        debounce(f, now, raw, &pe, &re);
        if (!f->key_stable) {
            f->state = PWR_ST_OFF_PENDING;
            return EV(PWR_ACT_CUT_POWER, 0);        /* tuş bırakıldı: artık kes */
        }
        return EV(PWR_ACT_NONE, 0);

    case PWR_ST_OFF_PENDING:
    default:
        return EV(PWR_ACT_NONE, 0);
    }
}
