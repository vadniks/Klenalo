// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include <stdio.h>
#include "../common/defs.h"

int main() {
    setbuf(stdout, nullptr); // so printf output can be yielded on test fails, otherwise ctest truncates ignores stdout



    return 0;
}
