// The characters: flat shapes with two eyes, drawn fresh for every frame so they can
// lean, stretch and melt into each other. Output is an 8-bit mask that LVGL tints.
#include "charm_face.h"

#include <math.h>
#include <string.h>

#define POINTS 96
#define EYE_POINTS 20
#define PI 3.14159265f
#define RADIUS 86.0f

typedef struct { float x0, y0, x1, y1; } edge_t;

static float outline[POINTS];           // radius per direction, current
static float goal[POINTS];              // the shape it is turning into
static edge_t edges[POINTS + 2 * EYE_POINTS];
static float row[FACE_SIZE + 2];

// n sides with rounded corners; a larger p gives sharper corners.
static float polygon(float a, int n, float p) {
    float sum = 0;
    for (int k = 0; k < n; k++) {
        float c = cosf(a - PI / 2 - PI / n - 2 * PI * k / n);
        if (c > 0) sum += powf(c, p);
    }
    return powf(sum, -1 / p);
}

// Round lobes set around a circle.
static float flower(float a, int n, float spread, float lobe, float turn) {
    float step = 2 * PI / n, best = 0;
    for (int k = 0; k < n; k++) {
        float d = a - turn - k * step, s = spread * sinf(d), q = lobe * lobe - s * s;
        if (q > 0) best = LV_MAX(best, spread * cosf(d) + sqrtf(q));
    }
    return best;
}

static float shape_radius(face_shape_t shape, float a) {
    // a: 0 = right, pi/2 = down, -pi/2 = up
    float c = fabsf(cosf(a)), s = fabsf(sinf(a));
    switch (shape) {
        case FACE_TRIANGLE: return 0.70f * polygon(a + PI / 3, 3, 5.5f);
        case FACE_SQUARE: return 0.88f * polygon(a + PI / 4, 4, 10);
        case FACE_PENTAGON: return 0.94f * polygon(a + PI, 5, 15);
        case FACE_HEXAGON: return 0.97f * polygon(a, 6, 22);
        case FACE_DIAMOND: return 0.86f * polygon(a, 4, 7);
        case FACE_CLOVER: return flower(a, 4, 0.52f, 0.56f, PI / 4);
        case FACE_CLOUD: return flower(a, 5, 0.55f, 0.52f, -PI / 2);
        case FACE_FLOWER: return flower(a, 6, 0.66f, 0.42f, -PI / 2);
        case FACE_PILL: {
            float h = 0.72f, w = 1.16f - h;  // half height, half length of the straight part
            if (s > 0 && h / s * c <= w) return h / s;
            return w * c + sqrtf(h * h - w * w * s * s);
        }
        case FACE_DROP: {
            float r = 0.84f, tip = 1.4f, round = powf(0.84f / 1.18f, 9), from_top = acosf(LV_CLAMP(-1.0f, -sinf(a), 1.0f)), edge = acosf(r / tip);
            if (from_top >= edge) return r;
            return r * powf((1 + round) / (powf(cosf(edge - from_top), 9) + round), 1 / 9.0f);
        }
        default: return 1.0f;
    }
}

void face_set_shape(face_shape_t shape, bool now) {
    for (int i = 0; i < POINTS; i++) {
        goal[i] = shape_radius(shape, 2 * PI * i / POINTS);
        if (now) outline[i] = goal[i];
    }
}

bool face_morph(void) {
    bool moving = false;
    for (int i = 0; i < POINTS; i++) {
        float d = goal[i] - outline[i];
        if (fabsf(d) < 0.004f) outline[i] = goal[i];
        else outline[i] += d * 0.28f, moving = true;
    }
    return moving;
}

static int add_loop(int n, const float* xs, const float* ys, int count, bool reverse) {
    for (int i = 0; i < count; i++) {
        int j = (i + 1) % count;
        edges[n++] = reverse ? (edge_t){xs[j], ys[j], xs[i], ys[i]} : (edge_t){xs[i], ys[i], xs[j], ys[j]};
    }
    return n;
}

