#pragma once

#include <stdint.h>

#include "Global.h"

enum class WallpaperSettingsSection : uint8_t
{
    Image,
    Transition,
    Duration,
    Interval,
    Clock,
    Count
};

struct WallpaperSettingsMenuData
{
    const char *description;
    const char *const *options;
    uint8_t optionCount;
    uint8_t selectedOption;
};

bool buildWallpaperSettingsMenu(lv_obj_t *parent);
void setWallpaperSettingsMenuVisible(bool visible);
void setWallpaperSettingsSubmenuVisible(bool visible);
void updateWallpaperSettingsMenu(
    const WallpaperSettingsMenuData &data,
    WallpaperSettingsSection selectedSection);
