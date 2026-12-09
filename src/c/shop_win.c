#include "shop_win.h"

#include "comm.h"
#include "confirm_win.h"
#include "shop.h"
#include "shop_recipes_win.h"
#include "ui.h"

#define FRAME_MS 300
#define HEADER_H 28
#define SUMMARY_H 46
#define SETTING_H 38
#define ROW_PAD 10
#define MIN_ROW_H 34
#define NAME_MAX_H 44
#define DETAIL_H 16
#define CHECK_W 18
#define DONE_MS 1800
#define ERROR_MS 3500

typedef enum { TopSummary, TopStore, TopList, TopRecipes } TopRow;

// What an action menu item does; its action data also carries an option index.
typedef enum {
  MenuLater = 1,
  MenuNow,
  MenuUncheck,
  MenuIgnore,
  MenuDelete,
  MenuCategory,
  MenuList,
  MenuStore,
  MenuFilter,
} MenuAct;

#define MENU_DATA(act, option) ((void *)(uintptr_t)(((uint32_t)(act) << 8) | (uint32_t)(option)))

static Window *s_window;
static Layer *s_status;
static MenuLayer *s_menu;
static Layer *s_overlay;
static Layer *s_toast;
static AppTimer *s_anim;
static uint8_t s_frame;
static TopRow s_top[4];
static uint8_t s_top_count;
static int16_t *s_heights;
static bool s_placed;
// The selection, so it stays put when a new list arrives: a top row, or a food in a kind of section.
static int s_sel_top;
static uint32_t s_sel_food;
static uint8_t s_sel_kind;
static uint16_t s_sel_row;
// Set while a new list loads, when the old selection may point at another row.
static bool s_reloading;
// The row an action menu or a dialog is about.
static uint16_t s_menu_row;
static ShopAct s_confirm_act;
static ShopTarget s_confirm_target;

static void prv_overlay_click_config(void *context);

// Layout ------------------------------------------------------------------------------------------

static uint16_t prv_row_index(MenuIndex index) {
  const Shop *s = shop_get();
  return (uint16_t)(s->sections[index.section - 1].first + index.row);
}

static MenuIndex prv_menu_index(uint16_t row) {
  const Shop *s = shop_get();
  const ShopRow *r = &s->rows[row];
  return (MenuIndex){.section = (uint16_t)(r->section + 1), .row = (uint16_t)(row - s->sections[r->section].first)};
}

static int16_t prv_text_w(void) {
  return (int16_t)(layer_get_bounds(window_get_root_layer(s_window)).size.w - 3 * UI_PAD - CHECK_W);
}

static int16_t prv_measure(const ShopRow *row, int16_t w) {
  int16_t h = ui_text_height(row->name, ui_font_row(), w, NAME_MAX_H);
  if (row->amount[0] || row->info[0] || row->until > 0) {
    h += DETAIL_H;
  }
  h += ROW_PAD;
  return h < MIN_ROW_H ? MIN_ROW_H : h;
}

static void prv_measure_all(void) {
  const Shop *s = shop_get();
  free(s_heights);
  s_heights = s->row_count ? malloc(s->row_count * sizeof(int16_t)) : NULL;
  if (!s_heights) {
    return;
  }
  const int16_t w = prv_text_w();
  for (uint16_t i = 0; i < s->row_count; i++) {
    s_heights[i] = prv_measure(&s->rows[i], w);
  }
}

static void prv_build_top(void) {
  const Shop *s = shop_get();
  s_top_count = 0;
  s_top[s_top_count++] = TopSummary;
  if (s->store_count > 0) {
    s_top[s_top_count++] = TopStore;
  }
  if (s->list_count > 0) {
    s_top[s_top_count++] = TopList;
  }
  if (s->recipe_count > 0) {
    s_top[s_top_count++] = TopRecipes;
  }
}

// Menu --------------------------------------------------------------------------------------------

static uint16_t prv_sections(MenuLayer *menu, void *context) {
  return (uint16_t)(1 + shop_get()->section_count);
}

static uint16_t prv_rows(MenuLayer *menu, uint16_t section, void *context) {
  return section == 0 ? s_top_count : shop_get()->sections[section - 1].count;
}

// Round status bars have no title, so the list names itself above the summary.
static int16_t prv_header_height(MenuLayer *menu, uint16_t section, void *context) {
  return (section == 0 && !UI_ROUND) ? 0 : HEADER_H;
}

