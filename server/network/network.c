// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../core/lifecycle.h"
#include "discovery.h"
#include "network.h"

enum {
    MASTER_PERIOD = 1000,
    DISCOVERY_LISTEN_PERIOD = MASTER_PERIOD,
    DISCOVERY_BROADCAST_PERIOD = MASTER_PERIOD
};

static bool gInitialized = false;

void networkInit() {
    assert(!gInitialized && lifecycleInitialized());
    gInitialized = true;

    discoveryInit();
}

bool networkInitialized() {
    return gInitialized;
}

void networkLoopBody() {
    assert(gInitialized);

    static ulong lastDiscoveryListen = 0, lastDiscoveryBroadcast = 0;
    runPeriodically(&lastDiscoveryListen, DISCOVERY_LISTEN_PERIOD, discoveryListen);
    runPeriodically(&lastDiscoveryBroadcast, DISCOVERY_BROADCAST_PERIOD, discoveryBroadcast);
}

void networkQuit() {
    assert(gInitialized);
    gInitialized = false;

    discoveryQuit();
}
