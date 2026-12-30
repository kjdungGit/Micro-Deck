#include "Wallpaper.h"

#include <stdio.h>
#include <string.h>

#include "Apps/App.h"
#include "Global.h"
#include "battery.h"
#include "buttons.h"
#include "clock.h"
#include "Components/header.h"
#include "Components/mainMenu/screenMainMenu.h"
#include "Components/WallpaperSettingsMenu.h"
#include "Image_Assets/Wallpaper/Wallpaper_Nazuna.h"
#include "Image_Assets/Wallpaper/Wallpaper_BlueStones.h"
#include "runtime.h"

namespace
{
constexpr int32_t WALLPAPER_WIDTH = 128;
constexpr int32_t WALLPAPER_HEIGHT = 64;
constexpr uint32_t WALLPAPER_FRAME_INTERVAL_MS = 50;
constexpr size_t TEXT_OUTLINE_OFFSET_COUNT = 8;
constexpr uint8_t I1_PALETTE_BYTES = 8;
constexpr size_t WALLPAPER_FRAME_BYTES = WALLPAPER_WIDTH * WALLPAPER_HEIGHT / 8;

enum class WallpaperInput : int8_t
{
    Select,
    Up,
    Down,
    Back,
    Next
};

const lv_image_dsc_t *const WALLPAPERS[] = {
    &Wallpaper_Nazuna,
    &Wallpaper_BlueStones};
const char *const WALLPAPER_NAMES[] = {"NAZUNA", "BLUE STONES"};
const char *const TRANSITION_NAMES[] = {"DITHER", "SLIDE", "RANDOM"};
const char *const DURATION_NAMES[] = {"0.5S", "1S", "2S", "4S"};
const char *const INTERVAL_NAMES[] = {"5S", "10S", "15S", "30S"};
const char *const CLOCK_OPTIONS[] = {"OFF", "ON"};
constexpr uint16_t TRANSITION_DURATIONS_MS[] = {500, 1000, 2000, 4000};
constexpr uint16_t ROTATION_INTERVALS_SECONDS[] = {5, 10, 15, 30};
constexpr size_t WALLPAPER_COUNT = sizeof(WALLPAPERS) / sizeof(WALLPAPERS[0]);

constexpr int8_t TEXT_OUTLINE_OFFSETS[TEXT_OUTLINE_OFFSET_COUNT][2] = {
    {-1, -1}, {0, -1}, {1, -1},
    {-1, 0},            {1, 0},
    {-1, 1},  {0, 1},  {1, 1}};
constexpr uint8_t BAYER_4X4[16] = {
    0, 8, 2, 10,
    12, 4, 14, 6,
    3, 11, 1, 9,
    15, 7, 13, 5};

struct WallpaperTextLabel
{
    lv_obj_t *outline[TEXT_OUTLINE_OFFSET_COUNT] = {};
    lv_obj_t *label = nullptr;
};

lv_obj_t *wallpaperScreen = nullptr;
lv_obj_t *wallpaperImage = nullptr;
WallpaperTextLabel wallpaperClockLabel;
WallpaperTextLabel wallpaperK1Label;
WallpaperTextLabel wallpaperK2Label;
lv_timer_t *wallpaperTimer = nullptr;
size_t currentWallpaperIndex = 0;
uint32_t lastWallpaperChangeMs = 0;
bool wallpaperHeaderWasHidden = true;
bool wallpaperClockVisible = true;
bool wallpaperMenuOpen = false;
bool wallpaperSubmenuOpen = false;
bool wallpaperSettingsMenuReady = false;
WallpaperSettingsSection wallpaperSelectedSection = WallpaperSettingsSection::Image;
uint8_t wallpaperSelectedOption = 0;
uint8_t wallpaperTransition = 0;
uint8_t wallpaperDurationSelection = 1;
uint8_t wallpaperIntervalSelection = 2;
uint32_t wallpaperMenuOpenedMs = 0;
int8_t lastClockSecond = -1;
char wallpaperClockText[20] = {};
uint8_t wallpaperTransitionFrame[I1_PALETTE_BYTES + WALLPAPER_FRAME_BYTES] = {};
lv_image_dsc_t wallpaperTransitionImage = {};
uint8_t transitionFromIndex = 0;
uint32_t transitionStartedMs = 0;
bool transitionActive = false;
bool wallpaperChangedInMenu = false;

void showWallpaper(size_t index)
{
    transitionActive = false;
    currentWallpaperIndex = index % WALLPAPER_COUNT;
    lv_image_set_src(wallpaperImage, WALLPAPERS[currentWallpaperIndex]);
    lastWallpaperChangeMs = millis();
}

bool getWallpaperPixel(uint8_t imageIndex, int32_t x, int32_t y)
{
    const lv_image_dsc_t *const image = WALLPAPERS[imageIndex];
    if (image->header.cf != LV_COLOR_FORMAT_I1 ||
        image->header.w == 0 || image->header.h == 0 ||
        image->header.stride == 0 ||
        image->data_size < I1_PALETTE_BYTES + image->header.stride * image->header.h)
        return false;

    const int32_t sourceX = (x * image->header.w) / WALLPAPER_WIDTH;
    const int32_t sourceY = (y * image->header.h) / WALLPAPER_HEIGHT;
    const uint8_t *const pixels = image->data + I1_PALETTE_BYTES;
    const size_t byteIndex = static_cast<size_t>(sourceY) * image->header.stride + sourceX / 8;
    return (pixels[byteIndex] & (0x80U >> (sourceX % 8))) != 0;
}

bool randomTransitionPixel(uint8_t x, uint8_t y, uint16_t progress)
{
    uint32_t value = static_cast<uint32_t>(x) * 0x9E3779B9U;
    value ^= static_cast<uint32_t>(y) * 0x85EBCA6BU;
    value ^= value >> 16;
    value *= 0x7FEB352DU;
    value ^= value >> 15;
    return static_cast<uint16_t>(value >> 16) < progress;
}

void renderWallpaperTransition(uint32_t now)
{
    const uint32_t duration = TRANSITION_DURATIONS_MS[wallpaperDurationSelection];
    const uint32_t elapsed = now - transitionStartedMs;
    if (elapsed >= duration)
    {
        transitionActive = false;
        lv_image_set_src(wallpaperImage, WALLPAPERS[currentWallpaperIndex]);
        lastWallpaperChangeMs = now;
        return;
    }

    memset(
        wallpaperTransitionFrame + I1_PALETTE_BYTES,
        0,
        WALLPAPER_FRAME_BYTES);
    const uint16_t progress = static_cast<uint16_t>((elapsed * 65535U) / duration);
    const int32_t overwriteWidth = static_cast<int32_t>((elapsed * WALLPAPER_WIDTH) / duration);
    for (int32_t y = 0; y < WALLPAPER_HEIGHT; ++y)
    {
        for (int32_t x = 0; x < WALLPAPER_WIDTH; ++x)
        {
            bool pixelOn = false;
            if (wallpaperTransition == 1)
            {
                pixelOn = getWallpaperPixel(x < overwriteWidth ? currentWallpaperIndex : transitionFromIndex, x, y);
            }
            else if (wallpaperTransition == 2)
            {
                const bool useTarget = randomTransitionPixel(
                    static_cast<uint8_t>(x),
                    static_cast<uint8_t>(y),
                    progress);
                pixelOn = getWallpaperPixel(useTarget ? currentWallpaperIndex : transitionFromIndex, x, y);
            }
            else if (progress < 32768U)
            {
                const uint32_t fadeStep = (static_cast<uint32_t>(progress) * 16U) / 32768U;
                pixelOn = getWallpaperPixel(transitionFromIndex, x, y) &&
                          BAYER_4X4[(y % 4) * 4 + x % 4] >= fadeStep;
            }
            else
            {
                const uint32_t fadeStep =
                    (static_cast<uint32_t>(progress - 32768U) * 16U) / 32768U;
                pixelOn = getWallpaperPixel(currentWallpaperIndex, x, y) &&
                          BAYER_4X4[(y % 4) * 4 + x % 4] < fadeStep;
            }

            if (pixelOn)
            {
                const size_t offset =
                    I1_PALETTE_BYTES + static_cast<size_t>(y) * (WALLPAPER_WIDTH / 8) + x / 8;
                wallpaperTransitionFrame[offset] |= static_cast<uint8_t>(0x80U >> (x % 8));
            }
        }
    }
    lv_obj_invalidate(wallpaperImage);
}

void startWallpaperTransition(uint8_t target, uint32_t now)
{
    if (target >= WALLPAPER_COUNT || target == currentWallpaperIndex)
        return;

    transitionFromIndex = static_cast<uint8_t>(currentWallpaperIndex);
    currentWallpaperIndex = target;
    transitionStartedMs = now;
    transitionActive = true;
    lv_image_set_src(wallpaperImage, &wallpaperTransitionImage);
    renderWallpaperTransition(now);
}

void advanceWallpaper()
{
    startWallpaperTransition(
        static_cast<uint8_t>((currentWallpaperIndex + 1) % WALLPAPER_COUNT),
        millis());
}

void styleWallpaperText(lv_obj_t *label)
{
    if (label == nullptr)
        return;
    lv_obj_set_style_text_font(label, &fixed6, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(label, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
}

void styleWallpaperTextOutline(lv_obj_t *label)
{
    if (label == nullptr)
        return;
    lv_obj_set_style_text_font(label, &fixed6, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(label, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
}

WallpaperTextLabel createWallpaperTextLabel(
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height)
{
    WallpaperTextLabel label;
    for (size_t i = 0; i < TEXT_OUTLINE_OFFSET_COUNT; ++i)
    {
        lv_obj_t *outline = lv_label_create(parent);
        if (outline == nullptr)
            continue;

        lv_obj_set_pos(
            outline,
            x + TEXT_OUTLINE_OFFSETS[i][0],
            y + TEXT_OUTLINE_OFFSETS[i][1]);
        lv_obj_set_size(outline, width, height);
        styleWallpaperTextOutline(outline);
        label.outline[i] = outline;
    }

    label.label = lv_label_create(parent);
    if (label.label != nullptr)
    {
        lv_obj_set_pos(label.label, x, y);
        lv_obj_set_size(label.label, width, height);
        styleWallpaperText(label.label);
    }
    return label;
}

void setWallpaperText(const WallpaperTextLabel &label, const char *text)
{
    for (lv_obj_t *outline : label.outline)
    {
        if (outline != nullptr)
            lv_label_set_text(outline, text);
    }
    if (label.label != nullptr)
        lv_label_set_text(label.label, text);
}

void setWallpaperTextAlign(const WallpaperTextLabel &label, lv_text_align_t align)
{
    for (lv_obj_t *outline : label.outline)
    {
        if (outline != nullptr)
            lv_obj_set_style_text_align(outline, align, LV_PART_MAIN);
    }
    if (label.label != nullptr)
        lv_obj_set_style_text_align(label.label, align, LV_PART_MAIN);
}

void setWallpaperTextHidden(const WallpaperTextLabel &label, bool hidden)
{
    for (lv_obj_t *outline : label.outline)
    {
        if (outline == nullptr)
            continue;
        if (hidden)
            lv_obj_add_flag(outline, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_clear_flag(outline, LV_OBJ_FLAG_HIDDEN);
    }
    if (label.label == nullptr)
        return;
    if (hidden)
        lv_obj_add_flag(label.label, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(label.label, LV_OBJ_FLAG_HIDDEN);
}

void setWallpaperClock()
{
    const DateTime now = getNow();
    if (lastClockSecond == static_cast<int8_t>(now.second()))
        return;

    lastClockSecond = static_cast<int8_t>(now.second());
    snprintf(
        wallpaperClockText,
        sizeof(wallpaperClockText),
        "%02u:%02u:%02u %u%%",
        static_cast<unsigned>(now.hour()),
        static_cast<unsigned>(now.minute()),
        static_cast<unsigned>(now.second()),
        static_cast<unsigned>(getBatteryChargePercent()));
    setWallpaperText(wallpaperClockLabel, wallpaperClockText);
}

uint8_t getCurrentSectionOption()
{
    switch (wallpaperSelectedSection)
    {
    case WallpaperSettingsSection::Image:
        return static_cast<uint8_t>(currentWallpaperIndex);
    case WallpaperSettingsSection::Transition:
        return wallpaperTransition;
    case WallpaperSettingsSection::Duration:
        return wallpaperDurationSelection;
    case WallpaperSettingsSection::Interval:
        return wallpaperIntervalSelection;
    case WallpaperSettingsSection::Clock:
        return wallpaperClockVisible ? 1 : 0;
    case WallpaperSettingsSection::Count:
        return 0;
    }
    return 0;
}

uint8_t getSectionOptionCount()
{
    switch (wallpaperSelectedSection)
    {
    case WallpaperSettingsSection::Image:
        return static_cast<uint8_t>(WALLPAPER_COUNT);
    case WallpaperSettingsSection::Transition:
        return static_cast<uint8_t>(sizeof(TRANSITION_NAMES) / sizeof(TRANSITION_NAMES[0]));
    case WallpaperSettingsSection::Duration:
        return static_cast<uint8_t>(sizeof(DURATION_NAMES) / sizeof(DURATION_NAMES[0]));
    case WallpaperSettingsSection::Interval:
        return static_cast<uint8_t>(sizeof(INTERVAL_NAMES) / sizeof(INTERVAL_NAMES[0]));
    case WallpaperSettingsSection::Clock:
        return static_cast<uint8_t>(sizeof(CLOCK_OPTIONS) / sizeof(CLOCK_OPTIONS[0]));
    case WallpaperSettingsSection::Count:
        return 0;
    }
    return 0;
}

void refreshWallpaperSettingsMenu()
{
    const char *description = nullptr;
    const char *const *options = nullptr;
    uint8_t optionCount = 0;
    switch (wallpaperSelectedSection)
    {
    case WallpaperSettingsSection::Image:
        description = "Choose wallpaper";
        options = WALLPAPER_NAMES;
        optionCount = static_cast<uint8_t>(WALLPAPER_COUNT);
        break;
    case WallpaperSettingsSection::Transition:
        description = "Image change effect";
        options = TRANSITION_NAMES;
        optionCount = getSectionOptionCount();
        break;
    case WallpaperSettingsSection::Duration:
        description = "Effect duration";
        options = DURATION_NAMES;
        optionCount = getSectionOptionCount();
        break;
    case WallpaperSettingsSection::Interval:
        description = "Auto change delay";
        options = INTERVAL_NAMES;
        optionCount = getSectionOptionCount();
        break;
    case WallpaperSettingsSection::Clock:
        description = "Show clock overlay";
        options = CLOCK_OPTIONS;
        optionCount = getSectionOptionCount();
        break;
    case WallpaperSettingsSection::Count:
        return;
    }

    const WallpaperSettingsMenuData data = {
        description,
        options,
        optionCount,
        wallpaperSelectedOption};
    updateWallpaperSettingsMenu(data, wallpaperSelectedSection);
}

void openWallpaperSettingsMenu()
{
    wallpaperMenuOpen = true;
    wallpaperSubmenuOpen = false;
    wallpaperMenuOpenedMs = millis();
    wallpaperChangedInMenu = false;
    wallpaperSelectedSection = WallpaperSettingsSection::Image;
    wallpaperSelectedOption = getCurrentSectionOption();
    lv_obj_add_flag(wallpaperImage, LV_OBJ_FLAG_HIDDEN);
    setWallpaperTextHidden(wallpaperClockLabel, true);
    setWallpaperTextHidden(wallpaperK1Label, true);
    setWallpaperTextHidden(wallpaperK2Label, true);
    refreshWallpaperSettingsMenu();
    setWallpaperSettingsMenuVisible(true);
}

void openWallpaperSettingsSubmenu()
{
    wallpaperSelectedOption = getCurrentSectionOption();
    wallpaperSubmenuOpen = true;
    refreshWallpaperSettingsMenu();
    setWallpaperSettingsSubmenuVisible(true);
}

void closeWallpaperSettingsSubmenu()
{
    wallpaperSubmenuOpen = false;
    setWallpaperSettingsSubmenuVisible(false);
}

void closeWallpaperSettingsMenu()
{
    const uint32_t now = millis();
    wallpaperMenuOpen = false;
    wallpaperSubmenuOpen = false;
    setWallpaperSettingsMenuVisible(false);
    if (wallpaperChangedInMenu)
        showWallpaper(currentWallpaperIndex);
    else if (transitionActive)
    {
        transitionStartedMs += now - wallpaperMenuOpenedMs;
        renderWallpaperTransition(now);
    }
    else
    {
        lv_image_set_src(wallpaperImage, WALLPAPERS[currentWallpaperIndex]);
        lastWallpaperChangeMs = now;
    }
    lv_obj_clear_flag(wallpaperImage, LV_OBJ_FLAG_HIDDEN);
    setWallpaperTextHidden(wallpaperClockLabel, !wallpaperClockVisible);
    setWallpaperTextHidden(wallpaperK1Label, false);
    setWallpaperTextHidden(wallpaperK2Label, false);
    lastClockSecond = -1;
    setWallpaperClock();
    wallpaperChangedInMenu = false;
}

void applyWallpaperSetting()
{
    switch (wallpaperSelectedSection)
    {
    case WallpaperSettingsSection::Image:
        currentWallpaperIndex = wallpaperSelectedOption;
        wallpaperChangedInMenu = true;
        break;
    case WallpaperSettingsSection::Transition:
        wallpaperTransition = wallpaperSelectedOption;
        break;
    case WallpaperSettingsSection::Duration:
        wallpaperDurationSelection = wallpaperSelectedOption;
        break;
    case WallpaperSettingsSection::Interval:
        wallpaperIntervalSelection = wallpaperSelectedOption;
        break;
    case WallpaperSettingsSection::Clock:
        wallpaperClockVisible = wallpaperSelectedOption != 0;
        break;
    case WallpaperSettingsSection::Count:
        return;
    }

    refreshWallpaperSettingsMenu();
}

void wallpaperClockCallback(lv_timer_t *)
{
    if (wallpaperMenuOpen)
        return;

    const uint32_t now = millis();
    if (transitionActive)
        renderWallpaperTransition(now);
    else if (now - lastWallpaperChangeMs >=
        static_cast<uint32_t>(ROTATION_INTERVALS_SECONDS[wallpaperIntervalSelection]) * 1000U)
        advanceWallpaper();
    setWallpaperClock();
}

void createWallpaperScreen(lv_obj_t *parent)
{
    wallpaperScreen = lv_obj_create(parent);
    if (wallpaperScreen == nullptr)
        return;

    lv_obj_set_size(wallpaperScreen, WALLPAPER_WIDTH, WALLPAPER_HEIGHT);
    lv_obj_set_pos(wallpaperScreen, 0, 0);
    lv_obj_set_style_bg_color(wallpaperScreen, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(wallpaperScreen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(wallpaperScreen, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(wallpaperScreen, 0, LV_PART_MAIN);
    lv_obj_add_flag(wallpaperScreen, LV_OBJ_FLAG_IGNORE_LAYOUT);

    wallpaperImage = lv_image_create(wallpaperScreen);
    if (wallpaperImage == nullptr)
        return;
    lv_obj_set_size(wallpaperImage, WALLPAPER_WIDTH, WALLPAPER_HEIGHT);
    lv_obj_set_pos(wallpaperImage, 0, 0);
    lv_image_set_src(wallpaperImage, WALLPAPERS[currentWallpaperIndex]);

    wallpaperTransitionFrame[0] = 0x00;
    wallpaperTransitionFrame[1] = 0x00;
    wallpaperTransitionFrame[2] = 0x00;
    wallpaperTransitionFrame[3] = 0xFF;
    wallpaperTransitionFrame[4] = 0xFF;
    wallpaperTransitionFrame[5] = 0xFF;
    wallpaperTransitionFrame[6] = 0xFF;
    wallpaperTransitionFrame[7] = 0xFF;
    wallpaperTransitionImage.header.magic = LV_IMAGE_HEADER_MAGIC;
    wallpaperTransitionImage.header.cf = LV_COLOR_FORMAT_I1;
    wallpaperTransitionImage.header.flags = 0;
    wallpaperTransitionImage.header.w = WALLPAPER_WIDTH;
    wallpaperTransitionImage.header.h = WALLPAPER_HEIGHT;
    wallpaperTransitionImage.header.stride = WALLPAPER_WIDTH / 8;
    wallpaperTransitionImage.header.reserved_2 = 0;
    wallpaperTransitionImage.data_size = sizeof(wallpaperTransitionFrame);
    wallpaperTransitionImage.data = wallpaperTransitionFrame;
    wallpaperTransitionImage.reserved = nullptr;
    wallpaperTransitionImage.reserved_2 = nullptr;

    wallpaperClockLabel = createWallpaperTextLabel(wallpaperScreen, 0, 54, WALLPAPER_WIDTH, 10);
    setWallpaperTextAlign(wallpaperClockLabel, LV_TEXT_ALIGN_CENTER);

    wallpaperK2Label = createWallpaperTextLabel(wallpaperScreen, 2, 54, 24, 10);
    setWallpaperText(wallpaperK2Label, "2 x");

    wallpaperK1Label = createWallpaperTextLabel(wallpaperScreen, 104, 54, 24, 10);
    setWallpaperText(wallpaperK1Label, "1 .");
    setWallpaperTextAlign(wallpaperK1Label, LV_TEXT_ALIGN_RIGHT);
    wallpaperSettingsMenuReady = buildWallpaperSettingsMenu(wallpaperScreen);
}

void bindWallpaperButtons()
{
    buttonK1->pressedFunction = []()
    {
        postAppInput(static_cast<int8_t>(
            wallpaperMenuOpen ? WallpaperInput::Back : WallpaperInput::Select));
    };
    buttonK1->releasedFunction = []() {};
    buttonK1->downFunction = []() {};
    buttonK2->pressedFunction = []()
    {
        if (wallpaperMenuOpen)
            postAppInput(static_cast<int8_t>(WallpaperInput::Up));
        else
            App::closeActiveApp();
    };
    buttonK2->releasedFunction = []() {};
    buttonK2->downFunction = []() {};
    buttonK3->pressedFunction = []()
    {
        if (wallpaperMenuOpen)
            postAppInput(static_cast<int8_t>(WallpaperInput::Down));
        else
            postAppInput(static_cast<int8_t>(WallpaperInput::Next));
    };
    buttonK3->releasedFunction = []() {};
    buttonK3->downFunction = []() {};
    buttonK4->pressedFunction = []()
    {
        if (wallpaperMenuOpen)
            postAppInput(static_cast<int8_t>(WallpaperInput::Select));
    };
    buttonK4->releasedFunction = []() {};
    buttonK4->downFunction = []() {};
}
}

bool activateWallpaperUI()
{
    configASSERT(isRuntimeUiTask());
    if (wallpaperScreen == nullptr)
        createWallpaperScreen(lv_scr_act());

    if (wallpaperScreen == nullptr || wallpaperImage == nullptr ||
        wallpaperClockLabel.label == nullptr || !wallpaperSettingsMenuReady)
    {
        Serial.println("[Wallpaper] Failed to create the wallpaper screen");
        return false;
    }

    wallpaperMenuOpen = false;
    wallpaperClockVisible = true;
    lastClockSecond = -1;
    lastWallpaperChangeMs = millis();
    lv_image_set_src(wallpaperImage, WALLPAPERS[currentWallpaperIndex]);
    setWallpaperClock();
    lv_obj_clear_flag(wallpaperScreen, LV_OBJ_FLAG_HIDDEN);
    setWallpaperSettingsMenuVisible(false);
    lv_obj_clear_flag(wallpaperImage, LV_OBJ_FLAG_HIDDEN);
    setWallpaperTextHidden(wallpaperClockLabel, false);
    setWallpaperTextHidden(wallpaperK1Label, false);
    setWallpaperTextHidden(wallpaperK2Label, false);
    if (lv_menu_screen != nullptr)
        lv_obj_add_flag(lv_menu_screen, LV_OBJ_FLAG_HIDDEN);
    if (lv_header != nullptr)
    {
        wallpaperHeaderWasHidden = lv_obj_has_flag(lv_header, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lv_header, LV_OBJ_FLAG_HIDDEN);
    }

    if (wallpaperTimer == nullptr)
        wallpaperTimer = lv_timer_create(wallpaperClockCallback, WALLPAPER_FRAME_INTERVAL_MS, nullptr);
    if (wallpaperTimer == nullptr)
    {
        Serial.println("[Wallpaper] Failed to create the wallpaper clock timer");
        lv_obj_add_flag(wallpaperScreen, LV_OBJ_FLAG_HIDDEN);
        return false;
    }

    bindWallpaperButtons();
    return true;
}

void restoreWallpaperUI()
{
    configASSERT(isRuntimeUiTask());
    wallpaperMenuOpen = false;
    if (wallpaperTimer != nullptr)
    {
        lv_timer_delete(wallpaperTimer);
        wallpaperTimer = nullptr;
    }

    if (wallpaperScreen != nullptr)
        lv_obj_add_flag(wallpaperScreen, LV_OBJ_FLAG_HIDDEN);
    setWallpaperSettingsMenuVisible(false);
    if (lv_menu_screen != nullptr)
        lv_obj_clear_flag(lv_menu_screen, LV_OBJ_FLAG_HIDDEN);
    if (lv_header != nullptr && !wallpaperHeaderWasHidden)
        lv_obj_clear_flag(lv_header, LV_OBJ_FLAG_HIDDEN);

    if (buttonK1 != nullptr)
    {
        buttonK1->pressedFunction = []()
        { toggleMainMenuHeader(); };
        buttonK1->releasedFunction = []() {};
        buttonK1->downFunction = []() {};
    }
    initMainMenuButtons(buttonK3, buttonK2, buttonK4);
    setMainMenuActive(true);
}

void processWallpaperInput(int8_t direction)
{
    postRuntimeUiMessage(
        RuntimeUiMessageType::WallpaperInput,
        static_cast<uint8_t>(direction));
}

void processWallpaperUiInput(int8_t direction)
{
    configASSERT(isRuntimeUiTask());
    if (wallpaperClockLabel.label == nullptr || !wallpaperSettingsMenuReady)
        return;

    const WallpaperInput input = static_cast<WallpaperInput>(direction);
    switch (input)
    {
    case WallpaperInput::Select:
        if (wallpaperMenuOpen)
        {
            if (wallpaperSubmenuOpen)
                applyWallpaperSetting();
            else
                openWallpaperSettingsSubmenu();
        }
        else
            openWallpaperSettingsMenu();
        break;
    case WallpaperInput::Up:
    case WallpaperInput::Down:
        if (!wallpaperMenuOpen)
            return;
        {
            const uint8_t currentIndex = wallpaperSubmenuOpen
                                             ? wallpaperSelectedOption
                                             : static_cast<uint8_t>(wallpaperSelectedSection);
            const uint8_t itemCount = wallpaperSubmenuOpen
                                          ? getSectionOptionCount()
                                          : static_cast<uint8_t>(WallpaperSettingsSection::Count);
            const uint8_t nextIndex = input == WallpaperInput::Up
                                          ? static_cast<uint8_t>((currentIndex + itemCount - 1) % itemCount)
                                          : static_cast<uint8_t>((currentIndex + 1) % itemCount);
            if (wallpaperSubmenuOpen)
                wallpaperSelectedOption = nextIndex;
            else
            {
                wallpaperSelectedSection = static_cast<WallpaperSettingsSection>(nextIndex);
                wallpaperSelectedOption = getCurrentSectionOption();
            }
        }
        refreshWallpaperSettingsMenu();
        break;
    case WallpaperInput::Back:
        if (wallpaperMenuOpen)
        {
            if (wallpaperSubmenuOpen)
                closeWallpaperSettingsSubmenu();
            else
                closeWallpaperSettingsMenu();
        }
        break;
    case WallpaperInput::Next:
        if (!wallpaperMenuOpen)
            advanceWallpaper();
        break;
    default:
        break;
    }
}
