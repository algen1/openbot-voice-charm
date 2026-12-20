// Connects the charm's screens (charm_ui.c) to the XiaoZhi firmware.
#pragma once

#include <esp_lvgl_port.h>
#include <cctype>
#include <cstring>
#include <functional>
#include <string>

#include "application.h"
#include "charm_ui.h"
#include "display/lcd_display.h"

class CharmDisplay : public SpiLcdDisplay {
public:
    using SpiLcdDisplay::SpiLcdDisplay;

    // Set by the board: keeps the device awake when the screen is touched.
    std::function<void()> on_touch;
    // Set by the board: false when no battery is fitted.
    std::function<bool()> has_battery;

    void SetupUI() override {
        SpiLcdDisplay::SetupUI();
        DisplayLockGuard lock(this);
        // The stock widgets stay (the base class uses them) but are never drawn.
        for (auto obj : {container_, emoji_box_, top_bar_, status_bar_, bottom_bar_}) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
        self_ = this;
        static const charm_callbacks_t callbacks = {
            .on_tap = []() { self_->Tap(); },
            .on_agent = [](int index) { self_->Swiped(index); },
        };
        charm_ui_create(lv_screen_active(), &callbacks);
        charm_ui_set_state(CHARM_MESSAGE);
        charm_ui_set_title("Starting");
        lv_obj_set_size(low_battery_popup_, 300, 64);
        lv_obj_set_style_radius(low_battery_popup_, 32, 0);
        lv_obj_set_style_border_width(low_battery_popup_, 0, 0);
        lv_obj_align(low_battery_popup_, LV_ALIGN_CENTER, 0, 130);
        lv_obj_move_foreground(low_battery_popup_);
        Arm();
    }

    void SetStatus(const char* status) override {
        DisplayLockGuard lock(this);
        if (isdigit((unsigned char)status[0]) && strchr(status, ':') != nullptr) {
            charm_ui_set_clock(status);
            return;
        }
        status_ = status;
        switch (Application::GetInstance().GetDeviceState()) {
            case kDeviceStateIdle:
                idle_seconds_ = 0;
                charm_ui_set_state(sleeping_ ? CHARM_SLEEP : CHARM_HOME);
                Arm();
                break;
            case kDeviceStateConnecting:
                charm_ui_set_state(CHARM_CONNECTING);
                break;
            case kDeviceStateListening:
                charm_ui_set_state(CHARM_LISTENING);
                break;
            case kDeviceStateSpeaking:
            case kDeviceStateNotifying:
                // Stays on "thinking" until the first sentence arrives.
                if (charm_ui_get_state() != CHARM_SPEAKING) {
                    charm_ui_set_state(CHARM_THINKING);
                }
                break;
            default:
                charm_ui_set_state(CHARM_MESSAGE);
                charm_ui_set_title(status);
                break;
        }
    }

    void ShowNotification(const char* notification, int duration_ms = 3000) override {
        DisplayLockGuard lock(this);
        if (charm_ui_get_state() == CHARM_MESSAGE) {
            charm_ui_set_title(notification);
        }
    }
    void ShowNotification(const std::string& notification, int duration_ms = 3000) override {
        ShowNotification(notification.c_str(), duration_ms);
    }

    void SetChatMessage(const char* role, const char* content) override {
        DisplayLockGuard lock(this);
        bool empty = content == nullptr || content[0] == '\0';
        auto device_state = Application::GetInstance().GetDeviceState();
        if (strcmp(role, "user") == 0) {
            if (!empty) {
                charm_ui_set_state(CHARM_THINKING);
                charm_ui_set_text(content);
            }
        } else if (strcmp(role, "assistant") == 0) {
            if (empty) {
                return;
            }
            if (device_state == kDeviceStateIdle) {  // the startup hint, not an answer
                if (charm_ui_get_state() == CHARM_HOME) {
                    charm_ui_set_title(HomeHint());
                }
                return;
            }
            int agent = charm_agent_from_reply(content);
            if (agent >= 0) {  // "Mika here": that agent is now on the line
                charm_ui_set_agent(agent, true);
                Application::GetInstance().SetOpeningMessage("");
            }
            if (charm_ui_get_state() != CHARM_SPEAKING) {
                charm_ui_set_state(CHARM_SPEAKING);
                charm_ui_set_text("");
            }
            charm_ui_add_text(content);
        } else if (empty) {
            if (charm_ui_get_state() == CHARM_MESSAGE) {
                charm_ui_set_text("");
                if (device_state == kDeviceStateIdle) {
                    charm_ui_set_state(CHARM_HOME);
                }
            }
        } else if (device_state != kDeviceStateStarting) {  // at start it is only a version number
            charm_ui_set_state(CHARM_MESSAGE);
            charm_ui_set_title(status_.c_str());
            std::string text = content;
            for (size_t at; (at = text.find(" http")) != std::string::npos;) {
                text[at] = '\n';
            }
            charm_ui_set_text(text.c_str());
        }
    }

