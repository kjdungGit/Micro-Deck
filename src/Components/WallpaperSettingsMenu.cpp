#include "WallpaperSettingsMenu.h"

#include "Components/component_lib.h"

namespace
{
constexpr int32_t WALLPAPER_WIDTH = 128;
constexpr int32_t WALLPAPER_HEIGHT = 64;
constexpr int32_t SIDEBAR_WIDTH = 18;
constexpr int32_t SUBMENU_WIDTH = WALLPAPER_WIDTH - SIDEBAR_WIDTH;
constexpr int32_t SUBMENU_HIDDEN_X = WALLPAPER_WIDTH;
constexpr int32_t SUBMENU_VISIBLE_X = SIDEBAR_WIDTH;
constexpr int32_t SUBMENU_ANIMATION_STEP = 22;
constexpr uint8_t SECTION_COUNT = static_cast<uint8_t>(WallpaperSettingsSection::Count);
constexpr uint8_t MAX_OPTION_COUNT = 4;

const char *const SECTION_LABELS[SECTION_COUNT] = {
    "IMAGE", "TRANSITION", "DURATION", "INTERVAL", "CLOCK"};
const char *const SECTION_TITLES[SECTION_COUNT] = {
    "IMAGE", "TRANSITION", "DURATION", "INTERVAL", "CLOCK"};

lv_obj_t *settingsMenu = nullptr;
lv_obj_t *sectionRows[SECTION_COUNT] = {};
lv_obj_t *submenu = nullptr;
lv_obj_t *submenuTitle = nullptr;
lv_obj_t *submenuDescription = nullptr;
lv_obj_t *submenuRows[MAX_OPTION_COUNT] = {};
lv_timer_t *submenuAnimationTimer = nullptr;
bool submenuAnimationTargetVisible = false;
bool settingsMenuReady = false;

void styleMenuText(lv_obj_t *label)
{
    lv_obj_set_style_text_font(label, &fixed6, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_letter_space(label, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
}

void deleteSubmenuAnimation()
{
    if (submenuAnimationTimer != nullptr)
    {
        lv_timer_delete(submenuAnimationTimer);
        submenuAnimationTimer = nullptr;
    }
}

void animateSubmenu(lv_timer_t *timer)
{
    const int32_t currentX = lv_obj_get_x(submenu);
    const int32_t nextX = submenuAnimationTargetVisible
                              ? currentX - SUBMENU_ANIMATION_STEP
                              : currentX + SUBMENU_ANIMATION_STEP;
    const bool finished = submenuAnimationTargetVisible
                              ? nextX <= SUBMENU_VISIBLE_X
                              : nextX >= SUBMENU_HIDDEN_X;

    if (finished)
    {
        lv_obj_set_x(submenu, submenuAnimationTargetVisible
                                  ? SUBMENU_VISIBLE_X
                                  : SUBMENU_HIDDEN_X);
        if (!submenuAnimationTargetVisible)
            lv_obj_add_flag(submenu, LV_OBJ_FLAG_HIDDEN);
        submenuAnimationTimer = nullptr;
        lv_timer_delete(timer);
        return;
    }

    lv_obj_set_x(submenu, nextX);
}

void setSectionSelectionStyle(uint8_t row, bool selected)
{
    lv_obj_t *label = sectionRows[row];
    lv_obj_set_style_bg_opa(label, selected ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_color(label, selected ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_text_color(label, selected ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
}
}

bool buildWallpaperSettingsMenu(lv_obj_t *parent)
{
    if (settingsMenuReady)
        return true;

    settingsMenu = lv_obj_create(parent);
    if (settingsMenu == nullptr)
        return false;
    lv_obj_set_size(settingsMenu, WALLPAPER_WIDTH, WALLPAPER_HEIGHT);
    lv_obj_set_pos(settingsMenu, 0, 0);
    lv_obj_set_style_bg_color(settingsMenu, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(settingsMenu, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(settingsMenu, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(settingsMenu, 0, LV_PART_MAIN);
    lv_obj_clear_flag(settingsMenu, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(settingsMenu, LV_OBJ_FLAG_HIDDEN);

    for (uint8_t row = 0; row < SECTION_COUNT; ++row)
    {
        sectionRows[row] = lv_label_create(settingsMenu);
        if (sectionRows[row] == nullptr)
        {
            Serial.printf("[Wallpaper] Failed to create section row %u\n", row);
            return false;
        }
        lv_obj_set_pos(sectionRows[row], 0, 2 + row * 12);
        lv_obj_set_size(sectionRows[row], WALLPAPER_WIDTH, 9);
        styleMenuText(sectionRows[row]);
        lv_obj_set_style_pad_left(sectionRows[row], 2, LV_PART_MAIN);
        lv_obj_set_style_text_align(sectionRows[row], LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
        lv_label_set_text(sectionRows[row], SECTION_LABELS[row]);
    }

    submenu = lv_obj_create(settingsMenu);
    if (submenu == nullptr)
        return false;
    lv_obj_set_size(submenu, SUBMENU_WIDTH, WALLPAPER_HEIGHT);
    lv_obj_set_pos(submenu, SUBMENU_HIDDEN_X, 0);
    lv_obj_set_style_bg_color(submenu, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(submenu, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(submenu, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(submenu, 0, LV_PART_MAIN);
    lv_obj_clear_flag(submenu, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(submenu, LV_OBJ_FLAG_HIDDEN);

    submenuTitle = lv_label_create(submenu);
    submenuDescription = lv_label_create(submenu);
    if (submenuTitle == nullptr || submenuDescription == nullptr)
    {
        Serial.println("[Wallpaper] Failed to create submenu headings");
        return false;
    }
    lv_obj_set_pos(submenuTitle, 3, 2);
    lv_obj_set_size(submenuTitle, SUBMENU_WIDTH - 6, 8);
    styleMenuText(submenuTitle);
    lv_obj_set_pos(submenuDescription, 3, 12);
    lv_obj_set_size(submenuDescription, SUBMENU_WIDTH - 6, 8);
    styleMenuText(submenuDescription);

    lv_obj_t *submenuDivider = lv_line_create(submenu);
    if (submenuDivider == nullptr)
    {
        Serial.println("[Wallpaper] Failed to create the submenu divider");
        return false;
    }
    static lv_point_precise_t submenuDividerPoints[] = {
        {0, 10},
        {SUBMENU_WIDTH - 1, 10}};
    lv_line_set_points(submenuDivider, submenuDividerPoints, 2);
    lv_obj_set_style_line_color(submenuDivider, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_line_width(submenuDivider, 1, LV_PART_MAIN);

    for (uint8_t row = 0; row < MAX_OPTION_COUNT; ++row)
    {
        submenuRows[row] = lv_label_create(submenu);
        if (submenuRows[row] == nullptr)
        {
            Serial.printf("[Wallpaper] Failed to create submenu option %u\n", row);
            return false;
        }
        lv_obj_set_pos(submenuRows[row], 3, 22 + row * 10);
        lv_obj_set_size(submenuRows[row], SUBMENU_WIDTH - 6, 8);
        styleMenuText(submenuRows[row]);
        lv_obj_set_style_pad_left(submenuRows[row], 2, LV_PART_MAIN);
    }

    settingsMenuReady = true;
    return true;
}

void setWallpaperSettingsMenuVisible(bool visible)
{
    if (settingsMenu == nullptr)
        return;
    if (visible)
        lv_obj_clear_flag(settingsMenu, LV_OBJ_FLAG_HIDDEN);
    else
    {
        deleteSubmenuAnimation();
        if (submenu != nullptr)
        {
            lv_obj_add_flag(submenu, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_x(submenu, SUBMENU_HIDDEN_X);
        }
        lv_obj_add_flag(settingsMenu, LV_OBJ_FLAG_HIDDEN);
    }
}

void setWallpaperSettingsSubmenuVisible(bool visible)
{
    if (submenu == nullptr)
        return;

    deleteSubmenuAnimation();
    submenuAnimationTargetVisible = visible;
    if (visible)
    {
        lv_obj_clear_flag(submenu, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_x(submenu, SUBMENU_HIDDEN_X);
    }

    submenuAnimationTimer = lv_timer_create(animateSubmenu, 5, nullptr);
    if (submenuAnimationTimer != nullptr)
        return;

    Serial.println("[Wallpaper] Failed to create submenu animation timer");
    lv_obj_set_x(submenu, visible ? SUBMENU_VISIBLE_X : SUBMENU_HIDDEN_X);
    if (!visible)
        lv_obj_add_flag(submenu, LV_OBJ_FLAG_HIDDEN);
}

void updateWallpaperSettingsMenu(
    const WallpaperSettingsMenuData &data,
    WallpaperSettingsSection selectedSection)
{
    if (!settingsMenuReady)
        return;

    const uint8_t selectedRow = static_cast<uint8_t>(selectedSection);
    for (uint8_t row = 0; row < SECTION_COUNT; ++row)
        setSectionSelectionStyle(row, row == selectedRow);

    lv_label_set_text(submenuTitle, SECTION_TITLES[selectedRow]);
    lv_label_set_text(submenuDescription, data.description);
    for (uint8_t row = 0; row < MAX_OPTION_COUNT; ++row)
    {
        lv_obj_t *label = submenuRows[row];
        if (row >= data.optionCount)
        {
            lv_label_set_text(label, "");
            lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
            continue;
        }

        lv_label_set_text(label, data.options[row]);
        const bool selected = row == data.selectedOption;
        lv_obj_set_style_bg_opa(label, selected ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_bg_color(label, selected ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_text_color(label, selected ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
    }
}
