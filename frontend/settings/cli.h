/*
 * libgcfrontend: GBI .cli import. A .cli file holds Game Boy Interface's
 * command line, one argument per line (gbi-notes/06 §3): "--format=custom",
 * "--scan-mode=progressive", ... up to a "--" line, after which come
 * positional arguments and "##" comments. The options both programs have
 * an equivalent for are mapped onto settings; the rest are reported as
 * ignored, with the reason.
 *
 * Tolerates what trips GBI up (gbi-notes/09 §5): a missing final newline,
 * CRLF line ends, spaces around arguments, and an option's value on the
 * line after it.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 */

#ifndef GCF_CLI_H
#define GCF_CLI_H

#include <stdbool.h>
#include <stddef.h>
#include "options.h"

/* Called once per argument (or part of one: a --scan-mode token, a
 * --format modifier). applied: mapped onto a setting; detail says onto
 * what, or why not. */
typedef void (*cli_note_t)(void *user, bool applied, const char *arg, const char *detail);

typedef struct {
	unsigned applied, ignored;
} cli_result_t;

/*
 * Imports text (len bytes, need not end in a newline) into opts. name is
 * the file's name: a gbisr-* or gbihf-* file first selects the Speedrun or
 * High-Fidelity profile (presets.h, when PresetsInit was called with these
 * opts), as those editions' own defaults sit under their presets. The
 * display preset is set to none, then matched again afterwards.
 */
cli_result_t CLIImport(const option_t *opts, unsigned count, const char *name, const char *text, size_t len,
	cli_note_t note, void *user);

#endif /* GCF_CLI_H */
