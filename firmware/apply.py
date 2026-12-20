"""Adds the charm's design, big button and agent switching to XiaoZhi v2.6.0. Usage: apply.py <xiaozhi folder>"""
import pathlib, shutil, sys
here, root = pathlib.Path(__file__).parent, pathlib.Path(sys.argv[1])
board = root / "main/boards/waveshare/esp32-s3-touch-amoled-1.75"
WAKE_LIMIT = "0.05f"
FIXED_GAIN = """        for (int i = 0; i < chunksize; i++) {
            input_buffer_[i] = (int16_t)std::clamp((int)input_buffer_[i] * 8, -32000, 32000);
        }
"""
AUTO_GAIN = """        int peak = 0;
        for (int i = 0; i < chunksize; i++) {
            peak = std::max(peak, abs((int)input_buffer_[i]));
        }
        level_ = std::max({(float)peak, level_ * 0.985f, 400.0f});
        const float gain = std::clamp(14000.0f / level_, 1.0f, 24.0f);
        for (int i = 0; i < chunksize; i++) {
            input_buffer_[i] = (int16_t)std::clamp(input_buffer_[i] * gain, -32000.0f, 32000.0f);
        }
"""
WAKE_GAIN = AUTO_GAIN
def patch(path, *changes):
    s = path.read_text()
    for old, new in changes:
        assert s.count(old) == 1, (path.name, s.count(old), old)
        s = s.replace(old, new.replace("WAKE_LIMIT", WAKE_LIMIT).replace("WAKE_GAIN\n", WAKE_GAIN))
    path.write_text(s)
for f in ["charm_ui.c", "charm_ui.h", "charm_face.c", "charm_face.h", "charm_display.h", "charm_font_22.c", "charm_font_28.c", "charm_font_34.c"]:
    shutil.copy(here / f, board / f)
patch(root / "main/application.h", ("    void ToggleChatState();\n", """    void ToggleChatState();
    // Text sent by itself when the next conversation opens, e.g. "switch to Mika".
    void SetOpeningMessage(const std::string& text);
    // Sends it right away if a conversation is already listening.
    void SendOpeningMessageNow();
"""), ("    std::string last_error_message_;\n", "    std::string last_error_message_;\n    std::string opening_message_;\n"))
patch(root / "main/application.cc", ("void Application::StartListening() {", """void Application::SetOpeningMessage(const std::string& text) {
    Schedule([this, text]() { opening_message_ = text; });
}

void Application::SendOpeningMessageNow() {
    Schedule([this]() {
        if (GetDeviceState() == kDeviceStateListening && protocol_ && !opening_message_.empty()) {
            protocol_->SendWakeWordDetected(opening_message_);
        }
    });
}

void Application::StartListening() {"""),
("""            SetDeviceState(kDeviceStateIdle);
            return;
        }
    }

    SetListeningMode(mode);
}
""", """            SetDeviceState(kDeviceStateIdle);
            return;
        }
    }

    if (!opening_message_.empty()) {
        protocol_->SendWakeWordDetected(opening_message_);
    }
    SetListeningMode(mode);
}
"""),
("    protocol_->SendWakeWordDetected(wake_word);\n    SetListeningMode(", """    // "Hi Ace" always calls Ace, whichever agent is on the screen.
    protocol_->SendWakeWordDetected("switch to Ace");
    SetListeningMode("""))
