#include "ui.h"

#include <string.h>

#include "timers.h"

#define MAX_STATUS 8

static const uint32_t ICON_RESOURCES[IconCount] = {
    [IconPlan] = RESOURCE_ID_ICON_PLAN,
    [IconSearch] = RESOURCE_ID_ICON_SEARCH,
    [IconRecent] = RESOURCE_ID_ICON_RECENT,
    [IconBook] = RESOURCE_ID_ICON_BOOK,
    [IconTag] = RESOURCE_ID_ICON_TAG,
    [IconAll] = RESOURCE_ID_ICON_ALL,
    [IconRandom] = RESOURCE_ID_ICON_RANDOM,
    [IconTimer] = RESOURCE_ID_ICON_TIMER,
    [IconResume] = RESOURCE_ID_ICON_RESUME,
    [IconChevron] = RESOURCE_ID_ICON_CHEVRON,
    [IconClock] = RESOURCE_ID_ICON_CLOCK,
    [IconUsers] = RESOURCE_ID_ICON_USERS,
    [IconPlay] = RESOURCE_ID_ICON_PLAY,
    [IconCheckOn] = RESOURCE_ID_ICON_CHECK_ON,
    [IconCheckOff] = RESOURCE_ID_ICON_CHECK_OFF,
    [IconPause] = RESOURCE_ID_ICON_PAUSE,
    [IconPlaySmall] = RESOURCE_ID_ICON_PLAY_SMALL,
    [IconPlus] = RESOURCE_ID_ICON_PLUS,
    [IconDismiss] = RESOURCE_ID_ICON_DISMISS,
    [IconStep] = RESOURCE_ID_ICON_STEP,
    [IconBell] = RESOURCE_ID_ICON_BELL,
    [IconDone] = RESOURCE_ID_ICON_DONE,
    [IconSetup] = RESOURCE_ID_ICON_SETUP,
    [IconOffline] = RESOURCE_ID_ICON_OFFLINE,
    [IconEmpty] = RESOURCE_ID_ICON_EMPTY,
    [IconCart] = RESOURCE_ID_ICON_CART,
    [IconStore] = RESOURCE_ID_ICON_STORE,
    [IconRefresh] = RESOURCE_ID_ICON_REFRESH,
    [IconCancel] = RESOURCE_ID_ICON_CANCEL,
    [IconTrash] = RESOURCE_ID_ICON_TRASH,
    [IconIgnore] = RESOURCE_ID_ICON_IGNORE,
};

static GBitmap *s_icons[IconCount];
static Layer *s_status[MAX_STATUS];

typedef struct {
  const char *title;
} StatusData;

// Fonts ---------------------------------------------------------------------------------------

GFont ui_font_title(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
}

GFont ui_font_big_title(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD);
}

GFont ui_font_row(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
}

GFont ui_font_text(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_18);
}

GFont ui_font_body(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_24);
}

GFont ui_font_small(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_14);
}

GFont ui_font_small_bold(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
}

GFont ui_font_digits(void) {
  return fonts_get_system_font(FONT_KEY_LECO_20_BOLD_NUMBERS);
}

GFont ui_font_digits_big(void) {
  return fonts_get_system_font(FONT_KEY_LECO_36_BOLD_NUMBERS);
}

// Icons ---------------------------------------------------------------------------------------

static GBitmap *prv_icon(IconId id) {
  if (id >= IconCount) {
    return NULL;
  }
  if (!s_icons[id]) {
    s_icons[id] = gbitmap_create_with_resource(ICON_RESOURCES[id]);
  }
  return s_icons[id];
}

GSize ui_icon_size(IconId id) {
  GBitmap *bmp = prv_icon(id);
  return bmp ? gbitmap_get_bounds(bmp).size : GSize(0, 0);
}

void ui_icon_draw(GContext *ctx, IconId id, GPoint origin, GColor color) {
  GBitmap *bmp = prv_icon(id);
  if (!bmp) {
    return;
  }
  int entries = 0;
  switch (gbitmap_get_format(bmp)) {
    case GBitmapFormat1BitPalette: entries = 2; break;
    case GBitmapFormat2BitPalette: entries = 4; break;
    case GBitmapFormat4BitPalette: entries = 16; break;
    default: break;
  }
  GColor *palette = gbitmap_get_palette(bmp);
  for (int i = 0; palette && i < entries; i++) {
    // Keep the entry's alpha (the top two bits), take the colour from `color`.
    palette[i].argb = (uint8_t)((palette[i].argb & 0xC0) | (color.argb & 0x3F));
  }
  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(ctx, bmp, GRect(origin.x, origin.y, gbitmap_get_bounds(bmp).size.w,
                                               gbitmap_get_bounds(bmp).size.h));
  graphics_context_set_compositing_mode(ctx, GCompOpAssign);
}

