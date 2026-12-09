#include "shop_recipes_win.h"

#include "confirm_win.h"
#include "recipe_win.h"
#include "shop.h"
#include "stepper_win.h"
#include "ui.h"

#define ROW_PAD 10
#define MIN_ROW_H 44
#define TITLE_MAX_H 44
#define SUB_H 16
#define ROUND_HEADER_H 26
#define DONE_MS 1800
#define ERROR_MS 3500

typedef enum { MenuOpen = 1, MenuServings, MenuRemove } MenuAct;

static Window *s_window;
static Layer *s_status;
static MenuLayer *s_menu;
static Layer *s_empty;
static Layer *s_toast;
static int16_t s_heights[32];
// The recipe the action menu, the stepper or the dialog is about.
static uint8_t s_menu_recipe;
static ShopTarget s_target;
static int32_t s_servings_before;

static int16_t prv_text_w(void) {
  return (int16_t)(layer_get_bounds(window_get_root_layer(s_window)).size.w - 2 * UI_PAD);
}

// "4 servings · Today · Dinner"
static void prv_subtitle(const ShopRecipe *r, char *buf, size_t size) {
  char servings[32] = "";
  if (r->servings > 0) {
    char num[16];
    ui_format_x100(num, sizeof(num), r->servings);
    snprintf(servings, sizeof(servings), "%s %s", num, r->servings == 100 ? "serving" : "servings");
  }
  if (servings[0] && r->info[0]) {
    snprintf(buf, size, "%s \u00b7 %s", servings, r->info);
  } else {
    snprintf(buf, size, "%s", servings[0] ? servings : r->info);
  }
}

static void prv_measure(void) {
  const Shop *s = shop_get();
  const int16_t w = prv_text_w();
  for (uint8_t i = 0; i < s->recipe_count && i < ARRAY_LENGTH(s_heights); i++) {
    const int16_t h = (int16_t)(ui_text_height(s->recipes[i].name, ui_font_row(), w, TITLE_MAX_H) + SUB_H + ROW_PAD);
    s_heights[i] = h < MIN_ROW_H ? MIN_ROW_H : h;
  }
}

// Menu --------------------------------------------------------------------------------------------

static uint16_t prv_rows(MenuLayer *menu, uint16_t section, void *context) {
  return shop_get()->recipe_count;
}

static int16_t prv_cell_height(MenuLayer *menu, MenuIndex *index, void *context) {
  if (UI_ROUND) {
    if (!menu_layer_is_index_selected(menu, index)) {
      return UI_ROUND_ROW_H;
    }
    const ShopRecipe *r = &shop_get()->recipes[index->row];
    char sub[80];
    prv_subtitle(r, sub, sizeof(sub));
    return ui_round_row_height(menu, &(UiRow){.icon = IconCount, .title = r->name, .subtitle = sub});
  }
  return index->row < ARRAY_LENGTH(s_heights) ? s_heights[index->row] : MIN_ROW_H;
}

// Round status bars have no title, so the list names itself.
static int16_t prv_header_height(MenuLayer *menu, uint16_t section, void *context) {
  return ROUND_HEADER_H;
}

static void prv_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *context) {
  ui_draw_section_header(ctx, cell, "ON THE LIST");
}

