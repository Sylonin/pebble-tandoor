#include "recipe_win.h"

#include "comm.h"
#include "cook_win.h"
#include "model.h"
#include "stepper_win.h"
#include "ui.h"

#define FRAME_MS 300
#define ROW_H 44
#define LABEL_H 28
#define SECTION_H 30
#define STEP_PREVIEW_H 40

enum { SectionTop, SectionIngredients, SectionSteps, SectionCount };
// Round screens show the hero as the first row, so it can be selected to read it in full; rect
// screens draw it as the header of the top section.
typedef enum { TopHero, TopStart, TopServings, TopCount } TopRow;

static Window *s_window;
static Layer *s_status;
static MenuLayer *s_menu;
static Layer *s_overlay;
static AppTimer *s_anim;
static uint8_t s_frame;
static int s_resume_step = -1;
static int16_t s_hero_h;
// Round screens: the hero's height when it is selected.
static int16_t s_hero_focus_h;
static int16_t s_ing_h[MAX_INGREDIENTS];
static int16_t s_step_h[MAX_STEPS];
static bool s_measured_ready;
static bool s_placed;

static void prv_click_config(void *context);

static int16_t prv_width(void) {
  return layer_get_bounds(window_get_root_layer(s_window)).size.w;
}

static TopRow prv_top(uint16_t row) {
  return (TopRow)(UI_ROUND ? row : row + TopStart);
}

static uint16_t prv_top_index(TopRow top) {
  return (uint16_t)(UI_ROUND ? top : top - TopStart);
}

static void prv_servings_text(char *buf, size_t size) {
  const Recipe *r = model_recipe();
  char num[20];
  ui_format_x100(num, sizeof(num), r->chosen_x100);
  if (r->servtext[0]) {
    snprintf(buf, size, "%s %s", num, r->servtext);
  } else {
    snprintf(buf, size, "%s %s", num, r->chosen_x100 == 100 ? "serving" : "servings");
  }
}

// Measuring -------------------------------------------------------------------------------------

#define HERO_NAME_MAX 90
#define HERO_DESC_MAX 92
// Round screens: the hero above the selected row gets two lines of name, and the selected hero stays
// clear of the narrow top and bottom of the screen.
#define HERO_ROUND_W 168
#define HERO_ROUND_FOCUS_W 180
#define HERO_ROUND_NAME_MAX 60
#define HERO_ROUND_FOCUS_MAX 184
#define META_H 20
#define STEP_ROUND_W 196
#define STEP_ROUND_TEXT_MAX 62

// Round screens: how much of the description fits under a name of `name_h`.
static int16_t prv_round_desc_h(int16_t name_h) {
  const Recipe *r = model_recipe();
  const int16_t room = (int16_t)(HERO_ROUND_FOCUS_MAX - 8 - name_h - 4 - META_H - 6);
  if (!r->desc[0] || room < 20) {
    return 0;
  }
  return ui_text_height(r->desc, ui_font_text(), HERO_ROUND_FOCUS_W, room < HERO_DESC_MAX ? room : HERO_DESC_MAX);
}

static void prv_measure_hero(void) {
  const Recipe *r = model_recipe();
  if (UI_ROUND) {
    s_hero_h = (int16_t)(ui_text_height(r->name, ui_font_title(), HERO_ROUND_W, HERO_ROUND_NAME_MAX) + 2 + META_H + 4);
    const int16_t name_h = ui_text_height(r->name, ui_font_title(), HERO_ROUND_FOCUS_W, HERO_NAME_MAX);
    const int16_t desc_h = prv_round_desc_h(name_h);
    s_hero_focus_h = (int16_t)(8 + name_h + 4 + META_H + (desc_h ? desc_h + 4 : 0) + 6);
    return;
  }
  const int16_t w = (int16_t)(prv_width() - 2 * UI_PAD);
  int16_t h = 4 + ui_text_height(r->name, ui_font_title(), w, HERO_NAME_MAX) + 4;
  h += 22;  // the time and servings line
  if (r->desc[0]) {
    h += ui_text_height(r->desc, ui_font_text(), w, HERO_DESC_MAX) + 4;
  }
  s_hero_h = (int16_t)(h + 6);
}