typedef struct {
  UiRow row;
  GColor sub_color;
  char title[24];
  char sub[48];
} TopText;

static void prv_summary_text(TopText *out) {
  const Shop *s = shop_get();
  const uint16_t n = shop_to_buy();
  if (n > 0) {
    snprintf(out->title, sizeof(out->title), "%d to buy", n);
  } else {
    snprintf(out->title, sizeof(out->title), "%s", s->row_count ? "All done" : "Nothing to buy");
  }
  char when[24];
  ui_format_time(when, sizeof(when), s->loaded_at);
  out->row.icon = IconRefresh;
  if (s->reloading) {
    snprintf(out->sub, sizeof(out->sub), "Updating\u2026");
  } else if (s->offline) {
    snprintf(out->sub, sizeof(out->sub), "Offline \u00b7 saved %s", when);
    out->sub_color = UI_HOT;
  } else if (s->unsynced) {
    snprintf(out->sub, sizeof(out->sub), "Waiting to sync");
    out->sub_color = UI_HOT;
  } else {
    snprintf(out->sub, sizeof(out->sub), "Updated %s", when);
  }
  // Round screens show the line under the title on the selected row only; the icon carries a warning.
  if (UI_ROUND && (s->offline || s->unsynced)) {
    out->row.icon = s->offline ? IconOffline : IconRefresh;
    out->row.icon_color = UI_HOT;
  }
}

// What a row above the food shows: the summary, then the store, list and recipe settings.
static void prv_top_text(uint16_t index, TopText *out) {
  const Shop *s = shop_get();
  out->row = (UiRow){.icon_color = UI_ACCENT, .title = out->title, .title_color = UI_FG, .subtitle = out->sub};
  out->sub_color = UI_MUTED;
  out->title[0] = '\0';
  out->sub[0] = '\0';
  switch (s_top[index]) {
    case TopSummary: prv_summary_text(out); break;
    case TopStore: {
      const ShopOption *store = shop_selected(s->stores, s->store_count);
      out->row.icon = IconStore;
      out->row.title = "Store";
      out->row.subtitle = store ? store->name : "";
      break;
    }
    case TopList: {
      const ShopOption *list = shop_selected(s->lists, s->list_count);
      out->row.icon = IconAll;
      out->row.title = "List";
      out->row.subtitle = list ? list->name : "";
      break;
    }
    case TopRecipes:
      out->row.icon = IconBook;
      out->row.title = "Recipes";
      snprintf(out->sub, sizeof(out->sub), "%d", s->recipe_count);
      break;
  }
}

// The small line under a food: when "Shop later" ends, then the recipes it is for.
static void prv_detail(const ShopRow *row, uint8_t kind, bool after_amount, char *buf, size_t size) {
  char until[32] = "";
  if (kind == SHOP_SECTION_LATER && row->until > 0) {
    char when[24];
    ui_format_time(when, sizeof(when), row->until);
    snprintf(until, sizeof(until), "%s %s", after_amount ? "until" : "Until", when);
  }
  const char *first = until[0] ? until : row->info;
  const char *second = until[0] ? row->info : "";
  if (!first[0]) {
    buf[0] = '\0';
  } else if (second[0]) {
    snprintf(buf, size, "%s%s \u00b7 %s", after_amount ? "\u00b7 " : "", first, second);
  } else {
    snprintf(buf, size, "%s%s", after_amount ? "\u00b7 " : "", first);
  }
}

// A food as round screens draw it; the amount and the detail share the line under the name.
static UiRow prv_round_food(uint16_t index, char *sub, size_t size) {
  const Shop *s = shop_get();
  const ShopRow *row = &s->rows[index];
  const uint8_t kind = s->sections[row->section].kind;
  char rest[112];
  prv_detail(row, kind, row->amount[0] != '\0', rest, sizeof(rest));
  snprintf(sub, size, "%s%s%s", row->amount, row->amount[0] && rest[0] ? " " : "", rest);
  return (UiRow){.icon = row->checked ? IconCheckOn : IconCheckOff,
                 .icon_color = row->checked ? UI_DONE : UI_MUTED,
                 .title = row->name,
                 .title_color = (row->checked || kind == SHOP_SECTION_LATER) ? UI_MUTED : UI_FG,
                 .subtitle = sub};
}