// Text and numbers ----------------------------------------------------------------------------

int16_t ui_text_height(const char *text, GFont font, int16_t width, int16_t max_height) {
  if (!text || !text[0]) {
    return 0;
  }
  // Ellipsis mode stops at the box, so `max_height` caps the lines the way drawing will.
  return graphics_text_layout_get_content_size(text, font, GRect(0, 0, width, max_height),
                                               GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft)
      .h;
}

void ui_copy(char *dst, size_t size, const char *src) {
  if (size == 0) {
    return;
  }
  size_t n = src ? strlen(src) : 0;
  if (n >= size) {
    n = size - 1;
    // Back off to the start of a UTF-8 sequence.
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) {
      n--;
    }
  }
  if (n) {
    memcpy(dst, src, n);
  }
  dst[n] = '\0';
}

void ui_format_clock(char *buf, size_t size, int32_t seconds) {
  const char *sign = "";
  if (seconds < 0) {
    sign = "+";
    seconds = -seconds;
  }
  const int32_t h = seconds / 3600;
  const int32_t m = (seconds / 60) % 60;
  const int32_t s = seconds % 60;
  if (h > 0) {
    snprintf(buf, size, "%s%d:%02d:%02d", sign, (int)h, (int)m, (int)s);
  } else {
    snprintf(buf, size, "%s%d:%02d", sign, (int)m, (int)s);
  }
}

void ui_format_minutes(char *buf, size_t size, int32_t minutes) {
  if (minutes < 60) {
    snprintf(buf, size, "%d min", (int)minutes);
  } else if (minutes % 60 == 0) {
    snprintf(buf, size, "%d h", (int)(minutes / 60));
  } else {
    snprintf(buf, size, "%d h %d min", (int)(minutes / 60), (int)(minutes % 60));
  }
}

void ui_format_duration(char *buf, size_t size, int32_t seconds) {
  if (seconds < 60) {
    snprintf(buf, size, "%d s", (int)seconds);
  } else if (seconds % 60 == 0) {
    ui_format_minutes(buf, size, seconds / 60);
  } else {
    ui_format_clock(buf, size, seconds);
  }
}

typedef struct {
  int16_t milli;
  const char *text;
} Fraction;

// Kitchen fractions, matched within FRACTION_SLACK thousandths.
static const Fraction FRACTIONS[] = {
    {125, "1/8"}, {250, "\u00bc"}, {333, "1/3"}, {500, "\u00bd"}, {667, "2/3"}, {750, "\u00be"},
};
#define FRACTION_SLACK 20

void ui_format_amount(char *buf, size_t size, int32_t milli) {
  if (milli < 0) {
    milli = 0;
  }
  int32_t whole = milli / 1000;
  const int32_t rest = milli % 1000;
  if (whole >= 10) {
    // Big amounts (250 g) don't need fractions.
    snprintf(buf, size, "%d", (int)((milli + 500) / 1000));
    return;
  }
  if (rest <= FRACTION_SLACK || rest >= 1000 - FRACTION_SLACK) {
    snprintf(buf, size, "%d", (int)((milli + 500) / 1000));
    return;
  }
  for (size_t i = 0; i < ARRAY_LENGTH(FRACTIONS); i++) {
    const int32_t diff = rest - FRACTIONS[i].milli;
    if (diff <= FRACTION_SLACK && diff >= -FRACTION_SLACK) {
      const bool ascii = FRACTIONS[i].text[0] != '\xc2';
      if (whole == 0) {
        snprintf(buf, size, "%s", FRACTIONS[i].text);
      } else {
        // "1 1/3" needs a space; "1½" reads better without.
        snprintf(buf, size, ascii ? "%d %s" : "%d%s", (int)whole, FRACTIONS[i].text);
      }
      return;
    }
  }
  // Anything else: one decimal, two below 1 (0.15 tsp).
  if (whole == 0 && rest < 100) {
    snprintf(buf, size, "0.%02d", (int)((rest + 5) / 10));
    return;
  }
  int32_t tenths = (rest + 50) / 100;
  if (tenths == 10) {
    whole++;
    tenths = 0;
  }
  if (tenths == 0) {
    snprintf(buf, size, "%d", (int)whole);
  } else {
    snprintf(buf, size, "%d.%d", (int)whole, (int)tenths);
  }
}