static int16_t prv_measure_ingredient(uint8_t i) {
  const Ingredient *ing = &model_recipe()->ingredients[i];
  if (ing->flags & INGREDIENT_HEADER) {
    return LABEL_H;
  }
  char text[NAME_LEN + FOOD_LEN];
  model_ingredient_text(ing, text, sizeof(text));
  const int16_t w = (int16_t)(prv_width() - 2 * UI_PAD - 18 - UI_PAD);
  int16_t h = ui_text_height(text, ui_font_row(), w, 66);
  if (ing->note) {
    h += ui_text_height(ing->note, ui_font_small(), w, 34);
  }
  h += 10;
  return h < 34 ? 34 : h;
}

static void prv_measure_lists(void) {
  const Recipe *r = model_recipe();
  for (uint8_t i = 0; i < r->ingredients_received; i++) {
    s_ing_h[i] = prv_measure_ingredient(i);
  }
  const int16_t w = (int16_t)(prv_width() - 2 * UI_PAD - 26);
  for (uint8_t i = 0; i < r->step_count; i++) {
    const Step *s = &r->steps[i];
    int16_t h = 10;
    if (!s->received) {
      h += 22;
    } else {
      if (s->name) {
        h += ui_text_height(s->name, ui_font_row(), w, 22);
      }
      h += ui_text_height(s->text ? s->text : "", ui_font_text(), w, STEP_PREVIEW_H);
      if (s->seconds > 0) {
        h += 18;
      }
    }
    s_step_h[i] = h < ROW_H ? ROW_H : h;
  }
}

// Rows ------------------------------------------------------------------------------------------

// The start and servings rows as round screens draw them.
static UiRow prv_round_top(TopRow top, char *sub, size_t size) {
  const Recipe *r = model_recipe();
  if (top == TopServings) {
    prv_servings_text(sub, size);
    return (UiRow){.icon = IconUsers, .icon_color = UI_ACCENT, .title = sub, .title_color = UI_FG};
  }
  if (r->state == RecipeReady) {
    snprintf(sub, size, r->step_count == 1 ? "1 step" : "%d steps", r->step_count);
  } else {
    snprintf(sub, size, "Loading steps\u2026");
  }
  return (UiRow){.icon = IconPlay, .icon_color = UI_ACCENT, .title = "Start cooking", .title_color = UI_FG, .subtitle = sub};
}

// An ingredient as round screens draw it; headers are labels and never use this.
static UiRow prv_round_ingredient(uint8_t i, char *text, size_t size) {
  const Ingredient *ing = &model_recipe()->ingredients[i];
  const bool checked = model_ingredient_checked(i);
  model_ingredient_text(ing, text, size);
  return (UiRow){.icon = checked ? IconCheckOn : IconCheckOff,
                 .icon_color = checked ? UI_DONE : UI_MUTED,
                 .title = text,
                 .title_color = checked ? UI_MUTED : UI_FG,
                 .subtitle = ing->note};
}

static void prv_draw_ring(GContext *ctx, GPoint center, uint8_t i, GColor color) {
  char num[4];
  snprintf(num, sizeof(num), "%d", i + 1);
  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, center, 9);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, num, ui_font_small_bold(), GRect((int16_t)(center.x - 9), (int16_t)(center.y - 10), 19, 16),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Lays out the selected step on a round screen, centred in `width`, and draws it when ctx is set.
