# MicroDeck Code

MicroDeck Code is firmware for a compact ESP32-C3 device. It combines shared
embedded-system services with five launcher applications: Power, Task Manager,
Guitar Hero, Wallpaper, and NetWatch. The project centers on a small physical
interface and apps that work within its display, input, memory, and timing
constraints.

## Platform

The target hardware profile includes an ESP32-C3, a DS3231 real-time clock, an
SSD1309 128x64 monochrome OLED, and four buttons named K1 through K4. The
firmware uses the Arduino framework, FreeRTOS task and queue primitives, LVGL 9
for the UI, and RTClib for clock access.

The shared firmware initializes NVS, the RTC, buttons, registered apps, the
display, and LVGL. Its runtime separates app launch and input requests from UI
updates: workers post messages, and the LVGL-owning UI task applies screen
changes. Shared services include launcher navigation, app lifecycle and button
routing, time display, battery sampling, and light/deep sleep handling.

## Applications

### Power

Power presents Return, Sleep, and Power Off selections. Return restores the
launcher; Sleep requests light sleep; Power Off requests deep sleep, which can
wake on configured button GPIOs and is not a physical power disconnect. The
menu is controlled with K2/K3 for selection and K4 to confirm.

### Task Manager

Task Manager displays live device and resource information, including flash
and RAM usage, MCU temperature, battery voltage and estimated charge, NVS
status, boot count, and uptime. A second view shows battery and power-related
information. K2/K3 switch between its views, and K4 exits to the launcher.

### Guitar Hero

Guitar Hero is a four-lane rhythm game driven by local song chart data. Notes
move toward a hit line and K1 through K4 provide the lane inputs; timing
judgments feed score, streak, and feedback displays. Players can select a song
and note speed, replay a completed song, or return to song selection. Holding
K1 and K4 together exits the app.

### Wallpaper

Wallpaper displays monochrome images and rotates between the built-in wallpaper
choices. Its settings menu supports image selection, transition style,
transition duration, rotation interval, and an optional clock overlay sourced
from the device time. The app uses LVGL timers for clock refresh, image rotation,
and transitions; its buttons open and navigate settings or advance images.

### NetWatch

NetWatch shows Wi-Fi connection information, including SSID, local IP, Wi-Fi
protocol, RSSI-derived signal bars, and latency. Its second page graphs signal
bars and latency and shows connected Wi-Fi duration. It samples local UDP
loopback RTT at `127.0.0.1`; this measures the ESP32 network stack, not the
router, LAN, or Internet. The visible latency average and chart point update
every five UI frames, with a dynamic chart range. Throughput and server features
are not part of the current app.

## AI development approach

The initial MicroDeck framework layer was built by hand. AI later refined the
application flow, added the runtime, and refactored the existing architecture.
NetWatch and Guitar Hero are AI-only application projects: their app design and
implementation were produced through an AI-directed coding workflow. AI-only
describes their creation, not a runtime dependency; neither app requires an AI
model or a cloud AI service to operate.

This project demonstrates AI-produced application work in an embedded context.
Generated code must fit a defined MCU, shared runtime, four physical controls,
small monochrome display, and existing firmware lifecycle. Current app plans
include additional board-level build and behavior validation before claiming
measured results.

## Build configuration

The PlatformIO project defines the `seeed_xiao_esp32c3` environment and uses
Arduino with LVGL 9, RTClib, and the display support libraries. The actual
NetWatch Wi-Fi profile belongs in a local ignored credentials file; use the
provided example as the setup reference and keep real values out of commits and
serial output.

No build or hardware test status is implied by this README. Verify the firmware
on the target board before treating timing, sleep wake behavior, Wi-Fi recovery,
or battery readings as hardware-validated.

## Project map

- `src/`: firmware entry points, shared runtime, components, and apps.
- `src/Apps/`: Power, Task Manager, Guitar Hero, Wallpaper, and NetWatch.
- `src/Image_Assets/`: monochrome UI and app assets.
- `platformio.ini`: target environment, build flags, and dependencies.
- `partitions.csv`: ESP32 flash partition layout.
- `STATE_FLOW.md`: startup, launcher, app, worker, and sleep transitions.
- `plan.md`: current NetWatch behavior and validation plan.
