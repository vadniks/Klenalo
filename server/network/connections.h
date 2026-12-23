// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../../common/collections/treemap.h"

void connectionsInit(unsigned interfaceIndex);
void connectionsTryConnectToNodes(typed(Treemap* restrict, In6Addr, DiscoveredNode* restrict) nodesMap);
void connectionsListen();
void connectionsQuit();
