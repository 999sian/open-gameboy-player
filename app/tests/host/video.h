/*
 * Open GameBoy Player tests: stands in for libgcfrontend's video.h, which
 * needs libogc2's video headers. This is all that session.c takes from it.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef HOST_VIDEO_H
#define HOST_VIDEO_H

#include <stdint.h>

uint32_t VideoMissedRefreshes(void);

#endif /* HOST_VIDEO_H */
