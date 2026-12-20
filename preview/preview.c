// Draws every screen on this computer with the same code the board uses.
#include "charm_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t now; static uint32_t tick(void) { return now; }
static uint16_t fb[466 * 466], buf[466 * 40];
static uint64_t px; 
static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* p) {
    uint16_t* s = (uint16_t*)p;
    for (int y = a->y1; y <= a->y2; y++) for (int x = a->x1; x <= a->x2; x++) fb[y * 466 + x] = *s++;
    px += lv_area_get_size(a); lv_display_flush_ready(d);
}
static void run(int ms) { for (int i = 0; i < ms; i += 10) { now += 10; lv_timer_handler(); } }
static void shot(const char* n, int ms) {
    run(ms); char f[99]; snprintf(f, 99, "out/%s.ppm", n); FILE* o = fopen(f, "wb"); fprintf(o, "P6 466 466 255\n");
    for (int i = 0; i < 466 * 466; i++) { int x = i % 466 - 233, y = i / 466 - 233; uint16_t c = fb[i]; unsigned char q[3] = {(c >> 11) << 3, (c >> 5 & 63) << 2, (c & 31) << 3};
        if (x * x + y * y > 233 * 233) q[0] = q[1] = q[2] = 60; fwrite(q, 3, 1, o); }
    fclose(o); 
}
static int voice_at(void) { uint32_t a = now % 900; return a < 620 ? 1500 + 3500 * ((now / 130 * 7919) % 10) / 10 : 60; }
static void talk(const char* n, int frames, int gap) {
    for (int f = 0; f < frames; f++) { for (int i = 0; i < gap; i += 10) { charm_mic_level = charm_voice_level = voice_at(); run(10); } char b[40]; snprintf(b, 40, "%s%c", n, 'a' + f); shot(b, 0); }
}
int main(void) {
    lv_init(); lv_tick_set_cb(tick); lv_display_t* d = lv_display_create(466, 466);
    lv_display_set_flush_cb(d, flush); lv_display_set_buffers(d, buf, NULL, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    charm_ui_create(lv_screen_active(), NULL); charm_ui_set_clock("15:58"); charm_ui_set_battery(72, false, true); run(400);
    charm_ui_set_state(CHARM_SLEEP); charm_ui_set_state(CHARM_HOME); run(1000);
    for (int i = 0; i < 11; i++) { charm_ui_set_agent(i, true); char b[20]; snprintf(b, 20, "%d-agent", i + 1); shot(b, 1200); }
    charm_ui_set_agent(8, true); run(1200); charm_ui_set_agent(9, true); shot("12-melting", 90);
    charm_ui_set_agent(0, true); charm_ui_set_state(CHARM_LISTENING); run(800); talk("13-listen", 4, 230);
    charm_ui_set_state(CHARM_THINKING); charm_ui_set_text("What's on my calendar tomorrow?"); run(500); talk("14-think", 4, 400);
    charm_ui_set_state(CHARM_SPEAKING); charm_ui_set_text(""); charm_ui_add_text("You have two meetings tomorrow"); run(600); talk("15-speak", 2, 190);
    charm_ui_set_agent(7, true); charm_ui_add_text("The first one is at nine, so leaving by half past eight is a good idea"); run(600); talk("16-speak", 2, 190);
    charm_ui_set_agent(2, true); charm_ui_set_state(CHARM_SLEEP); shot("17-sleep", 1500); charm_ui_set_state(CHARM_CONNECTING); shot("18-connect", 700);
    charm_ui_set_agent(3, true); charm_ui_set_state(CHARM_MESSAGE); charm_ui_set_title("Wi-Fi setup"); charm_ui_set_text("Hotspot: Xiaozhi-3481\nConfig URL:\nhttp://192.168.4.1"); shot("19-wifi", 1300);
}
