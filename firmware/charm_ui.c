#include "charm_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "charm_face.h"

LV_FONT_DECLARE(charm_font_22);
LV_FONT_DECLARE(charm_font_28);
LV_FONT_DECLARE(charm_font_34);

#define SIZE 466
#define MID (SIZE / 2)
#define FRAME_MS 30  // about 25 frames a second on the board
#define RINGS 2
#define FACE_HOME_Y 190

typedef struct {
    const char* name;
    uint32_t color;
    face_shape_t shape;
} agent_t;

// The first one is the main agent. Names must match OpenBot's.
static const agent_t AGENTS[] = {
    {"Ace", 0xFFFFFF, FACE_CIRCLE},
    {"Book Keeper", 0xF5A93B, FACE_SQUARE},
    {"Researcher", 0x3F87F7, FACE_CLOUD},
    {"Emailer", 0xEC4149, FACE_PENTAGON},
    {"School", 0xFFD43B, FACE_TRIANGLE},
    {"Job Applier", 0x9A6BF5, FACE_HEXAGON},
    {"Personal Accountant", 0x5AC97D, FACE_PILL},
    {"CV’er", 0xF46BA9, FACE_FLOWER},
    {"Mika", 0xF1732E, FACE_CLOVER},
    {"Health Coach", 0x2CC5C0, FACE_DROP},
    {"A", 0x8F96A3, FACE_DIAMOND},
};
#define AGENT_COUNT ((int)(sizeof(AGENTS) / sizeof(AGENTS[0])))

static charm_callbacks_t cb;
static charm_state_t state = CHARM_HOME;
static int agent;
static bool sad, has_battery;
static float slide;
static uint32_t state_since, next_blink = 2500, blink_start, frame_count;

static lv_obj_t *root, *face;
static lv_obj_t* ring[RINGS];
static lv_obj_t *clock_label, *name_label, *hint_label, *top_label, *text_box, *text_label;
static lv_obj_t *battery, *battery_fill, *battery_tip, *dots[AGENT_COUNT], *stop_button, *think[3];

volatile int charm_mic_level, charm_voice_level;  // written by the audio tasks, 0 to 32767

static uint8_t* mask;
static lv_image_dsc_t mask_image;
static lv_area_t drawn;

// Everything that moves does so on a spring, which gives it a little bounce.
typedef struct { float at, speed; } spring_t;
static struct { spring_t y, scale, wide, tall, rotate, look_x, look_y, eye_open, eye_wide; } now_at;
static float loudness, loudest = 1500, kick;

static float spring(spring_t* s, float goal, float pull, float damp) {
    s->speed = (s->speed + (goal - s->at) * pull) * damp;
    s->at += s->speed;
    if (fabsf(goal - s->at) < 0.002f && fabsf(s->speed) < 0.002f) s->at = goal, s->speed = 0;
    return s->at;
}

// 0 to 1, follows speech quickly upwards and slowly downwards, adapts to loud or quiet voices.
static float hear(int raw) {
    loudest = LV_MAX(LV_MAX(loudest * 0.995f, 900.0f), (float)raw);
    float v = LV_CLAMP(0.0f, (raw - 160) / (loudest * 0.8f), 1.0f);
    loudness += (v - loudness) * (v > loudness ? 0.7f : 0.25f);
    return loudness;
}

static float swing(uint32_t t, uint32_t period) { return sinf((float)(t % period) / period * 6.2831853f); }

static lv_obj_t* shape(lv_obj_t* parent, lv_color_t color, int radius) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

static lv_obj_t* label(const lv_font_t* font, uint32_t color, int width, int y) {
    lv_obj_t* o = lv_label_create(root);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(o, LV_LABEL_LONG_DOT);
    lv_obj_set_size(o, width, lv_font_get_line_height(font));
    lv_obj_set_pos(o, MID - width / 2, y);
    lv_label_set_text(o, "");
    return o;
}

