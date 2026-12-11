// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../core/lifecycle.h"
#include "discovery.h"
#include "network.h"

enum {
    DISCOVERY_LISTEN_PERIOD = 1000,
    DISCOVERY_BROADCAST_PERIOD = 1000,
    ESTABLISH_CONNECTIONS_PERIOD = 1000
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

static void establishConnectionsWithDiscoveredNodes() {
    typed(Treemap*, In6Addr, DiscoveryDiscoveredNode* restrict) discoveredNodesMap = discoveryDiscoveredNodes();
    treemapPrint(discoveredNodesMap);
    treemapDestroy(discoveredNodesMap);
}

void networkLoopBody() {
    static ulong lastDiscoveryListen = 0, lastDiscoveryBroadcast = 0, lastEstablishConnections;
    runPeriodically(&lastDiscoveryListen, DISCOVERY_LISTEN_PERIOD, discoveryListen);
    runPeriodically(&lastDiscoveryBroadcast, DISCOVERY_BROADCAST_PERIOD, discoveryBroadcast);
    runPeriodically(&lastEstablishConnections, ESTABLISH_CONNECTIONS_PERIOD, establishConnectionsWithDiscoveredNodes);
}

void networkQuit() {
    assert(gInitialized);
    gInitialized = false;

    discoveryQuit();
}
