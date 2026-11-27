/*
 * sound.c - sound effects player, see sound.h. Bank 0 (runs in the VBlank
 * interrupt). Pitches are PSG periods: frequency = 3,579,545 / (32 x period),
 * so a smaller period is a higher note (A4 = 254, C6 = 107).
 */
#include "SMSlib.h"
#include "sound.h"

__sfr __at 0x7F psg_port;

/* One step of an effect. vol: low nibble the starting attenuation (0 loud,
   15 silent), high nibble added each frame (decay). slide: added to the
   period each frame. A step with frames 0 ends the effect. On the noise
   channel the period is the noise control (4 + rate 0..3 = white noise). */
typedef struct {
    uint16_t period;
    int8_t   slide;
    uint8_t  vol;
    uint8_t  frames;
} Step;

#define V(start, decay) ((uint8_t)((start) | ((decay) << 4)))
#define END { 0u, 0, 0u, 0u }

static const Step hit[]      = { { 170u, 8, V(4, 4), 3u }, END };
static const Step brk[]      = { { 5u, 0, V(3, 2), 7u }, END };
static const Step cash[]     = { { 113u, 0, V(2, 0), 3u }, { 85u, 0, V(2, 2), 7u }, END };
/* diamond: a high twinkle, each note fading fast (C7 G7 E7 C8) */
static const Step diamond[]  = { { 53u, 0, V(2, 3), 3u }, { 36u, 0, V(2, 3), 3u },
                                 { 42u, 0, V(2, 3), 3u }, { 27u, 0, V(2, 1), 10u }, END };
/* stage clear: a slower, lower fanfare, ta-ta-taaa (G4 G4 C5 E5 G5) */
static const Step stage[]    = { { 285u, 0, V(2, 0), 6u }, { 285u, 0, V(15, 0), 2u },
                                 { 285u, 0, V(2, 0), 4u }, { 214u, 0, V(2, 0), 6u },
                                 { 170u, 0, V(2, 0), 6u }, { 143u, 0, V(2, 1), 20u }, END };
static const Step buy[]      = { { 214u, -6, V(3, 1), 5u }, END };
static const Step sell[]     = { { 143u, 8, V(3, 1), 6u }, END };
static const Step deny[]     = { { 700u, 0, V(3, 0), 4u }, { 700u, 0, V(15, 0), 2u },
                                 { 700u, 0, V(3, 2), 5u }, END };
static const Step move[]     = { { 143u, 0, V(6, 4), 2u }, END };
static const Step prestige[] = { { 427u, 0, V(1, 0), 3u }, { 339u, 0, V(1, 0), 3u },
                                 { 285u, 0, V(1, 0), 3u }, { 214u, 0, V(1, 0), 3u },
                                 { 170u, 0, V(1, 0), 3u }, { 143u, 0, V(1, 0), 3u },
                                 { 107u, 0, V(1, 1), 15u }, END };

static const Step * const sfx_steps[SFX_COUNT] = {
    hit, brk, cash, diamond, stage, buy, sell, deny, move, prestige
};
/* Channels 0-2 tone, 3 noise. One channel per kind of sound, so a brick
   hit never cuts off a purchase. */
static const uint8_t sfx_chan[SFX_COUNT] = { 0, 3, 1, 1, 2, 2, 2, 2, 2, 2 };
static const uint8_t sfx_prio[SFX_COUNT] = { 1, 1, 2, 3, 3, 2, 2, 2, 1, 4 };

#define CHANNELS 4u

/* One channel's state; one struct (through a pointer) keeps SDCC's code
   small, which matters in bank 0. */
typedef struct {
    const Step *step;       /* next step to load */
    uint16_t period;
    int8_t   slide;
    uint8_t  vol, decay;
    uint8_t  left;          /* frames left in the current step */
    uint8_t  prio;
    uint8_t  latch;         /* channel bits for the PSG latch bytes (c << 5) */
    bool     playing;
} Chan;

volatile bool sound_enabled = true;
uint8_t sound_volume = SOUND_HIGH;
static volatile uint8_t atten;              /* added to every volume: 0, 3, 6 */
static volatile uint8_t req[CHANNELS];      /* posted: effect + 1, or 0 */
static Chan chan[CHANNELS];

