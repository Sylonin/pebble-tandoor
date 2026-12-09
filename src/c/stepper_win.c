#include "stepper_win.h"

#include "ui.h"

#define MIN_VALUE 100
#define MAX_VALUE 9900
#define REPEAT_MS 150
// Round screens: how far the arrows, the number and the note move down.
#define ROUND_DY 12

static Window *s_window;
static Layer *s_layer;
static Layer *s_status;
static StepperConfig s_config;
static char s_title[24];
static char s_unit[24];
static char s_note[48];

static void prv_fill_arrow(GContext *ctx, const GPoint points[3]) {
  GPathInfo info = {.num_points = 3, .points = (GPoint *)points};
  GPath *path = gpath_create(&info);
  if (path) {
    gpath_draw_filled(ctx, path);
    gpath_destroy(path);
  }
}

static void prv_update(Layer *layer, GContext *ctx) {
  const GRect b = layer_get_bounds(layer);
  const int16_t cx = b.size.w / 2;
  // Round screens have no title in the status bar: it goes above the arrows, and the rest moves
  // down to keep the number in the middle of the screen.
  const int16_t dy = UI_ROUND ? ROUND_DY : 0;
  const int16_t inset = UI_ROUND ? UI_ROUND_PREVIEW_INSET : UI_PAD;
  if (UI_ROUND) {
    graphics_context_set_text_color(ctx, UI_FG);
    graphics_draw_text(ctx, s_title, ui_font_row(), GRect(inset, 8, (int16_t)(b.size.w - 2 * inset), 24),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
  char num[20];
  ui_format_x100(num, sizeof(num), s_config.value);
  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_fill_color(ctx, UI_ACCENT);
  // Up and down arrows above and below the number.
  const GPoint up[] = {{cx, (int16_t)(32 + dy)}, {(int16_t)(cx + 12), (int16_t)(46 + dy)}, {(int16_t)(cx - 12), (int16_t)(46 + dy)}};
  const GPoint down[] = {{cx, (int16_t)(156 + dy)}, {(int16_t)(cx + 12), (int16_t)(142 + dy)}, {(int16_t)(cx - 12), (int16_t)(142 + dy)}};
  prv_fill_arrow(ctx, up);
  prv_fill_arrow(ctx, down);
  graphics_context_set_text_color(ctx, UI_FG);
  graphics_draw_text(ctx, num, ui_font_digits_big(), GRect(0, (int16_t)(70 + dy), b.size.w, 44), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  graphics_context_set_text_color(ctx, UI_MUTED);
  graphics_draw_text(ctx, s_unit, ui_font_text(), GRect(0, (int16_t)(112 + dy), b.size.w, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, s_note, ui_font_small(), GRect(inset, (int16_t)(172 + dy), (int16_t)(b.size.w - 2 * inset), 20),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

static void prv_change(int32_t delta) {
  // Whole servings: from 1.5, up goes to 2 and down to 1.
  int32_t v = s_config.value;
  if (delta > 0) {
    v = (v / 100 + 1) * 100;
  } else {
    v = v % 100 ? (v / 100) * 100 : v - 100;
  }
  if (v < MIN_VALUE || v > MAX_VALUE) {
    return;
  }
  s_config.value = v;
  layer_mark_dirty(s_layer);
  if (s_config.on_change) {
    s_config.on_change(v, s_config.context);
  }
}

static void prv_up(ClickRecognizerRef recognizer, void *context) {
  prv_change(1);
}

static void prv_down(ClickRecognizerRef recognizer, void *context) {
  prv_change(-1);
}

static void prv_select(ClickRecognizerRef recognizer, void *context) {
  const StepperConfig config = s_config;
  window_stack_remove(s_window, true);
  if (config.on_done) {
    config.on_done(config.value, config.context);
  }
}

static void prv_click_config(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, REPEAT_MS, prv_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, REPEAT_MS, prv_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select);
}

static void prv_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds(root);
  s_status = ui_status_create(GRect(0, 0, b.size.w, UI_STATUS_H), s_title);
  s_layer = layer_create(GRect(0, UI_STATUS_H, b.size.w, b.size.h - UI_STATUS_H));
  layer_set_update_proc(s_layer, prv_update);
  layer_add_child(root, s_layer);
  layer_add_child(root, s_status);
}

static void prv_unload(Window *window) {
  layer_destroy(s_layer);
  ui_status_destroy(s_status);
  window_destroy(window);
  s_window = NULL;
}

void stepper_win_push(const StepperConfig *config) {
  stepper_win_close();
  s_config = *config;
  ui_copy(s_title, sizeof(s_title), config->title);
  ui_copy(s_unit, sizeof(s_unit), config->unit);
  ui_copy(s_note, sizeof(s_note), config->note);
  s_config.title = s_title;
  s_config.unit = s_unit;
  s_config.note = s_note;
  s_window = window_create();
  window_set_background_color(s_window, UI_BG);
  window_set_click_config_provider(s_window, prv_click_config);
  window_set_window_handlers(s_window, (WindowHandlers){.load = prv_load, .unload = prv_unload});
  window_stack_push(s_window, true);
}

void stepper_win_close(void) {
  if (s_window) {
    window_stack_remove(s_window, false);
  }
}
