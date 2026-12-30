#include <stdio.h>
#include <string.h>
#include "power_fsm.h"
#include "board_config.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); fails++; } } while (0)

/* tuşu [from,to) ms aralığında basılı tutarak simüle et; görülen eylemleri say */
typedef struct { int latch, abort_, son, soff, prog, hide, begin, cut; } seen_t;
static void feed(power_fsm_t *f, seen_t *s, uint32_t from, uint32_t to, bool pressed)
{
    for (uint32_t t = from; t < to; t += 10) {
        power_event_t e = power_fsm_tick(f, t, pressed);
        switch (e.action) {
        case PWR_ACT_LATCH_ON: s->latch++; break;
        case PWR_ACT_ABORT_BOOT: s->abort_++; break;
        case PWR_ACT_SCREEN_ON: s->son++; break;
        case PWR_ACT_SCREEN_OFF: s->soff++; break;
        case PWR_ACT_SHOW_OFF_PROGRESS: s->prog++; break;
        case PWR_ACT_HIDE_OFF_PROGRESS: s->hide++; break;
        case PWR_ACT_BEGIN_SHUTDOWN: s->begin++; break;
        case PWR_ACT_CUT_POWER: s->cut++; break;
        default: break;
        }
    }
}

int main(void)
{
    power_fsm_t f; seen_t s;

    /* 1) Açılış: 1.5 sn basıp bırak -> latch YOK, abort */
    memset(&s, 0, sizeof s); power_fsm_init(&f, 0, true);
    feed(&f, &s, 10, 1500, true); feed(&f, &s, 1500, 1700, false);
    CHECK(s.latch == 0 && s.abort_ == 1, "erken bırakma açmamalı");

    /* 2) Açılış: 2 sn basılı -> latch, bırakınca ekran OYNAMAZ */
    memset(&s, 0, sizeof s); power_fsm_init(&f, 0, true);
    feed(&f, &s, 10, 2100, true); feed(&f, &s, 2100, 2400, false);
    CHECK(s.latch == 1 && f.state == PWR_ST_ON_SCREEN_ON, "2sn basış açmalı");
    CHECK(s.soff == 0 && s.son == 0, "açılış basışı ekranı kapatmamalı");

    /* 3) Açıkken kısa basış -> ekran kapanır; tekrar kısa -> açılır; ASLA kapatma */
    memset(&s, 0, sizeof s);
    feed(&f, &s, 3000, 3200, true); feed(&f, &s, 3200, 3500, false);
    CHECK(s.soff == 1 && f.state == PWR_ST_ON_SCREEN_OFF, "kısa basış ekranı karartmalı");
    feed(&f, &s, 4000, 4200, true); feed(&f, &s, 4200, 4500, false);
    CHECK(s.son == 1 && f.state == PWR_ST_ON_SCREEN_ON, "kısa basış ekranı açmalı");
    CHECK(s.begin == 0 && s.cut == 0, "kısa basış kapatmamalı");

    /* 4) Titreşim (bounce) < 30 ms yok sayılır */
    memset(&s, 0, sizeof s);
    feed(&f, &s, 5000, 5020, true); feed(&f, &s, 5020, 5200, false);
    CHECK(s.soff == 0 && s.son == 0, "debounce");

    /* 5) Kapatma ortasında bırak -> iptal, ekran durumu değişmez */
    memset(&s, 0, sizeof s);
    feed(&f, &s, 6000, 7500, true); feed(&f, &s, 7500, 7700, false);
    CHECK(s.prog > 0 && s.hide == 1 && s.begin == 0, "yarım uzun basış iptal");
    CHECK(f.state == PWR_ST_ON_SCREEN_ON, "yarım basış durumu bozmamalı");

    /* 6) Tam uzun basış -> kapanış; shutdown_done sonrası tuş basılıyken KESME YOK */
    memset(&s, 0, sizeof s);
    feed(&f, &s, 8000, 10800, true);
    CHECK(s.begin == 1 && f.state == PWR_ST_SHUTTING_DOWN, "2.5sn basış kapatmayı başlatmalı");
    power_fsm_shutdown_done(&f);
    feed(&f, &s, 10800, 12000, true);
    CHECK(s.cut == 0, "tuş basılıyken güç kesilmemeli (yeniden açılma önleme)");
    feed(&f, &s, 12000, 12200, false);
    CHECK(s.cut == 1 && f.state == PWR_ST_OFF_PENDING, "bırakılınca kesmeli");

    /* 7) Ekran kapalıyken uzun basış da kapatır */
    memset(&s, 0, sizeof s); power_fsm_init(&f, 0, true);
    feed(&f, &s, 10, 2100, true); feed(&f, &s, 2100, 2400, false);
    feed(&f, &s, 3000, 3200, true); feed(&f, &s, 3200, 3400, false);  /* ekran kapalı */
    feed(&f, &s, 4000, 6800, true);
    CHECK(s.begin == 1, "ekran kapalıyken uzun basış kapatmalı");

    printf(fails ? "FAILED (%d)\n" : "ALL POWER_FSM TESTS PASSED\n", fails);
    return fails != 0;
}