void ui_format_x100(char *buf, size_t size, int32_t x100) {
  if (x100 % 100 == 0) {
    snprintf(buf, size, "%d", (int)(x100 / 100));
  } else if (x100 % 10 == 0) {
    snprintf(buf, size, "%d.%d", (int)(x100 / 100), (int)((x100 % 100) / 10));
  } else {
    snprintf(buf, size, "%d.%02d", (int)(x100 / 100), (int)(x100 % 100));
  }
}

void ui_format_time(char *buf, size_t size, time_t when) {
  const time_t now = time(NULL);
  const struct tm today = *localtime(&now);
  const struct tm at = *localtime(&when);
  const bool h24 = clock_is_24h_style();
  char clock[12];
  strftime(clock, sizeof(clock), h24 ? "%H:%M" : "%I:%M %p", &at);
  // "9:05 AM", not "09:05 AM".
  const char *c = (!h24 && clock[0] == '0') ? clock + 1 : clock;
  // Days apart, near enough across a new year for "within a week".
  const int days = (at.tm_year - today.tm_year) * 365 + at.tm_yday - today.tm_yday;
  if (days == 0) {
    snprintf(buf, size, "%s", c);
    return;
  }
  char day[12];
  strftime(day, sizeof(day), (days > -7 && days < 7) ? "%a" : "%d %b", &at);
  snprintf(buf, size, "%s %s", day[0] == '0' ? day + 1 : day, c);
}

// Drawing -------------------------------------------------------------------------------------

#define ROUND_MESSAGE_W 208
#define ROUND_TOAST_W 164
#define ACTION_BAR_W 34
// Round screens: the action bar is the part of this circle inside the screen's right edge, with the
// icons this far apart.
#define ROUND_BAR_R 274
#define ROUND_BAR_STEP 41

void ui_draw_loading(GContext *ctx, GRect rect, uint8_t frame) {
  const int16_t cx = rect.origin.x + rect.size.w / 2;
  const int16_t cy = rect.origin.y + rect.size.h / 2;
  graphics_context_set_antialiased(ctx, true);
  for (int i = 0; i < 3; i++) {
    const bool lit = (frame % 3) == i;
    graphics_context_set_fill_color(ctx, lit ? UI_ACCENT : UI_LINE);
    graphics_fill_circle(ctx, GPoint((int16_t)(cx + (i - 1) * 16), cy), lit ? 5 : 4);
  }
}

void ui_draw_message(GContext *ctx, GRect rect, IconId icon, GColor icon_color, const char *title, const char *body) {
  int16_t w = rect.size.w - 2 * UI_PAD;
  if (UI_ROUND && w > ROUND_MESSAGE_W) {
    // Keeps the lines above and below the middle inside the circle.
    w = ROUND_MESSAGE_W;
  }
  const int16_t x = (int16_t)(rect.origin.x + (rect.size.w - w) / 2);
  const GSize isz = ui_icon_size(icon);
  const int16_t title_h = ui_text_height(title, ui_font_title(), w, 60);
  const int16_t body_h = ui_text_height(body, ui_font_text(), w, 100);
  const int16_t total = isz.h + 8 + title_h + body_h;
  int16_t y = rect.origin.y + (rect.size.h - total) / 2;
  if (y < rect.origin.y + 4) {
    y = rect.origin.y + 4;
  }
  ui_icon_draw(ctx, icon, GPoint((int16_t)(rect.origin.x + (rect.size.w - isz.w) / 2), y), icon_color);
  y += isz.h + 6;
  graphics_context_set_text_color(ctx, UI_FG);
  graphics_draw_text(ctx, title, ui_font_title(), GRect(x, y, w, title_h + 4), GTextOverflowModeWordWrap,
                     GTextAlignmentCenter, NULL);
  y += title_h + 2;
  if (body && body[0]) {
    graphics_context_set_text_color(ctx, UI_MUTED);
    graphics_draw_text(ctx, body, ui_font_text(), GRect(x, y, w, body_h + 4), GTextOverflowModeWordWrap,
                       GTextAlignmentCenter, NULL);
  }
}

