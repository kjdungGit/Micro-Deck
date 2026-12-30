# MicroDeck project state flow

This flow chart follows the firmware initialization, launcher, registered apps,
runtime workers, and sleep behavior represented in `src/`.

```mermaid
flowchart TD
    POWER_ON([Power applied or reset]) --> SETUP["Start Serial and I2C; scan devices"]
    SETUP --> INIT_NVS["Initialize NVS and boot count"]
    INIT_NVS --> INIT_RTC["Initialize DS3231 RTC"]
    INIT_RTC --> INIT_BUTTONS["Create K1-K4 buttons"]
    INIT_BUTTONS --> INIT_APPS["Register launcher apps"]
    INIT_APPS --> TASKS{"Create runtime tasks and queues"}
    TASKS -->|Failure| STARTUP_FAILED["Report startup failure"]
    TASKS -->|Success| UI_SETUP["Initialize SSD1309 display and LVGL; build launcher"]
    UI_SETUP --> READY{"UI ready within 10 seconds?"}
    READY -->|No| STARTUP_FAILED
    READY -->|Yes| LAUNCHER["Launcher active"]

    LAUNCHER -->|K2/K3| MENU_MOVE["Move through registered apps"]
    MENU_MOVE --> LAUNCHER
    LAUNCHER -->|K1| HEADER["Toggle launcher header"]
    HEADER --> LAUNCHER
    LAUNCHER -->|K4| QUEUE_OPEN["Queue selected app launch"]
    QUEUE_OPEN --> APP_START["App worker claims target and requests UI activation"]
    APP_START --> APP_UI{"Registered app UI"}

    APP_UI -->|Power| POWER_MENU["Return / Sleep / Power Off"]
    POWER_MENU -->|K2/K3| POWER_MOVE["Change selection"]
    POWER_MOVE --> POWER_MENU
    POWER_MENU -->|Return| CLOSE_APP["Close app and restore launcher"]
    POWER_MENU -->|Sleep| LIGHT_REQUEST["Queue close and light-sleep request"]
    POWER_MENU -->|Power Off| DEEP_REQUEST["Queue close and deep-sleep request"]

    LIGHT_REQUEST --> LIGHT_CONFIG["Configure GPIO 4/5 wake; clear display"]
    LIGHT_CONFIG --> LIGHT_SLEEP["Light sleep"]
    LIGHT_SLEEP -->|Wake| LIGHT_RESUME["Resume runtime; refresh display; reset launcher selection"]
    LIGHT_RESUME --> LAUNCHER
    DEEP_REQUEST --> DEEP_CONFIG["Configure active-low K2/K3 wake; clear display"]
    DEEP_CONFIG --> DEEP_SLEEP["Deep sleep; not a physical power disconnect"]
    DEEP_SLEEP -->|K2/K3 wake| POWER_ON

    APP_UI -->|Task Manager| TASK_MANAGER["Resource, battery, boot, and uptime views"]
    TASK_MANAGER -->|K2/K3| TASK_NAV["Slide between views"]
    TASK_NAV --> TASK_MANAGER
    TASK_MANAGER -->|K4| CLOSE_APP

    APP_UI -->|Guitar Hero| SONG_SELECT["Select local song chart"]
    SONG_SELECT -->|K2/K3 then K1| SPEED_SELECT["Choose note speed"]
    SPEED_SELECT -->|K1| GAMEPLAY["K1-K4 hit the four lanes"]
    GAMEPLAY -->|Song ends| SONG_COMPLETE["Show score and completion feedback"]
    SONG_COMPLETE -->|Replay| GAMEPLAY
    SONG_COMPLETE -->|Back| SONG_SELECT
    SONG_SELECT -->|Hold K1+K4| CLOSE_APP
    SPEED_SELECT -->|Hold K1+K4| CLOSE_APP
    GAMEPLAY -->|Hold K1+K4| CLOSE_APP

    APP_UI -->|Wallpaper| WALLPAPER["Show image, optional clock, and rotation"]
    WALLPAPER -->|K1| WALL_MENU["Open or back out of settings"]
    WALLPAPER -->|K3| WALL_NEXT["Advance wallpaper"]
    WALL_NEXT --> WALLPAPER
    WALL_MENU -->|K2/K3/K4| WALL_SETTINGS["Choose image, transition, duration, interval, or clock"]
    WALL_SETTINGS --> WALL_MENU
    WALLPAPER -->|K2| CLOSE_APP

    APP_UI -->|NetWatch| NETWATCH_INFO["Wi-Fi status and connection details"]
    NETWATCH_INFO -->|K1/K2/K3| NETWATCH_GRAPHS["Signal and local UDP latency graphs"]
    NETWATCH_GRAPHS -->|K1/K2/K3| NETWATCH_INFO
    NETWATCH_INFO -->|K4| NETWATCH_STOP["Stop refresh; request Wi-Fi and probe cleanup"]
    NETWATCH_GRAPHS -->|K4| NETWATCH_STOP
    NETWATCH_STOP --> CLOSE_APP

    APP_UI -->|No registered UI| CLOSE_APP
    CLOSE_APP --> LAUNCHER

    subgraph WORKERS["Runtime workers while awake"]
        BUTTON_WORKER["Poll K1-K4 and dispatch input"]
        UI_WORKER["Process UI messages and LVGL timers"]
        CLOCK_WORKER["Refresh launcher time"]
        APP_WORKER["Process app launch, input, and close requests"]
        BATTERY_WORKER["Sample battery and estimate charge"]
    end
    LAUNCHER -. alongside .-> BUTTON_WORKER
    LAUNCHER -. alongside .-> UI_WORKER
    LAUNCHER -. alongside .-> CLOCK_WORKER
    LAUNCHER -. alongside .-> APP_WORKER
    LAUNCHER -. alongside .-> BATTERY_WORKER

    subgraph APP_WORK["App-specific work"]
        NETWATCH_BACKEND["Poll Wi-Fi and local UDP RTT"]
        NETWATCH_UI["Queue snapshot refresh at 50 ms cadence"]
        TASK_REFRESH["Queue resource refresh while Task Manager is active"]
        WALLPAPER_TIMER["Rotate wallpaper and update clock while open"]
        GUITAR_TIMER["Advance rhythm notes while game is open"]
    end
    NETWATCH_INFO -. active .-> NETWATCH_BACKEND
    NETWATCH_GRAPHS -. active .-> NETWATCH_UI
    TASK_MANAGER -. active .-> TASK_REFRESH
    WALLPAPER -. active .-> WALLPAPER_TIMER
    GAMEPLAY -. active .-> GUITAR_TIMER
```

