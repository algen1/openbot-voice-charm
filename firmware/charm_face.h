#pragma once
#include <lvgl.h>
#include <stdbool.h>
#include <stdint.h>

#define FACE_SIZE 256  // width and height of the mask

typedef enum {
    FACE_CIRCLE, FACE_TRIANGLE, FACE_SQUARE, FACE_PENTAGON, FACE_HEXAGON, FACE_DIAMOND,
    FACE_CLOVER, FACE_CLOUD, FACE_FLOWER, FACE_PILL, FACE_DROP,
} face_shape_t;

typedef struct {
    float x, y, scale;       // offset in pixels, size (1 = home screen)
    float wide, tall;        // stretch
    float rotate;            // radians
    float wobble, phase;     // ripple along the outline
    float look_x, look_y;    // eye position
    float eye_open, eye_wide;
} face_pose_t;

void face_set_shape(face_shape_t shape, bool now);
bool face_morph(void);  // one step towards the new shape; false once it is there
void face_draw(const face_pose_t* pose, uint8_t* mask, lv_area_t* used);
