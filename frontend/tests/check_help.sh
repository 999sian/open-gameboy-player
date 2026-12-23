#!/bin/sh
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
# Fails, listing them, when an option key in the given settings.c tables has
# no sentence in frontend/settings/help.c.
# usage: check_help.sh <settings.c>...
help="$(dirname "$0")/../settings/help.c"
keys=$(grep -ho '^\s*{ "[a-z0-9_]*",\s*"' "$@" | grep -o '"[a-z0-9_]*"' | sort -u)
missing=""
n=0
for k in $keys; do
	n=$((n + 1))
	grep -q "{ $k," "$help" || missing="$missing $k"
done
if [ -n "$missing" ]; then
	echo "help: no sentence for:$missing"
	exit 1
fi
echo "help: $n keys covered"
