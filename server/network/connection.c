// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "shared.h"
#include "network.h"
#include "connection.h"

static bool gInitialized = false;

void connectionInit() {
    assert(!gInitialized && networkInitialized());
    gInitialized = true;
}

void connectionQuit() {
    assert(gInitialized);
    gInitialized = false;
}
