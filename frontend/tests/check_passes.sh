#!/bin/sh
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.
# Fails, listing them, when a GX drawing pass leaves something to the pass
# before it: the channel swap (red and blue changed places in the Accumulate
# filter when two pictures were filtered in one draw), or the constant of a
# TEV stage that uses one. Also when the swap is the wrong way round, or only
# comes after the pass has drawn. A function with several set-ups (one for
# each scaler, say) has each of them checked, and one that only changes the
# stages of another's has their constants checked.
cd "$(dirname "$0")/../video" || exit 1
awk '
function report(what) { printf "passes: %s (%s:%d) %s\n", name, file, line, what; bad = 1 }
function finish(  s, want) {
	if (line) {
		passes++
		# Only taking the source picture apart swaps red and blue.
		want = file == "gx_planar.c" || name == "GXPackedApplyYUV" ? "BLUE,GREEN,RED,ALPHA" : "RED,GREEN,BLUE,ALPHA"
		if (!swap) report("does not set the channel swap before it draws")
		else if (swap != want) report("has the channels as " swap ", not " want)
	} else line = konst
	for (s in konst_c) if (!(s in sel_c)) report("does not set the colour constant of " s)
	for (s in konst_a) if (!(s in sel_a)) report("does not set the alpha constant of " s)
	line = drawn = konst = 0; swap = ""
	split("", konst_c); split("", konst_a); split("", sel_c); split("", sel_a)
}
function stage(  t) { t = $0; sub(/^[^(]*\(/, "", t); sub(/,.*/, "", t); return t }
/^[a-z].*\)$/ { finish(); name = $0; sub(/\(.*/, "", name); sub(/.*[ *]/, "", name); file = FILENAME; sub(/.*\//, "", file); next }
/GX_SetNumTevStages/ { finish(); line = FNR }
/GX_Begin\(|GX_EndDispList\(|GX[A-Z][a-z]+Copy[A-Za-z]*\(/ { drawn = 1 }
/GX_SetTevSwapModeTable\(GX_TEV_SWAP0/ && !drawn { swap = $0; sub(/.*GX_TEV_SWAP0, */, "", swap); sub(/\).*/, "", swap); gsub(/GX_CH_| /, "", swap) }
/GX_SetTevKColorSel/ { sel_c[stage()] }
/GX_SetTevKAlphaSel/ { sel_a[stage()] }
/GX_SetTevColorIn.*GX_CC_KONST/ { konst_c[stage()]; if (!konst) konst = FNR }
/GX_SetTevAlphaIn.*GX_CA_KONST/ { konst_a[stage()]; if (!konst) konst = FNR }
END { finish(); if (bad) exit 1; print "passes: " passes " set their own state" }
' gx_*.c ../ui/ui_draw.c
