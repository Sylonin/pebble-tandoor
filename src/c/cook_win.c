#include "cook_win.h"

#include "comm.h"
#include "model.h"
#include "timers.h"
#include "timers_win.h"
#include "ui.h"

#define PROGRESS_H 5
#define CARD_H 54
#define SCROLL_MS 180
#define SLIDE 36
#define MAX_STEP_INGREDIENTS 16
#define CONTENT_MAX 4000
// Round screens: the timer card is a cap of the circle, the step text flows inside the circle with
// this inset and turns page by page, and arrows above and below the page say there is more.
#define CARD_ROUND_H 64
#define FLOW_INSET 10
#define ARROW_H 10
#define ROUND_PROGRESS_W 120
#define DONE_ROUND_INSET 30
#define DONE_ROUND_PILL_W 150
#define RULE_H 6
#define LABEL_H 18

typedef enum { LogIdle, LogSending, LogDone, LogFailed } LogState;

static Window *s_window;
static Layer *s_status;
static Layer *s_progress;
static Layer *s_content;
static Layer *s_card;
// Round screens: flow and paging of the step text.
static GTextAttributes *s_attrs;
static Animation *s_anim;
static uint8_t s_step;
static int16_t s_offset;
static int16_t s_slide;
static int16_t s_content_h;
static int16_t s_from_offset;
static int16_t s_to_offset;
static int16_t s_from_slide;
static LogState s_log;
static uint32_t s_log_req;
static char s_log_text[96];
static char s_title[TIMER_LABEL_LEN];

static const Recipe *prv_recipe(void) {
  return model_recipe();
}

static bool prv_done_page(void) {
  return s_step >= prv_recipe()->step_count;
}

static const Step *prv_current(void) {
  return prv_done_page() ? NULL : &prv_recipe()->steps[s_step];
}

static bool prv_has_timer(void) {
  const Step *s = prv_current();
  return s && s->seconds > 0;
}

static int16_t prv_view_h(void) {
  return layer_get_bounds(s_content).size.h;
}

static int16_t prv_max_offset(void) {
  if (UI_ROUND) {
    // Pages turn whole, so the last one starts at a multiple of the page height.
    const int16_t page = prv_view_h();
    const int16_t pages = (int16_t)((s_content_h + page - 1) / page);
    return pages > 1 ? (int16_t)((pages - 1) * page) : 0;
  }
  const int16_t m = (int16_t)(s_content_h - prv_view_h());
  return m > 0 ? m : 0;
}

// Content ---------------------------------------------------------------------------------------

typedef struct {
  GContext *ctx;  // NULL while measuring
  int16_t x;
  int16_t w;
  int16_t y;
  int16_t shift;  // scroll offset and slide
  GTextAlignment align;
  // Round screens: the text's attributes, and where the content layer and its page are on screen.
  GTextAttributes *attrs;
  GRect page;
} Pen;

static Pen prv_pen(GContext *ctx) {
  const GRect frame = layer_get_frame(s_content);
  if (UI_ROUND) {
    return (Pen){.ctx = ctx, .x = 0, .w = frame.size.w, .align = GTextAlignmentCenter, .attrs = s_attrs, .page = frame};
  }
  return (Pen){.ctx = ctx, .x = UI_PAD, .w = (int16_t)(frame.size.w - 2 * UI_PAD), .align = GTextAlignmentLeft};
}

// The height of `text` at the pen. Round screens flow it inside the circle, a page at a time: a line
// that would cross the end of a page moves to the next one.
static int16_t prv_text_h(const Pen *pen, const char *text, GFont font, int16_t max_h, GTextOverflowMode mode) {
  if (!pen->attrs) {
    return ui_text_height(text, font, pen->w, max_h);
  }
  graphics_text_attributes_enable_paging(
      pen->attrs, GPoint((int16_t)(pen->page.origin.x + pen->x), (int16_t)(pen->page.origin.y + pen->y)), pen->page);
  return graphics_text_layout_get_content_size_with_attributes(text, font, GRect(pen->x, pen->y, pen->w, max_h), mode,
                                                               pen->align, pen->attrs)
      .h;
}

