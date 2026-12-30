# NetWatch plan

## Current implementation

NetWatch is a two-page launcher app for the Micro-Deck ESP32-C3. The UI shows
Wi-Fi details on page one and signal and latency histories on page two.

- Page one displays SSID, DHCP address, Wi-Fi protocol, connection state, and
  `Latency:`. The displayed latency is the mean of five consecutive UI-frame
  samples; the value refreshes on frame five.
- Page two plots Wi-Fi bars at 20 Hz. It checks the latency high-water mark
  every frame, then updates the latency axis, appends one point, and refreshes
  the line graph together every fifth frame. The axis maximum is one millisecond
  above the highest valid latency observed. The latency line is 2 px wide.
- The bottom field shows connected Wi-Fi duration as `HH-MM-SS-ss`
  (centiseconds). It resets when association drops.
- UDP probes target `127.0.0.1` and measure local stack RTT. They do not measure
  the router, LAN, or Internet path.
- There is no throughput feature, HTTP server/client, throughput helper, or
  throughput graph.
- Serial output is limited to Wi-Fi scan and connection failures, Wi-Fi
  association/disconnection, app Wi-Fi loading and decoupling, and page
  navigation. Duplicate runtime/app startup messages, routine telemetry, and
  successful UDP samples are not printed repeatedly. Credential values are
  never logged.
- `NetWatch_Mockup.html` mirrors the current two-page display and sample cadence.

## Project and hardware context

- Target: Seeed XIAO ESP32-C3, Arduino framework, SSD1309 128x64 monochrome
  OLED, LVGL 9.
- Apps are registered in `src/init.cpp`; lifecycle and controls are routed by
  `src/runtime.cpp` and the runtime UI message queue.
- K1-K4 follow the existing app routing conventions. Page changes are logged
  once when the active page changes.
- `src/Apps/NetWatch/Credentials.c` is local configuration and must not be
  inspected or committed. `Credentials.example.c` provides placeholder setup.
  The active Wi-Fi profile may also be stored in NVS.

## Backend behavior

1. Scan asynchronously and connect to the configured SSID without blocking the
   UI task. Retry failed scans and connection attempts on a bounded schedule.
2. Publish connection state, SSID, DHCP IP, RSSI-derived bars, and 802.11
   protocol through a mutex-protected snapshot. Never log credentials.
3. Send one 8-byte UDP loopback probe at a time. Match its sequence number and
   calculate RTT with `millis()` from send to response. Expire unanswered
   probes and mark their latency invalid.
4. On app close, stop probes, delete scan results, and disconnect Wi-Fi from
   the backend worker. Avoid access to LVGL outside its UI task.

## UI behavior

- Page 1: status sprite, SSID, IP, Wi-Fi state, protocol, latency, and status.
- Page 2: bars and latency line charts plus Wi-Fi session duration. Histories
  are fixed-size. Invalid samples create gaps rather than false zero values.
- Check the latency high-water mark each UI frame. On every fifth frame,
  update the visible mean, chart range, chart point, and line refresh together;
  set the chart range to `highest + 1 ms`.
- Keep the 14x14 clipped sprite and its 500 ms connected-state flash.
- Update `NetWatch_Mockup.html` for every UI layout or sampling change.

## Diagnostics policy

Keep serial messages for scan failure, connection timeout, association and
disconnection transitions, Wi-Fi loading/decoupling, and actual page changes.
Remove periodic telemetry, per-probe success, duplicate runtime/app lifecycle
messages, chart refresh, and routine setup chatter. All retained messages must omit SSID passwords and credential data.

## Validation still needed

- Build the PlatformIO target using a local credentials file without reading or
  exposing its contents.
- On hardware, check successful connection, missing SSID, wrong credentials,
  disconnect/reconnect, app close/reopen, page navigation, loopback timeout,
  chart rendering, and five-frame update cadence.
- Check the latency chart remains visible at low values and the dynamic maximum
  grows to one millisecond above each new valid high sample.
- Confirm Wi-Fi duration formatting and reset behavior after disconnect.

## Cross-app mockup artifact

- `MicroDeck_Design_Studio.html` is a static browser showcase using the
  Homescreen, NetWatch, and Guitar Hero device photos as scaled-down mockups.
- Its asset board renders embedded pixel previews from the LVGL I1 arrays for
  MenuTree, Wi-Fi frames, power icons, and both wallpaper assets. Program-flow
  diagrams cover framework dispatch, NetWatch sampling, Guitar Hero play, and
  input/display updates.
- Keep MenuTree and BlueStones previews within their tile bounds and show the
  Wi-Fi sprite strip enlarged horizontally for legibility.
- The HTML is an illustrative design reference; source app behavior and
  hardware output remain authoritative.
