#include "NetWatch.h"

#include "Global.h"
#include "Apps/App.h"
#include "buttons.h"
#include "Components/header.h"
#include "Components/mainMenu/screenMainMenu.h"
#include "runtime.h"
#include "NetWatchBackend.h"
#include "NetWatchUI.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>

namespace
{
TaskHandle_t netWatchRefreshTaskHandle = nullptr;
std::atomic<bool> netWatchRefreshActive{false};
uint8_t netWatchPage = 0;

void netWatchRefreshTask(void *)
{
    for (;;)
    {
        if (!netWatchRefreshActive.load())
        {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        postRuntimeUiMessage(RuntimeUiMessageType::UpdateNetWatchUI);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
    }
}

void clearNetWatchButtons()
{
    if (buttonK1)
    {
        buttonK1->pressedFunction = nullptr;
        buttonK1->releasedFunction = nullptr;
        buttonK1->downFunction = nullptr;
    }
    if (buttonK2)
    {
        buttonK2->pressedFunction = nullptr;
        buttonK2->releasedFunction = nullptr;
        buttonK2->downFunction = nullptr;
    }
    if (buttonK3)
    {
        buttonK3->pressedFunction = nullptr;
        buttonK3->releasedFunction = nullptr;
        buttonK3->downFunction = nullptr;
    }
    if (buttonK4)
    {
        buttonK4->pressedFunction = nullptr;
        buttonK4->releasedFunction = nullptr;
        buttonK4->downFunction = nullptr;
    }
}

void bindNetWatchButtons()
{
    clearNetWatchButtons();
    buttonK1->pressedFunction = []() { postAppInput(0); }; // toggle pages
    buttonK2->pressedFunction = []() { postAppInput(-1); };
    buttonK3->pressedFunction = []() { postAppInput(1); };
    buttonK4->pressedFunction = []()
    {
        App::closeActiveApp();
    };
}
}

bool activateNetWatchUI()
{
    configASSERT(isRuntimeUiTask());
    if (lv_menu_screen != nullptr)
    {
        lv_obj_add_flag(lv_menu_screen, LV_OBJ_FLAG_HIDDEN);
    }

    buildNetWatchUI(lv_scr_act());
    netWatchPage = 0;
    setNetWatchPage(0);
    if (!netWatchBackendStart())
    {
        return false;
    }

    if (netWatchRefreshTaskHandle == nullptr)
    {
        if (xTaskCreate(netWatchRefreshTask, "NetWatchRefresh", 2048, nullptr, 1, &netWatchRefreshTaskHandle) != pdPASS)
        {
            netWatchRefreshTaskHandle = nullptr;
            netWatchBackendStop();
            Serial.println("[NetWatch] UI start failed: could not create refresh worker");
            return false;
        }
    }
    netWatchRefreshActive.store(true);
    xTaskNotifyGive(netWatchRefreshTaskHandle);
    bindNetWatchButtons();
    return true;
}

void restoreNetWatchUI()
{
    configASSERT(isRuntimeUiTask());
    netWatchRefreshActive.store(false);
    if (netWatchRefreshTaskHandle != nullptr)
        xTaskNotifyGive(netWatchRefreshTaskHandle);
    netWatchBackendStop();
    destroyNetWatchUI();
    clearNetWatchButtons();
    if (lv_menu_screen != nullptr)
        lv_obj_clear_flag(lv_menu_screen, LV_OBJ_FLAG_HIDDEN);
    if (buttonK1 != nullptr)
    {
        buttonK1->pressedFunction = []()
        { toggleMainMenuHeader(); };
        buttonK1->releasedFunction = nullptr;
        buttonK1->downFunction = nullptr;
    }
    initMainMenuButtons(buttonK2, buttonK3, buttonK4);
    setMainMenuActive(true);
}

void processNetWatchInput(int8_t direction)
{
    postRuntimeUiMessage(RuntimeUiMessageType::NetWatchInput,
                         static_cast<uint8_t>(direction));
}

void processNetWatchUiInput(int8_t direction)
{
    configASSERT(isRuntimeUiTask());
    if (direction == 0)
        netWatchPage = netWatchPage == 0 ? 1 : 0;
    else
    {
        int next = static_cast<int>(netWatchPage) + (direction > 0 ? 1 : -1);
        if (next < 0)
            next = 1;
        if (next > 1)
            next = 0;
        netWatchPage = static_cast<uint8_t>(next);
    }
    setNetWatchPage(netWatchPage);
}
