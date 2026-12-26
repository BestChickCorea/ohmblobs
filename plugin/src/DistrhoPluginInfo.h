/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs as a VST3 / AU instrument (DPF: plugin/dpf). The whole pet: it hears the DAW's notes on its keys, sings
 * back as audio, shows its screen and panel, and is saved with the project. */
#ifndef DISTRHO_PLUGIN_INFO_H_INCLUDED
#define DISTRHO_PLUGIN_INFO_H_INCLUDED

#define DISTRHO_PLUGIN_BRAND    "BestChickCorea"
#define DISTRHO_PLUGIN_NAME     "Ohmblobs"
#define DISTRHO_PLUGIN_URI      "https://github.com/BestChickCorea/ohmblobs"
#define DISTRHO_PLUGIN_CLAP_ID  "com.bestchickcorea.ohmblobs"

#define DISTRHO_PLUGIN_BRAND_ID  BcCo
#define DISTRHO_PLUGIN_UNIQUE_ID Ohmb

#define DISTRHO_PLUGIN_HAS_UI          1
#define DISTRHO_PLUGIN_IS_SYNTH        1
#define DISTRHO_PLUGIN_IS_RT_SAFE      1
#define DISTRHO_PLUGIN_NUM_INPUTS      0
#define DISTRHO_PLUGIN_NUM_OUTPUTS     2
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT 1
#define DISTRHO_PLUGIN_WANT_STATE      1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1   /* (the window asks its plugin whether it has the pet) */

#define DISTRHO_PLUGIN_AU_TYPE         aumu
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Instrument|Synth"
#define DISTRHO_PLUGIN_CLAP_FEATURES   "instrument", "synthesizer", "stereo"

#define DISTRHO_UI_USE_NANOVG       1
#define DISTRHO_UI_USER_RESIZABLE   1
#define DISTRHO_UI_FILE_BROWSER     0
#define DISTRHO_UI_DEFAULT_WIDTH    780
#define DISTRHO_UI_DEFAULT_HEIGHT   620

#endif