GRect ui_body_frame(GRect bounds) {
  const int16_t bottom = UI_ROUND ? UI_STATUS_H : 0;
  return GRect(0, UI_STATUS_H, bounds.size.w, (int16_t)(bounds.size.h - UI_STATUS_H - bottom));
}

GRect ui_draw_action_bar(GContext *ctx, GRect bounds, GColor fill, const IconId icons[3], const GColor colors[3]) {
  const int16_t w = bounds.size.w;
  const int16_t h = bounds.size.h;
  graphics_context_set_fill_color(ctx, fill);
  int16_t centers[3];
  GRect content;
  if (UI_ROUND) {
    const int16_t left = (int16_t)(w - ACTION_BAR_WIDTH);
    graphics_context_set_antialiased(ctx, true);
    graphics_fill_circle(ctx, GPoint((int16_t)(left + ROUND_BAR_R), (int16_t)(h / 2)), ROUND_BAR_R);
    centers[0] = (int16_t)(h / 2 - ROUND_BAR_STEP);
    centers[1] = (int16_t)(h / 2);
    centers[2] = (int16_t)(h / 2 + ROUND_BAR_STEP);
    content = GRect(ACTION_BAR_WIDTH, 0, (int16_t)(w - 2 * ACTION_BAR_WIDTH), h);
  } else {
    graphics_fill_rect(ctx, GRect((int16_t)(w - ACTION_BAR_W), 0, ACTION_BAR_W, h), 0, GCornerNone);
    centers[0] = (int16_t)(h / 6);
    centers[1] = (int16_t)(h / 2);
    centers[2] = (int16_t)(h * 5 / 6);
    content = GRect(0, 0, (int16_t)(w - ACTION_BAR_W), h);
  }
  for (int i = 0; i < 3; i++) {
    if (icons[i] == IconCount) {
      continue;
    }
    const GSize s = ui_icon_size(icons[i]);
    // Round screens: the crescent's middle, which bulges 2 px left of the column's.
    const int16_t x = UI_ROUND ? (int16_t)(w - ACTION_BAR_WIDTH / 2 - 2 - s.w / 2)
                               : (int16_t)(w - ACTION_BAR_W + (ACTION_BAR_W - s.w) / 2);
    ui_icon_draw(ctx, icons[i], GPoint(x, (int16_t)(centers[i] - s.h / 2)), colors[i]);
  }
  return content;
}

void ui_style_menu(MenuLayer *menu) {
  menu_layer_set_normal_colors(menu, UI_BG, UI_FG);
  menu_layer_set_highlight_colors(menu, UI_ACCENT, GColorBlack);
}

