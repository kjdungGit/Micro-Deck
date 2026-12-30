#include "NetWatchBackend.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include "esp_wifi.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <atomic>
#include <string.h>

#if !__has_include("Credentials.c")
#error "NetWatch: copy src/Apps/NetWatch/Credentials.example.c to src/Apps/NetWatch/Credentials.c and set target_wifi_connect/target_wifi_cred."
#endif
#include "Credentials.h"

namespace
{
// Profile persistence and backend-owned state.
constexpr char WIFI_PREFERENCES_NAMESPACE[] = "netwatch";
constexpr char WIFI_PROFILE_KEY[] = "profile";
constexpr uint8_t WIFI_PROFILE_VERSION = 1;
constexpr size_t WIFI_SSID_STORAGE = 33;
constexpr size_t WIFI_PASSWORD_STORAGE = 65;

struct SavedWifiProfile
{
    uint8_t version;
    char ssid[WIFI_SSID_STORAGE];
    char password[WIFI_PASSWORD_STORAGE];
};

SemaphoreHandle_t snapshotMutex = nullptr;
TaskHandle_t backendTask = nullptr;
NetWatchSnapshot snapshot{};
std::atomic<bool> backendActive{false};
std::atomic<bool> backendCleanupPending{false};
std::atomic<bool> backendNeedsSetup{false};
WiFiUDP loopbackUdp;
bool udpStarted = false;
uint32_t udpSequence = 0;
uint32_t udpSentAtMs = 0;
uint32_t udpNextProbeMs = 0;
bool udpAwaitingReply = false;
bool scanInProgress = false;
bool connectionAttemptInProgress = false;
bool wasAssociated = false;
uint32_t connectionAttemptStartedMs = 0;
uint32_t nextScanAttemptMs = 0;
uint8_t connectionAttempts = 0;
char activeSsid[WIFI_SSID_STORAGE]{};
char activePassword[WIFI_PASSWORD_STORAGE]{};
char localFallbackSsid[WIFI_SSID_STORAGE]{};
char localFallbackPassword[WIFI_PASSWORD_STORAGE]{};
bool activeProfileFromNvs = false;
bool localFallbackAvailable = false;
bool localFallbackAttempted = false;
bool credentialsStoredInNvs = false;
bool credentialsSaveAttempted = false;

constexpr uint16_t LOOPBACK_UDP_PORT = 19427;
constexpr uint32_t UDP_TIMEOUT_MS = 250;
constexpr uint32_t NETWORK_SAMPLE_INTERVAL_MS = 50;
constexpr uint32_t LOOPBACK_PROBE_INTERVAL_MS = 50;

void publishSnapshot(const NetWatchSnapshot &next);
void copyText(char *dst, size_t size, const char *src);

// Scan asynchronously and start a connection attempt when results are ready.
void startAsyncScan(uint32_t now)
{
    if (scanInProgress || now < nextScanAttemptMs)
        return;
    const int16_t result = WiFi.scanNetworks(true);
    scanInProgress = result == WIFI_SCAN_RUNNING || result >= 0;
    connectionAttemptInProgress = false;
    if (!scanInProgress)
    {
        nextScanAttemptMs = now + 5000;
        Serial.printf("[NetWatch] Wi-Fi scan start failed (code=%d); retrying in 5s\n", result);
    }

    NetWatchSnapshot next = netWatchBackendSnapshot();
    copyText(next.connectionState, sizeof(next.connectionState),
             scanInProgress ? "scanning" : "scan failed");
    publishSnapshot(next);
}

// Sample local UDP loopback RTT without blocking Wi-Fi state polling.
void measureLoopback()
{
    if (WiFi.status() != WL_CONNECTED)
    {
        if (udpStarted)
        {
            loopbackUdp.stop();
            udpStarted = false;
        }
        udpAwaitingReply = false;
        return;
    }

    if (!udpStarted)
        udpStarted = loopbackUdp.begin(LOOPBACK_UDP_PORT);
    if (!udpStarted)
    {
        return;
    }

    const uint32_t now = millis();
    if (udpAwaitingReply)
    {
        if (now - udpSentAtMs >= UDP_TIMEOUT_MS)
        {
            uint8_t discard[16];
            while (loopbackUdp.parsePacket() > 0)
            {
                while (loopbackUdp.available() > 0)
                {
                    const size_t remaining = static_cast<size_t>(loopbackUdp.available());
                    const size_t count = remaining < sizeof(discard) ? remaining : sizeof(discard);
                    if (loopbackUdp.read(discard, count) <= 0)
                        break;
                }
            }
            udpAwaitingReply = false;
            udpNextProbeMs = now + LOOPBACK_PROBE_INTERVAL_MS;
            NetWatchSnapshot next = netWatchBackendSnapshot();
            next.latencyValid = false;
            next.latencyMs = 0;
            next.udpReachable = false;
            next.udpTargetConfigured = true;
            publishSnapshot(next);
        }
    }

    if (udpAwaitingReply)
    {
        const int packetSize = loopbackUdp.parsePacket();
        if (packetSize == 8)
        {
            uint8_t packet[8]{};
            const int read = loopbackUdp.read(packet, sizeof(packet));
            if (read == 8 && packet[0] == 'N' && packet[1] == 'W')
            {
                const uint32_t sequence = static_cast<uint32_t>(packet[2]) |
                                          (static_cast<uint32_t>(packet[3]) << 8) |
                                          (static_cast<uint32_t>(packet[4]) << 16) |
                                          (static_cast<uint32_t>(packet[5]) << 24);
                if (sequence == udpSequence)
                {
                    NetWatchSnapshot next = netWatchBackendSnapshot();
                    next.latencyValid = true;
                    next.latencyMs = now - udpSentAtMs;
                    next.udpReachable = true;
                    next.udpTargetConfigured = true;
                    publishSnapshot(next);
                    udpAwaitingReply = false;
                }
            }
        }
        else if (packetSize > 0)
        {
            uint8_t discard[16];
            while (loopbackUdp.available() > 0)
            {
                const size_t remaining = static_cast<size_t>(loopbackUdp.available());
                const size_t count = remaining < sizeof(discard) ? remaining : sizeof(discard);
                if (loopbackUdp.read(discard, count) <= 0)
                    break;
            }
        }
    }

    if (!udpAwaitingReply && now >= udpNextProbeMs)
    {
        uint8_t discard[16];
        while (loopbackUdp.parsePacket() > 0)
        {
            while (loopbackUdp.available() > 0)
            {
                const size_t remaining = static_cast<size_t>(loopbackUdp.available());
                const size_t count = remaining < sizeof(discard) ? remaining : sizeof(discard);
                if (loopbackUdp.read(discard, count) <= 0)
                    break;
            }
        }
        ++udpSequence;
        udpSentAtMs = now;
        udpNextProbeMs = now + LOOPBACK_PROBE_INTERVAL_MS;
        udpAwaitingReply = true;
        uint8_t packet[8] = {'N', 'W',
                             static_cast<uint8_t>(udpSequence),
                             static_cast<uint8_t>(udpSequence >> 8),
                             static_cast<uint8_t>(udpSequence >> 16),
                             static_cast<uint8_t>(udpSequence >> 24),
                             0, 0};
        const bool packetStarted =
            loopbackUdp.beginPacket(IPAddress(127, 0, 0, 1), LOOPBACK_UDP_PORT);
        const size_t bytesWritten = packetStarted ? loopbackUdp.write(packet, sizeof(packet)) : 0;
        const bool packetSent = packetStarted &&
                                bytesWritten == sizeof(packet) &&
                                loopbackUdp.endPacket() == 1;
        if (!packetSent)
        {
            udpAwaitingReply = false;
            udpNextProbeMs = now + 5000;
            NetWatchSnapshot next = netWatchBackendSnapshot();
            next.latencyValid = false;
            next.latencyMs = 0;
            next.udpReachable = false;
            publishSnapshot(next);
        }
    }
}

// Share backend telemetry with the UI task through a short mutex-protected copy.
void publishSnapshot(const NetWatchSnapshot &next)
{
    if (snapshotMutex == nullptr)
        return;
    if (xSemaphoreTake(snapshotMutex, pdMS_TO_TICKS(20)) == pdTRUE)
    {
        snapshot = next;
        xSemaphoreGive(snapshotMutex);
    }
}

uint8_t rssiToBars(int32_t rssi)
{
    if (rssi >= -55) return 5;
    if (rssi >= -65) return 4;
    if (rssi >= -75) return 3;
    if (rssi >= -85) return 2;
    return 1;
}

void copyText(char *dst, size_t size, const char *src)
{
    if (size == 0)
        return;
    strncpy(dst, src ? src : "", size - 1);
    dst[size - 1] = '\0';
}

bool hasValidCredentialText(const char *text, size_t storageSize, size_t maxLength)
{
    if (text == nullptr || text[0] == '\0')
        return false;
    const char *terminator = static_cast<const char *>(memchr(text, '\0', storageSize));
    return terminator != nullptr &&
           static_cast<size_t>(terminator - text) <= maxLength;
}

// Read and validate the versioned NVS profile before selecting credentials.
bool readSavedWifiProfile(SavedWifiProfile &profile)
{
    Preferences storedPreferences;
    if (!storedPreferences.begin(WIFI_PREFERENCES_NAMESPACE, true))
    {
        return false;
    }

    const size_t storedLength = storedPreferences.getBytesLength(WIFI_PROFILE_KEY);
    if (storedLength != sizeof(profile))
    {
        storedPreferences.end();
        if (storedLength != 0)
        return false;
    }

    const size_t bytesRead = storedPreferences.getBytes(WIFI_PROFILE_KEY, &profile, sizeof(profile));
    storedPreferences.end();
    if (bytesRead != sizeof(profile) ||
        profile.version != WIFI_PROFILE_VERSION ||
        !hasValidCredentialText(profile.ssid, sizeof(profile.ssid), 32) ||
        !hasValidCredentialText(profile.password, sizeof(profile.password), 64))
    {
        return false;
    }
    return true;
}

// Prefer NVS and retain the local profile only as a bounded fallback.
bool loadConnectionProfile()
{
    const size_t localSsidLength = strlen(target_wifi_connect);
    const size_t localPasswordLength = strlen(target_wifi_cred);
    const bool localProfileValid =
        localSsidLength > 0 && localSsidLength <= 32 &&
        localPasswordLength > 0 && localPasswordLength <= 64;

    localFallbackAttempted = false;

    if (localProfileValid)
    {
        copyText(localFallbackSsid, sizeof(localFallbackSsid), target_wifi_connect);
        copyText(localFallbackPassword, sizeof(localFallbackPassword), target_wifi_cred);
    }
    else
    {
        localFallbackSsid[0] = '\0';
        localFallbackPassword[0] = '\0';
    }

    SavedWifiProfile storedProfile{};
    if (readSavedWifiProfile(storedProfile))
    {
        copyText(activeSsid, sizeof(activeSsid), storedProfile.ssid);
        copyText(activePassword, sizeof(activePassword), storedProfile.password);
        activeProfileFromNvs = true;
        credentialsStoredInNvs = true;
        credentialsSaveAttempted = true;
        localFallbackAvailable =
            localProfileValid &&
            (strcmp(localFallbackSsid, activeSsid) != 0 ||
             strcmp(localFallbackPassword, activePassword) != 0);
        return true;
    }

    if (!localProfileValid)
    {
        activeSsid[0] = '\0';
        activePassword[0] = '\0';
        localFallbackAvailable = false;
        return false;
    }

    copyText(activeSsid, sizeof(activeSsid), localFallbackSsid);
    copyText(activePassword, sizeof(activePassword), localFallbackPassword);
    activeProfileFromNvs = false;
    localFallbackAvailable = false;
    credentialsStoredInNvs = false;
    credentialsSaveAttempted = false;
    return true;
}

bool saveActiveWifiProfileToNvs()
{
    SavedWifiProfile profile{};
    profile.version = WIFI_PROFILE_VERSION;
    copyText(profile.ssid, sizeof(profile.ssid), activeSsid);
    copyText(profile.password, sizeof(profile.password), activePassword);

    Preferences storedPreferences;
    if (!storedPreferences.begin(WIFI_PREFERENCES_NAMESPACE, false))
    {
        return false;
    }
    const size_t bytesWritten =
        storedPreferences.putBytes(WIFI_PROFILE_KEY, &profile, sizeof(profile));
    storedPreferences.end();
    if (bytesWritten != sizeof(profile))
    {
        return false;
    }
    return true;
}

void selectLocalFallbackProfile()
{
    copyText(activeSsid, sizeof(activeSsid), localFallbackSsid);
    copyText(activePassword, sizeof(activePassword), localFallbackPassword);
    activeProfileFromNvs = false;
    localFallbackAvailable = false;
    localFallbackAttempted = true;
    credentialsStoredInNvs = false;
    credentialsSaveAttempted = false;
}

// Own Wi-Fi lifecycle, telemetry snapshots, and app-close cleanup.
void backendTaskLoop(void *)
{
    uint32_t lastNetworkSampleMs = 0;
    for (;;)
    {
        if (backendCleanupPending.load())
        {
            backendCleanupPending.store(false);
            if (udpStarted)
            {
                loopbackUdp.stop();
                udpStarted = false;
            }
            udpAwaitingReply = false;
            udpNextProbeMs = 0;
            scanInProgress = false;
            connectionAttemptInProgress = false;
            wasAssociated = false;
            copyText(Local_IP, sizeof(Local_IP), "");
            WiFi.scanDelete();
            WiFi.setAutoReconnect(false);
            WiFi.disconnect(true, false);
            Serial.println("[NetWatch] Wi-Fi decoupled during app cleanup");
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }

        if (backendNeedsSetup.exchange(false))
        {
            Serial.println("[NetWatch] Wi-Fi loading: scanning for configured network");
            scanInProgress = false;
            connectionAttemptInProgress = false;
            wasAssociated = false;
            connectionAttempts = 0;
            nextScanAttemptMs = 0;
            udpAwaitingReply = false;
            udpNextProbeMs = 0;
            WiFi.persistent(false);
            WiFi.mode(WIFI_STA);
            WiFi.setAutoReconnect(false);
            WiFi.disconnect(false, false);
            startAsyncScan(millis());
        }

        if (!backendActive.load())
        {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        const uint32_t now = millis();
        const bool associated = WiFi.status() == WL_CONNECTED;
        if (associated)
        {
            measureLoopback();
        }

        if (now - lastNetworkSampleMs >= NETWORK_SAMPLE_INTERVAL_MS)
        {
            lastNetworkSampleMs = now;
            NetWatchSnapshot next = netWatchBackendSnapshot();
            if (associated)
            {
                if (!wasAssociated)
                {
                    Serial.println("[NetWatch] Wi-Fi connection successful");
                    if (!credentialsStoredInNvs && !credentialsSaveAttempted)
                    {
                        credentialsSaveAttempted = true;
                        credentialsStoredInNvs = saveActiveWifiProfileToNvs();
                    }
                }
                wasAssociated = true;
                connectionAttemptInProgress = false;
                scanInProgress = false;
                connectionAttempts = 0;
                next.wifiAssociated = true;
                copyText(next.connectionState, sizeof(next.connectionState), "connected");
                copyText(next.ssid, sizeof(next.ssid), WiFi.SSID().c_str());
                const IPAddress localIp = WiFi.localIP();
                if (localIp[0] == 0)
                {
                    copyText(next.ip, sizeof(next.ip), "");
                    copyText(Local_IP, sizeof(Local_IP), "");
                    next.udpTargetConfigured = true;
                    next.udpReachable = false;
                    next.latencyValid = false;
                    next.latencyMs = 0;
                    copyText(next.connectionState, sizeof(next.connectionState), "waiting for IP");
                }
                else
                {
                    copyText(next.ip, sizeof(next.ip), localIp.toString().c_str());
                    copyText(Local_IP, sizeof(Local_IP), localIp.toString().c_str());
                    next.udpTargetConfigured = true;
                }

                wifi_ap_record_t ap{};
                const esp_err_t apInfoResult = esp_wifi_sta_get_ap_info(&ap);
                if (apInfoResult == ESP_OK)
                {
                    if (ap.phy_11n) copyText(next.protocol, sizeof(next.protocol), "802.11n");
                    else if (ap.phy_11g) copyText(next.protocol, sizeof(next.protocol), "802.11g");
                    else if (ap.phy_11b) copyText(next.protocol, sizeof(next.protocol), "802.11b");
                    else copyText(next.protocol, sizeof(next.protocol), "802.11");
                }
                else
                {
                    copyText(next.protocol, sizeof(next.protocol), "unavailable");
                }

                next.bars = rssiToBars(WiFi.RSSI());
                publishSnapshot(next);
            }
            else
            {
                next.wifiAssociated = false;
                next.bars = 0;
                next.latencyValid = false;
                next.latencyMs = 0;
                copyText(next.ip, sizeof(next.ip), "");
                copyText(Local_IP, sizeof(Local_IP), "");
                copyText(next.protocol, sizeof(next.protocol), "disconnected");
                next.udpReachable = false;
                next.udpTargetConfigured = false;
                if (wasAssociated)
                {
                    wasAssociated = false;
                    Serial.println("[NetWatch] Wi-Fi disconnected; clearing link metrics and retrying");
                    udpAwaitingReply = false;
                    udpNextProbeMs = 0;
                    if (udpStarted)
                    {
                        loopbackUdp.stop();
                        udpStarted = false;
                    }
                    copyText(next.connectionState, sizeof(next.connectionState), "disconnected");
                    connectionAttemptInProgress = false;
                    scanInProgress = false;
                    nextScanAttemptMs = now + 1000;
                }
                else if (connectionAttemptInProgress &&
                         now - connectionAttemptStartedMs >= 15000)
                {
                    WiFi.disconnect(false, false);
                    connectionAttemptInProgress = false;
                    if (activeProfileFromNvs && localFallbackAvailable && !localFallbackAttempted)
                    {
                        selectLocalFallbackProfile();
                        connectionAttempts = 0;
                        nextScanAttemptMs = now + 1000;
                        copyText(next.connectionState, sizeof(next.connectionState), "trying local fallback");
                    }
                    else
                    {
                        ++connectionAttempts;
                        nextScanAttemptMs = now + (connectionAttempts >= 3 ? 15000 : 5000);
                        Serial.printf("[NetWatch] Wi-Fi connection timed out; retry=%u delay=%us\n",
                                      static_cast<unsigned>(connectionAttempts),
                                      static_cast<unsigned>(connectionAttempts >= 3 ? 15 : 5));
                        copyText(next.connectionState, sizeof(next.connectionState), "connect failed");
                    }
                }

                if (scanInProgress)
                {
                    const int16_t scanResult = WiFi.scanComplete();
                    if (scanResult >= 0)
                    {
                        bool targetFound = false;
                        for (int16_t i = 0; i < scanResult; ++i)
                        {
                            if (WiFi.SSID(i) == activeSsid)
                            {
                                targetFound = true;
                                break;
                            }
                        }
                        WiFi.scanDelete();
                        scanInProgress = false;
                        if (targetFound)
                        {
                            WiFi.begin(activeSsid, activePassword);
                            connectionAttemptInProgress = true;
                            connectionAttemptStartedMs = now;
                            copyText(next.connectionState, sizeof(next.connectionState), "connecting");
                        }
                        else
                        {
                            WiFi.begin(activeSsid, activePassword);
                            connectionAttemptInProgress = true;
                            connectionAttemptStartedMs = now;
                            copyText(next.connectionState, sizeof(next.connectionState), "connecting directly");
                        }
                    }
                    else if (scanResult == WIFI_SCAN_FAILED)
                    {
                        Serial.println("[NetWatch] Wi-Fi scan failed; retrying in 5s");
                        scanInProgress = false;
                        WiFi.scanDelete();
                        copyText(next.connectionState, sizeof(next.connectionState), "scan failed");
                        nextScanAttemptMs = now + 5000;
                    }
                }

                publishSnapshot(next);
                if (!scanInProgress && !connectionAttemptInProgress)
                    startAsyncScan(now);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
}

// Start backend state and queue Wi-Fi loading on the worker.
bool netWatchBackendStart()
{
    if (backendActive.load())
    {
        return true;
    }

    if (!loadConnectionProfile())
    {
        Serial.println("[NetWatch] Backend start failed: configure a valid Wi-Fi profile in NVS or Credentials.c");
        return false;
    }
    if (snapshotMutex == nullptr)
        snapshotMutex = xSemaphoreCreateMutex();
    if (snapshotMutex == nullptr)
    {
        return false;
    }

    if (backendTask == nullptr)
    {
        if (xTaskCreate(backendTaskLoop, "NetWatchBackend", 4096, nullptr, 1, &backendTask) != pdPASS)
        {
            backendTask = nullptr;
            return false;
        }
    }
    Serial.println("[NetWatch] Wi-Fi loading started");

    NetWatchSnapshot initial{};
    copyText(initial.ssid, sizeof(initial.ssid), activeSsid);
    copyText(initial.protocol, sizeof(initial.protocol), "unavailable");
    copyText(initial.connectionState, sizeof(initial.connectionState), "scanning");
    publishSnapshot(initial);
    backendNeedsSetup.store(true);
    backendActive.store(true);
    return true;
}

// Stop sampling and disconnect the station on the backend worker.
void netWatchBackendStop()
{
    Serial.println("[NetWatch] Wi-Fi decoupling started");
    backendActive.store(false);
    backendCleanupPending.store(true);
    NetWatchSnapshot stopped{};
    publishSnapshot(stopped);
}

NetWatchSnapshot netWatchBackendSnapshot()
{
    NetWatchSnapshot copy{};
    if (snapshotMutex != nullptr && xSemaphoreTake(snapshotMutex, pdMS_TO_TICKS(20)) == pdTRUE)
    {
        copy = snapshot;
        xSemaphoreGive(snapshotMutex);
    }
    return copy;
}
