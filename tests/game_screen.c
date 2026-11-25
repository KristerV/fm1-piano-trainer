/* SPDX-License-Identifier: GPL-3.0-only */
/* The beat game's screens on the host (firmware/src/game_draw.c): each state drawn into a 240 x 240 frame, written
 * as PPM files into the folder argv[1] (screen_*.ppm). */
#include "game_test_base.h"
static uint16_t fb[240 * 240];
static void lcd_sync(void) {}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u) {
                uint16_t c = px[j * w + i];
                fb[(y + j) * 240u + x + i] = (uint16_t)((c >> 8) | (c << 8));   /* (the canvas holds them swapped) */
            }
}
#include "../firmware/src/gfx.c"
#include "../firmware/src/game_draw.c"
static void shot(const char *dir, const char *name)
{
    char p[512];
    FILE *f;
    uint32_t i;
    gm_force = 1;
    game_draw();
    snprintf(p, sizeof p, "%s/screen_%s.ppm", dir, name);
    f = fopen(p, "wb");
    if (!f)
        return;
    fprintf(f, "P6 240 240 255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = fb[i];
        uint8_t rgb[3] = {(uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63u) << 2), (uint8_t)((c & 31u) << 3)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    fm1_ms = 1000;
    host_init();
    palette_set(0);
    gm_mode = GM_DUO; gm_state = GS_LEAD; gm_inst = 0; gm_lead = 0; gm_beatno = 0;
    shot(dir, "1_p1_plays_drums");
    gm_state = GS_COPY; gm_beatno = 2; gm_fb = GF_LOOP; gm_fb_n++;
    shot(dir, "2_p2_copies_drums");
    gm_state = GS_LEAD; gm_inst = 1; gm_lead = 1; gm_have = 1; gm_fb = GF_YES; gm_fb_n++; gm_beatno = 1;
    shot(dir, "3_p2_plays_bass");
    gm_state = GS_COPY; gm_inst = 3; gm_lead = 1; gm_have = 7; gm_fb = GF_AGAIN; gm_fb_n++; gm_beatno = 3; gm_oct = 1;
    shot(dir, "4_p1_copies_voice");
    gm_fb_on = 0; gm_loopbars = 2; gm_loopbar = 1;
    shot(dir, "5_two_bar_loop");
    gm_state = GS_WIN; gm_have = 15; gm_fb = GF_WIN; gm_oct = 0;
    shot(dir, "6_win");
    gm_mode = GM_SOLO; gm_beat = 7; song.g[G_BPM] = 96; gm_fb = GF_YES; gm_fb_n++; gm_loopbars = 1;
    shot(dir, "7_solo");
    printf("game_screen: ok\n");
    return 0;
}