static void prv_draw_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  const ShopRecipe *r = &shop_get()->recipes[index->row];
  char sub[80];
  prv_subtitle(r, sub, sizeof(sub));
  if (UI_ROUND) {
    ui_draw_round_row(ctx, cell, &(UiRow){.icon = IconCount, .title = r->name, .title_color = UI_FG, .subtitle = sub});
    return;
  }
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  const int16_t w = (int16_t)(b.size.w - 2 * UI_PAD);
  const int16_t title_h = ui_text_height(r->name, ui_font_row(), w, TITLE_MAX_H);
  const int16_t y = (int16_t)((b.size.h - title_h - SUB_H) / 2 - 3);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_FG);
  graphics_draw_text(ctx, r->name, ui_font_row(), GRect(UI_PAD, y, w, title_h + 2), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_MUTED);
  graphics_draw_text(ctx, sub, ui_font_small(), GRect(UI_PAD, (int16_t)(y + title_h), w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

// Actions -----------------------------------------------------------------------------------------

static void prv_servings_done(int32_t value_x100, void *context) {
  if (value_x100 != s_servings_before) {
    shop_act(ShopActServings, s_target, value_x100);
  }
}

static void prv_remove(void *context) {
  shop_act(ShopActRemove, s_target, 0);
}

static void prv_action(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  const Shop *s = shop_get();
  if (s_menu_recipe >= s->recipe_count) {
    return;
  }
  const ShopRecipe *r = &s->recipes[s_menu_recipe];
  s_target = shop_recipe_target(s_menu_recipe);
  switch ((MenuAct)(uintptr_t)action_menu_item_get_action_data(item)) {
    case MenuOpen: recipe_win_push(r->recipe, r->name, -1); break;
    case MenuServings:
      s_servings_before = r->servings > 0 ? r->servings : 100;
      stepper_win_push(&(StepperConfig){
          .title = "Servings",
          .unit = "servings",
          .note = "Shopping amounts follow.",
          .value = s_servings_before,
          .on_done = prv_servings_done,
      });
      break;
    case MenuRemove: {
      char body[128];
      snprintf(body, sizeof(body), "%s and its items come off your shopping list.", r->name);
      confirm_win_push(IconTrash, "Remove?", body, prv_remove, NULL);
      break;
    }
  }
}

static void prv_menu_closed(ActionMenu *menu, const ActionMenuItem *performed, void *context) {
  action_menu_hierarchy_destroy(action_menu_get_root_level(menu), NULL, NULL);
  shop_release();
}

static void prv_select(MenuLayer *menu, MenuIndex *index, void *context) {
  const ShopRecipe *r = &shop_get()->recipes[index->row];
  ActionMenuLevel *root = action_menu_level_create(3);
  if (!root) {
    return;
  }
  s_menu_recipe = (uint8_t)index->row;
  if (r->recipe > 0) {
    action_menu_level_add_action(root, "Open recipe", prv_action, (void *)MenuOpen);
  }
  action_menu_level_add_action(root, "Change servings", prv_action, (void *)MenuServings);
  action_menu_level_add_action(root, "Remove from list", prv_action, (void *)MenuRemove);
  // Holds the list while the menu shows its strings.
  shop_hold();
  ActionMenuConfig config = {
      .root_level = root,
      .colors = {.background = UI_ACCENT, .foreground = GColorBlack},
      .did_close = prv_menu_closed,
      .align = ActionMenuAlignCenter,
  };
  if (!action_menu_open(&config)) {
    action_menu_hierarchy_destroy(root, NULL, NULL);
    shop_release();
  }
}

// Window ------------------------------------------------------------------------------------------

static void prv_empty_update(Layer *layer, GContext *ctx) {
  ui_draw_message(ctx, layer_get_bounds(layer), IconBook, UI_ACCENT, "No recipes",
                  "No recipe has items on the shopping list.");
}

static void prv_apply(void) {
  const bool empty = shop_get()->recipe_count == 0;
  layer_set_hidden(s_empty, !empty);
  layer_set_hidden(menu_layer_get_layer(s_menu), empty);
  prv_measure();
  menu_layer_reload_data(s_menu);
}

static void prv_on_shop(ShopEvent event, const char *text) {
  switch (event) {
    case ShopEventChanged: prv_apply(); break;
    case ShopEventBusy: ui_toast_show(s_toast, text, false, 0); break;
    case ShopEventDone: ui_toast_show(s_toast, text, false, DONE_MS); break;
    case ShopEventError: ui_toast_show(s_toast, text, true, ERROR_MS); break;
  }
}

static void prv_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds(root);
  s_status = ui_status_create(GRect(0, 0, b.size.w, UI_STATUS_H), "On the list");
  const GRect body = ui_body_frame(b);
  s_menu = menu_layer_create(body);
  ui_style_menu(s_menu);
  menu_layer_set_callbacks(s_menu, NULL,
                           (MenuLayerCallbacks){
                               .get_num_rows = prv_rows,
                               .get_cell_height = prv_cell_height,
                               .get_header_height = UI_ROUND ? prv_header_height : NULL,
                               .draw_header = UI_ROUND ? prv_draw_header : NULL,
                               .draw_row = prv_draw_row,
                               .select_click = prv_select,
                           });
  menu_layer_set_click_config_onto_window(s_menu, window);
  s_empty = layer_create(body);
  layer_set_update_proc(s_empty, prv_empty_update);
  s_toast = ui_toast_create(body);
  layer_add_child(root, menu_layer_get_layer(s_menu));
  layer_add_child(root, s_empty);
  layer_add_child(root, s_status);
  layer_add_child(root, s_toast);
  shop_listen(prv_on_shop);
  prv_apply();
}

static void prv_unload(Window *window) {
  shop_unlisten(prv_on_shop);
  menu_layer_destroy(s_menu);
  layer_destroy(s_empty);
  ui_toast_destroy(s_toast);
  ui_status_destroy(s_status);
  window_destroy(s_window);
  s_window = NULL;
}

void shop_recipes_win_push(void) {
  if (s_window) {
    return;
  }
  s_window = window_create();
  window_set_background_color(s_window, UI_BG);
  window_set_window_handlers(s_window, (WindowHandlers){.load = prv_load, .unload = prv_unload});
  window_stack_push(s_window, true);
}
