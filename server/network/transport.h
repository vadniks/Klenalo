// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../../common/defs.h"
#include "shared.h"

void transportInit(unsigned interfaceIndex);
unsigned transportUpdateInternals(int socket); // returns how many retransmissions have been done
int transportCreateSocket(In6Addr listenedAddress, int listenedPort); // both inquirer and listener
void transportDiscoveryBroadcastReceived(const Endpoint* restrict endpoint);
ushort transportSend(int socket, const void* restrict buffer, ushort size, const Endpoint* restrict endpoints);
#define transportSend(s, b, z, ...) transportSend(s, b, z, (const Endpoint restrict const[]) {__VA_ARGS__, {}})
ushort transportReceive(int socket, void* restrict buffer, ushort size, Endpoint* restrict endpoint);
void transportQuit();
