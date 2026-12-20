# OpenBot voice charm

A small round voice device for talking to your [OpenBot](https://github.com/openbot-hub/openbot) agents. Tap it or say "Hi Ace", speak, and the agent answers aloud. Each agent has its own moving character.

![Every screen of the charm](designs/screens.png)

It ran on a **Waveshare ESP32-S3-Touch-AMOLED-1.75C** (32 MB flash, 8 MB PSRAM) with a home server, in December 2026. It was only used on home Wi-Fi.

## What it does

- Tap the screen, short-press the big button, or say "Hi Ace" to talk. Holding the big button still switches the charm off.
- Swipe to change agent, or say "switch to Researcher". "Hi Ace" always calls the main agent.
- The characters blink and look around, move with your voice while listening, and with their own while speaking.

## How it works

    charm --Wi-Fi--> voice server --> bridge --> OpenBot (MCP)
                     speech to text,
                     text to speech

| Folder | What is in it |
|---|---|
| `designs/` | A picture of every screen |
| `firmware/` | The design and changes for [XiaoZhi](https://github.com/78/xiaozhi-esp32) v2.6.0, an installer, and the built program in `prebuilt/` |
| `preview/` | Draws every screen on a computer, without the charm |
| `server/` | The bridge to OpenBot, and the setup for [xiaozhi-esp32-server](https://github.com/xinnan-tech/xiaozhi-esp32-server) |

## Make it yours

The agents' names, colours and shapes are in the `AGENTS` list in `firmware/charm_ui.c`. The names must match the ones in OpenBot. "Ace" is also named in `firmware/apply.py`, for the wake phrase. Build the firmware again after a change.

## Server

You need Docker and an OpenBot MCP key. `compose.yaml` expects OpenBot's container to be called `sourceagent` and its network `sourceagent_default`; change them if yours differ.

1. In `server/config.example.yaml`, replace `YOUR_SERVER_IP` with your server's address.
2. Run `sh install.sh`.
3. Run `sh set-key.sh` and paste the OpenBot key. It is stored in a private Docker volume, not in this folder.
4. Optional: `sh pick-agent.sh Ace` sets the main agent.

Keep ports 8000 and 8003 on your home network. Do not open them on your router. Text to speech uses Microsoft's Edge voices, so the text of each answer goes to Microsoft.

## Firmware

**Back up your board first.** Step 2 replaces everything on it:

    esptool --chip esp32s3 --port PORT read-flash 0x0 0x2000000 factory-backup.bin

1. Download `v2.6.0_waveshare-esp32-s3-touch-amoled-1.75c.zip` from the [XiaoZhi v2.6.0 release](https://github.com/78/xiaozhi-esp32/releases/tag/v2.6.0).
2. Install it: `esptool --chip esp32s3 --port PORT write-flash 0x0 merged-binary.bin`
3. Point it at your server. The address is the `ota_url` text value in the `wifi` namespace of the board's settings (NVS, at 0x9000, size 0x4000): `http://YOUR_SERVER_IP:8003/xiaozhi/ota/`
4. Add the charm's program: `PORT=/dev/cu.usbmodem101 bash firmware/install.sh all`

To build it yourself, with ESP-IDF v6.1.1:

    git clone --branch v2.6.0 https://github.com/78/xiaozhi-esp32
    cd xiaozhi-esp32
    python scripts/build.py waveshare/esp32-s3-touch-amoled-1.75 --name esp32-s3-touch-amoled-1.75c
    python /path/to/firmware/apply.py .
    idf.py reconfigure && idf.py build

Check that `sdkconfig` has `CONFIG_LANGUAGE_EN_US=y` for English. Then copy `build/xiaozhi.bin` and `build/generated_assets.bin` to `firmware/prebuilt/` as `charm-app.bin` and `charm-assets.bin`.

## Preview and tests

    cd preview && make LVGL=/path/to/lvgl     # writes out/all.png
    cd server && python3 test_bridge.py

## Known limits

- "Hi Alice" and "My ace of spades" also woke it in tests.
- Use away from home is not set up. It would need a tunnel to the server and a phone hotspot.

## Other people's work

XiaoZhi is MIT licensed (`firmware/XiaoZhi-LICENSE.txt`). The Inter font is under the SIL Open Font License (`firmware/Inter-LICENSE.txt`). `prebuilt/` also contains Espressif's speech models, which are licensed for use on Espressif chips. This project is not affiliated with OpenBot, XiaoZhi, Waveshare or Espressif.
