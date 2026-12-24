// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../../common/defs.h"
#include "shared.h"

void transportInit(unsigned interfaceIndex);
unsigned transportUpdateInternals(int socket); // returns how many retransmissions have been done // TODO: rename to tick or just update?
int transportCreateSocket(In6Addr listenedAddress, int listenedPort); // both inquirer and listener
void transportDiscoveryBroadcastReceived(const Endpoint* restrict endpoint);
unsigned transportSend(int socket, const void* restrict buffer, ushort size, const Endpoint* restrict endpoints); // returns number of successful sendings
#define transportSend(s, b, z, ...) transportSend(s, b, z, (const Endpoint restrict const[]) {__VA_ARGS__, {}})
bool transportHasPendingReceivedPackets(int socket); // returns true whenever there's smth to give, even when they're still not ready to be handed out
ushort transportReceive(int socket, void* restrict buffer, ushort size, Endpoint* restrict endpoint); // actually size is expected to be XPACKET_BODY_MAX_SIZE
testfun void testTransportSimulatePacketsLoss();
testfun void testTransportSimulatePacketsDelayed();
void transportQuit();
