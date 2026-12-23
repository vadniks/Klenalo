// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "core/lifecycle.h"

// const int argc, const char* restrict const* restrict const argv, const char* restrict const* restrict const envp
int main() {
    lifecycleInit();
    lifecycleLoop();
    lifecycleQuit();
    return 0;
}
