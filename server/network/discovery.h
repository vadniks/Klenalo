// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "shared.h"
#include "../../common/collections/treemap.h"

typedef struct {
    In6Addr address;
    bool verified;
} DiscoveryDiscoveredNode; // TODO: rename

void discoveryInit();
void discoveryListen();
void discoveryBroadcast();
typed(Treemap*, In6Addr, DiscoveryDiscoveredNode* restrict) discoveryDiscoveredNodes(); // TODO: rename
void discoveryQuit();