// Adds the part of one edge that crosses row y (area coverage, so borders are smooth).
static void cover(const edge_t* e, int y) {
    float dir = 1, x0 = e->x0, y0 = e->y0, x1 = e->x1, y1 = e->y1;
    if (y0 == y1) return;
    if (y0 > y1) {
        float t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
        dir = -1;
    }
    float top = LV_MAX(y0, (float)y), bottom = LV_MIN(y1, (float)(y + 1));
    if (top >= bottom) return;
    float slope = (x1 - x0) / (y1 - y0);
    float xa = LV_CLAMP(0, x0 + (top - y0) * slope, FACE_SIZE - 0.01f);
    float xb = LV_CLAMP(0, x0 + (bottom - y0) * slope, FACE_SIZE - 0.01f);
    float d = (bottom - top) * dir, left = LV_MIN(xa, xb), right = LV_MAX(xa, xb);
    int first = (int)left, last = (int)right;
    if (first == last) {
        float mid = (left + right) / 2 - first;
        row[first] += d * (1 - mid);
        row[first + 1] += d * mid;
        return;
    }
    float per = d / (right - left), before = 0;
    for (int x = first; x <= last; x++) {
        float a = LV_MAX(left, (float)x), b = LV_MIN(right, (float)(x + 1));
        float part = (b - a) * per, mid = (a + b) / 2 - x;
        row[x] += part * (1 - mid) + before;
        before = part * mid;
    }
    row[last + 1] += before;
}

void face_draw(const face_pose_t* p, uint8_t* mask, lv_area_t* used) {
    static float xs[POINTS], ys[POINTS];
    const float mid = FACE_SIZE / 2.0f, size = RADIUS * p->scale;
    float cr = cosf(p->rotate), sr = sinf(p->rotate);
    float top = FACE_SIZE, bottom = 0, left = FACE_SIZE, right = 0;
    for (int i = 0; i < POINTS; i++) {
        float a = 2 * PI * i / POINTS, r = outline[i] * size * (1 + p->wobble * sinf(3 * a + p->phase));
        float x = r * cosf(a), y = r * sinf(a);
        float rx = x * cr - y * sr, ry = x * sr + y * cr;  // turn first, then stretch up and down
        xs[i] = mid + p->x + rx * p->wide;
        ys[i] = mid + p->y + ry * p->tall;
        top = LV_MIN(top, ys[i]); bottom = LV_MAX(bottom, ys[i]);
        left = LV_MIN(left, xs[i]); right = LV_MAX(right, xs[i]);
    }
    int n = add_loop(0, xs, ys, POINTS, false);
    for (int e = 0; e < 2; e++) {
        // Eyes slide over the shape as on a ball: near the edge they get narrower.
        float ex = (e ? 24 : -24) + p->look_x, ey = p->look_y, u = ex / 92;
        float w = 10.5f * p->eye_wide * sqrtf(LV_MAX(0.15f, 1 - u * u)), h = LV_MAX(23 * p->eye_open, 2.5f);
        float lean = p->look_x * p->look_y * -0.0005f;
        float cl = cosf(lean), sl = sinf(lean), r = LV_MIN(w, h);
        for (int i = 0; i < EYE_POINTS; i++) {
            float a = 2 * PI * (i + 0.5f) / EYE_POINTS, x = cosf(a) * r, y = sinf(a) * r;
            x += x > 0 ? w - r : r - w;
            y += y > 0 ? h - r : r - h;
            float lx = (ex + x * cl - y * sl) * p->scale, ly = (ey + x * sl + y * cl) * p->scale;
            xs[i] = mid + p->x + (lx * cr - ly * sr) * p->wide;
            ys[i] = mid + p->y + (lx * sr + ly * cr) * p->tall;
        }
        n = add_loop(n, xs, ys, EYE_POINTS, true);
    }
    int y0 = LV_MAX(0, (int)top - 1), y1 = LV_MIN(FACE_SIZE - 1, (int)bottom + 1);
    memset(mask, 0, FACE_SIZE * FACE_SIZE);
    for (int y = y0; y <= y1; y++) {
        memset(row, 0, sizeof(row));
        for (int i = 0; i < n; i++) {
            if (LV_MAX(edges[i].y0, edges[i].y1) > y && LV_MIN(edges[i].y0, edges[i].y1) < y + 1) cover(&edges[i], y);
        }
        float sum = 0;
        uint8_t* out = mask + y * FACE_SIZE;
        for (int x = 0; x < FACE_SIZE; x++) {
            sum += row[x];
            float v = -sum;  // outline runs clockwise on screen
            out[x] = v <= 0.004f ? 0 : v >= 0.996f ? 255 : (uint8_t)(v * 255);
        }
    }
    used->x1 = LV_MAX(0, (int)left - 1); used->x2 = LV_MIN(FACE_SIZE - 1, (int)right + 1);
    used->y1 = y0; used->y2 = y1;
}
