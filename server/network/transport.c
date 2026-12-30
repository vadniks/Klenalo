// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/collections/treemap.h"
#include "../../common/collections/deque.h"
#include "../../common/collections/vector.h"
#include "transport.h"

// QUIC, MTP inspired application-level message-oriented point-to-multipoint-like mesh-network transport protocol

void transportInit(const unsigned interfaceIndex) {

}

int transportTick(const int socket) {
    return 0;
}

int transportCreateSocket(const In6Addr listenedAddress, const ushort listenedPort) {
    return 0;
}

void transportDiscoveryBroadcastReceived(const Endpoint* restrict const endpoint) {

}

#undef transportSend
short transportSend(const int socket, const void* restrict const buffer, const ushort buffSize, const Endpoint* restrict const endpoints) {
    return 0;
}

bool transportHasPendingReceivedPackets(const int socket) {
    return false;
}

short transportReceive(const int socket, void* restrict const buffer, const ushort buffSize, Endpoint* restrict const endpoint) {
    return 0;
}

testfun void $transportSimulatePacketsLoss() {

}

testfun void $transportSimulatePacketsDelayed() {

}

void transportQuit() {

}
