#pragma once

#include <pebble.h>

// Charcoal and flame, after Tandoor's logo.
#define UI_BG GColorBlack
#define UI_FG GColorWhite
#define UI_ACCENT GColorChromeYellow
#define UI_HOT GColorOrange
#define UI_MUTED GColorLightGray
#define UI_LINE GColorDarkGray
#define UI_DONE GColorMayGreen

#define UI_PAD 8
#define UI_STATUS_H 22

#if defined(PBL_ROUND)
#define UI_ROUND true
#else
#define UI_ROUND false
#endif

// Round screens keep a menu's selected row in the middle: it gets the full width and every detail,
// and the other rows are one-line previews, narrow enough to stay inside the circle anywhere.
#define UI_ROUND_ROW_H 32
#define UI_ROUND_INSET 18
#define UI_ROUND_PREVIEW_INSET 40

typedef enum {
  IconPlan,
  IconSearch,
  IconRecent,
  IconBook,
  IconTag,
  IconAll,
  IconRandom,
  IconTimer,
  IconResume,
  IconChevron,
  IconClock,
  IconUsers,
  IconPlay,
  IconCheckOn,
  IconCheckOff,
  IconPause,
  IconPlaySmall,
  IconPlus,
  IconDismiss,
  IconStep,
  IconBell,
  IconDone,
  IconSetup,
  IconOffline,
  IconEmpty,
  IconCart,
  IconStore,
  IconRefresh,
  IconCancel,
  IconTrash,
  IconIgnore,
  IconCount,
} IconId;

void ui_deinit(void);

GFont ui_font_title(void);       // Gothic 24 Bold
GFont ui_font_big_title(void);   // Gothic 28 Bold
GFont ui_font_row(void);         // Gothic 18 Bold
GFont ui_font_text(void);        // Gothic 18
GFont ui_font_body(void);        // Gothic 24
GFont ui_font_small(void);       // Gothic 14
GFont ui_font_small_bold(void);  // Gothic 14 Bold
GFont ui_font_digits(void);      // LECO 20 Bold numbers
GFont ui_font_digits_big(void);  // LECO 36 Bold numbers

// Draws an icon as a mask in `color`, keeping its antialiasing.
void ui_icon_draw(GContext *ctx, IconId id, GPoint origin, GColor color);
GSize ui_icon_size(IconId id);

int16_t ui_text_height(const char *text, GFont font, int16_t width, int16_t max_height);

// "4:05", "1:02:03"; negative values get a leading "+" (time past the end).
void ui_format_clock(char *buf, size_t size, int32_t seconds);
// "25 min", "1 h", "1 h 10 min".
void ui_format_minutes(char *buf, size_t size, int32_t minutes);
// "45 s", "10 min", "1 h 30 min"; "1:30" when not whole minutes.
void ui_format_duration(char *buf, size_t size, int32_t seconds);
// An amount given ×1000: "2", "1½", "⅓" as "1/3", "0.15", "250".
void ui_format_amount(char *buf, size_t size, int32_t milli);
// A number given ×100, as servings: "4", "1.5", "0.25".
void ui_format_x100(char *buf, size_t size, int32_t x100);
// A moment in the watch's clock style: "14:02" today, "Tue 14:02" within a week, "21 Nov 14:02".
void ui_format_time(char *buf, size_t size, time_t when);
// Copies with UTF-8-safe truncation.
void ui_copy(char *dst, size_t size, const char *src);

// Three pulsing dots centred in `rect`; `frame` advances the pulse.
void ui_draw_loading(GContext *ctx, GRect rect, uint8_t frame);
// A centred card: a large icon, a title and a sentence.
void ui_draw_message(GContext *ctx, GRect rect, IconId icon, GColor icon_color, const char *title, const char *body);
// The frame under the status bar for a menu or a message. Round screens keep the same margin at the
// bottom, so a menu's selected row sits in the middle of the screen.
GRect ui_body_frame(GRect bounds);
// The bar of Up, Select and Down icons at the right edge, drawn on a layer that covers the window;
// IconCount leaves a button without one. Round screens draw it as a crescent along the edge.
// Returns the area left for the content.
GRect ui_draw_action_bar(GContext *ctx, GRect bounds, GColor fill, const IconId icons[3], const GColor colors[3]);
// Menu row: optional icon at left, title, optional subtitle.
void ui_draw_row(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *subtitle);
// The same with the subtitle in `sub_color` when the row isn't highlighted.
void ui_draw_row_colored(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *subtitle,
                         GColor sub_color);
// Menu row with a value at the right: "Store   Lidl".
void ui_draw_row_value(GContext *ctx, const Layer *cell, IconId icon, const char *title, const char *value);
// Small-caps-style section header with a hairline.
void ui_draw_section_header(GContext *ctx, const Layer *cell, const char *text);
void ui_style_menu(MenuLayer *menu);

// A menu row on a round screen: the icon and the title centred, and on the selected row the
// subtitle under them. Colours apply to the other rows; the selected one is black on the accent.
typedef struct {
  IconId icon;  // IconCount for none
  GColor icon_color;
  const char *title;
  GColor title_color;
  const char *subtitle;
  bool more;  // a chevron after the title: the row opens a list
} UiRow;
void ui_draw_round_row(GContext *ctx, const Layer *cell, const UiRow *row);
// The height `row` needs as the selected row of `menu`; the others are UI_ROUND_ROW_H.
int16_t ui_round_row_height(MenuLayer *menu, const UiRow *row);

// Status bar: title at left, the clock or the next timer at right; round screens centre the clock
// or the timer and leave the title out. One per window.
Layer *ui_status_create(GRect frame, const char *title);
void ui_status_set_title(Layer *layer, const char *title);
void ui_status_destroy(Layer *layer);
// Redraws every status bar (called from the timers' tick).
void ui_status_refresh_all(void);

// Toast: a short message in a pill at the bottom of `frame`, over whatever is below it.
Layer *ui_toast_create(GRect frame);
// `ms` 0 keeps it until the next one; `error` paints it orange.
void ui_toast_show(Layer *toast, const char *text, bool error, uint32_t ms);
void ui_toast_hide(Layer *toast);
void ui_toast_destroy(Layer *toast);
