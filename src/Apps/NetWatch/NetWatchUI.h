#pragma once

#include <lvgl.h>
#include "NetWatchBackend.h"

// Call all four functions from the runtime's LVGL-owning UI task.
void buildNetWatchUI(lv_obj_t *parent);
void updateNetWatchUI(const NetWatchSnapshot &snapshot);
void setNetWatchPage(uint8_t page);
void destroyNetWatchUI();