static int16_t prv_cell_height(MenuLayer *menu, MenuIndex *index, void *context) {
  if (UI_ROUND) {
    if (!menu_layer_is_index_selected(menu, index)) {
      return UI_ROUND_ROW_H;
    }
    if (index->section == 0) {
      TopText text;
      prv_top_text(index->row, &text);
      return ui_round_row_height(menu, &text.row);
    }
    char sub[160];
    const UiRow row = prv_round_food(prv_row_index(*index), sub, sizeof(sub));
    return ui_round_row_height(menu, &row);
  }
  if (index->section == 0) {
    return s_top[index->row] == TopSummary ? SUMMARY_H : SETTING_H;
  }
  const uint16_t row = prv_row_index(*index);
  return s_heights && row < shop_get()->row_count ? s_heights[row] : MIN_ROW_H;
}

static void prv_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *context) {
  if (section == 0) {
    if (UI_ROUND) {
      ui_draw_section_header(ctx, cell, "SHOPPING LIST");
    }
    return;
  }
  const ShopSection *sec = &shop_get()->sections[section - 1];
  char text[48];
  snprintf(text, sizeof(text), "%s \u00b7 %d", sec->title, sec->count);
  ui_draw_section_header(ctx, cell, text);
}

static void prv_draw_top(GContext *ctx, const Layer *cell, uint16_t index) {
  TopText text;
  prv_top_text(index, &text);
  if (UI_ROUND) {
    ui_draw_round_row(ctx, cell, &text.row);
  } else if (s_top[index] == TopSummary) {
    ui_draw_row_colored(ctx, cell, text.row.icon, text.row.title, text.row.subtitle, text.sub_color);
  } else {
    ui_draw_row_value(ctx, cell, text.row.icon, text.row.title, text.row.subtitle);
  }
}

