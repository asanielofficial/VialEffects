/* Vial effect pack interface, format 2 (format 1 packs keep working).  License: MIT, so packs may use any license.
 *
 * A pack is a native library that exports ONE function, vial_effect_entry(). Everything is plain C: no C++ types,
 * exceptions or allocation-on-the-audio-thread cross this boundary. See docs of the host (VialFX, VialSynth) and
 * VialLauncher/docs/EFFECT_PACKS.md for the folder layout and effect.json.
 *
 * Threading: create/destroy/reset/loadState/saveState are called on a non-audio thread or while audio is stopped.
 * setParam and process are called on the audio thread, in that order, once per block (setParam may be called at
 * any time before process; the host sends every parameter that changed since the last block). Neither may allocate,
 * lock or block. A pack must not call back into the host except through VialEffectHost.log.
 *
 * Parameters: `index` is the position of the parameter in effect.json "params" (the host-owned "on" switch is not listed
 * there and is never passed). `value` is the value AFTER the host's scaling of the control, exactly what a built-in
 * effect's processor would receive: the control runs from min to max of the parameter, modulation is added, then the
 * "scale" is applied: kLinear v; kQuadratic v^2; kCubic v^3;
 * kQuartic v^4; kSquareRoot sqrt(v); kExponential 2^v; kIndexed the integer index. (Negative v for the power scales is
 * clamped to 0 first.) The "units"/"display_multiply" fields are display only. A pack therefore never scales itself.
 */
#ifndef VIAL_EFFECT_H
#define VIAL_EFFECT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VIAL_EFFECT_API_VERSION 2u   /* 2 adds the optional pack-drawn user interface (VialUi*, VialCanvas) */

#if defined(_WIN32)
  #define VIAL_EFFECT_EXPORT __declspec(dllexport)
#else
  #define VIAL_EFFECT_EXPORT __attribute__((visibility("default")))
#endif

typedef enum { VIAL_LOG_INFO = 0, VIAL_LOG_WARNING = 1, VIAL_LOG_ERROR = 2 } VialLogLevel;

/* Passed to create(). The only call a pack may make into the host. Valid until destroy(). May be NULL fields. */
typedef struct VialEffectHost {
  uint32_t struct_size;                                            /* sizeof(VialEffectHost) */
  void* context;
  void (*log)(void* context, int level, const char* message);       /* not for the audio thread */
} VialEffectHost;

typedef void* VialEffectInstance;

/* ---------------------------------------------------------------------------------------------------------------------
 * Pack-drawn user interface (format 2, optional).
 *
 * A pack that fills the ui_* entries of VialEffectApi draws its own panel instead of the host's generic grid of knobs.
 * The panel is a canvas: the pack draws with the calls of VialCanvas (rectangles, lines, paths, gradients, text,
 * images), the host renders them and forwards mouse events. The pack decides where the knobs are: it lists them in
 * VialUiInfo, and the host places its own knobs there, so every knob stays automatable, modulatable and saved in presets
 * exactly like the knobs of a built-in effect. The pack draws everything else (backgrounds, displays, labels art).
 *
 * The UI is a separate object (ui_create) that knows nothing about the audio instance: it is only told parameter values
 * through VialCanvas.param. All ui_* calls come from the host's UI thread only, never from the audio thread.
 *
 * Coordinates are in "design units": a panel of VialUiInfo.width x height units (the single-row effects use 580 x 136.5);
 * the host scales the drawing to the real size of the panel. Colours are 0xAARRGGBB. Text is UTF-8.
 */
typedef void* VialUiInstance;

#define VIAL_UI_MAX_KNOBS 16

typedef struct VialUiKnob {
  int32_t param;             /* index into effect.json "params" */
  float x, y, w, h;          /* the cell of the knob: the knob and, below it, its label (text from effect.json "label") */
  int32_t bipolar;           /* 1 for a knob that is drawn from its centre (like a built-in bipolar knob) */
} VialUiKnob;

#define VIAL_UI_ANIMATED 1u  /* the picture changes over time: the host repaints about 30 times a second */

typedef struct VialUiInfo {
  uint32_t struct_size;      /* sizeof(VialUiInfo); the pack fills the fields inside the size the host gave */
  uint32_t flags;            /* VIAL_UI_* */
  float width, height;       /* design size of the panel */
  int32_t num_knobs;
  VialUiKnob knobs[VIAL_UI_MAX_KNOBS];
} VialUiInfo;

/* Theme colours of the host (VialCanvas.color), so a panel follows the skin the user chose. */
enum {
  VIAL_COLOR_BODY_TEXT = 0, VIAL_COLOR_BACKGROUND = 1, VIAL_COLOR_WIDGET_BACKGROUND = 2, VIAL_COLOR_ACCENT = 3,
  VIAL_COLOR_ACCENT_2 = 4, VIAL_COLOR_LINE = 5, VIAL_COLOR_FILL_FROM = 6, VIAL_COLOR_FILL_TO = 7
};

