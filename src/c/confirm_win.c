#include "confirm_win.h"

typedef struct {
  IconId icon;
  char title[32];
  char body[128];
  ConfirmCallback on_yes;
  void *context;
  Layer *layer;
} ConfirmData;

static void prv_update(Layer *layer, GContext *ctx) {
  const ConfirmData *d = window_get_user_data(layer_get_window(layer));
  static const IconId icons[] = {IconDismiss, IconCount, IconCancel};
  const GColor colors[] = {UI_ACCENT, UI_FG, UI_FG};
  const GRect content = ui_draw_action_bar(ctx, layer_get_bounds(layer), UI_LINE, icons, colors);
  ui_draw_message(ctx, content, d->icon, UI_HOT, d->title, d->body);
}

static void prv_yes(ClickRecognizerRef recognizer, void *context) {
  Window *window = context;
  const ConfirmData *d = window_get_user_data(window);
  const ConfirmCallback on_yes = d->on_yes;
  void *on_yes_context = d->context;
  window_stack_remove(window, true);
  if (on_yes) {
    on_yes(on_yes_context);
  }
}

static void prv_no(ClickRecognizerRef recognizer, void *context) {
  window_stack_remove((Window *)context, true);
}

static void prv_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_yes);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_no);
}

static void prv_load(Window *window) {
  ConfirmData *d = window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  d->layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(d->layer, prv_update);
  layer_add_child(root, d->layer);
}

static void prv_unload(Window *window) {
  ConfirmData *d = window_get_user_data(window);
  layer_destroy(d->layer);
  free(d);
  window_destroy(window);
}

void confirm_win_push(IconId icon, const char *title, const char *body, ConfirmCallback on_yes, void *context) {
  ConfirmData *d = calloc(1, sizeof(ConfirmData));
  if (!d) {
    return;
  }
  d->icon = icon;
  ui_copy(d->title, sizeof(d->title), title);
  ui_copy(d->body, sizeof(d->body), body);
  d->on_yes = on_yes;
  d->context = context;
  Window *window = window_create();
  window_set_user_data(window, d);
  window_set_background_color(window, UI_BG);
  window_set_click_config_provider_with_context(window, prv_click_config, window);
  window_set_window_handlers(window, (WindowHandlers){.load = prv_load, .unload = prv_unload});
  window_stack_push(window, true);
}