// Returns its height.
static int16_t prv_round_step(GContext *ctx, uint8_t i, int16_t width) {
  const Step *s = &model_recipe()->steps[i];
  const int16_t x = (int16_t)((width - STEP_ROUND_W) / 2);
  int16_t y = 6;
  if (ctx) {
    prv_draw_ring(ctx, GPoint((int16_t)(width / 2), (int16_t)(y + 10)), i, GColorBlack);
    graphics_context_set_text_color(ctx, GColorBlack);
  }
  y += 24;
  if (!s->received) {
    if (ctx) {
      graphics_draw_text(ctx, "Loading\u2026", ui_font_text(), GRect(x, y, STEP_ROUND_W, 22), GTextOverflowModeFill,
                         GTextAlignmentCenter, NULL);
    }
    return (int16_t)(y + 22 + 8);
  }
  if (s->name) {
    const int16_t h = ui_text_height(s->name, ui_font_row(), STEP_ROUND_W, 44);
    if (ctx) {
      graphics_draw_text(ctx, s->name, ui_font_row(), GRect(x, y, STEP_ROUND_W, h), GTextOverflowModeTrailingEllipsis,
                         GTextAlignmentCenter, NULL);
    }
    y += h;
  }
  const char *text = s->text ? s->text : "";
  const int16_t h = ui_text_height(text, ui_font_text(), STEP_ROUND_W, STEP_ROUND_TEXT_MAX);
  if (ctx) {
    graphics_draw_text(ctx, text, ui_font_text(), GRect(x, y, STEP_ROUND_W, h), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);
  }
  y += h;
  if (s->seconds > 0) {
    if (ctx) {
      char clock[16];
      ui_format_duration(clock, sizeof(clock), s->seconds);
      const GSize c = graphics_text_layout_get_content_size(clock, ui_font_small_bold(), GRect(0, 0, 100, 18),
                                                            GTextOverflowModeFill, GTextAlignmentLeft);
      const int16_t cx = (int16_t)((width - c.w - 18) / 2);
      ui_icon_draw(ctx, IconClock, GPoint(cx, (int16_t)(y + 3)), GColorBlack);
      graphics_draw_text(ctx, clock, ui_font_small_bold(), GRect((int16_t)(cx + 18), (int16_t)(y - 1), c.w + 2, 18),
                         GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    }
    y += 18;
  }
  return (int16_t)(y + 10);
}

// Menu ------------------------------------------------------------------------------------------

static uint16_t prv_sections(MenuLayer *menu, void *context) {
  return SectionCount;
}

static uint16_t prv_rows(MenuLayer *menu, uint16_t section, void *context) {
  const Recipe *r = model_recipe();
  switch (section) {
    case SectionTop: return prv_top_index(TopCount);
    case SectionIngredients: return r->ingredients_received;
    default: return r->step_count;
  }
}

static int16_t prv_header_height(MenuLayer *menu, uint16_t section, void *context) {
  const Recipe *r = model_recipe();
  switch (section) {
    case SectionTop: return UI_ROUND ? 0 : s_hero_h;
    case SectionIngredients: return r->ingredient_count ? SECTION_H : 0;
    default: return r->step_count ? SECTION_H : 0;
  }
}

static int16_t prv_round_cell_height(MenuLayer *menu, MenuIndex *index) {
  const bool selected = menu_layer_is_index_selected(menu, index);
  switch (index->section) {
    case SectionTop: {
      const TopRow top = prv_top(index->row);
      if (top == TopHero) {
        return selected ? s_hero_focus_h : s_hero_h;
      }
      if (!selected) {
        return UI_ROUND_ROW_H;
      }
      char sub[48];
      const UiRow row = prv_round_top(top, sub, sizeof(sub));
      return ui_round_row_height(menu, &row);
    }
    case SectionIngredients: {
      if (model_recipe()->ingredients[index->row].flags & INGREDIENT_HEADER) {
        return LABEL_H;
      }
      if (!selected) {
        return UI_ROUND_ROW_H;
      }
      char text[NAME_LEN + FOOD_LEN];
      const UiRow row = prv_round_ingredient((uint8_t)index->row, text, sizeof(text));
      return ui_round_row_height(menu, &row);
    }
    default: return selected ? prv_round_step(NULL, (uint8_t)index->row, prv_width()) : UI_ROUND_ROW_H;
  }
}

static int16_t prv_cell_height(MenuLayer *menu, MenuIndex *index, void *context) {
  if (UI_ROUND) {
    return prv_round_cell_height(menu, index);
  }
  switch (index->section) {
    case SectionTop: return ROW_H;
    case SectionIngredients: return s_ing_h[index->row];
    default: return s_step_h[index->row];
  }
}

static int16_t prv_meta_w(IconId icon, const char *text) {
  const GSize t = graphics_text_layout_get_content_size(text, ui_font_text(), GRect(0, 0, 160, 22),
                                                        GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  return (int16_t)(ui_icon_size(icon).w + 4 + t.w);
}

static void prv_draw_meta(GContext *ctx, int16_t x, int16_t y, IconId icon, const char *text, int16_t *out_x) {
  const GSize s = ui_icon_size(icon);
  ui_icon_draw(ctx, icon, GPoint(x, (int16_t)(y + (18 - s.h) / 2 + 1)), UI_ACCENT);
  x += s.w + 4;
  const GSize t = graphics_text_layout_get_content_size(text, ui_font_text(), GRect(0, 0, 160, 22),
                                                        GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  graphics_context_set_text_color(ctx, UI_MUTED);
  graphics_draw_text(ctx, text, ui_font_text(), GRect(x, (int16_t)(y - 3), t.w + 2, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  *out_x = (int16_t)(x + t.w + 12);
}

// The time and servings line; round screens centre it in `width`.
static void prv_draw_metas(GContext *ctx, int16_t width, int16_t y) {
  const Recipe *r = model_recipe();
  const int32_t minutes = r->working + r->waiting;
  char time_text[20];
  ui_format_minutes(time_text, sizeof(time_text), minutes);
  char servings[48];
  prv_servings_text(servings, sizeof(servings));
  int16_t x = UI_PAD;
  if (UI_ROUND) {
    const int16_t total = (int16_t)((minutes > 0 ? prv_meta_w(IconClock, time_text) + 12 : 0) +
                                    prv_meta_w(IconUsers, servings));
    x = (int16_t)((width - total) / 2);
  }
  if (minutes > 0) {
    prv_draw_meta(ctx, x, y, IconClock, time_text, &x);
  }
  prv_draw_meta(ctx, x, y, IconUsers, servings, &x);
}

static void prv_draw_hero(GContext *ctx, const Layer *cell) {
  const Recipe *r = model_recipe();
  const GRect b = layer_get_bounds(cell);
  const int16_t w = (int16_t)(b.size.w - 2 * UI_PAD);
  graphics_context_set_fill_color(ctx, UI_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  int16_t y = 0;
  const int16_t name_h = ui_text_height(r->name, ui_font_title(), w, HERO_NAME_MAX);
  graphics_context_set_text_color(ctx, UI_FG);
  graphics_draw_text(ctx, r->name, ui_font_title(), GRect(UI_PAD, y, w, name_h + 4), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  y += name_h + 8;
  prv_draw_metas(ctx, b.size.w, y);
  y += 22;
  if (r->desc[0]) {
    graphics_context_set_text_color(ctx, UI_MUTED);
    graphics_draw_text(ctx, r->desc, ui_font_text(), GRect(UI_PAD, (int16_t)(y - 2), w, HERO_DESC_MAX),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
}

// Round screens: the hero row. It is text to read, not a choice, so it keeps the background when
// selected and shows the description then.
static void prv_draw_round_hero(GContext *ctx, const Layer *cell) {
  const Recipe *r = model_recipe();
  const GRect b = layer_get_bounds(cell);
  const bool focus = menu_cell_layer_is_highlighted(cell);
  graphics_context_set_fill_color(ctx, UI_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  const int16_t w = focus ? HERO_ROUND_FOCUS_W : HERO_ROUND_W;
  const int16_t x = (int16_t)((b.size.w - w) / 2);
  int16_t y = focus ? 8 : 0;
  const int16_t name_h = ui_text_height(r->name, ui_font_title(), w, focus ? HERO_NAME_MAX : HERO_ROUND_NAME_MAX);
  graphics_context_set_text_color(ctx, UI_FG);
  graphics_draw_text(ctx, r->name, ui_font_title(), GRect(x, (int16_t)(y - 4), w, name_h + 4),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  y += name_h + (focus ? 4 : 2);
  prv_draw_metas(ctx, b.size.w, y);
  y += META_H + 4;
  const int16_t desc_h = focus ? prv_round_desc_h(name_h) : 0;
  if (desc_h > 0) {
    graphics_context_set_text_color(ctx, UI_MUTED);
    graphics_draw_text(ctx, r->desc, ui_font_text(), GRect(x, (int16_t)(y - 4), w, desc_h + 4),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
}

static void prv_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *context) {
  const Recipe *r = model_recipe();
  char text[32];
  switch (section) {
    case SectionTop:
      if (!UI_ROUND) {
        prv_draw_hero(ctx, cell);
      }
      return;
    case SectionIngredients: {
      int n = 0;
      for (uint8_t i = 0; i < r->ingredients_received; i++) {
        n += (r->ingredients[i].flags & INGREDIENT_HEADER) ? 0 : 1;
      }
      snprintf(text, sizeof(text), "INGREDIENTS \u00b7 %d", n);
      break;
    }
    default: snprintf(text, sizeof(text), "STEPS \u00b7 %d", r->step_count); break;
  }
  ui_draw_section_header(ctx, cell, text);
}

static void prv_draw_top(GContext *ctx, const Layer *cell, uint16_t row) {
  const TopRow top = prv_top(row);
  if (UI_ROUND) {
    if (top == TopHero) {
      prv_draw_round_hero(ctx, cell);
      return;
    }
    char sub[48];
    const UiRow round = prv_round_top(top, sub, sizeof(sub));
    ui_draw_round_row(ctx, cell, &round);
    return;
  }
  const Recipe *r = model_recipe();
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  if (top == TopStart) {
    char sub[24];
    if (r->state == RecipeReady) {
      snprintf(sub, sizeof(sub), r->step_count == 1 ? "1 step" : "%d steps", r->step_count);
    } else {
      snprintf(sub, sizeof(sub), "Loading steps\u2026");
    }
    ui_draw_row(ctx, cell, IconPlay, "Start cooking", sub);
    return;
  }
  ui_draw_row(ctx, cell, IconUsers, "Servings", NULL);
  char num[20];
  ui_format_x100(num, sizeof(num), r->chosen_x100);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_ACCENT);
  graphics_draw_text(ctx, num, ui_font_title(), GRect(b.size.w - 70 - UI_PAD, (int16_t)((b.size.h - 30) / 2), 70, 30),
                     GTextOverflowModeFill, GTextAlignmentRight, NULL);
}

static void prv_draw_ingredient(GContext *ctx, const Layer *cell, uint8_t i) {
  const Ingredient *ing = &model_recipe()->ingredients[i];
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  if (ing->flags & INGREDIENT_HEADER) {
    // Round screens centre the label, inside the circle wherever it scrolls.
    const int16_t inset = UI_ROUND ? UI_ROUND_PREVIEW_INSET : UI_PAD;
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_ACCENT);
    graphics_draw_text(ctx, ing->food ? ing->food : "", ui_font_small_bold(),
                       GRect(inset, (int16_t)(b.size.h - 21), b.size.w - 2 * inset, 18),
                       GTextOverflowModeTrailingEllipsis, UI_ROUND ? GTextAlignmentCenter : GTextAlignmentLeft, NULL);
    return;
  }
  if (UI_ROUND) {
    char text[NAME_LEN + FOOD_LEN];
    const UiRow row = prv_round_ingredient(i, text, sizeof(text));
    ui_draw_round_row(ctx, cell, &row);
    return;
  }
  const bool checked = model_ingredient_checked(i);
  const IconId icon = checked ? IconCheckOn : IconCheckOff;
  const GSize s = ui_icon_size(icon);
  ui_icon_draw(ctx, icon, GPoint(UI_PAD, 7), hi ? GColorBlack : checked ? UI_DONE : UI_MUTED);
  const int16_t x = (int16_t)(UI_PAD + s.w + UI_PAD);
  const int16_t w = (int16_t)(b.size.w - x - UI_PAD);
  char text[NAME_LEN + FOOD_LEN];
  model_ingredient_text(ing, text, sizeof(text));
  const int16_t text_h = ui_text_height(text, ui_font_row(), w, 66);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : checked ? UI_MUTED : UI_FG);
  graphics_draw_text(ctx, text, ui_font_row(), GRect(x, 1, w, text_h + 2), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  if (ing->note) {
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_MUTED);
    graphics_draw_text(ctx, ing->note, ui_font_small(), GRect(x, (int16_t)(text_h + 1), w, 34),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
}

// Round screens: a step that is not selected shows its number and one line, centred.
static void prv_draw_round_step_preview(GContext *ctx, const Layer *cell, uint8_t i) {
  const Step *s = &model_recipe()->steps[i];
  const GRect b = layer_get_bounds(cell);
  const bool bold = !s->received || s->name;
  const char *text = !s->received ? "Loading\u2026" : s->name ? s->name : s->text ? s->text : "";
  const GFont font = bold ? ui_font_row() : ui_font_text();
  const GSize t = graphics_text_layout_get_content_size(
      text, font, GRect(0, 0, (int16_t)(b.size.w - 2 * UI_ROUND_PREVIEW_INSET - 26), 22),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  const int16_t x = (int16_t)((b.size.w - 26 - t.w) / 2);
  prv_draw_ring(ctx, GPoint((int16_t)(x + 9), (int16_t)(b.size.h / 2)), i, UI_ACCENT);
  graphics_context_set_text_color(ctx, s->received && s->name ? UI_FG : UI_MUTED);
  graphics_draw_text(ctx, text, font, GRect((int16_t)(x + 26), (int16_t)(b.size.h / 2 - 13), (int16_t)(t.w + 2), 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}

static void prv_draw_step(GContext *ctx, const Layer *cell, uint8_t i) {
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  if (UI_ROUND) {
    if (hi) {
      prv_round_step(ctx, i, b.size.w);
    } else {
      prv_draw_round_step_preview(ctx, cell, i);
    }
    return;
  }
  const Step *s = &model_recipe()->steps[i];
  prv_draw_ring(ctx, GPoint(UI_PAD + 9, 16), i, hi ? GColorBlack : UI_ACCENT);
  const int16_t x = UI_PAD + 26;
  const int16_t w = (int16_t)(b.size.w - x - UI_PAD);
  int16_t y = 3;
  if (!s->received) {
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_MUTED);
    graphics_draw_text(ctx, "Loading\u2026", ui_font_text(), GRect(x, y, w, 22), GTextOverflowModeFill,
                       GTextAlignmentLeft, NULL);
    return;
  }
  if (s->name) {
    const int16_t h = ui_text_height(s->name, ui_font_row(), w, 22);
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_FG);
    graphics_draw_text(ctx, s->name, ui_font_row(), GRect(x, y, w, h), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentLeft, NULL);
    y += h;
  }
  const char *text = s->text ? s->text : "";
  const int16_t h = ui_text_height(text, ui_font_text(), w, STEP_PREVIEW_H);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : s->name ? UI_MUTED : UI_FG);
  graphics_draw_text(ctx, text, ui_font_text(), GRect(x, y, w, h), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  y += h;
  if (s->seconds > 0) {
    char clock[16];
    ui_format_duration(clock, sizeof(clock), s->seconds);
    ui_icon_draw(ctx, IconClock, GPoint(x, (int16_t)(y + 3)), hi ? GColorBlack : UI_HOT);
    graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_HOT);
    graphics_draw_text(ctx, clock, ui_font_small_bold(), GRect(x + 18, (int16_t)(y - 1), 80, 18),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  }
}

static void prv_draw_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  switch (index->section) {
    case SectionTop: prv_draw_top(ctx, cell, index->row); break;
    case SectionIngredients: prv_draw_ingredient(ctx, cell, (uint8_t)index->row); break;
    default: prv_draw_step(ctx, cell, (uint8_t)index->row); break;
  }
}

// Servings stepper ------------------------------------------------------------------------------

static void prv_servings_changed(int32_t value_x100, void *context) {
  model_recipe()->chosen_x100 = value_x100;
}

static void prv_serv_push(void) {
  const Recipe *r = model_recipe();
  stepper_win_push(&(StepperConfig){
      .title = "Servings",
      .unit = r->servtext[0] ? r->servtext : "servings",
      .note = "Ingredient amounts follow.",
      .value = r->chosen_x100,
      .on_change = prv_servings_changed,
  });
}

// Selection -------------------------------------------------------------------------------------

// Ingredient headers are labels, not choices: the selection steps over them.
static void prv_selection_will_change(MenuLayer *menu, MenuIndex *new_index, MenuIndex old_index, void *context) {
  const Recipe *r = model_recipe();
  if (new_index->section != SectionIngredients || !(r->ingredients[new_index->row].flags & INGREDIENT_HEADER)) {
    return;
  }
  const bool down = menu_index_compare(new_index, &old_index) > 0;
  if (down) {
    if (new_index->row + 1 < r->ingredients_received) {
      new_index->row++;
    } else {
      *new_index = (MenuIndex){.section = SectionSteps, .row = 0};
    }
  } else if (new_index->row > 0) {
    new_index->row--;
  } else {
    *new_index = (MenuIndex){.section = SectionTop, .row = prv_top_index(TopServings)};
  }
}

static void prv_select(MenuLayer *menu, MenuIndex *index, void *context) {
  const Recipe *r = model_recipe();
  switch (index->section) {
    case SectionTop: {
      // The hero, on round screens, is text to read.
      const TopRow top = prv_top(index->row);
      if (top == TopServings) {
        prv_serv_push();
      } else if (top == TopStart && r->state == RecipeReady && r->step_count > 0) {
        cook_win_push(0);
      } else if (top == TopStart) {
        vibes_short_pulse();
      }
      break;
    }
    case SectionIngredients:
      if (!(r->ingredients[index->row].flags & INGREDIENT_HEADER)) {
        model_ingredient_toggle((uint8_t)index->row);
        layer_mark_dirty(menu_layer_get_layer(s_menu));
      }
      break;
    default:
      if (r->state == RecipeReady) {
        cook_win_push((uint8_t)index->row);
      } else {
        vibes_short_pulse();
      }
      break;
  }
}

// Overlay: loading and errors -------------------------------------------------------------------

static void prv_frame(void *context) {
  s_anim = NULL;
  s_frame++;
  layer_mark_dirty(s_overlay);
  if (!model_recipe()->has_head && model_recipe()->state == RecipeLoading) {
    s_anim = app_timer_register(FRAME_MS, prv_frame, NULL);
  }
}

static void prv_overlay_update(Layer *layer, GContext *ctx) {
  const Recipe *r = model_recipe();
  const GRect b = layer_get_bounds(layer);
  if (r->state == RecipeFailed) {
    char body[128];
    snprintf(body, sizeof(body), "%s\nSelect to try again.", r->error_text);
    ui_draw_message(ctx, b, r->error == ERR_OFFLINE ? IconOffline : r->error == ERR_SETUP ? IconSetup : IconEmpty,
                    UI_HOT, r->error == ERR_NOT_FOUND ? "Not found" : "Couldn\u2019t load", body);
    return;
  }
  const int16_t inset = UI_ROUND ? UI_ROUND_PREVIEW_INSET : UI_PAD;
  const int16_t w = (int16_t)(b.size.w - 2 * inset);
  if (UI_ROUND) {
    // The name sits above the dots, where the circle is wide enough for it.
    const int16_t name_h = ui_text_height(r->name, ui_font_title(), w, HERO_ROUND_NAME_MAX);
    graphics_context_set_text_color(ctx, UI_FG);
    graphics_draw_text(ctx, r->name, ui_font_title(), GRect(inset, (int16_t)(b.size.h / 2 - name_h - 4), w, name_h + 4),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  } else {
    graphics_context_set_text_color(ctx, UI_FG);
    graphics_draw_text(ctx, r->name, ui_font_title(), GRect(UI_PAD, 0, w, HERO_NAME_MAX),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
  ui_draw_loading(ctx, GRect(0, b.size.h / 2, b.size.w, 40), s_frame);
}

static void prv_apply(void) {
  const Recipe *r = model_recipe();
  const bool overlay = !r->has_head || r->state == RecipeFailed;
  layer_set_hidden(s_overlay, !overlay);
  layer_set_hidden(menu_layer_get_layer(s_menu), overlay);
  if (overlay) {
    window_set_click_config_provider(s_window, prv_click_config);
    layer_mark_dirty(s_overlay);
    if (r->state == RecipeLoading && !s_anim) {
      s_anim = app_timer_register(FRAME_MS, prv_frame, NULL);
    }
    return;
  }
  menu_layer_set_click_config_onto_window(s_menu, s_window);
  prv_measure_hero();
  prv_measure_lists();
  menu_layer_reload_data(s_menu);
  if (UI_ROUND && !s_placed) {
    // Round screens open on Start, with the hero above it.
    s_placed = true;
    menu_layer_set_selected_index(s_menu, (MenuIndex){.section = SectionTop, .row = TopStart}, MenuRowAlignCenter,
                                  false);
  }
}

static void prv_retry(ClickRecognizerRef recognizer, void *context) {
  Recipe *r = model_recipe();
  if (r->state != RecipeFailed) {
    return;
  }
  const uint32_t id = r->id;
  char name[NAME_LEN];
  ui_copy(name, sizeof(name), r->name);
  model_recipe_reset(id, name);
  if (!comm_request_recipe(id)) {
    model_recipe_fail(ERR_OFFLINE, "Too many requests at once.");
  }
  prv_apply();
}

static void prv_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_retry);
}

void recipe_win_on_update(void) {
  if (!s_window) {
    return;
  }
  const Recipe *r = model_recipe();
  prv_apply();
  if (r->state == RecipeReady && !s_measured_ready && s_resume_step >= 0) {
    // Resuming: go straight on to the step, once.
    const int step = s_resume_step > r->step_count ? r->step_count : s_resume_step;
    s_resume_step = -1;
    cook_win_push((uint8_t)step);
  }
  s_measured_ready = r->state == RecipeReady;
}

// Window ----------------------------------------------------------------------------------------

static void prv_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds(root);
  s_status = ui_status_create(GRect(0, 0, b.size.w, UI_STATUS_H), "Recipe");
  s_placed = false;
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
                               .selection_will_change = prv_selection_will_change,
                           });
  s_overlay = layer_create(UI_ROUND ? body : GRect(0, UI_STATUS_H + 4, b.size.w, b.size.h - UI_STATUS_H - 4));
  layer_set_update_proc(s_overlay, prv_overlay_update);
  layer_add_child(root, menu_layer_get_layer(s_menu));
  layer_add_child(root, s_overlay);
  layer_add_child(root, s_status);
  prv_apply();
}

static void prv_appear(Window *window) {
  // Servings may have changed in the stepper.
  if (model_recipe()->has_head) {
    prv_measure_lists();
    menu_layer_reload_data(s_menu);
  }
}

static void prv_unload(Window *window) {
  if (s_anim) {
    app_timer_cancel(s_anim);
    s_anim = NULL;
  }
  menu_layer_destroy(s_menu);
  layer_destroy(s_overlay);
  ui_status_destroy(s_status);
  window_destroy(s_window);
  s_window = NULL;
}

void recipe_win_push(uint32_t id, const char *name_hint, int resume_step) {
  // One recipe at a time: windows of the old one would show the new recipe's data.
  cook_win_close();
  stepper_win_close();
  if (s_window) {
    window_stack_remove(s_window, false);
  }
  s_resume_step = resume_step;
  s_measured_ready = false;
  model_recipe_reset(id, name_hint);
  if (!comm_request_recipe(id)) {
    model_recipe_fail(ERR_OFFLINE, "Too many requests at once.");
  }
  s_window = window_create();
  window_set_background_color(s_window, UI_BG);
  window_set_window_handlers(s_window, (WindowHandlers){
                                           .load = prv_load,
                                           .appear = prv_appear,
                                           .unload = prv_unload,
                                       });
  window_stack_push(s_window, true);
}

void recipe_win_open_step(uint32_t id, const char *name, uint8_t step) {
  const Recipe *r = model_recipe();
  if (r->state == RecipeReady && r->id == id && s_window) {
    cook_win_push(step > r->step_count ? r->step_count : step);
    return;
  }
  recipe_win_push(id, name, step);
}