static void prv_draw_food(GContext *ctx, const Layer *cell, uint16_t index) {
  if (UI_ROUND) {
    char sub[160];
    const UiRow row = prv_round_food(index, sub, sizeof(sub));
    ui_draw_round_row(ctx, cell, &row);
    return;
  }
  const Shop *s = shop_get();
  const ShopRow *row = &s->rows[index];
  const uint8_t kind = s->sections[row->section].kind;
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  const bool dim = row->checked || kind == SHOP_SECTION_LATER;
  ui_icon_draw(ctx, row->checked ? IconCheckOn : IconCheckOff, GPoint(UI_PAD, 7),
               hi ? GColorBlack : row->checked ? UI_DONE : UI_MUTED);
  const int16_t x = UI_PAD + CHECK_W + UI_PAD;
  const int16_t w = (int16_t)(b.size.w - x - UI_PAD);
  const int16_t name_h = ui_text_height(row->name, ui_font_row(), w, NAME_MAX_H);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : dim ? UI_MUTED : UI_FG);
  graphics_draw_text(ctx, row->name, ui_font_row(), GRect(x, 1, w, name_h + 2), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  const int16_t y = (int16_t)(name_h + 1);
  int16_t dx = x;
  if (row->amount[0]) {
    const GSize a = graphics_text_layout_get_content_size(row->amount, ui_font_small_bold(), GRect(0, 0, w, 18),
                                                          GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
    graphics_context_set_text_color(ctx, hi ? GColorBlack : row->checked ? UI_MUTED : UI_ACCENT);
    graphics_draw_text(ctx, row->amount, ui_font_small_bold(), GRect(dx, y, a.w + 2, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    dx = (int16_t)(dx + a.w + 4);
  }
  char rest[112];
  prv_detail(row, kind, row->amount[0] != '\0', rest, sizeof(rest));
  if (rest[0] && dx < x + w) {
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_MUTED);
    graphics_draw_text(ctx, rest, ui_font_small(), GRect(dx, y, (int16_t)(x + w - dx), 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
}

static void prv_draw_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  if (index->section == 0) {
    prv_draw_top(ctx, cell, index->row);
  } else {
    prv_draw_food(ctx, cell, prv_row_index(*index));
  }
}

// Selection ---------------------------------------------------------------------------------------

static void prv_remember(MenuIndex index) {
  const Shop *s = shop_get();
  if (index.section == 0) {
    s_sel_top = index.row < s_top_count ? (int)s_top[index.row] : TopSummary;
    return;
  }
  if (index.section > s->section_count) {
    return;
  }
  const uint16_t row = prv_row_index(index);
  if (row < s->row_count) {
    s_sel_top = -1;
    s_sel_food = s->rows[row].food;
    s_sel_kind = s->sections[s->rows[row].section].kind;
    s_sel_row = row;
  }
}

// The first row to buy when the list opens; afterwards the same row, else the same place.
static void prv_restore(void) {
  const Shop *s = shop_get();
  MenuIndex index = {.section = 0, .row = 0};
  if (!s_placed) {
    s_placed = true;
    for (uint8_t i = 0; i < s->section_count; i++) {
      if (s->sections[i].kind == SHOP_SECTION_BUY) {
        index = (MenuIndex){.section = (uint16_t)(i + 1), .row = 0};
        break;
      }
    }
  } else if (s_sel_top >= 0) {
    for (uint8_t i = 0; i < s_top_count; i++) {
      if ((int)s_top[i] == s_sel_top) {
        index.row = i;
      }
    }
  } else if (s->row_count > 0) {
    uint16_t found = s_sel_row < s->row_count ? s_sel_row : (uint16_t)(s->row_count - 1);
    for (uint16_t i = 0; i < s->row_count; i++) {
      if (s->rows[i].food == s_sel_food && s->sections[s->rows[i].section].kind == s_sel_kind) {
        found = i;
        break;
      }
    }
    index = prv_menu_index(found);
  }
  // MenuRowAlignNone keeps the scroll offset, so a selection that moved is centred instead.
  const MenuIndex current = menu_layer_get_selected_index(s_menu);
  const bool moved = menu_index_compare(&current, &index) != 0;
  menu_layer_set_selected_index(s_menu, index, moved ? MenuRowAlignCenter : MenuRowAlignNone, false);
  prv_remember(index);
}

static void prv_selection_changed(MenuLayer *menu, MenuIndex new_index, MenuIndex old_index, void *context) {
  if (!s_reloading) {
    prv_remember(new_index);
  }
}

// Action menus ------------------------------------------------------------------------------------

static void prv_confirmed(void *context) {
  shop_act(s_confirm_act, s_confirm_target, 0);
}

static void prv_confirm(ShopAct act, IconId icon, const char *title, const char *body_format) {
  const ShopRow *row = &shop_get()->rows[s_menu_row];
  s_confirm_act = act;
  s_confirm_target = shop_row_target(s_menu_row);
  char body[128];
  snprintf(body, sizeof(body), body_format, row->name);
  confirm_win_push(icon, title, body, prv_confirmed, NULL);
}

static void prv_action(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  const uintptr_t data = (uintptr_t)action_menu_item_get_action_data(item);
  const MenuAct act = (MenuAct)(data >> 8);
  const uint8_t option = (uint8_t)(data & 0xFF);
  const Shop *s = shop_get();
  const ShopTarget target = shop_row_target(s_menu_row);
  switch (act) {
    case MenuLater: shop_act(ShopActLater, target, 0); break;
    case MenuNow: shop_act(ShopActNow, target, 0); break;
    case MenuUncheck:
      shop_toggle(s_menu_row);
      layer_mark_dirty(menu_layer_get_layer(s_menu));
      break;
    case MenuCategory:
      if (option < s->category_count) {
        shop_act(ShopActCategory, target, s->categories[option].id);
      }
      break;
    case MenuList:
      if (option < s->list_count) {
        // "No list" takes the entries off every list.
        const int32_t id = s->lists[option].id;
        shop_act(ShopActList, target, id > 0 ? id : 0);
      }
      break;
    case MenuStore:
      if (option < s->store_count) {
        shop_act(ShopActStore, (ShopTarget){0}, s->stores[option].id);
      }
      break;
    case MenuFilter:
      if (option < s->list_count) {
        shop_act(ShopActFilter, (ShopTarget){0}, s->lists[option].id);
      }
      break;
    case MenuIgnore:
      prv_confirm(ShopActIgnore, IconIgnore, "Never auto-add?",
                  "%s is checked off, and Tandoor won\u2019t add it to the list again.");
      break;
    case MenuDelete: prv_confirm(ShopActDelete, IconTrash, "Delete?", "%s comes off your shopping list."); break;
  }
}

static void prv_menu_closed(ActionMenu *menu, const ActionMenuItem *performed, void *context) {
  action_menu_hierarchy_destroy(action_menu_get_root_level(menu), NULL, NULL);
  shop_release();
}

// Holds the list while the menu shows its strings.
static void prv_open_menu(ActionMenuLevel *root) {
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

static ActionMenuLevel *prv_level(uint16_t count) {
  return action_menu_level_create(count > 0 ? count : 1);
}

static void prv_open_row_menu(uint16_t row) {
  const Shop *s = shop_get();
  const ShopRow *r = &s->rows[row];
  s_menu_row = row;
  ActionMenuLevel *root = prv_level(6);
  if (!root) {
    return;
  }
  if (r->checked) {
    action_menu_level_add_action(root, "Uncheck", prv_action, MENU_DATA(MenuUncheck, 0));
  } else {
    if (s->sections[r->section].kind == SHOP_SECTION_LATER) {
      action_menu_level_add_action(root, "Shop now", prv_action, MENU_DATA(MenuNow, 0));
    } else {
      action_menu_level_add_action(root, "Shop later", prv_action, MENU_DATA(MenuLater, 0));
    }
    if (s->category_count > 0) {
      ActionMenuLevel *level = prv_level(s->category_count);
      for (uint8_t i = 0; level && i < s->category_count; i++) {
        action_menu_level_add_action(level, s->categories[i].name, prv_action, MENU_DATA(MenuCategory, i));
      }
      if (level) {
        action_menu_level_add_child(root, level, "Move to category");
      }
    }
    if (s->list_count > 0) {
      // The real lists, then "No list"; "All lists" is only a filter.
      ActionMenuLevel *level = prv_level(s->list_count);
      for (uint8_t i = 0; level && i < s->list_count; i++) {
        if (s->lists[i].id > 0) {
          action_menu_level_add_action(level, s->lists[i].name, prv_action, MENU_DATA(MenuList, i));
        }
      }
      for (uint8_t i = 0; level && i < s->list_count; i++) {
        if (s->lists[i].id == SHOP_FILTER_NONE) {
          action_menu_level_add_action(level, s->lists[i].name, prv_action, MENU_DATA(MenuList, i));
        }
      }
      if (level) {
        action_menu_level_add_child(root, level, "Move to list");
      }
    }
    action_menu_level_add_action(root, "Never auto-add", prv_action, MENU_DATA(MenuIgnore, 0));
  }
  action_menu_level_add_action(root, "Delete", prv_action, MENU_DATA(MenuDelete, 0));
  prv_open_menu(root);
}

static void prv_open_picker(MenuAct act) {
  const Shop *s = shop_get();
  const ShopOption *options = act == MenuStore ? s->stores : s->lists;
  const uint8_t count = act == MenuStore ? s->store_count : s->list_count;
  ActionMenuLevel *root = prv_level(count);
  if (!root) {
    return;
  }
  for (uint8_t i = 0; i < count; i++) {
    action_menu_level_add_action(root, options[i].name, prv_action, MENU_DATA(act, i));
  }
  prv_open_menu(root);
}

static void prv_select(MenuLayer *menu, MenuIndex *index, void *context) {
  if (index->section == 0) {
    switch (s_top[index->row]) {
      case TopSummary: shop_load(false); break;
      case TopStore: prv_open_picker(MenuStore); break;
      case TopList: prv_open_picker(MenuFilter); break;
      case TopRecipes: shop_recipes_win_push(); break;
    }
    return;
  }
  shop_toggle(prv_row_index(*index));
  layer_mark_dirty(menu_layer_get_layer(s_menu));
}

static void prv_select_long(MenuLayer *menu, MenuIndex *index, void *context) {
  if (index->section == 0) {
    prv_select(menu, index, context);
    return;
  }
  prv_open_row_menu(prv_row_index(*index));
}

// Loading, errors and the empty list --------------------------------------------------------------

static void prv_frame(void *context) {
  s_anim = NULL;
  s_frame++;
  layer_mark_dirty(s_overlay);
  if (shop_get()->state == ShopLoading) {
    s_anim = app_timer_register(FRAME_MS, prv_frame, NULL);
  }
}

static void prv_overlay_update(Layer *layer, GContext *ctx) {
  const Shop *s = shop_get();
  const GRect b = layer_get_bounds(layer);
  if (s->state == ShopFailed) {
    char body[128];
    snprintf(body, sizeof(body), "%s\nSelect to try again.", s->error_text);
    const IconId icon = s->error == ERR_SETUP ? IconSetup : s->error == ERR_OFFLINE ? IconOffline : IconEmpty;
    const char *title = s->error == ERR_SETUP    ? "Not set up"
                        : s->error == ERR_OFFLINE ? "Can\u2019t connect"
                        : s->error == ERR_AUTH    ? "Token refused"
                                                  : "Something broke";
    ui_draw_message(ctx, b, icon, UI_HOT, title, body);
    return;
  }
  if (s->state == ShopReady) {
    ui_draw_message(ctx, b, IconDone, UI_DONE, "Nothing to buy",
                    "Your shopping list is empty.\nSelect to check again.");
    return;
  }
  ui_draw_loading(ctx, b, s_frame);
}

static void prv_overlay_select(ClickRecognizerRef recognizer, void *context) {
  if (shop_get()->state != ShopLoading) {
    shop_load(false);
  }
}

static void prv_overlay_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_overlay_select);
}

static void prv_apply(void) {
  const Shop *s = shop_get();
  const bool ready = s->state == ShopReady;
  const bool empty = ready && s->row_count == 0 && s->store_count == 0 && s->list_count == 0;
  const bool overlay = !ready || empty;
  layer_set_hidden(s_overlay, !overlay);
  layer_set_hidden(menu_layer_get_layer(s_menu), overlay);
  if (overlay) {
    window_set_click_config_provider(s_window, prv_overlay_click_config);
    layer_mark_dirty(s_overlay);
    if (s->state == ShopLoading && !s_anim) {
      s_anim = app_timer_register(FRAME_MS, prv_frame, NULL);
    }
    return;
  }
  prv_build_top();
  prv_measure_all();
  menu_layer_set_click_config_onto_window(s_menu, s_window);
  s_reloading = true;
  menu_layer_reload_data(s_menu);
  s_reloading = false;
  prv_restore();
}

static void prv_on_shop(ShopEvent event, const char *text) {
  switch (event) {
    case ShopEventChanged: prv_apply(); break;
    case ShopEventBusy: ui_toast_show(s_toast, text, false, 0); break;
    case ShopEventDone: ui_toast_show(s_toast, text, false, DONE_MS); break;
    case ShopEventError: ui_toast_show(s_toast, text, true, ERROR_MS); break;
  }
}

// Window ------------------------------------------------------------------------------------------

static void prv_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds(root);
  s_status = ui_status_create(GRect(0, 0, b.size.w, UI_STATUS_H), "Shopping");
  const GRect body = ui_body_frame(b);
  s_menu = menu_layer_create(body);
  ui_style_menu(s_menu);
  menu_layer_set_callbacks(s_menu, NULL,
                           (MenuLayerCallbacks){
                               .get_num_sections = prv_sections,
                               .get_num_rows = prv_rows,
                               .get_header_height = prv_header_height,
                               .get_cell_height = prv_cell_height,
                               .draw_header = prv_draw_header,
                               .draw_row = prv_draw_row,
                               .select_click = prv_select,
                               .select_long_click = prv_select_long,
                               .selection_changed = prv_selection_changed,
                           });
  s_overlay = layer_create(body);
  layer_set_update_proc(s_overlay, prv_overlay_update);
  s_toast = ui_toast_create(body);
  layer_add_child(root, menu_layer_get_layer(s_menu));
  layer_add_child(root, s_overlay);
  layer_add_child(root, s_status);
  layer_add_child(root, s_toast);
  s_placed = false;
  s_sel_top = TopSummary;
  shop_listen(prv_on_shop);
  shop_load(false);
}

static void prv_unload(Window *window) {
  shop_unlisten(prv_on_shop);
  shop_close();
  if (s_anim) {
    app_timer_cancel(s_anim);
    s_anim = NULL;
  }
  menu_layer_destroy(s_menu);
  layer_destroy(s_overlay);
  ui_toast_destroy(s_toast);
  ui_status_destroy(s_status);
  free(s_heights);
  s_heights = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void shop_win_push(void) {
  if (s_window) {
    return;
  }
  s_window = window_create();
  window_set_background_color(s_window, UI_BG);
  window_set_window_handlers(s_window, (WindowHandlers){.load = prv_load, .unload = prv_unload});
  window_stack_push(s_window, true);
}
