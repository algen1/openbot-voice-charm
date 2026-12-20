// Screen design for the voice charm. Plain LVGL, so it also runs on a computer for previews.
#pragma once
#include <lvgl.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHARM_HOME,        // clock, character, agent name
    CHARM_SLEEP,       // the same, eyes closed
    CHARM_CONNECTING,
    CHARM_LISTENING,   // rings around the character
    CHARM_THINKING,    // what you said, while the agent works
    CHARM_SPEAKING,    // the answer as text
    CHARM_MESSAGE,     // setup steps and errors
} charm_state_t;

typedef struct {
    void (*on_tap)(void);
    void (*on_agent)(int index);  // after a swipe
} charm_callbacks_t;

void charm_ui_create(lv_obj_t* screen, const charm_callbacks_t* callbacks);
void charm_ui_set_state(charm_state_t state);
charm_state_t charm_ui_get_state(void);
uint32_t charm_ui_frames(void);  // frames drawn so far, to check smoothness
void charm_ui_set_agent(int index, bool animate);
int charm_ui_get_agent(void);
void charm_ui_set_clock(const char* text);
void charm_ui_set_battery(int percent, bool charging, bool present);
void charm_ui_set_title(const char* text);   // CHARM_MESSAGE and CHARM_HOME: small line
void charm_ui_set_text(const char* text);
void charm_ui_add_text(const char* text);    // next sentence of the same answer
void charm_ui_set_sad(bool sad);

// How loud you are and how loud the charm is, set by the audio code.
extern volatile int charm_mic_level, charm_voice_level;

int charm_agent_count(void);
const char* charm_agent_name(int index);
int charm_agent_from_reply(const char* text);  // "Mika here" -> index, otherwise -1
#ifdef __cplusplus
}
#endif