static void stop(Chan *ch)
{
    ch->playing = false;
    psg_port = (uint8_t)(0x9Fu | ch->latch);  /* attenuation 15: silent */
}

/* Start posted effects, advance each channel one 60 Hz frame. */
static void sound_step(void)
{
    Chan *ch = chan;
    uint8_t c;

    for (c = 0; c < CHANNELS; c++, ch++) {
        uint8_t r = req[c];

        if (!sound_enabled) {
            req[c] = 0;
            if (ch->playing) stop(ch);
            continue;
        }
        if (r) {
            req[c] = 0;
            r--;
            /* r < SFX_COUNT always holds; checked because a bad index
               would make the player walk through random memory */
            if (r < SFX_COUNT && (!ch->playing || sfx_prio[r] >= ch->prio)) {
                ch->step = sfx_steps[r];
                ch->prio = sfx_prio[r];
                ch->left = 0;
                ch->playing = true;
            }
        }
        if (!ch->playing) continue;

        if (ch->left == 0u) {
            const Step *st = ch->step;
            if (st->frames == 0u) { stop(ch); continue; }
            ch->period = st->period;
            ch->slide = st->slide;
            ch->vol = (uint8_t)(st->vol & 0x0Fu);
            ch->decay = (uint8_t)(st->vol >> 4);
            ch->left = st->frames;
            ch->step = st + 1;
            if (c == 3u) psg_port = (uint8_t)(0xE0u | (ch->period & 0x07u));  /* noise mode */
        } else {
            ch->period = (uint16_t)(ch->period + ch->slide);
            ch->vol = (uint8_t)(ch->vol + ch->decay);
            if (ch->vol > 15u) ch->vol = 15u;
        }
        if (c != 3u) {
            psg_port = (uint8_t)(0x80u | ch->latch | (uint8_t)(ch->period & 0x0Fu));
            psg_port = (uint8_t)((ch->period >> 4) & 0x3Fu);
        }
        {
            uint8_t v = (uint8_t)(ch->vol + atten);
            psg_port = (uint8_t)(0x90u | ch->latch | (v > 15u ? 15u : v));
        }
        ch->left--;
    }
}

/* From the VBlank interrupt. PAL: 6 steps every 5 frames; the catch-up
   step cuts the current note one frame short, unheard, so keep every effect
   step at 2 frames or more (a 1-frame step could be skipped). */
static bool pal_catchup;
volatile uint8_t sound_vblanks;

static void sound_frame(void)
{
    sound_vblanks++;
    static uint8_t div = 0;

    sound_step();
    if (pal_catchup && ++div >= 5u) {
        div = 0;
        sound_step();
    }
}

void sound_init(bool pal)
{
    uint8_t c;

    pal_catchup = pal;

    for (c = 0; c < CHANNELS; c++) {
        chan[c].latch = (uint8_t)(c << 5);
        stop(&chan[c]);
    }
    /* Interrupt code must not use the alternate registers (EXX, EX AF):
       core asm keeps live values there (bignum.c div_loop), and SMSlib's
       handler saves only the main set. Plain SDCC C is fine. */
    SMS_setFrameInterruptHandler(sound_frame);
}

void sound_set_volume(uint8_t level)
{
    if (level >= SOUND_LEVELS) level = SOUND_HIGH;
    sound_volume = level;
    atten = (uint8_t)((SOUND_HIGH - level) * 3u);
}

void sound_play(uint8_t sfx)
{
    uint8_t c = sfx_chan[sfx];

    uint8_t r = req[c];

    /* Two requests for a channel in one frame: keep the more important.
       No critical section (and none wanted: SDCC 4.6.0 miscompiles a
       parameter used inside __critical with --nmos-z80, docs/sdcc-bugs #3,
       which made this store garbage requests). If the VBlank player takes
       the old request between the read and the write, either this one is
       still written, or it's skipped for being less important than the
       effect that just started, which the player would refuse anyway. */
    if (r == 0u || sfx_prio[sfx] >= sfx_prio[r - 1u]) req[c] = (uint8_t)(sfx + 1u);
}
