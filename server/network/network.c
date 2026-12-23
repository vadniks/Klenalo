// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../core/lifecycle.h"
#include "discovery.h"
#include "connections.h"
#include "network.h"

enum {
    MASTER_PERIOD = 1000,
    DISCOVERY_LISTEN_PERIOD = MASTER_PERIOD,
    DISCOVERY_BROADCAST_PERIOD = MASTER_PERIOD,
    // CONNECTIONS_ESTABLISH_PERIOD = MASTER_PERIOD,
    // CONNECTIONS_LISTEN_PERIOD = MASTER_PERIOD
};

static bool gInitialized = false;

void networkInit() {
    assert(!gInitialized && lifecycleInitialized());
    gInitialized = true;

    discoveryInit();
    // connectionsInit(discoveryInterfaceIndex());
}

bool networkInitialized() {
    return gInitialized;
}

// static void establishConnectionsWithDiscoveredNodes() {
//     typed(Treemap* restrict const, In6Addr, DiscoveredNode* restrict) discoveredNodesMap = discoveryDiscoveredNodes();
//     connectionsTryConnectToNodes(discoveredNodesMap);
//     treemapDestroy(discoveredNodesMap);
// }

void networkLoopBody() {
    assert(gInitialized);

    static ulong lastDiscoveryListen = 0, lastDiscoveryBroadcast = 0/*, lastConnectionsEstablish, lastConnectionsListen*/;
    runPeriodically(&lastDiscoveryListen, DISCOVERY_LISTEN_PERIOD, discoveryListen);
    runPeriodically(&lastDiscoveryBroadcast, DISCOVERY_BROADCAST_PERIOD, discoveryBroadcast);
    // TODO: deprecated: tcp in this case would be way too congested
    // runPeriodically(&lastConnectionsEstablish, CONNECTIONS_ESTABLISH_PERIOD, establishConnectionsWithDiscoveredNodes);
    // runPeriodically(&lastConnectionsListen, CONNECTIONS_LISTEN_PERIOD, connectionsListen);
}

void networkQuit() {
    assert(gInitialized);
    gInitialized = false;

    // connectionsQuit();
    discoveryQuit();
}
