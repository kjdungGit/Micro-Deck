#include "NetWatchUI.h"

#include "../../Image_Assets/NetWatch/wifi_conn.h"

#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(fixed6);

namespace
{
constexpr int32_t SCREEN_WIDTH = 128;
constexpr int32_t SCREEN_HEIGHT = 64;
constexpr uint16_t CHART_POINT_COUNT = 24;
constexpr uint8_t LATENCY_DISPLAY_SAMPLE_COUNT = 5;

lv_obj_t *root = nullptr;
lv_obj_t *infoPage = nullptr;
lv_obj_t *graphPage = nullptr;
lv_obj_t *statusViewport = nullptr;
lv_obj_t *statusImage = nullptr;
lv_obj_t *ssidLabel = nullptr;
lv_obj_t *ipLabel = nullptr;
lv_obj_t *linkLabel = nullptr;
lv_obj_t *protocolLabel = nullptr;
lv_obj_t *udpLabel = nullptr;
lv_obj_t *stateLabel = nullptr;
lv_obj_t *barsValueLabel = nullptr;
lv_obj_t *latencyValueLabel = nullptr;
lv_obj_t *wifiDurationLabel = nullptr;
lv_obj_t *barsChart = nullptr;
lv_obj_t *latencyChart = nullptr;
lv_chart_series_t *barsSeries = nullptr;
lv_chart_series_t *latencySeries = nullptr;
bool barsHistory[CHART_POINT_COUNT]{};
bool latencyHistory[CHART_POINT_COUNT]{};
lv_timer_t *flashTimer = nullptr;
uint8_t activePage = 0;
bool flashVisible = true;
uint64_t latencySampleTotalMs = 0;
uint8_t latencySampleCount = 0;
uint8_t latencyFrameCount = 0;
bool displayedLatencyValid = false;
uint32_t displayedLatencyMs = 0;
uint32_t highestLatencyMs = 0;
bool wifiWasAssociated = false;
uint32_t wifiSessionStartedMs = 0;

lv_obj_t *createLabel(lv_obj_t *parent, int32_t x, int32_t y, int32_t width, int32_t height)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    lv_obj_set_style_text_font(label, &fixed6, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(label, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(label, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    return label;
}

void copyDisplayText(
    const char *source,
    size_t sourceCapacity,
    char *destination,
    size_t destinationCapacity)
{
    if (destinationCapacity == 0)
        return;

    size_t index = 0;
    if (source != nullptr)
    {
        while (index < sourceCapacity &&
               index + 1 < destinationCapacity &&
               source[index] != '\0')
        {
            const unsigned char character = static_cast<unsigned char>(source[index]);
            destination[index] = character >= 0x20 && character <= 0x7e
                                     ? static_cast<char>(character)
                                     : '?';
            ++index;
        }
    }
    destination[index] = '\0';
}

void stylePage(lv_obj_t *page)
{
    lv_obj_set_size(page, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_set_pos(page, 0, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(page, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(page, 0, LV_PART_MAIN);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *createChart(
    lv_obj_t *parent,
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t minimum,
    int32_t maximum,
    lv_chart_series_t **series)
{
    lv_obj_t *chart = lv_chart_create(parent);
    lv_obj_set_pos(chart, x, y);
    lv_obj_set_size(chart, width, 13);
    lv_obj_set_style_bg_opa(chart, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(chart, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(chart, 0, LV_PART_MAIN);
    lv_obj_set_style_line_width(chart, 1, LV_PART_ITEMS);
    lv_obj_set_style_width(chart, 1, LV_PART_INDICATOR);
    lv_obj_set_style_height(chart, 1, LV_PART_INDICATOR);
    lv_obj_clear_flag(chart, LV_OBJ_FLAG_SCROLLABLE);

    lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(chart, CHART_POINT_COUNT);
    lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, minimum, maximum);
    lv_chart_set_div_line_count(chart, 0, 0);
    lv_chart_set_update_mode(chart, LV_CHART_UPDATE_MODE_SHIFT);
    *series = lv_chart_add_series(chart, lv_color_white(), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(chart, *series, LV_CHART_POINT_NONE);
    lv_chart_hide_series(chart, *series, true);
    return chart;
}

void appendChartValue(
    lv_obj_t *chart,
    lv_chart_series_t *series,
    bool *validHistory,
    bool valid,
    int32_t value)
{
    for (uint16_t i = 1; i < CHART_POINT_COUNT; ++i)
        validHistory[i - 1] = validHistory[i];
    validHistory[CHART_POINT_COUNT - 1] = valid;

    lv_chart_set_next_value(chart, series, valid ? value : LV_CHART_POINT_NONE);

    bool hasLineSegment = false;
    for (uint16_t i = 1; i < CHART_POINT_COUNT; ++i)
    {
        if (validHistory[i - 1] && validHistory[i])
        {
            hasLineSegment = true;
            break;
        }
    }
    lv_chart_hide_series(chart, series, !hasLineSegment);
}

void updateStatusSprite(const NetWatchSnapshot &snapshot)
{
    if (statusImage == nullptr)
        return;

    uint8_t frame = 0;
    if (snapshot.wifiAssociated)
    {
        frame = snapshot.bars > 5 ? 5 : snapshot.bars;
    }
    lv_obj_set_pos(statusImage, 0, -static_cast<int32_t>(frame) * 14);

    const bool shouldFlash = frame > 0 && snapshot.wifiAssociated;
    if (shouldFlash && flashTimer == nullptr)
    {
        flashVisible = true;
        lv_obj_clear_flag(statusViewport, LV_OBJ_FLAG_HIDDEN);
        flashTimer = lv_timer_create(
            [](lv_timer_t *) {
                if (statusViewport == nullptr)
                    return;
                flashVisible = !flashVisible;
                if (flashVisible)
                    lv_obj_clear_flag(statusViewport, LV_OBJ_FLAG_HIDDEN);
                else
                    lv_obj_add_flag(statusViewport, LV_OBJ_FLAG_HIDDEN);
            },
            500,
            nullptr);
    }
    else if (!shouldFlash && flashTimer != nullptr)
    {
        lv_timer_delete(flashTimer);
        flashTimer = nullptr;
        flashVisible = true;
        lv_obj_clear_flag(statusViewport, LV_OBJ_FLAG_HIDDEN);
    }
    else if (!shouldFlash)
    {
        lv_obj_clear_flag(statusViewport, LV_OBJ_FLAG_HIDDEN);
    }
}


}

// Build the information page and the bars/latency chart page.
void buildNetWatchUI(lv_obj_t *parent)
{
    if (parent == nullptr)
        return;
    if (root != nullptr)
        destroyNetWatchUI();

    root = lv_obj_create(parent);
    if (root == nullptr)
        return;
    memset(barsHistory, 0, sizeof(barsHistory));
    memset(latencyHistory, 0, sizeof(latencyHistory));
    latencySampleTotalMs = 0;
    latencySampleCount = 0;
    latencyFrameCount = 0;
    displayedLatencyValid = false;
    displayedLatencyMs = 0;
    highestLatencyMs = 0;
    wifiWasAssociated = false;
    wifiSessionStartedMs = 0;
    lv_obj_set_size(root, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(root, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(root, 0, LV_PART_MAIN);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    infoPage = lv_obj_create(root);
    stylePage(infoPage);
    graphPage = lv_obj_create(root);
    stylePage(graphPage);
    lv_obj_add_flag(graphPage, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *infoTitle = createLabel(infoPage, 0, 0, 58, 10);
    lv_label_set_text(infoTitle, "NETWATCH");
    statusViewport = lv_obj_create(infoPage);
    lv_obj_set_size(statusViewport, 14, 14);
    lv_obj_set_pos(statusViewport, 112, 0);
    lv_obj_set_style_bg_opa(statusViewport, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(statusViewport, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(statusViewport, 0, LV_PART_MAIN);
    lv_obj_clear_flag(statusViewport, LV_OBJ_FLAG_SCROLLABLE);
    statusImage = lv_image_create(statusViewport);
    lv_image_set_src(statusImage, &wifi_conn);
    lv_obj_set_pos(statusImage, 0, 0);

    ssidLabel = createLabel(infoPage, 0, 13, SCREEN_WIDTH, 9);
    ipLabel = createLabel(infoPage, 0, 23, SCREEN_WIDTH, 9);
    linkLabel = createLabel(infoPage, 0, 33, 62, 9);
    protocolLabel = createLabel(infoPage, 62, 2, 48, 9);
    udpLabel = createLabel(infoPage, 0, 43, SCREEN_WIDTH, 9);
    stateLabel = createLabel(infoPage, 0, 53, SCREEN_WIDTH, 9);

    lv_obj_t *graphTitle = createLabel(graphPage, 0, 0, 104, 10);
    lv_label_set_text(graphTitle, "LIVE GRAPH 2/2");
    lv_label_set_text(createLabel(graphPage, 0, 14, 32, 9), "BARS");
    lv_label_set_text(createLabel(graphPage, 0, 31, 45, 9), "LATENCY");
    wifiDurationLabel = createLabel(graphPage, 0, 55, SCREEN_WIDTH, 9);
    barsChart = createChart(graphPage, 34, 12, 66, 0, 5, &barsSeries);
    latencyChart = createChart(
        graphPage,
        47,
        29,
        53,
        0,
        1,
        &latencySeries);
    lv_obj_set_style_line_width(latencyChart, 2, LV_PART_ITEMS);
    barsValueLabel = createLabel(graphPage, 103, 14, 25, 9);
    latencyValueLabel = createLabel(graphPage, 103, 31, 25, 9);

    lv_label_set_text(ssidLabel, "SSID: scanning...");
    lv_label_set_text(ipLabel, "Local_IP: --");
    lv_label_set_text(linkLabel, "WiFi: scanning");
    lv_label_set_text(protocolLabel, "--");
    lv_label_set_text(udpLabel, "Latency: not configured");
    lv_label_set_text(stateLabel, "Status: scanning / connecting");
    lv_label_set_text(barsValueLabel, "--");
    lv_label_set_text(latencyValueLabel, "--");
    lv_label_set_text(wifiDurationLabel, "WIFI --");
    setNetWatchPage(activePage);
}

// Refresh labels, five-frame latency average, and chart samples.
void updateNetWatchUI(const NetWatchSnapshot &snapshot)
{
    if (root == nullptr)
        return;

    char ssid[34];
    char ip[17];
    char protocol[17];
    char text[64];
    copyDisplayText(snapshot.ssid, sizeof(snapshot.ssid), ssid, sizeof(ssid));
    copyDisplayText(snapshot.ip, sizeof(snapshot.ip), ip, sizeof(ip));
    copyDisplayText(snapshot.protocol, sizeof(snapshot.protocol), protocol, sizeof(protocol));

    if (ssid[0] == '\0')
        lv_label_set_text(ssidLabel, "SSID: scanning...");
    else
    {
        snprintf(text, sizeof(text), "SSID: %.32s", ssid);
        lv_label_set_text(ssidLabel, text);
    }

    if (snapshot.wifiAssociated && ip[0] != '\0')
    {
        snprintf(text, sizeof(text), "Local_IP: %.15s", ip);
        lv_label_set_text(ipLabel, text);
    }
    else
        lv_label_set_text(
            ipLabel,
            snapshot.wifiAssociated ? "Local_IP: waiting for DHCP" : "Local_IP: --");

    lv_label_set_text(linkLabel, snapshot.wifiAssociated ? "WiFi: up" : "WiFi: scan/connect");
    if (snapshot.wifiAssociated && protocol[0] != '\0')
    {
        snprintf(text, sizeof(text), "%.15s", protocol);
        lv_label_set_text(protocolLabel, text);
    }
    else
        lv_label_set_text(protocolLabel, "unavailable");

    const bool latencyAvailable =
        snapshot.wifiAssociated && snapshot.udpTargetConfigured &&
        snapshot.udpReachable && snapshot.latencyValid;
    if (snapshot.wifiAssociated && !wifiWasAssociated)
        wifiSessionStartedMs = millis();
    else if (!snapshot.wifiAssociated)
        wifiSessionStartedMs = 0;
    wifiWasAssociated = snapshot.wifiAssociated;

    if (snapshot.wifiAssociated)
    {
        const uint32_t elapsedCentiseconds = (millis() - wifiSessionStartedMs) / 10;
        const uint32_t hours = elapsedCentiseconds / 360000;
        const uint32_t minutes = (elapsedCentiseconds / 6000) % 60;
        const uint32_t seconds = (elapsedCentiseconds / 100) % 60;
        const uint32_t centiseconds = elapsedCentiseconds % 100;
        snprintf(text, sizeof(text), "WIFI %02lu-%02lu-%02lu-%02lu",
                 static_cast<unsigned long>(hours),
                 static_cast<unsigned long>(minutes),
                 static_cast<unsigned long>(seconds),
                 static_cast<unsigned long>(centiseconds));
        lv_label_set_text(wifiDurationLabel, text);
    }
    else
        lv_label_set_text(wifiDurationLabel, "WIFI --");

    if (latencyAvailable)
    {
        const uint32_t plottedLatencyMs = snapshot.latencyMs == 0 ? 1 : snapshot.latencyMs;
        if (plottedLatencyMs > highestLatencyMs)
            highestLatencyMs = plottedLatencyMs;
    }
    if (latencyAvailable)
        latencySampleTotalMs += snapshot.latencyMs;
    else
    {
        latencySampleTotalMs = 0;
        latencySampleCount = 0;
    }
    if (latencyAvailable)
        ++latencySampleCount;
    ++latencyFrameCount;
    if (latencyFrameCount >= LATENCY_DISPLAY_SAMPLE_COUNT)
    {
        const int32_t latencyAxisMaximum = static_cast<int32_t>(
            highestLatencyMs >= static_cast<uint32_t>(INT32_MAX - 1)
                ? INT32_MAX
                : highestLatencyMs + 1);
        lv_chart_set_axis_range(latencyChart, LV_CHART_AXIS_PRIMARY_Y, 0, latencyAxisMaximum);
        displayedLatencyValid = latencySampleCount == LATENCY_DISPLAY_SAMPLE_COUNT;
        if (displayedLatencyValid)
            displayedLatencyMs = latencySampleTotalMs / LATENCY_DISPLAY_SAMPLE_COUNT;
        latencySampleTotalMs = 0;
        latencySampleCount = 0;
        latencyFrameCount = 0;

        if (!snapshot.udpTargetConfigured)
            lv_label_set_text(udpLabel, "Latency: not configured");
        else if (!snapshot.wifiAssociated)
            lv_label_set_text(udpLabel, "Latency: offline");
        else if (!displayedLatencyValid)
            lv_label_set_text(udpLabel, "Latency: unavailable");
        else
        {
            snprintf(text, sizeof(text), "Latency: %lums",
                     static_cast<unsigned long>(displayedLatencyMs));
            lv_label_set_text(udpLabel, text);
        }

        if (!displayedLatencyValid)
            lv_label_set_text(latencyValueLabel, "--");
        else if (displayedLatencyMs > 999)
            lv_label_set_text(latencyValueLabel, "999+");
        else
        {
            snprintf(text, sizeof(text), "%lu", static_cast<unsigned long>(displayedLatencyMs));
            lv_label_set_text(latencyValueLabel, text);
        }

        const int32_t chartLatency = displayedLatencyMs == 0
                                         ? 1
                                         : static_cast<int32_t>(displayedLatencyMs > INT32_MAX - 1
                                                                    ? INT32_MAX - 1
                                                                    : displayedLatencyMs);
        appendChartValue(
            latencyChart,
            latencySeries,
            latencyHistory,
            displayedLatencyValid,
            chartLatency);
        lv_chart_refresh(latencyChart);
    }

    if (snapshot.connectionState[0] != '\0')
    {
        snprintf(text, sizeof(text), "Status: %.23s", snapshot.connectionState);
        lv_label_set_text(stateLabel, text);
    }
    else if (!snapshot.wifiAssociated)
        lv_label_set_text(stateLabel, "Status: scanning / connecting");
    else if (ip[0] == '\0')
        lv_label_set_text(stateLabel, "Status: connected; waiting for IP");
    else if (!snapshot.udpTargetConfigured)
        lv_label_set_text(stateLabel, "Status: loopback probe not configured");
    else if (!snapshot.udpReachable)
        lv_label_set_text(stateLabel, "Status: loopback RTT unavailable");
    else
        lv_label_set_text(stateLabel, "Status: local loopback reachable");

    appendChartValue(
        barsChart,
        barsSeries,
        barsHistory,
        snapshot.wifiAssociated,
        static_cast<int32_t>(snapshot.bars > 5 ? 5 : snapshot.bars));
    if (snapshot.wifiAssociated)
    {
        snprintf(
            text,
            sizeof(text),
            "%u/5",
            static_cast<unsigned>(snapshot.bars > 5 ? 5 : snapshot.bars));
        lv_label_set_text(barsValueLabel, text);
    }
    else
        lv_label_set_text(barsValueLabel, "--");


    updateStatusSprite(snapshot);
    lv_chart_refresh(barsChart);
}

// Switch between connection details and live history graphs.
void setNetWatchPage(uint8_t page)
{
    const uint8_t nextPage = page == 0 ? 0 : 1;
    if (infoPage == nullptr || graphPage == nullptr)
        return;
    if (nextPage != activePage)
        Serial.printf("[NetWatch] Navigation: page %u\n", static_cast<unsigned>(nextPage + 1));
    activePage = nextPage;

    if (activePage == 0)
    {
        lv_obj_clear_flag(infoPage, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(graphPage, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(infoPage, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(graphPage, LV_OBJ_FLAG_HIDDEN);
    }
}

// Release page objects and reset histories for a clean reopen.
void destroyNetWatchUI()
{
    if (flashTimer != nullptr)
    {
        lv_timer_delete(flashTimer);
        flashTimer = nullptr;
    }
    if (root != nullptr)
        lv_obj_delete(root);

    root = nullptr;
    infoPage = nullptr;
    graphPage = nullptr;
    statusImage = nullptr;
    statusViewport = nullptr;
    ssidLabel = nullptr;
    ipLabel = nullptr;
    linkLabel = nullptr;
    protocolLabel = nullptr;
    udpLabel = nullptr;
    stateLabel = nullptr;
    barsValueLabel = nullptr;
    latencyValueLabel = nullptr;
    wifiDurationLabel = nullptr;
    barsChart = nullptr;
    latencyChart = nullptr;
    barsSeries = nullptr;
    latencySeries = nullptr;
    memset(barsHistory, 0, sizeof(barsHistory));
    memset(latencyHistory, 0, sizeof(latencyHistory));
    activePage = 0;
    flashVisible = true;
}