patch(board / "esp32-s3-touch-amoled-1.75.cc",
('#include "display/lcd_display.h"\n', '#include "charm_display.h"\n'),
("        WriteReg(0x63, 0x01); // set Main battery term charge current to 25mA\n    }\n", """        WriteReg(0x63, 0x01); // set Main battery term charge current to 25mA

        WriteReg(0x41, ReadReg(0x41) | 0x08);  // report short presses of the power button
        WriteReg(0x49, 0x08);                  // forget the press that switched the device on
    }

    bool HasBattery() { return (ReadReg(0x00) & 0x08) != 0; }

    // True once for every short press of the power button.
    bool PowerButtonPressed() {
        // Polled often, so a failed read is skipped (ReadReg would restart the device).
        const uint8_t reg = 0x49, clear[] = {0x49, 0x08};
        uint8_t status = 0;
        if (i2c_master_transmit_receive(i2c_device_, &reg, 1, &status, 1, 100) != ESP_OK ||
            (status & 0x08) == 0) {
            return false;
        }
        return i2c_master_transmit(i2c_device_, clear, sizeof(clear), 100) == ESP_OK;
    }
"""),
("class CustomLcdDisplay : public SpiLcdDisplay {", "class CustomLcdDisplay : public CharmDisplay {"),
("        : SpiLcdDisplay(io_handle, panel_handle,", "        : CharmDisplay(io_handle, panel_handle,"),
("        SpiLcdDisplay::SetupUI();\n", "        CharmDisplay::SetupUI();\n"),
("""        boot_button_.OnClick([this]() {
""", """        display_->on_touch = [this]() { power_save_timer_->WakeUp(); };
        display_->has_battery = [this]() { return pmic_->HasBattery(); };
        // The big power button: a short press talks or stops, holding it still switches off.
        xTaskCreate([](void* arg) {
            auto self = static_cast<WaveshareEsp32s3TouchAMOLED1inch75*>(arg);
            while (true) {
                vTaskDelay(pdMS_TO_TICKS(80));
                if (!self->pmic_->PowerButtonPressed()) {
                    continue;
                }
                auto& app = Application::GetInstance();
                auto state = app.GetDeviceState();
                ESP_LOGI(TAG, "Power button pressed");
                if (state == kDeviceStateIdle || state == kDeviceStateListening ||
                    state == kDeviceStateSpeaking) {
                    self->power_save_timer_->WakeUp();
                    app.ToggleChatState();
                }
            }
        }, "power_button", 4096, this, 2, nullptr);

        boot_button_.OnClick([this]() {
"""))
patch(root / "main/audio/audio_service.cc",
("bool AudioService::ReadAudioData(", """// Loudness for the charm's animation.
extern "C" volatile int charm_mic_level, charm_voice_level;

static int Loudness(const std::vector<int16_t>& pcm, int channels) {
    float sum = 0;
    for (size_t i = 0; i < pcm.size(); i += channels) {
        sum += (float)pcm[i] * pcm[i];
    }
    return pcm.empty() ? 0 : (int)std::sqrt(sum * channels / pcm.size());
}

bool AudioService::ReadAudioData("""),
("    /* Update the last input time */\n", "    charm_mic_level = Loudness(data, codec_->input_channels());\n\n    /* Update the last input time */\n"),
("        codec_->OutputData(task.pcm);\n", "        charm_voice_level = Loudness(task.pcm, 1);\n        codec_->OutputData(task.pcm);\n"))
p = root / "main/audio/audio_service.cc"
p.write_text("#include <cmath>\n" + p.read_text())
patch(root / "main/audio/wake_words/custom_wake_word.cc",
("#include <esp_log.h>\n", "#include <esp_log.h>\n#include <algorithm>\n"),
("    multinet_model_data_ = multinet_->create(mn_name_, duration_);\n", """    // Measured for "Hi Ace": a lower limit wakes more easily, also by mistake.
    threshold_ = WAKE_LIMIT;
    duration_ = 6000;  // fewer restarts, so the phrase is rarely cut in two
    multinet_model_data_ = multinet_->create(mn_name_, duration_);
"""),
("        esp_mn_state_t mn_state = multinet_->detect(", """        // This microphone is quiet, so raise the level for the recogniser.
WAKE_GAIN
        esp_mn_state_t mn_state = multinet_->detect("""))
patch(root / "main/audio/wake_words/custom_wake_word.h", ("    float threshold_ = 0.2;\n", "    float threshold_ = 0.2;\n    float level_ = 1000;  // how loud it has been lately\n"))
# Wake phrase "Hi Ace", heard on the device by the English speech model.
config = root / "sdkconfig"
drop = ("CONFIG_USE_AFE_WAKE_WORD", "CONFIG_USE_CUSTOM_WAKE_WORD", "CONFIG_CUSTOM_WAKE_WORD", "CONFIG_SR_MN_EN_", "CONFIG_SR_WN_WN9_HIESP")
lines = [l for l in config.read_text().splitlines() if not l.removeprefix("# ").startswith(drop)]
config.write_text("\n".join(lines + ["CONFIG_USE_CUSTOM_WAKE_WORD=y", 'CONFIG_CUSTOM_WAKE_WORD="hi ace"',
    'CONFIG_CUSTOM_WAKE_WORD_DISPLAY="Hi Ace"', "CONFIG_CUSTOM_WAKE_WORD_THRESHOLD=20", "CONFIG_SR_MN_EN_MULTINET7_QUANT=y"]) + "\n")
print("charm added")
