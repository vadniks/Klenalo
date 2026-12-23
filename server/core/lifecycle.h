// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "../../common/defs.h"

typedef void (* LifecycleAsyncActionFunction)(void* restrict nullable);

void lifecycleInit();
bool lifecycleInitialized();
void lifecycleRunDeferred(LifecycleAsyncActionFunction function, void* restrict nullable parameter);
void lifecycleLoop();
void lifecycleQuit();
