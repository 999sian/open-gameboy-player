/*
 * libgcfrontend: one-line explanations of the settings (help.h).
 *
 * Copyright (c) 2026 Open GameBoy Player contributors.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include <string.h>
#include "help.h"

/* What each setting does, in a line. Both programs' keys; checked by
 * tests/check_help.sh. Keep each under 70 characters. */
const options_help_t options_help[] = {
	/* Profiles */
	{ "profile",           "A bundle of picture settings: Standard, Speedrun or High-Fidelity." },
	{ "display",           "Sets the video mode for your TV, scaler or HDMI adapter." },

	/* Video */
	{ "scan_mode",         "Auto: 480p if Swiss or the console was using it, else 480i." },
	{ "video_timing",      "Refresh rate: the Game Boy's own 59.73 Hz, or your TV's." },
	{ "clock2x",           "54 MHz video clock. Sharper on HDMI adapters with GCVideo 3+." },
	{ "size2x",            "Twice the pixels per line. Use with the 54 MHz clock." },
	{ "aspect",            "TV shape. Auto: 16:9 with 480p or HD, else 4:3." },
	{ "strobe",            "Black frames between pictures for clearer motion (120 Hz)." },
	{ "clock_lock",        "Less lag and no drift. Turn off if the TV loses the picture." },
	{ "video_buffers",     "Fewer buffers: less lag. More: smoother if frames run late." },
	{ "vfilter",           "Softens the picture between lines when it is copied out." },
	{ "colourspace",       "How colours are encoded. Leave on the default unless told." },
	{ "colour_output",     "Who draws the picture: the GPU (fast) or the CPU (exact)." },
	{ "chroma_location",   "Where colour samples sit. Only matters for exact colour work." },

	/* Picture */
	{ "screen",            "How big the picture is: Normal, Full or Stretched to the screen." },
	{ "filter",            "Smoothing or pixel-art upscaling (Scale2x, Scale3x, Eagle)." },
	{ "scaler",            "How the picture is scaled up to the screen." },
	{ "dither",            "Hides colour banding from the GameCube's 6-bit output." },
	{ "interpolation",     "Blends frames so motion is smooth when rates don't match." },
	{ "blend",             "Leaves a faint trail like a real Game Boy LCD." },
	{ "auto_lcd",          "Game Boy Color or Advance screen colours, to suit the cartridge." },
	{ "colour_profile",    "Matches the colours of a real Game Boy screen." },
	{ "profile_intent",    "How colours outside the screen's range are brought in." },
	{ "offset_x",          "Moves the picture left or right, to centre it on a CRT." },
	{ "offset_y",          "Moves the picture up or down, to centre it on a CRT." },
	{ "scaled_size",       "Whole TV lines per Game Boy pixel, as many as fit. Overrides size." },
	{ "cropped_size",      "Limits what is shown, e.g. title-safe or just the Game Boy screen." },
	{ "picture_border",    "Keeps a clear border above and below the picture." },
	{ "gb_crop",           "In GB mode, show only the 160x144 Game Boy picture." },
	{ "osd",               "Shows messages and the speed on screen." },
	{ "speed_check",       "Shows who is slow. While things move, 60/60 is full speed." },
	{ "input_viewer",      "Shows the buttons you press, for videos and speedruns." },
	{ "frame_counter",     "Shows a frame count, for speedruns." },

	/* Game Boy */
	{ "model",             "Which console to be: Game Boy, Color, Advance or Super GB." },
	{ "auto_sgb_cgb",      "In Auto, play games made for both on a Super Game Boy." },
	{ "border",            "Show Super Game Boy borders around the picture." },
	{ "color_correction",  "Makes Game Boy Color colours look as on the real screen." },
	{ "dmg_palette",       "Colours for original Game Boy games." },
	{ "cgb_revision",      "Which Game Boy Color chip to copy. Rarely matters." },
	{ "agb_revision",      "Which Game Boy Advance chip to copy. Rarely matters." },
	{ "rtc_mode",          "Game clocks follow the GameCube's clock, or play time only." },
	{ "light_temperature", "Warm or cool light on the screen, as on a real Game Boy." },
	{ "frame_blending",    "Mixes frames to show flicker effects as the LCD did." },
	{ "rewind",            "How far back C-stick left can rewind. Off saves memory." },
	{ "fast_forward",      "How fast fast-forward runs." },
	{ "fast_forward_mode", "Hold the button to fast-forward, or press to toggle it." },
	{ "fast_forward_audio","Play sound while fast-forwarding, or mute it." },
	{ "slow_motion",       "How slow slow motion runs." },

	/* Controls */
	{ "rumble",            "Use the controller's rumble when a game asks for it." },
	{ "run_ahead",         "Hides input lag by running ahead. Costs speed." },
	{ "socd",              "What happens when opposite directions are held together." },
	{ "poll",              "How often controllers are read. Higher: less lag." },
	{ "reset_hold",        "The shortest time the game stays off after a reset." },
	{ "cart_watch",        "Cuts the power when the cartridge is taken out during play." },
	{ "gb_lr",             "Whether L and R reach games in Game Boy mode." },
	{ "map_a",             "The GameCube button for the Game Boy's A." },
	{ "map_b",             "The GameCube button for the Game Boy's B." },
	{ "map_select",        "The GameCube button for Select." },
	{ "map_start",         "The GameCube button for Start." },
	{ "map_turbo_a",       "A button that presses A over and over while held." },
	{ "map_turbo_b",       "A button that presses B over and over while held." },
	{ "turbo_rate",        "How fast turbo buttons repeat." },
	{ "map_fast_forward",  "The button for fast-forward." },
	{ "map_rewind",        "The button to hold for rewind." },
	{ "map_slow_motion",   "The button to hold for slow motion." },
	{ "map_screenshot",    "The button that saves a screenshot." },
	{ "map_record",        "The button that starts and stops audio recording." },

	/* Sound */
	{ "audio",             "Turns sound on or off." },
	{ "audio_window",      "How the Game Boy Player's sound is read. Try if it buzzes." },
	{ "audio_swap",        "Swaps the left and right speakers." },
	{ "audio_buffer",      "Bigger: fewer crackles. Smaller: less sound lag." },
	{ "highpass_filter",   "Removes the hum real Game Boys filter out." },
	{ "interference",      "Adds the buzz a real Game Boy's speaker makes." },
};

const unsigned options_help_count = sizeof options_help / sizeof options_help[0];

const char *OptionsHelp(const char *key)
{
	for (unsigned i = 0; i < options_help_count; i++)
		if (!strcmp(options_help[i].key, key))
			return options_help[i].text;
	return NULL;
}

unsigned OptionsSections(const option_t *opts, unsigned n, const char **out, unsigned max)
{
	unsigned count = 0;
	for (unsigned i = 0; i < n; i++) {
		const option_t *o = &opts[i];
		if (o->available && !o->available())
			continue;
		bool seen = false;
		for (unsigned j = 0; j < count; j++)
			seen |= !strcmp(out[j], o->section);
		if (!seen) {
			if (count == max)
				break;
			out[count++] = o->section;
		}
	}
	return count;
}
