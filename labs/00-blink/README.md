# Lab 00 (warm-up) – Blink the flash LED

The "hello world" of microcontrollers: make the board's flash LED blink once per second.
If this works, your toolchain, programmer and wiring are all good.

Wiring and the flash → run cycle are the same as in [Lab 00 – Board test](../00-board-test/README.md#wiring-ai-thinker-esp32-cam--ftdi-usb-serial-adapter).

## Run it

1. Connect **IO0 to GND**, press **RST**
2. `pio run -t upload`
3. Remove the IO0 wire, press **RST**
4. The flash LED blinks: short flash, then dark for almost a second
5. Optional: `pio device monitor` shows `on` / `off` messages

## Try this

- Make it blink faster or slower by changing the `delay()` values.
- Blink an SOS in Morse code: `... --- ...` (short = 200 ms, long = 600 ms).
- Keep the LED on for a long time – does the board reset? (Hint: the flash LED draws a lot of
  current. If your power supply is weak you'll see `Brownout detector was triggered`.)

## Why the short "on" time?

The flash LED is a high-power LED meant for short bursts. Keeping it on for long
periods makes it hot and loads the power supply, so we use 100 ms on, 900 ms off.