    void RemoveChatMessage(const char* role, const char* content) override {
        SetChatMessage("system", "");
        DisplayLockGuard lock(this);
        if (charm_ui_get_state() == CHARM_HOME) {
            charm_ui_set_title(HomeHint());
        }
    }
    void ClearChatMessages() override { SetChatMessage("system", ""); }
    void SetPreviewImage(std::unique_ptr<LvglImage> image) override {}
    void SetHideSubtitle(bool hide) override {}

    bool SetEmotion(const char* emotion) override {
        DisplayLockGuard lock(this);
        bool sad = false;
        for (auto name : {"sad", "crying", "circle_x", "cloud_off", "error", "triangle_alert"}) {
            sad = sad || strcmp(emotion, name) == 0;
        }
        charm_ui_set_sad(sad);
        return true;
    }

    void SetPowerSaveMode(bool on) override {
        DisplayLockGuard lock(this);
        sleeping_ = on;
        auto state = charm_ui_get_state();
        if (state == CHARM_HOME || state == CHARM_SLEEP) {
            charm_ui_set_state(on ? CHARM_SLEEP : CHARM_HOME);
        }
    }

    void UpdateStatusBar(bool update_all = false) override {
        SpiLcdDisplay::UpdateStatusBar(update_all);
        if (!setup_ui_called_) {
            return;
        }
        int level = 0;
        bool charging = false, discharging = false;
        bool present = has_battery && has_battery();
        if (present) {
            Board::GetInstance().GetBatteryLevel(level, charging, discharging);
        }
        DisplayLockGuard lock(this);
        charm_ui_set_battery(level, charging, present);
        static uint32_t frames = 0;
        static int seconds = 0;
        if (!update_all && ++seconds % 10 == 0) {
            ESP_LOGI("Charm", "%u frames in 10 s, screen %d", (unsigned)(charm_ui_frames() - frames),
                     (int)charm_ui_get_state());
            frames = charm_ui_frames();
        }
        // Back to the main agent after two quiet minutes.
        if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
            idle_seconds_ = 0;
        } else if (!update_all && ++idle_seconds_ == 120 && charm_ui_get_agent() != 0) {
            charm_ui_set_agent(0, true);
            Arm(true);
        }
    }

private:
    static const char* HomeHint() { return charm_ui_get_agent() == 0 ? "Tap or say “Hi Ace”" : "Tap to talk"; }

    static inline CharmDisplay* self_ = nullptr;
    std::string status_;
    bool sleeping_ = false;
    int idle_seconds_ = 0;

    // Choose what the next conversation opens with. The server starts with the main agent,
    // so nothing is needed for it unless another one may still be on the line.
    void Arm(bool changed = false) {
        int agent = charm_ui_get_agent();
        static bool first = true;
        if (agent != 0 || changed || first) {
            Application::GetInstance().SetOpeningMessage(std::string("switch to ") +
                                                         charm_agent_name(agent));
        }
        first = false;
    }

    void Touched() {
        idle_seconds_ = 0;
        if (on_touch) {
            on_touch();
        }
    }

    // Both run in the LVGL task, which already holds the display lock.
    void Tap() {
        Touched();
        auto state = Application::GetInstance().GetDeviceState();
        if (state == kDeviceStateIdle || state == kDeviceStateListening ||
            state == kDeviceStateSpeaking) {
            Application::GetInstance().ToggleChatState();
        }
    }

    void Swiped(int index) {
        Touched();
        Arm(true);
        Application::GetInstance().SendOpeningMessageNow();
    }
};