static void show(lv_obj_t* o, bool visible) {
    if (visible == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
        if (visible) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void place(lv_obj_t* o, int cx, int cy, int w, int h) {
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, cx - w / 2, cy - h / 2);
}

static void frame(lv_timer_t* timer) {
    uint32_t now = lv_tick_get(), t = now - state_since;
    frame_count++;
    // Resting states move slowly, so draw them less often and save battery.
    if ((state == CHARM_HOME || state == CHARM_MESSAGE) && frame_count % 2) return;
    if (state == CHARM_SLEEP && frame_count % 5) return;

    float y = FACE_HOME_Y, scale = 1, wide = 1, tall = 1, turn = 0, lx = 0, ly = -8, open = 1, eye_wide = 1, wobble = 0;
    float voice = hear(state == CHARM_LISTENING ? charm_mic_level : state == CHARM_SPEAKING ? charm_voice_level : 0);
    switch (state) {
        case CHARM_HOME: {
            // Looks around, tilts its head, and now and then gives a small hop.
            static const signed char looks[][3] = {{0, -8, 0}, {26, -20, 9}, {26, -20, 9}, {0, -8, 0}, {-28, -4, -7},
                                                   {0, -8, 0}, {0, 8, 0}, {-20, -24, -10}, {0, -8, 0}, {0, -8, 0}};
            const signed char* l = looks[now / 1300 % 10];
            lx = l[0], ly = l[1], turn = l[2] * 0.0175f;
            uint32_t hop = now % 13000;
            if (hop < 160) tall = 0.84f, wide = 1.12f;
            else if (hop < 420) y -= 22, tall = 1.1f, wide = 0.94f;
            tall += 0.012f * swing(now, 3600);
            break;
        }
        case CHARM_SLEEP:
            open = 0.06f, ly = 8, eye_wide = 1.15f;
            tall = 0.95f + 0.025f * swing(now, 4800);
            wide = 1.03f - 0.02f * swing(now, 4800);
            y += 6;
            break;
        case CHARM_CONNECTING:
            y = 160, scale = 0.84f;
            turn = 0.22f * swing(t, 1100);
            lx = 22 * swing(t, 1100);
            break;
        case CHARM_LISTENING:
            // Wide eyes, leaning in, swelling with your voice.
            scale = 1.0f + 0.13f * voice;
            turn = 0.10f * swing(t, 2600);
            lx = 9 * swing(t, 2600), ly = -12 - 6 * voice;
            open = 1.14f + 0.12f * voice, eye_wide = 1.08f;
            wobble = 0.014f * voice;
            break;
        case CHARM_THINKING:
            // Eyes travel in a circle while it rocks.
            y = 160, scale = 0.84f;
            lx = 24 * swing(t, 1900), ly = -10 + 17 * swing(t + 475, 1900);
            turn = 0.14f * swing(t + 300, 1900);
            open = 0.9f;
            break;
        case CHARM_SPEAKING:
            // Bounces and stretches with its own voice.
            scale = 0.74f;
            y = 112 - 13 * voice;
            tall = 0.95f + 0.24f * voice, wide = 1.04f - 0.11f * voice;
            turn = 0.13f * swing(t, 1500) * (0.35f + voice);
            lx = 10 * swing(t, 3100), ly = -6 - 8 * voice;
            open = 1.0f - 0.32f * voice, eye_wide = 1 + 0.14f * voice;
            wobble = 0.014f * voice;
            break;
        case CHARM_MESSAGE:
            y = 84, scale = 0.5f, ly = 10;
            if (sad) ly = 18, open = 0.55f, turn = -0.12f, tall = 0.93f;
            break;
    }
    if (kick != 0) tall -= 0.22f, wide += 0.16f, kick = LV_MAX(0, kick - 1);  // pressed

    // Blink, sometimes twice.
    if (state != CHARM_SLEEP) {
        if (now > next_blink) {
            blink_start = now;
            next_blink = now + (lv_rand(0, 3) ? lv_rand(2200, 5200) : 260);
        }
        if (now - blink_start < 110) open = 0.07f;
    }

    bool fast = state == CHARM_SPEAKING || state == CHARM_LISTENING;
    float pull = fast ? 0.42f : 0.22f, damp = fast ? 0.60f : 0.68f;
    face_pose_t p = {
        .scale = spring(&now_at.scale, scale, pull, damp),
        .wide = spring(&now_at.wide, wide, pull, damp),
        .tall = spring(&now_at.tall, tall, pull, damp),
        .rotate = spring(&now_at.rotate, turn, 0.2f, 0.7f),
        .look_x = spring(&now_at.look_x, lx, 0.34f, 0.58f),
        .look_y = spring(&now_at.look_y, ly, 0.34f, 0.58f),
        .eye_open = LV_CLAMP(0.05f, spring(&now_at.eye_open, open, 0.7f, 0.62f), 1.3f),
        .eye_wide = spring(&now_at.eye_wide, eye_wide, 0.4f, 0.6f),
        .wobble = wobble,
        .phase = now % 6283 * 0.006f,
    };
    float at_y = spring(&now_at.y, y, pull, damp);
    static float slide_at;
    slide_at = slide;
    slide = fabsf(slide) < 1 ? 0 : slide * 0.66f;
    p.x = slide_at;

    // The mask moves in whole pixels with the object; the rest goes into the drawing.
    int top = (int)floorf(at_y) - FACE_SIZE / 2;
    p.y = at_y - floorf(at_y);
    bool moved = top != lv_obj_get_style_y(face, 0);
    if (moved) lv_obj_set_y(face, top);

    static face_pose_t last;
    bool morphing = face_morph();
    if (morphing || memcmp(&last, &p, offsetof(face_pose_t, wobble)) || memcmp(&last.look_x, &p.look_x, 4 * sizeof(float)) ||
        wobble > 0 || last.wobble > 0) {
        last = p;
        lv_area_t next;
        face_draw(&p, mask, &next);
        lv_area_t dirty = {LV_MIN(next.x1, drawn.x1), LV_MIN(next.y1, drawn.y1), LV_MAX(next.x2, drawn.x2), LV_MAX(next.y2, drawn.y2)};
        drawn = next;
        lv_area_t box;
        lv_obj_get_coords(face, &box);
        lv_area_move(&dirty, box.x1, box.y1);
        lv_obj_invalidate_area(face, &dirty);
    }

    // Rings run outwards while it listens, brighter when you are louder.
    for (int i = 0; i < RINGS; i++) {
        bool on = state == CHARM_LISTENING;
        show(ring[i], on);
        if (on && frame_count % 2 == 0) {
            uint32_t step = (t + i * 1000) % 2000;
            int d = 214 + step * 96 / 2000;
            place(ring[i], MID, FACE_HOME_Y, d, d);
            lv_obj_set_style_border_opa(ring[i], (lv_opa_t)((70 + 185 * voice) * (2000 - step) / 2000), 0);
        }
    }
    for (int i = 0; i < 3; i++) {
        bool on = state == CHARM_THINKING || state == CHARM_CONNECTING;
        show(think[i], on);
        if (on) lv_obj_set_y(think[i], 259 - (int)(9 * LV_MAX(0.0f, swing(t + 1200 - i * 170, 1200))));
    }
}

static void paint_agent(void) {
    const agent_t* a = &AGENTS[agent];
    lv_color_t color = lv_color_hex(a->color);
    lv_obj_set_style_image_recolor(face, color, 0);
    face_set_shape(a->shape, false);
    for (int i = 0; i < RINGS; i++) lv_obj_set_style_border_color(ring[i], color, 0);
    for (int i = 0; i < 3; i++) lv_obj_set_style_bg_color(think[i], color, 0);
    lv_label_set_text(name_label, a->name);
    lv_label_set_text(top_label, a->name);
    for (int i = 0; i < AGENT_COUNT; i++) {
        lv_obj_set_style_bg_color(dots[i], i == agent ? color : lv_color_hex(0x3A3D45), 0);
    }
}

static void refresh(void) {
    bool home = state == CHARM_HOME || state == CHARM_SLEEP;
    bool talk = state == CHARM_LISTENING || state == CHARM_THINKING || state == CHARM_SPEAKING || state == CHARM_CONNECTING;
    show(clock_label, home);
    show(battery, home && has_battery);
    show(battery_tip, home && has_battery);
    show(name_label, home);
    show(hint_label, home || state == CHARM_LISTENING || state == CHARM_CONNECTING || state == CHARM_MESSAGE);
    show(top_label, talk && state != CHARM_SPEAKING);
    show(stop_button, talk);
    show(text_box, state == CHARM_THINKING || state == CHARM_SPEAKING || state == CHARM_MESSAGE);
    for (int i = 0; i < AGENT_COUNT; i++) show(dots[i], state == CHARM_HOME);

    if (state == CHARM_THINKING) {
        lv_obj_set_pos(text_box, MID - 175, 290);
        lv_obj_set_size(text_box, 350, 2 * lv_font_get_line_height(&charm_font_22) + 3);
    } else {
        lv_obj_set_pos(text_box, MID - 180, state == CHARM_MESSAGE ? 188 : 206);
        lv_obj_set_size(text_box, 360, state == CHARM_MESSAGE ? 220 : 4 * (lv_font_get_line_height(&charm_font_28) + 3));
    }
    // A long question is cut with dots; an answer scrolls.
    lv_label_set_long_mode(text_label, state == CHARM_THINKING ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
    lv_obj_set_size(text_label, lv_obj_get_style_width(text_box, 0),
                    state == CHARM_THINKING ? lv_obj_get_style_height(text_box, 0) : LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(text_label, state == CHARM_THINKING ? &charm_font_22 : &charm_font_28, 0);
    lv_obj_set_style_text_color(text_label, lv_color_hex(state == CHARM_THINKING ? 0xA9AEBA : 0xFFFFFF), 0);
    if (state == CHARM_HOME) lv_label_set_text(hint_label, agent == 0 ? "Tap or say “Hi Ace”" : "Tap to talk");
    if (state == CHARM_SLEEP) lv_label_set_text(hint_label, "");
    if (state == CHARM_LISTENING) lv_label_set_text(hint_label, "Listening");
    if (state == CHARM_CONNECTING) lv_label_set_text(hint_label, "Connecting");
    lv_obj_set_y(hint_label, state == CHARM_MESSAGE ? 146 : state == CHARM_CONNECTING ? 296 : state == CHARM_LISTENING ? 352 : 362);
    lv_obj_set_style_text_color(hint_label, lv_color_hex(state == CHARM_LISTENING ? 0xFFFFFF : 0x8E939F), 0);
}

// Keep the newest lines in view when the answer is longer than the screen.
static void fit_text(bool animate) {
    lv_obj_update_layout(text_box);
    int text_h = lv_obj_get_height(text_label), box_h = lv_obj_get_height(text_box);
    int y = text_h > box_h ? box_h - text_h : state == CHARM_SPEAKING ? LV_MIN((box_h - text_h) / 2, 20) : 0;
    // Show whole lines only.
    int line = lv_font_get_line_height(lv_obj_get_style_text_font(text_label, 0)) + lv_obj_get_style_text_line_space(text_label, 0);
    if (y < 0) y = -((-y + line - 1) / line * line);
    lv_anim_delete(text_label, NULL);
    if (animate && y < lv_obj_get_y_aligned(text_label)) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, text_label);
        lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
        lv_anim_set_values(&a, lv_obj_get_y_aligned(text_label), y);
        lv_anim_set_duration(&a, 250);
        lv_anim_start(&a);
    } else {
        lv_obj_set_y(text_label, y);
    }
}

static void on_press(lv_event_t* e) {
    if (lv_event_get_code(e) == LV_EVENT_SHORT_CLICKED) {
        kick = 3;
        if (cb.on_tap) cb.on_tap();
        return;
    }
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) return;
    lv_indev_wait_release(lv_indev_active());  // a swipe is not a tap
    if (state != CHARM_HOME && state != CHARM_SLEEP && state != CHARM_LISTENING) return;
    int next = (agent + (dir == LV_DIR_LEFT ? 1 : AGENT_COUNT - 1)) % AGENT_COUNT;
    charm_ui_set_agent(next, true);
    slide = dir == LV_DIR_LEFT ? 34 : -34;
    now_at.rotate.speed = dir == LV_DIR_LEFT ? -0.22f : 0.22f;  // rolls along with the finger
    if (cb.on_agent) cb.on_agent(next);
}

