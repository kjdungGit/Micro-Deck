#pragma once

#include <stdint.h>

struct NetWatchSnapshot
{
    bool wifiAssociated;
    bool udpReachable;
    bool udpTargetConfigured;
    char ssid[33];
    char ip[16];
    char protocol[16];
    char connectionState[24];
    uint8_t bars;
    bool latencyValid;
    uint32_t latencyMs;
};

bool netWatchBackendStart();
void netWatchBackendStop();
NetWatchSnapshot netWatchBackendSnapshot();
