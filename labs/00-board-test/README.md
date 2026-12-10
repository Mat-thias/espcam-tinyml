# Lab 00 – Board test

Goal: prove that your ESP32-CAM, programmer, and computer all work **before** we touch machine learning.

## Wiring (AI-Thinker ESP32-CAM + FTDI USB-serial adapter)

| FTDI adapter | ESP32-CAM | Notes |
|---|---|---|
| **5V** (VBUS) | **5V** | Never power from the adapter's 3.3V pin – too weak, the board brownouts |
| GND | GND | |
| **TX** | **U0R** | TX always goes to RX – crossed! |
| **RX** | **U0T** | |
| – | IO0 ↔ GND | Jumper wire: **only while flashing** |

Set the adapter's logic-level jumper to **3.3V**.

## Setup: make `pio` available in the terminal

Install the **PlatformIO IDE** extension in VS Code. It installs PlatformIO into
`~/.platformio`, but does not put the `pio` command on your PATH, so a terminal says
`Command 'pio' not found`. **Don't** `sudo apt install platformio` (old version). Instead, on Linux/macOS:

```
mkdir -p ~/.local/bin
ln -s ~/.platformio/penv/bin/pio ~/.local/bin/pio
ln -s ~/.platformio/penv/bin/platformio ~/.local/bin/platformio
```

Open a new terminal and check with `pio --version`. (On Windows, use the
*PlatformIO Core CLI* terminal from the PlatformIO sidebar instead.)

## Flash → run cycle

The FTDI adapter cannot reset the board by itself, so every upload is a little dance:

1. Connect **IO0 to GND**, press **RST** → board is now in *programming mode*
2. Upload: `pio run -t upload`
3. **Remove** the IO0–GND wire, press **RST** → your program runs
4. Watch the output: `pio device monitor`

## Expected output

```
===== ESP32-CAM board test =====
Chip: ESP32-D0WD-V3 rev 3, 2 cores, 240 MHz
Flash: 4194304 bytes
Internal heap free: 336780 bytes
[PASS] chip boots
PSRAM: 4192123 bytes total, 4192123 free
[PASS] PSRAM present
  camera sensor: OV3660 (PID 0x3660)
[PASS] camera init
  20/20 frames, 96x96, 9216 bytes each
  25.0 fps, mean brightness 146/255
[PASS] frame capture
[PASS] flash LED toggled (did you see it blink?)
===== 5 passed, 0 failed =====
brightness: 139  #################
brightness:  48  ######              <- hand over the lens
```

Your camera may say OV2640 instead of OV3660 – both are fine.

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| `Failed to connect ... No serial data received` | TX↔TX / RX↔RX wired straight | Cross them: TX→U0R, RX→U0T |
| Same error, wiring correct | Not in programming mode | IO0 to GND, then press RST *before* uploading |
| Upload works but monitor shows nothing | IO0 still grounded | Remove IO0 wire, press RST |
| `Brownout detector was triggered` in a loop | Not enough power | Use the adapter's **5V** pin → board 5V; short wires; other USB port / powered hub |
| USB adapter keeps disconnecting (`dmesg`: error -71) | Same power problem dragging USB down | As above |
| `camera init` FAIL, error 0x105 / 0x20004 | Ribbon cable not seated | Flip up the connector latch, re-seat the cable, close latch |

> Don't follow online tips that "fix" brownouts by disabling the brownout detector in code – it hides the power problem and causes random crashes later.

## What did we learn?

- A 96×96 grayscale image is **9,216 bytes** – this is the input size of our TinyML models.
- The chip has only ~330 KB of free internal RAM but **4 MB of PSRAM**: models and camera frames will live there.
- The camera delivers ~25 frames/second; later we'll see how much of that the neural network can keep up with.