enum { VIAL_TEXT_LEFT = 0, VIAL_TEXT_CENTER = 1, VIAL_TEXT_RIGHT = 2 };

/* What the host gives ui_paint. Valid only during that call. A path is built with path_* and then filled or stroked (the
 * path is cleared afterwards). Every call may be made in any order; clipping nests with save/restore. */
typedef struct VialCanvas {
  uint32_t struct_size;
  void* context;
  float width, height;       /* design size, as in VialUiInfo */

  void (*fill_rect)(void* c, float x, float y, float w, float h, uint32_t argb, float corner_radius);
  void (*stroke_rect)(void* c, float x, float y, float w, float h, uint32_t argb, float corner_radius, float thickness);
  void (*line)(void* c, float x1, float y1, float x2, float y2, uint32_t argb, float thickness);

  void (*path_move)(void* c, float x, float y);
  void (*path_line)(void* c, float x, float y);
  void (*path_quad)(void* c, float cx, float cy, float x, float y);
  void (*path_cubic)(void* c, float c1x, float c1y, float c2x, float c2y, float x, float y);
  void (*path_close)(void* c);
  void (*fill_path)(void* c, uint32_t argb);
  void (*fill_path_gradient)(void* c, float x1, float y1, uint32_t argb1, float x2, float y2, uint32_t argb2);
  void (*stroke_path)(void* c, uint32_t argb, float thickness);

  /* Draws `text` inside the box, vertically centred. `size` is the text height in design units. */
  void (*text)(void* c, const char* text, float x, float y, float w, float h, float size, uint32_t argb, int justify);
  /* Premultiplied-free 0xAARRGGBB pixels, row by row; the host copies them, so they may be freed after the call. */
  void (*image)(void* c, const uint32_t* argb_pixels, int pixel_w, int pixel_h, float x, float y, float w, float h);

  void (*save)(void* c);
  void (*restore)(void* c);
  void (*clip_rect)(void* c, float x, float y, float w, float h);

  uint32_t (*color)(void* c, int vial_color_id);   /* theme colour, see VIAL_COLOR_* */
  /* Current value of a parameter as set_param would receive it (after scaling), without modulation. */
  float (*param)(void* c, int index);
} VialCanvas;

enum { VIAL_MOUSE_DOWN = 0, VIAL_MOUSE_UP = 1, VIAL_MOUSE_MOVE = 2, VIAL_MOUSE_DRAG = 3, VIAL_MOUSE_EXIT = 4, VIAL_MOUSE_WHEEL = 5 };

typedef struct VialEffectApi {
  uint32_t struct_size;   /* sizeof(VialEffectApi) the pack was built with; the host reads only fields inside it */
  uint32_t api_version;   /* VIAL_EFFECT_API_VERSION the pack implements */

  /* Required. channels is 2 in format 1. Returns NULL on failure. */
  VialEffectInstance (*create)(double sample_rate, int max_block, int channels, const VialEffectHost* host);
  void (*destroy)(VialEffectInstance);
  /* Clear all internal state (delay lines, filters). Parameters keep their values. */
  void (*reset)(VialEffectInstance);
  void (*set_param)(VialEffectInstance, int index, float value);
  /* in and out hold `channels` pointers to `frames` floats each. In place (in == out) is allowed. */
  void (*process)(VialEffectInstance, const float* const* in, float* const* out, int frames);

  /* Optional (may be NULL). */
  int (*latency_samples)(VialEffectInstance);
  int (*tail_samples)(VialEffectInstance);
  /* Opaque extra state saved in presets. save_state writes at most `capacity` bytes and returns the bytes needed. */
  uint32_t (*save_state)(VialEffectInstance, void* buffer, uint32_t capacity);
  int (*load_state)(VialEffectInstance, const void* data, uint32_t size);   /* returns 0 on success */

  /* Format 2, optional (the host checks struct_size covers these fields and that they are not NULL). A pack without
   * them gets the generic panel. */
  VialUiInstance (*ui_create)(const VialEffectHost* host);
  void (*ui_destroy)(VialUiInstance);
  void (*ui_info)(VialUiInstance, VialUiInfo* out);                         /* may be called again after a resize */
  /* Draws the whole panel background (behind the knobs) for time `seconds` (steady clock, for animation). */
  void (*ui_paint)(VialUiInstance, const VialCanvas* canvas, double seconds);
  /* kind: VIAL_MOUSE_*; x, y in design units; buttons bit 0 = left, 1 = right; wheel = scroll amount for WHEEL.
   * Returns 1 if the pack used the event (the host then repaints). Events over the host's knobs are not forwarded. */
  int (*ui_mouse)(VialUiInstance, int kind, float x, float y, int buttons, float wheel);
} VialEffectApi;

/* The one exported symbol. Returns NULL if the pack cannot work with host_api_version. The table is static. */
VIAL_EFFECT_EXPORT const VialEffectApi* vial_effect_entry(uint32_t host_api_version);
typedef const VialEffectApi* (*VialEffectEntryFn)(uint32_t host_api_version);

#ifdef __cplusplus
}
#endif
#endif
