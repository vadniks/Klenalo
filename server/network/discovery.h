// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "shared.h"
#include "../../common/collections/treemap.h"

void discoveryInit();
void discoveryListen();
void discoveryBroadcast();
unsigned discoveryInterfaceIndex();
typed(Treemap*, In6Addr, DiscoveredNode* restrict) discoveryDiscoveredNodes(); // TODO: rename
void discoveryQuit();