// Draws `text` at the pen, after prv_text_h measured it there.
static void prv_draw(const Pen *pen, const char *text, GFont font, GColor color, int16_t box_h,
                     GTextOverflowMode mode) {
  graphics_context_set_text_color(pen->ctx, color);
  graphics_draw_text(pen->ctx, text, font, GRect(pen->x, (int16_t)(pen->y - pen->shift), pen->w, box_h), mode,
                     pen->align, pen->attrs);
}

static void prv_text(Pen *pen, const char *text, GFont font, GColor color, int16_t gap_after) {
  if (!text || !text[0]) {
    return;
  }
  const int16_t h = prv_text_h(pen, text, font, CONTENT_MAX, GTextOverflowModeWordWrap);
  if (pen->ctx) {
    prv_draw(pen, text, font, color, (int16_t)(h + 4), GTextOverflowModeWordWrap);
  }
  pen->y += h + gap_after;
}

// Round screens: starts the next page when fewer than `h` pixels are left on this one, so a rule
// stays with the lines it introduces. Returns whether it did.
static bool prv_keep(Pen *pen, int16_t h) {
  if (!pen->attrs) {
    return false;
  }
  const int16_t used = (int16_t)(pen->y % pen->page.size.h);
  if (used + h <= pen->page.size.h) {
    return false;
  }
  pen->y = (int16_t)(pen->y - used + pen->page.size.h);
  return true;
}

// A rule above `keep` pixels of content. Round screens leave it out at the top of a page.
static void prv_rule(Pen *pen, int16_t keep) {
  if (prv_keep(pen, (int16_t)(RULE_H + keep))) {
    return;
  }
  if (pen->ctx) {
    // Round screens centre a short rule.
    const int16_t x0 = UI_ROUND ? (int16_t)(pen->x + pen->w / 2 - 30) : pen->x;
    const int16_t x1 = UI_ROUND ? (int16_t)(pen->x + pen->w / 2 + 30) : (int16_t)(pen->x + pen->w);
    graphics_context_set_stroke_color(pen->ctx, UI_LINE);
    graphics_draw_line(pen->ctx, GPoint(x0, (int16_t)(pen->y - pen->shift)), GPoint(x1, (int16_t)(pen->y - pen->shift)));
  }
  pen->y += RULE_H;
}

// Lays out the step; draws it when pen->ctx is set. Returns the content height.
static int16_t prv_layout_step(Pen *pen) {
  const Recipe *r = prv_recipe();
  const Step *s = prv_current();
  char label[32];
  snprintf(label, sizeof(label), "STEP %d OF %d", s_step + 1, r->step_count);
  pen->y = 4;
  prv_text(pen, label, ui_font_small_bold(), UI_ACCENT, 0);
  if (!s->received) {
    prv_text(pen, "Loading\u2026", ui_font_body(), UI_MUTED, 6);
    return pen->y;
  }
  prv_text(pen, s->name, ui_font_row(), UI_FG, 0);
  prv_text(pen, s->text, ui_font_body(), UI_FG, 8);

  uint8_t ings[MAX_STEP_INGREDIENTS];
  const uint8_t n = model_step_ingredients(s_step, ings, MAX_STEP_INGREDIENTS);
  if (n > 0) {
    prv_rule(pen, LABEL_H + 22);
    prv_text(pen, "YOU NEED", ui_font_small_bold(), UI_MUTED, 0);
    // Bullets would scatter down the middle of centred lines.
    const char *bullet = UI_ROUND ? "" : "\u2022 ";
    for (uint8_t i = 0; i < n; i++) {
      const Ingredient *ing = &r->ingredients[ings[i]];
      char text[NAME_LEN + FOOD_LEN + NOTE_LEN];
      char main[NAME_LEN + FOOD_LEN];
      model_ingredient_text(ing, main, sizeof(main));
      if (ing->note) {
        snprintf(text, sizeof(text), "%s%s, %s", bullet, main, ing->note);
      } else {
        snprintf(text, sizeof(text), "%s%s", bullet, main);
      }
      prv_text(pen, text, ui_font_row(), UI_FG, 0);
    }
    pen->y += 8;
  }

  prv_rule(pen, LABEL_H + 44);
  if (s_step + 1 < r->step_count) {
    const Step *next = &r->steps[s_step + 1];
    prv_text(pen, "NEXT", ui_font_small_bold(), UI_ACCENT, 0);
    const char *preview = next->name ? next->name : next->text;
    if (preview) {
      // Two lines are enough to say what comes.
      const int16_t h = prv_text_h(pen, preview, ui_font_text(), 44, GTextOverflowModeTrailingEllipsis);
      if (pen->ctx) {
        prv_draw(pen, preview, ui_font_text(), UI_MUTED, h, GTextOverflowModeTrailingEllipsis);
      }
      pen->y += h;
    }
  } else {
    prv_text(pen, "LAST STEP", ui_font_small_bold(), UI_ACCENT, 0);
    prv_text(pen, "Press Down to finish.", ui_font_text(), UI_MUTED, 0);
  }
  // Round screens turn whole pages: a margin after the text could start an empty one.
  pen->y += UI_ROUND ? 0 : 10;
  return pen->y;
}

