// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../../common/defs.h"
#include "shared.h"

void transportInit();
ulong transportSend(int socket, void* restrict buffer, ulong size, const Endpoint* restrict const* restrict endpoints);
#define transportSend(s, b, z, ...) transportSend(s, b, z, (const TransportEndpoint* restrict const[]) {__VA_ARGS__, nullptr})
ulong transportReceive(int socket, void* restrict buffer, ulong size, Endpoint* restrict endpoint);
void transportQuit();