void charm_ui_create(lv_obj_t* screen, const charm_callbacks_t* callbacks) {
    if (callbacks) cb = *callbacks;
    root = shape(screen, lv_color_black(), 0);
    lv_obj_set_size(root, SIZE, SIZE);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(root, on_press, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(root, on_press, LV_EVENT_GESTURE, NULL);

    for (int i = 0; i < RINGS; i++) {
        ring[i] = shape(root, lv_color_black(), LV_RADIUS_CIRCLE);
        lv_obj_set_style_bg_opa(ring[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring[i], 3, 0);
    }
    mask = lv_malloc(FACE_SIZE * FACE_SIZE);
    LV_ASSERT_MALLOC(mask);
    memset(mask, 0, FACE_SIZE * FACE_SIZE);
    mask_image = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = FACE_SIZE, .h = FACE_SIZE, .stride = FACE_SIZE},
        .data_size = FACE_SIZE * FACE_SIZE,
        .data = mask,
    };
    face = lv_image_create(root);
    lv_obj_remove_flag(face, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(face, &mask_image);
    lv_obj_set_style_image_recolor_opa(face, LV_OPA_COVER, 0);
    lv_obj_set_pos(face, MID - FACE_SIZE / 2, FACE_HOME_Y - FACE_SIZE / 2);
    face_set_shape(AGENTS[0].shape, true);

    clock_label = label(&charm_font_28, 0xFFFFFF, 120, 34);
    top_label = label(&charm_font_22, 0xC9CDD6, 230, 14);
    name_label = label(&charm_font_34, 0xFFFFFF, 400, 312);
    hint_label = label(&charm_font_22, 0x8E939F, 340, 362);
    text_box = shape(root, lv_color_black(), 0);
    text_label = lv_label_create(text_box);
    lv_label_set_long_mode(text_label, LV_LABEL_LONG_WRAP);
    lv_label_set_text(text_label, "");
    lv_obj_set_style_text_align(text_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(text_label, 3, 0);

    battery = shape(root, lv_color_black(), 5);
    lv_obj_set_style_border_width(battery, 2, 0);
    lv_obj_set_style_border_color(battery, lv_color_hex(0x8E939F), 0);
    lv_obj_set_size(battery, 30, 16);
    lv_obj_set_pos(battery, MID - 16, 14);
    battery_fill = shape(battery, lv_color_white(), 2);
    lv_obj_set_pos(battery_fill, 2, 2);
    battery_tip = shape(root, lv_color_hex(0x8E939F), 1);
    lv_obj_set_size(battery_tip, 3, 6);
    lv_obj_set_pos(battery_tip, MID + 15, 19);
    charm_ui_set_battery(0, false, false);

    for (int i = 0; i < AGENT_COUNT; i++) {
        dots[i] = shape(root, lv_color_white(), LV_RADIUS_CIRCLE);
        place(dots[i], MID + (2 * i - AGENT_COUNT + 1) * 8, 414, 8, 8);
    }
    for (int i = 0; i < 3; i++) {
        think[i] = shape(root, lv_color_white(), LV_RADIUS_CIRCLE);
        place(think[i], MID + (i - 1) * 22, 262, 10, 10);
    }
    stop_button = shape(root, lv_color_hex(0xF0524F), LV_RADIUS_CIRCLE);
    place(stop_button, MID, 418, 52, 52);
    lv_obj_t* square = shape(stop_button, lv_color_white(), 4);
    lv_obj_set_size(square, 17, 17);
    lv_obj_center(square);

    now_at.y.at = FACE_HOME_Y;
    now_at.scale.at = 0.3f;  // pops up
    now_at.wide.at = now_at.tall.at = now_at.eye_open.at = now_at.eye_wide.at = 1;
    paint_agent();
    refresh();
    lv_timer_create(frame, FRAME_MS, NULL);
}

void charm_ui_set_state(charm_state_t next) {
    if (next == state) return;
    state = next;
    state_since = lv_tick_get();
    if (next != CHARM_MESSAGE) sad = false;
    if (next == CHARM_LISTENING || next == CHARM_HOME) lv_label_set_text(text_label, "");
    refresh();
    fit_text(false);
}

charm_state_t charm_ui_get_state(void) { return state; }
uint32_t charm_ui_frames(void) { return frame_count; }

void charm_ui_set_agent(int index, bool animate) {
    if (index < 0 || index >= AGENT_COUNT || index == agent) return;
    agent = index;
    paint_agent();
    if (state == CHARM_HOME) refresh();
    if (animate) now_at.scale.speed = 0.10f, now_at.eye_open.at = 0.1f;  // pops up
}

int charm_ui_get_agent(void) { return agent; }
void charm_ui_set_clock(const char* text) { lv_label_set_text(clock_label, text); }

void charm_ui_set_battery(int percent, bool charging, bool present) {
    has_battery = present;
    bool home = state == CHARM_HOME || state == CHARM_SLEEP;
    show(battery, home && present);
    show(battery_tip, home && present);
    int w = LV_CLAMP(2, percent * 22 / 100, 22);
    lv_obj_set_size(battery_fill, w, 8);
    lv_obj_set_style_bg_color(battery_fill, lv_color_hex(charging ? 0x53D769 : percent <= 15 ? 0xF0524F : 0xFFFFFF), 0);
}

void charm_ui_set_title(const char* text) { lv_label_set_text(hint_label, text); }

void charm_ui_set_text(const char* text) {
    lv_label_set_text(text_label, text ? text : "");
    fit_text(false);
}

void charm_ui_add_text(const char* text) {
    if (!text || !*text) return;
    const char* old = lv_label_get_text(text_label);
    size_t len = strlen(old);
    if (len > 1200) {
        charm_ui_set_text(text);
        return;
    }
    // The voice server splits answers at punctuation and drops the mark.
    if (len) lv_label_ins_text(text_label, LV_LABEL_POS_LAST, *text >= 'a' && *text <= 'z' ? ", " : "\n");
    lv_label_ins_text(text_label, LV_LABEL_POS_LAST, text);
    fit_text(true);
}

void charm_ui_set_sad(bool value) { sad = value; }
int charm_agent_count(void) { return AGENT_COUNT; }
const char* charm_agent_name(int i) { return i >= 0 && i < AGENT_COUNT ? AGENTS[i].name : ""; }

int charm_agent_from_reply(const char* text) {
    for (int i = 0; text && i < AGENT_COUNT; i++) {
        size_t n = strlen(AGENTS[i].name);
        if (strncmp(text, AGENTS[i].name, n) == 0 && strncmp(text + n, " here", 5) == 0 &&
            (text[n + 5] == '\0' || (text[n + 5] == '.' && text[n + 6] == '\0'))) return i;
    }
    return -1;
}