## Registered application scope

- **Power:** Return to the launcher, request light sleep, or request deep sleep
  through the Power Off menu item. Deep sleep is not a physical power disconnect.
- **Task Manager:** view resource, battery, boot-count, and uptime information;
  switch between views with K2/K3.
- **Guitar Hero:** select a local chart and note speed, play four input lanes,
  and replay or return after a song. Hold K1 and K4 to exit.
- **Wallpaper:** show built-in monochrome images, rotate them with selectable
  transition and interval settings, and optionally show the RTC clock.
- **NetWatch:** show Wi-Fi details and graph signal and local UDP loopback RTT;
  stop app-owned refresh, probes, and Wi-Fi on close.

## Current implementation notes

- `setupApps()` registers Power, Task Manager, Guitar Hero, Wallpaper, and
  NetWatch. The default `ZERO` app entry is the framework fallback.
- The Power menu's **Power Off** action enters deep sleep. The processor can
  wake on K2/K3; this is not equivalent to physically disconnecting power.
- Light sleep is a suspend/resume path. Its configured wake sources are GPIO 4
  and GPIO 5; after waking, firmware refreshes the UI and resets launcher
  navigation.
- Deep-sleep wake restarts `setup()` and follows normal initialization; app
  execution is not restored.
- NetWatch measures local UDP loopback time at `127.0.0.1`, not router, LAN, or
  Internet latency. It has no throughput server or throughput test.
- NetWatch latency chart axis, point, and refresh update together every fifth
  UI frame; its high-water mark is checked every frame.
- NetWatch Wi-Fi credentials are local configuration and are excluded from Git.
  This document does not contain credential values.