void ui_draw_row_colored(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *subtitle,
                         GColor sub_color) {
  if (UI_ROUND) {
    ui_draw_round_row(ctx, cell,
                      &(UiRow){.icon = icon, .icon_color = UI_ACCENT, .title = title, .title_color = UI_FG,
                               .subtitle = subtitle});
    return;
  }
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  int16_t x = UI_PAD;
  if (icon < IconCount) {
    const GSize isz = ui_icon_size(icon);
    ui_icon_draw(ctx, icon, GPoint(x, (int16_t)((b.size.h - isz.h) / 2)), hi ? GColorBlack : UI_ACCENT);
    x += isz.w + UI_PAD;
  }
  const int16_t w = b.size.w - x - UI_PAD;
  const bool has_sub = subtitle && subtitle[0];
  // One line when a subtitle follows; rows are sized for that.
  const int16_t title_h = ui_text_height(title, ui_font_row(), w, has_sub ? 22 : 44);
  const int16_t sub_h = has_sub ? 16 : 0;
  // Gothic glyphs sit low in their line box; lift the block a little.
  int16_t y = (int16_t)((b.size.h - title_h - sub_h) / 2 - 3);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_FG);
  graphics_draw_text(ctx, title, ui_font_row(), GRect(x, y, w, title_h + 2), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  if (has_sub) {
    graphics_context_set_text_color(ctx, hi ? GColorBlack : sub_color);
    graphics_draw_text(ctx, subtitle, ui_font_small(), GRect(x, (int16_t)(y + title_h), w, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
}

void ui_draw_row(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *subtitle) {
  ui_draw_row_colored(ctx, cell, icon, title, subtitle, UI_MUTED);
}

void ui_draw_row_value(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *value) {
  if (UI_ROUND) {
    ui_draw_round_row(ctx, cell,
                      &(UiRow){.icon = icon, .icon_color = UI_ACCENT, .title = title, .title_color = UI_FG,
                               .subtitle = value});
    return;
  }
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  const GSize isz = ui_icon_size(icon);
  const int16_t x = (int16_t)(UI_PAD + isz.w + UI_PAD);
  ui_icon_draw(ctx, icon, GPoint(UI_PAD, (int16_t)((b.size.h - isz.h) / 2)), hi ? GColorBlack : UI_ACCENT);
  const GSize tsz = graphics_text_layout_get_content_size(title, ui_font_row(), GRect(0, 0, b.size.w, 22),
                                                          GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  const int16_t y = (int16_t)((b.size.h - 22) / 2 - 2);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_FG);
  graphics_draw_text(ctx, title, ui_font_row(), GRect(x, y, tsz.w + 2, 22), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  const int16_t vx = (int16_t)(x + tsz.w + UI_PAD);
  graphics_context_set_text_color(ctx, hi ? GColorBlack : UI_ACCENT);
  graphics_draw_text(ctx, value, ui_font_row(), GRect(vx, y, (int16_t)(b.size.w - UI_PAD - vx), 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
}

void ui_draw_section_header(GContext *ctx, const Layer *cell, const char *text) {
  const GRect b = layer_get_bounds(cell);
  graphics_context_set_fill_color(ctx, UI_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_text_color(ctx, UI_ACCENT);
  if (UI_ROUND) {
    graphics_draw_text(ctx, text, ui_font_small_bold(),
                       GRect(UI_ROUND_PREVIEW_INSET, b.size.h - 19, b.size.w - 2 * UI_ROUND_PREVIEW_INSET, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    return;
  }
  graphics_draw_text(ctx, text, ui_font_small_bold(), GRect(UI_PAD, b.size.h - 19, b.size.w - 2 * UI_PAD, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_context_set_stroke_color(ctx, UI_LINE);
  graphics_draw_line(ctx, GPoint(UI_PAD, b.size.h - 1), GPoint(b.size.w - UI_PAD, b.size.h - 1));
}

// Round rows ----------------------------------------------------------------------------------

#define ROUND_TITLE_MAX_H 86  // three lines of Gothic 24 Bold
#define ROUND_SUB_MAX_H 34    // two lines of Gothic 14
#define ROUND_GAP 6

// The room the icon and the chevron take beside the title.
static int16_t prv_round_side(const UiRow *row) {
  int16_t side = 0;
  if (row->icon < IconCount) {
    side += ui_icon_size(row->icon).w + ROUND_GAP;
  }
  if (row->more) {
    side += ui_icon_size(IconChevron).w + ROUND_GAP;
  }
  return side;
}

static GSize prv_round_title_size(const UiRow *row, int16_t width, bool selected) {
  return graphics_text_layout_get_content_size(row->title ? row->title : "",
                                               selected ? ui_font_title() : ui_font_row(),
                                               GRect(0, 0, (int16_t)(width - prv_round_side(row)),
                                                     selected ? ROUND_TITLE_MAX_H : 22),
                                               GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter);
}

int16_t ui_round_row_height(MenuLayer *menu, const UiRow *row) {
  const int16_t w = (int16_t)(layer_get_bounds(menu_layer_get_layer(menu)).size.w - 2 * UI_ROUND_INSET);
  const int16_t h = (int16_t)(prv_round_title_size(row, w, true).h +
                              ui_text_height(row->subtitle, ui_font_small(), w, ROUND_SUB_MAX_H) + 18);
  return h < 48 ? 48 : h;
}

void ui_draw_round_row(GContext *ctx, const Layer *cell, const UiRow *row) {
  const GRect b = layer_get_bounds(cell);
  const bool hi = menu_cell_layer_is_highlighted(cell);
  const int16_t w = (int16_t)(b.size.w - 2 * (hi ? UI_ROUND_INSET : UI_ROUND_PREVIEW_INSET));
  const GSize tsz = prv_round_title_size(row, w, hi);
  const int16_t sub_h = hi ? ui_text_height(row->subtitle, ui_font_small(), w, ROUND_SUB_MAX_H) : 0;
  const int16_t title_w = (int16_t)(tsz.w + 4);
  int16_t x = (int16_t)((b.size.w - title_w - prv_round_side(row)) / 2);
  // Gothic glyphs sit low in their line box; lift the block a little.
  const int16_t y = (int16_t)((b.size.h - tsz.h - sub_h) / 2 - (hi ? 5 : 3));
  // The icons line up with the middle of the letters.
  const int16_t mid = (int16_t)(y + tsz.h / 2 + (hi ? 3 : 2));
  if (row->icon < IconCount) {
    const GSize isz = ui_icon_size(row->icon);
    ui_icon_draw(ctx, row->icon, GPoint(x, (int16_t)(mid - isz.h / 2)), hi ? GColorBlack : row->icon_color);
    x += isz.w + ROUND_GAP;
  }
  graphics_context_set_text_color(ctx, hi ? GColorBlack : row->title_color);
  graphics_draw_text(ctx, row->title ? row->title : "", hi ? ui_font_title() : ui_font_row(),
                     GRect(x, y, title_w, (int16_t)(tsz.h + 4)), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
  x += title_w + ROUND_GAP;
  if (row->more) {
    const GSize csz = ui_icon_size(IconChevron);
    ui_icon_draw(ctx, IconChevron, GPoint(x, (int16_t)(mid - csz.h / 2)), hi ? GColorBlack : UI_MUTED);
  }
  if (sub_h > 0) {
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, row->subtitle, ui_font_small(),
                       GRect((int16_t)((b.size.w - w) / 2), (int16_t)(y + tsz.h), w, (int16_t)(sub_h + 4)),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
}

// Status bar ----------------------------------------------------------------------------------

static void prv_status_update(Layer *layer, GContext *ctx) {
  const GRect b = layer_get_bounds(layer);
  const StatusData *data = layer_get_data(layer);
  graphics_context_set_fill_color(ctx, UI_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  char right[16];
  int16_t right_w = 0;
  int32_t left = 0;
  bool ringing = false;
  if (timers_next(&left, &ringing) >= 0) {
    if (ringing) {
      snprintf(right, sizeof(right), "Done");
    } else {
      ui_format_clock(right, sizeof(right), left);
    }
    const GSize tsz = graphics_text_layout_get_content_size(right, ui_font_small_bold(), GRect(0, 0, 80, 20),
                                                            GTextOverflowModeFill, GTextAlignmentLeft);
    const GSize isz = ui_icon_size(IconClock);
    // The pill, and the gap the title leaves before it.
    right_w = (int16_t)(tsz.w + isz.w + 18);
    const int16_t pill_w = (int16_t)(right_w - 4);
    // Round screens centre the pill, a little lower, where the circle is wide enough for it.
    const GRect pill = UI_ROUND ? GRect((int16_t)((b.size.w - pill_w) / 2), 5, pill_w, b.size.h - 6)
                                : GRect(b.size.w - pill_w - 4, 3, pill_w, b.size.h - 6);
    graphics_context_set_fill_color(ctx, UI_HOT);
    graphics_fill_rect(ctx, pill, (uint16_t)(pill.size.h / 2), GCornersAll);
    ui_icon_draw(ctx, IconClock, GPoint(pill.origin.x + 5, (int16_t)(pill.origin.y + (pill.size.h - isz.h) / 2)),
                 GColorBlack);
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, right, ui_font_small_bold(),
                       GRect(pill.origin.x + 5 + isz.w + 3, pill.origin.y - 2, tsz.w + 2, pill.size.h),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  } else if (UI_ROUND) {
    clock_copy_time_string(right, sizeof(right));
    graphics_context_set_text_color(ctx, UI_FG);
    graphics_draw_text(ctx, right, ui_font_small_bold(), GRect(0, 3, b.size.w, 18), GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
  } else {
    clock_copy_time_string(right, sizeof(right));
    right_w = 60;
    graphics_context_set_text_color(ctx, UI_FG);
    graphics_draw_text(ctx, right, ui_font_small_bold(), GRect(b.size.w - right_w - UI_PAD, 1, right_w, 18),
                       GTextOverflowModeFill, GTextAlignmentRight, NULL);
    right_w += UI_PAD;
  }

  // The top of a round screen has room for the clock only.
  if (data->title && !UI_ROUND) {
    graphics_context_set_text_color(ctx, UI_ACCENT);
    graphics_draw_text(ctx, data->title, ui_font_small_bold(), GRect(UI_PAD, 1, b.size.w - UI_PAD - right_w - 4, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  }
}

Layer *ui_status_create(GRect frame, const char *title) {
  Layer *layer = layer_create_with_data(frame, sizeof(StatusData));
  StatusData *data = layer_get_data(layer);
  data->title = title;
  layer_set_update_proc(layer, prv_status_update);
  for (int i = 0; i < MAX_STATUS; i++) {
    if (!s_status[i]) {
      s_status[i] = layer;
      break;
    }
  }
  return layer;
}

void ui_status_set_title(Layer *layer, const char *title) {
  StatusData *data = layer_get_data(layer);
  data->title = title;
  layer_mark_dirty(layer);
}

void ui_status_destroy(Layer *layer) {
  for (int i = 0; i < MAX_STATUS; i++) {
    if (s_status[i] == layer) {
      s_status[i] = NULL;
    }
  }
  layer_destroy(layer);
}

void ui_status_refresh_all(void) {
  for (int i = 0; i < MAX_STATUS; i++) {
    if (s_status[i]) {
      layer_mark_dirty(s_status[i]);
    }
  }
}

// Toast ---------------------------------------------------------------------------------------

typedef struct {
  char text[96];
  bool error;
  AppTimer *timer;
} ToastData;

static void prv_toast_update(Layer *layer, GContext *ctx) {
  const ToastData *d = layer_get_data(layer);
  const GRect b = layer_get_bounds(layer);
  const int16_t pill_w = UI_ROUND ? ROUND_TOAST_W : (int16_t)(b.size.w - 2 * UI_PAD);
  const int16_t w = (int16_t)(pill_w - 2 * UI_PAD);
  const int16_t text_h = ui_text_height(d->text, ui_font_row(), w, UI_ROUND ? 44 : 66);
  const int16_t h = (int16_t)(text_h + 12);
  const GRect pill = GRect((int16_t)((b.size.w - pill_w) / 2), (int16_t)(b.size.h - h - UI_PAD), pill_w, h);
  graphics_context_set_fill_color(ctx, d->error ? UI_HOT : UI_FG);
  graphics_fill_rect(ctx, pill, 10, GCornersAll);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, d->text, ui_font_row(),
                     GRect((int16_t)(pill.origin.x + UI_PAD), (int16_t)(pill.origin.y + 3), w, text_h + 4),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

Layer *ui_toast_create(GRect frame) {
  Layer *layer = layer_create_with_data(frame, sizeof(ToastData));
  ToastData *d = layer_get_data(layer);
  *d = (ToastData){0};
  layer_set_update_proc(layer, prv_toast_update);
  layer_set_hidden(layer, true);
  return layer;
}

static void prv_toast_expired(void *context) {
  Layer *layer = context;
  ToastData *d = layer_get_data(layer);
  d->timer = NULL;
  layer_set_hidden(layer, true);
}

void ui_toast_hide(Layer *toast) {
  ToastData *d = layer_get_data(toast);
  if (d->timer) {
    app_timer_cancel(d->timer);
    d->timer = NULL;
  }
  layer_set_hidden(toast, true);
}

void ui_toast_show(Layer *toast, const char *text, bool error, uint32_t ms) {
  ui_toast_hide(toast);
  ToastData *d = layer_get_data(toast);
  ui_copy(d->text, sizeof(d->text), text);
  d->error = error;
  if (ms > 0) {
    d->timer = app_timer_register(ms, prv_toast_expired, toast);
  }
  layer_set_hidden(toast, false);
  layer_mark_dirty(toast);
}

void ui_toast_destroy(Layer *toast) {
  ui_toast_hide(toast);
  layer_destroy(toast);
}

// Lifecycle -----------------------------------------------------------------------------------

void ui_deinit(void) {
  for (int i = 0; i < IconCount; i++) {
    if (s_icons[i]) {
      gbitmap_destroy(s_icons[i]);
      s_icons[i] = NULL;
    }
  }
}