static void prv_draw_done(GContext *ctx, GRect b) {
  const Recipe *r = prv_recipe();
  // Round screens keep the text and the button where the circle is wide enough for them.
  const int16_t inset = UI_ROUND ? DONE_ROUND_INSET : UI_PAD;
  const int16_t w = (int16_t)(b.size.w - 2 * inset);
  const GSize isz = ui_icon_size(IconDone);
  int16_t y = (int16_t)((UI_ROUND ? 24 : 16) - s_slide);
  ui_icon_draw(ctx, IconDone, GPoint((int16_t)((b.size.w - isz.w) / 2), y), UI_ACCENT);
  y += isz.h + 6;
  graphics_context_set_text_color(ctx, UI_FG);
  graphics_draw_text(ctx, "Enjoy your meal!", ui_font_title(), GRect(inset, y, w, 30), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  y += 30;
  graphics_context_set_text_color(ctx, UI_MUTED);
  graphics_draw_text(ctx, r->name, ui_font_text(), GRect(inset, y, w, 44), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
  const GRect pill = UI_ROUND ? GRect((int16_t)((b.size.w - DONE_ROUND_PILL_W) / 2), (int16_t)(b.size.h - 62),
                                      DONE_ROUND_PILL_W, 34)
                              : GRect(UI_PAD * 2, (int16_t)(b.size.h - 50), (int16_t)(b.size.w - 4 * UI_PAD), 34);
  y = pill.origin.y;
  const char *text = "Log as cooked";
  GColor fill = UI_ACCENT;
  GColor fg = GColorBlack;
  switch (s_log) {
    case LogIdle: break;
    case LogSending: text = "Logging\u2026"; fill = UI_LINE; fg = UI_FG; break;
    case LogDone: text = "Logged in Tandoor"; fill = UI_DONE; break;
    case LogFailed: text = "Retry logging"; fill = UI_HOT; break;
  }
  graphics_context_set_fill_color(ctx, fill);
  graphics_fill_rect(ctx, pill, 17, GCornersAll);
  graphics_context_set_text_color(ctx, fg);
  graphics_draw_text(ctx, text, ui_font_row(), GRect(pill.origin.x, (int16_t)(pill.origin.y + 5), pill.size.w, 24),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  if (s_log == LogFailed && s_log_text[0]) {
    graphics_context_set_text_color(ctx, UI_HOT);
    graphics_draw_text(ctx, s_log_text, ui_font_small(), GRect(inset, (int16_t)(y - 34), w, 34),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
}

static void prv_content_update(Layer *layer, GContext *ctx) {
  const GRect b = layer_get_bounds(layer);
  if (prv_done_page()) {
    prv_draw_done(ctx, b);
    return;
  }
  Pen pen = prv_pen(ctx);
  pen.shift = (int16_t)(s_offset - s_slide);
  prv_layout_step(&pen);
  // Scroll position, as a thin bar on the right. Round screens show arrows around the page instead.
  if (UI_ROUND) {
    return;
  }
  const int16_t max = (int16_t)(s_content_h - b.size.h);
  if (max > 0) {
    const int16_t bar_h = (int16_t)(b.size.h * b.size.h / s_content_h);
    const int16_t bar_y = (int16_t)((b.size.h - bar_h) * s_offset / max);
    graphics_context_set_fill_color(ctx, UI_LINE);
    graphics_fill_rect(ctx, GRect(b.size.w - 3, bar_y, 2, bar_h), 1, GCornersAll);
  }
}

static void prv_measure(void) {
  if (prv_done_page()) {
    s_content_h = 0;
    return;
  }
  Pen pen = prv_pen(NULL);
  s_content_h = prv_layout_step(&pen);
}

// Progress and timer card -----------------------------------------------------------------------

// A small triangle pointing up or down from `tip`.
static void prv_arrow(GContext *ctx, GPoint tip, bool up) {
  for (int16_t i = 0; i < 5; i++) {
    graphics_fill_rect(ctx, GRect((int16_t)(tip.x - i), (int16_t)(up ? tip.y + i : tip.y - i), (int16_t)(2 * i + 1), 1),
                       0, GCornerNone);
  }
}

static void prv_progress_update(Layer *layer, GContext *ctx) {
  const GRect b = layer_get_bounds(layer);
  const uint8_t n = prv_recipe()->step_count;
  if (n == 0) {
    return;
  }
  const int16_t gap = n > 20 ? 1 : 2;
  // Round screens centre a shorter bar, inside the narrow top of the circle.
  const int16_t total = UI_ROUND ? ROUND_PROGRESS_W : (int16_t)(b.size.w - 2 * UI_PAD);
  const int16_t left = (int16_t)((b.size.w - total) / 2);
  for (uint8_t i = 0; i < n; i++) {
    const int16_t x0 = (int16_t)(left + total * i / n);
    const int16_t x1 = (int16_t)(left + total * (i + 1) / n - (i + 1 < n ? gap : 0));
    GColor color = UI_LINE;
    if (i < s_step) {
      color = UI_ACCENT;
    } else if (i == s_step) {
      color = UI_FG;
    }
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(x0, 1, (int16_t)(x1 - x0), 3), 1, GCornersAll);
  }
  // Round screens: this layer reaches down to the timer card, around the page.
  if (UI_ROUND && !prv_done_page()) {
    graphics_context_set_fill_color(ctx, UI_MUTED);
    if (s_to_offset > 0) {
      prv_arrow(ctx, GPoint((int16_t)(b.size.w / 2), PROGRESS_H + 3), true);
    }
    if (s_to_offset < prv_max_offset()) {
      prv_arrow(ctx, GPoint((int16_t)(b.size.w / 2), (int16_t)(b.size.h - 4)), false);
    }
  }
}

typedef struct {
  GColor fill;
  GColor fg;
  GColor icon_bg;
  GColor icon_fg;
  IconId icon;
  const char *hint;
  int32_t seconds;
  // Seconds of the timer that have passed, and its length; a length of 0 hides the elapsed bar.
  int32_t done;
  int32_t duration;
} CardLook;

// Round screens: the card is the cap of the circle below the page, with the button and the time on
// one line and the hint under them.
static void prv_draw_round_card(GContext *ctx, const Layer *layer, const CardLook *look) {
  const GRect b = layer_get_bounds(layer);
  const GRect frame = layer_get_frame(layer);
  const GSize screen = layer_get_bounds(window_get_root_layer(s_window)).size;
  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_fill_color(ctx, look->fill);
  graphics_fill_circle(ctx, GPoint((int16_t)(b.size.w / 2), (int16_t)(screen.h / 2 - frame.origin.y)),
                       (uint16_t)(screen.w / 2 + 2));

  char clock[16];
  ui_format_clock(clock, sizeof(clock), look->seconds);
  const GSize csz = graphics_text_layout_get_content_size(clock, ui_font_digits(), GRect(0, 0, 120, 26),
                                                          GTextOverflowModeFill, GTextAlignmentLeft);
  const int16_t r = 12;
  const int16_t x = (int16_t)((b.size.w - 2 * r - UI_PAD - csz.w) / 2);
  const GPoint c = GPoint((int16_t)(x + r), 20);
  graphics_context_set_fill_color(ctx, look->icon_bg);
  graphics_fill_circle(ctx, c, r);
  const IconId shown = look->icon == IconBell ? IconTimer : look->icon;
  const GSize isz = ui_icon_size(shown);
  ui_icon_draw(ctx, shown,
               GPoint((int16_t)(c.x - isz.w / 2 + (shown == IconPlaySmall ? 1 : 0)), (int16_t)(c.y - isz.h / 2)),
               look->icon_fg);
  graphics_context_set_text_color(ctx, look->fg);
  graphics_draw_text(ctx, clock, ui_font_digits(), GRect((int16_t)(c.x + r + UI_PAD), (int16_t)(c.y - 14), csz.w + 2, 26),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, look->hint, ui_font_small_bold(), GRect(0, 33, b.size.w, 18), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  if (look->duration > 0) {
    const int16_t full = 80;
    graphics_context_set_fill_color(ctx, look->fg);
    graphics_fill_rect(ctx, GRect((int16_t)((b.size.w - full) / 2), 54, (int16_t)(full * look->done / look->duration), 2),
                       0, GCornerNone);
  }
}

// How the timer card of the current step looks; false when the step has no timer.
static bool prv_card_look(CardLook *look) {
  const Step *s = prv_current();
  if (!s || s->seconds <= 0) {
    return false;
  }
  const int slot = timers_find(prv_recipe()->id, s_step);
  const Timer *t = timers_get(slot);
  const TimerState state = t ? (TimerState)t->state : TimerIdle;
  *look = (CardLook){
      .fill = UI_LINE,
      .fg = UI_FG,
      .icon_bg = UI_ACCENT,
      .icon_fg = GColorBlack,
      .icon = IconPlaySmall,
      .hint = "Start",
      .seconds = s->seconds,
  };
  switch (state) {
    case TimerRunning:
      look->fill = UI_HOT;
      look->fg = GColorBlack;
      look->icon_bg = GColorBlack;
      look->icon_fg = UI_HOT;
      look->icon = IconPause;
      look->hint = "Pause";
      look->seconds = timers_left(slot);
      break;
    case TimerPaused:
      look->fg = UI_ACCENT;
      look->hint = "Resume";
      look->seconds = timers_left(slot);
      break;
    case TimerRinging:
      look->fill = UI_ACCENT;
      look->fg = GColorBlack;
      look->icon_bg = GColorBlack;
      look->icon_fg = UI_ACCENT;
      look->icon = IconBell;
      look->hint = "Done";
      look->seconds = timers_left(slot);
      break;
    case TimerIdle: break;
  }
  if ((state == TimerRunning || state == TimerPaused) && t->duration > 0) {
    look->done = t->duration - look->seconds;
    if (look->done < 0) {
      look->done = 0;
    }
    look->duration = t->duration;
  }
  return true;
}

static void prv_card_update(Layer *layer, GContext *ctx) {
  CardLook look;
  if (!prv_card_look(&look)) {
    return;
  }
  if (UI_ROUND) {
    prv_draw_round_card(ctx, layer, &look);
    return;
  }
  const GRect b = layer_get_bounds(layer);
  const GRect card = GRect(6, 4, (int16_t)(b.size.w - 12), (int16_t)(b.size.h - 10));
  graphics_context_set_fill_color(ctx, look.fill);
  graphics_fill_rect(ctx, card, 10, GCornersAll);

  // Round button with the action's icon.
  const int16_t r = 15;
  const GPoint c = GPoint((int16_t)(card.origin.x + 8 + r), (int16_t)(card.origin.y + card.size.h / 2));
  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_fill_color(ctx, look.icon_bg);
  graphics_fill_circle(ctx, c, r);
  const IconId shown = look.icon == IconBell ? IconTimer : look.icon;
  const GSize isz = ui_icon_size(shown);
  ui_icon_draw(ctx, shown, GPoint((int16_t)(c.x - isz.w / 2 + (shown == IconPlaySmall ? 1 : 0)), (int16_t)(c.y - isz.h / 2)),
               look.icon_fg);

  char clock[16];
  ui_format_clock(clock, sizeof(clock), look.seconds);
  const int16_t tx = (int16_t)(c.x + r + 10);
  graphics_context_set_text_color(ctx, look.fg);
  graphics_draw_text(ctx, clock, ui_font_digits(), GRect(tx, (int16_t)(card.origin.y + 7), 90, 26),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, look.hint, ui_font_small_bold(),
                     GRect(card.origin.x, (int16_t)(card.origin.y + 11), (int16_t)(card.size.w - 10), 18),
                     GTextOverflowModeFill, GTextAlignmentRight, NULL);
  // Elapsed share along the bottom edge.
  if (look.duration > 0) {
    const int16_t full = (int16_t)(card.size.w - 20);
    const int16_t w = (int16_t)(full * look.done / look.duration);
    graphics_context_set_fill_color(ctx, look.fg);
    graphics_fill_rect(ctx, GRect((int16_t)(card.origin.x + 10), (int16_t)(card.origin.y + card.size.h - 6), w, 2), 0,
                       GCornerNone);
  }
}

// Round screens: the progress layer reaches down to the card, so it can draw the arrows around the
// page; the done page uses the whole body.
static void prv_layout_round(GRect b) {
  const int16_t card_h = prv_has_timer() ? CARD_ROUND_H : 0;
  const int16_t bottom = (int16_t)(b.size.h - (card_h ? card_h : UI_STATUS_H));
  layer_set_frame(s_progress, GRect(0, UI_STATUS_H, b.size.w, (int16_t)(bottom - UI_STATUS_H)));
  if (prv_done_page()) {
    layer_set_frame(s_content, ui_body_frame(b));
  } else {
    const int16_t top = UI_STATUS_H + PROGRESS_H + ARROW_H;
    layer_set_frame(s_content, GRect(0, top, b.size.w, (int16_t)(bottom - ARROW_H - top)));
  }
  layer_set_frame(s_card, GRect(0, (int16_t)(b.size.h - card_h), b.size.w, card_h));
  layer_set_hidden(s_card, card_h == 0);
}

static void prv_layout(void) {
  const GRect b = layer_get_bounds(window_get_root_layer(s_window));
  if (UI_ROUND) {
    prv_layout_round(b);
    return;
  }
  const int16_t top = UI_STATUS_H + PROGRESS_H;
  const int16_t card_h = prv_has_timer() ? CARD_H : 0;
  layer_set_frame(s_content, GRect(0, top, b.size.w, (int16_t)(b.size.h - top - card_h)));
  layer_set_frame(s_card, GRect(0, (int16_t)(b.size.h - card_h), b.size.w, card_h));
  layer_set_hidden(s_card, card_h == 0);
}

// Scrolling and paging --------------------------------------------------------------------------

static void prv_anim_update(Animation *animation, const AnimationProgress progress) {
  s_offset = (int16_t)(s_from_offset + (s_to_offset - s_from_offset) * progress / ANIMATION_NORMALIZED_MAX);
  s_slide = (int16_t)(s_from_slide - s_from_slide * progress / ANIMATION_NORMALIZED_MAX);
  layer_mark_dirty(s_content);
  if (UI_ROUND) {
    layer_mark_dirty(s_progress);
  }
}

static const AnimationImplementation ANIM_IMPL = {.update = prv_anim_update};

static void prv_anim_stopped(Animation *animation, bool finished, void *context) {
  if (animation == s_anim) {
    s_anim = NULL;
  }
}

static void prv_animate(int16_t to_offset, int16_t from_slide) {
  if (s_anim) {
    animation_unschedule(s_anim);
    s_anim = NULL;
  }
  s_from_offset = s_offset;
  s_to_offset = to_offset;
  s_from_slide = from_slide;
  s_slide = from_slide;
  s_anim = animation_create();
  if (!s_anim) {
    s_offset = to_offset;
    s_slide = 0;
    layer_mark_dirty(s_content);
    return;
  }
  animation_set_duration(s_anim, SCROLL_MS);
  animation_set_curve(s_anim, AnimationCurveEaseOut);
  animation_set_implementation(s_anim, &ANIM_IMPL);
  // The system frees a finished animation; forget it then.
  animation_set_handlers(s_anim, (AnimationHandlers){.stopped = prv_anim_stopped}, NULL);
  animation_schedule(s_anim);
}

static void prv_go(uint8_t step, int16_t slide) {
  s_step = step;
  s_offset = 0;
  prv_layout();
  prv_measure();
  layer_mark_dirty(s_progress);
  layer_mark_dirty(s_card);
  if (prv_done_page()) {
    model_session_clear();
  } else {
    model_session_save(s_step);
  }
  prv_animate(0, slide);
}

// How far Up and Down scroll: round screens turn a whole page, others keep some lines in view.
static int16_t prv_page(void) {
  if (UI_ROUND) {
    return prv_view_h();
  }
  const int16_t page = (int16_t)(prv_view_h() - 44);
  return page < 40 ? 40 : page;
}

static void prv_down(ClickRecognizerRef recognizer, void *context) {
  const int16_t max = prv_max_offset();
  if (!prv_done_page() && s_to_offset < max) {
    const int16_t to = (int16_t)(s_to_offset + prv_page());
    prv_animate(to > max ? max : to, 0);
    return;
  }
  if (click_recognizer_is_repeating(recognizer) || prv_done_page()) {
    return;
  }
  prv_go((uint8_t)(s_step + 1), SLIDE);
}

static void prv_up(ClickRecognizerRef recognizer, void *context) {
  if (!prv_done_page() && s_to_offset > 0) {
    const int16_t to = (int16_t)(s_to_offset - prv_page());
    prv_animate(to < 0 ? 0 : to, 0);
    return;
  }
  if (click_recognizer_is_repeating(recognizer) || s_step == 0) {
    return;
  }
  prv_go((uint8_t)(s_step - 1), -SLIDE);
}

static void prv_log_cooked(void) {
  if (s_log == LogSending || s_log == LogDone) {
    return;
  }
  const Recipe *r = prv_recipe();
  s_log_req = comm_send_cooked(r->id, r->chosen_x100);
  s_log = s_log_req ? LogSending : LogFailed;
  layer_mark_dirty(s_content);
}

static void prv_select(ClickRecognizerRef recognizer, void *context) {
  if (prv_done_page()) {
    prv_log_cooked();
    return;
  }
  const Step *s = prv_current();
  if (!s->received || s->seconds <= 0) {
    prv_go((uint8_t)(s_step + 1), SLIDE);
    return;
  }
  const Recipe *r = prv_recipe();
  const int slot = timers_find(r->id, s_step);
  if (slot < 0) {
    if (timers_start(r->id, s_step, s->seconds, s_title) < 0) {
      vibes_double_pulse();
      return;
    }
    vibes_short_pulse();
  } else {
    timers_toggle(slot);
  }
  layer_mark_dirty(s_card);
}

// Step menu (long Select) -----------------------------------------------------------------------

typedef enum {
  ActStart,
  ActRestart,
  ActMinute,
  ActCancel,
  ActTimers,
  ActSteps,
  ActFinish,
} Act;

static void prv_action(ActionMenu *menu, const ActionMenuItem *item, void *context) {
  const Act act = (Act)(uintptr_t)action_menu_item_get_action_data(item);
  const Recipe *r = prv_recipe();
  const int slot = timers_find(r->id, s_step);
  switch (act) {
    case ActStart: {
      const Step *s = prv_current();
      if (s) {
        timers_start(r->id, s_step, s->seconds, s_title);
      }
      break;
    }
    case ActRestart: timers_restart(slot); break;
    case ActMinute: timers_add_minute(slot); break;
    case ActCancel: timers_cancel(slot); break;
    case ActTimers: timers_win_push(); break;
    case ActSteps: window_stack_remove(s_window, true); break;
    case ActFinish: prv_go(r->step_count, SLIDE); break;
  }
  layer_mark_dirty(s_card);
}

static void prv_menu_closed(ActionMenu *menu, const ActionMenuItem *performed, void *context) {
  action_menu_hierarchy_destroy(action_menu_get_root_level(menu), NULL, NULL);
}

static void prv_long_select(ClickRecognizerRef recognizer, void *context) {
  const Recipe *r = prv_recipe();
  ActionMenuLevel *level = action_menu_level_create(7);
  if (!level) {
    return;
  }
  const int slot = prv_done_page() ? -1 : timers_find(r->id, s_step);
  if (prv_has_timer()) {
    if (slot < 0) {
      action_menu_level_add_action(level, "Start timer", prv_action, (void *)ActStart);
    } else {
      action_menu_level_add_action(level, "Add a minute", prv_action, (void *)ActMinute);
      action_menu_level_add_action(level, "Restart timer", prv_action, (void *)ActRestart);
      action_menu_level_add_action(level, "Cancel timer", prv_action, (void *)ActCancel);
    }
  }
  uint8_t slots[MAX_TIMERS];
  if (timers_sorted(slots) > 0) {
    action_menu_level_add_action(level, "All timers", prv_action, (void *)ActTimers);
  }
  action_menu_level_add_action(level, "Ingredients and steps", prv_action, (void *)ActSteps);
  if (!prv_done_page()) {
    action_menu_level_add_action(level, "Finish cooking", prv_action, (void *)ActFinish);
  }
  ActionMenuConfig config = {
      .root_level = level,
      .colors = {.background = UI_ACCENT, .foreground = GColorBlack},
      .did_close = prv_menu_closed,
      .align = ActionMenuAlignCenter,
  };
  action_menu_open(&config);
}

static void prv_click_config(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 120, prv_down);
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 120, prv_up);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, prv_long_select, NULL);
}

// Window ----------------------------------------------------------------------------------------

static void prv_timers_changed(void) {
  if (s_card) {
    layer_mark_dirty(s_card);
  }
}

static void prv_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  const GRect b = layer_get_bounds(root);
  s_status = ui_status_create(GRect(0, 0, b.size.w, UI_STATUS_H), s_title);
  s_progress = layer_create(GRect(0, UI_STATUS_H, b.size.w, PROGRESS_H));
  layer_set_update_proc(s_progress, prv_progress_update);
  s_content = layer_create(GRect(0, UI_STATUS_H + PROGRESS_H, b.size.w, b.size.h - UI_STATUS_H - PROGRESS_H));
  layer_set_update_proc(s_content, prv_content_update);
  s_card = layer_create(GRect(0, b.size.h - CARD_H, b.size.w, CARD_H));
  layer_set_update_proc(s_card, prv_card_update);
  layer_add_child(root, s_content);
  layer_add_child(root, s_card);
  layer_add_child(root, s_progress);
  layer_add_child(root, s_status);
  if (UI_ROUND) {
    s_attrs = graphics_text_attributes_create();
    graphics_text_attributes_enable_screen_text_flow(s_attrs, FLOW_INSET);
  }
}

static void prv_appear(Window *window) {
  timers_observe(prv_timers_changed);
  if (model_settings()->backlight) {
    light_enable(true);
  }
}

static void prv_disappear(Window *window) {
  timers_unobserve(prv_timers_changed);
  light_enable(false);
}

static void prv_unload(Window *window) {
  if (s_anim) {
    animation_unschedule(s_anim);
    s_anim = NULL;
  }
  layer_destroy(s_content);
  layer_destroy(s_card);
  layer_destroy(s_progress);
  ui_status_destroy(s_status);
  if (s_attrs) {
    graphics_text_attributes_destroy(s_attrs);
    s_attrs = NULL;
  }
  s_content = NULL;
  s_card = NULL;
  window_destroy(s_window);
  s_window = NULL;
}

void cook_win_push(uint8_t step) {
  const Recipe *r = prv_recipe();
  if (step > r->step_count) {
    step = r->step_count;
  }
  if (s_window && window_stack_get_top_window() != s_window) {
    // Opened again from a timer while other windows cover it: open it afresh on top.
    window_stack_remove(s_window, false);
  }
  if (!s_window) {
    ui_copy(s_title, sizeof(s_title), r->name);
    s_log = LogIdle;
    s_log_req = 0;
    s_window = window_create();
    window_set_background_color(s_window, UI_BG);
    window_set_click_config_provider(s_window, prv_click_config);
    window_set_window_handlers(s_window, (WindowHandlers){
                                             .load = prv_load,
                                             .appear = prv_appear,
                                             .disappear = prv_disappear,
                                             .unload = prv_unload,
                                         });
    window_stack_push(s_window, true);
  }
  prv_go(step, 0);
}

void cook_win_close(void) {
  if (s_window) {
    window_stack_remove(s_window, false);
  }
}

void cook_win_on_result(uint32_t req, uint8_t state, const char *text) {
  if (!s_window || req != s_log_req) {
    return;
  }
  s_log = state == 0 ? LogDone : LogFailed;
  ui_copy(s_log_text, sizeof(s_log_text), text);
  if (s_log == LogDone) {
    vibes_short_pulse();
  }
  layer_mark_dirty(s_content);
}
