#include "shop.h"

#include <string.h>

#include "comm.h"
#include "ui.h"

#define FIELD_SEP '\x1f'
#define RECORD_END '\x1e'

// What the phone sends at most (docs/design.md, Limits), with the stores' "Any store" and the
// lists' "All lists" and "No list".
#define MAX_ROWS 200
#define MAX_SECTIONS 64
#define MAX_RECIPES 30
#define MAX_STORES 11
#define MAX_LISTS 12
#define MAX_CATEGORIES 40

#define FLAG_OFFLINE 1
#define FLAG_UNSYNCED 2
#define SYNC_PENDING 1

#define MAX_LISTENERS 2
#define MAX_ACTS 8
#define NO_ROW 0xFFFF

// A list with the buffers its strings point into.
typedef struct {
  Shop shop;
  char **chunks;
  uint16_t chunk_count;
  uint16_t chunk_cap;
  uint16_t row_cap;
  uint16_t section_cap;
  uint16_t recipe_cap;
  uint16_t store_cap;
  uint16_t list_cap;
  uint16_t category_cap;
} Data;

typedef struct {
  uint32_t req;
  uint8_t act;
  uint16_t row;
  uint32_t list;
} Pending;

static Data s_data;  // shown
static Data s_next;  // arriving
static uint32_t s_load_req;
static bool s_load_again;
static uint8_t s_hold;
static bool s_swap_waiting;
static Pending s_acts[MAX_ACTS];
static ShopListener s_listeners[MAX_LISTENERS];

// Listeners ---------------------------------------------------------------------------------------

static void prv_notify(ShopEvent event, const char *text) {
  for (int i = 0; i < MAX_LISTENERS; i++) {
    if (s_listeners[i]) {
      s_listeners[i](event, text);
    }
  }
}

void shop_listen(ShopListener listener) {
  for (int i = 0; i < MAX_LISTENERS; i++) {
    if (!s_listeners[i]) {
      s_listeners[i] = listener;
      return;
    }
  }
}

void shop_unlisten(ShopListener listener) {
  for (int i = 0; i < MAX_LISTENERS; i++) {
    if (s_listeners[i] == listener) {
      s_listeners[i] = NULL;
    }
  }
}

// Records -----------------------------------------------------------------------------------------

static bool prv_grow(void **items, uint16_t *cap, uint16_t count, size_t size, uint16_t max) {
  if (count < *cap) {
    return true;
  }
  if (*cap >= max) {
    return false;
  }
  uint16_t next = *cap ? (uint16_t)(*cap * 2) : 8;
  if (next > max) {
    next = max;
  }
  void *grown = realloc(*items, next * size);
  if (!grown) {
    return false;
  }
  *items = grown;
  *cap = next;
  return true;
}

// Cuts `*cursor` at the next separator and returns the field.
static char *prv_field(char **cursor) {
  char *start = *cursor;
  char *p = start;
  while (*p && *p != FIELD_SEP) {
    p++;
  }
  if (*p == FIELD_SEP) {
    *p = '\0';
    *cursor = p + 1;
  } else {
    *cursor = p;
  }
  return start;
}

static int32_t prv_num(const char *s) {
  int32_t sign = 1;
  int32_t v = 0;
  if (*s == '-') {
    sign = -1;
    s++;
  }
  while (*s >= '0' && *s <= '9') {
    v = v * 10 + (*s - '0');
    s++;
  }
  return sign * v;
}

static void prv_add_section(Data *d, char **cursor) {
  Shop *s = &d->shop;
  if (!prv_grow((void **)&s->sections, &d->section_cap, s->section_count, sizeof(ShopSection), MAX_SECTIONS)) {
    return;
  }
  ShopSection *section = &s->sections[s->section_count];
  section->kind = (uint8_t)prv_num(prv_field(cursor));
  section->title = prv_field(cursor);
  section->first = s->row_count;
  section->count = 0;
  s->section_count++;
}

static void prv_add_row(Data *d, char **cursor) {
  Shop *s = &d->shop;
  if (s->section_count == 0 ||
      !prv_grow((void **)&s->rows, &d->row_cap, s->row_count, sizeof(ShopRow), MAX_ROWS)) {
    return;
  }
  ShopRow *row = &s->rows[s->row_count];
  row->row = (uint16_t)prv_num(prv_field(cursor));
  row->food = (uint32_t)prv_num(prv_field(cursor));
  row->flags = (uint8_t)prv_num(prv_field(cursor));
  row->until = prv_num(prv_field(cursor));
  row->name = prv_field(cursor);
  row->amount = prv_field(cursor);
  row->info = prv_field(cursor);
  row->checked = (row->flags & SHOP_ROW_CHECKED) != 0;
  row->section = (uint8_t)(s->section_count - 1);
  s->sections[row->section].count++;
  s->row_count++;
}

static void prv_add_recipe(Data *d, char **cursor) {
  Shop *s = &d->shop;
  if (!prv_grow((void **)&s->recipes, &d->recipe_cap, s->recipe_count, sizeof(ShopRecipe), MAX_RECIPES)) {
    return;
  }
  ShopRecipe *recipe = &s->recipes[s->recipe_count];
  recipe->index = (uint16_t)prv_num(prv_field(cursor));
  recipe->recipe = (uint32_t)prv_num(prv_field(cursor));
  recipe->name = prv_field(cursor);
  recipe->servings = prv_num(prv_field(cursor));
  recipe->info = prv_field(cursor);
  s->recipe_count++;
}

static void prv_add_option(ShopOption **options, uint8_t *count, uint16_t *cap, uint16_t max, char **cursor,
                           bool has_selected) {
  if (!prv_grow((void **)options, cap, *count, sizeof(ShopOption), max)) {
    return;
  }
  ShopOption *option = &(*options)[*count];
  option->id = prv_num(prv_field(cursor));
  option->name = prv_field(cursor);
  option->selected = has_selected && prv_num(prv_field(cursor)) != 0;
  (*count)++;
}

// Keeps a copy of one SHOP Data and reads its records; the strings point into the copy.
static void prv_add_chunk(Data *d, const char *data) {
  if (!prv_grow((void **)&d->chunks, &d->chunk_cap, d->chunk_count, sizeof(char *), 255)) {
    return;
  }
  const size_t len = strlen(data);
  char *copy = malloc(len + 1);
  if (!copy) {
    return;
  }
  memcpy(copy, data, len + 1);
  d->chunks[d->chunk_count++] = copy;
  Shop *s = &d->shop;
  char *cursor = copy;
  while (*cursor) {
    char *end = strchr(cursor, RECORD_END);
    if (!end) {
      break;
    }
    *end = '\0';
    const char *type = prv_field(&cursor);
    switch (type[0]) {
      case 's': prv_add_section(d, &cursor); break;
      case 'f': prv_add_row(d, &cursor); break;
      case 'r': prv_add_recipe(d, &cursor); break;
      case 'm': prv_add_option(&s->stores, &s->store_count, &d->store_cap, MAX_STORES, &cursor, true); break;
      case 'l': prv_add_option(&s->lists, &s->list_count, &d->list_cap, MAX_LISTS, &cursor, true); break;
      case 'c':
        prv_add_option(&s->categories, &s->category_count, &d->category_cap, MAX_CATEGORIES, &cursor, false);
        break;
      default: break;
    }
    cursor = end + 1;
  }
}

static void prv_free(Data *d) {
  for (uint16_t i = 0; i < d->chunk_count; i++) {
    free(d->chunks[i]);
  }
  free((void *)d->chunks);
  free(d->shop.rows);
  free(d->shop.sections);
  free(d->shop.recipes);
  free(d->shop.stores);
  free(d->shop.lists);
  free(d->shop.categories);
  memset(d, 0, sizeof(*d));
}

// Loading -----------------------------------------------------------------------------------------

const Shop *shop_get(void) {
  return &s_data.shop;
}

static void prv_swap(void) {
  prv_free(&s_data);
  s_data = s_next;
  memset(&s_next, 0, sizeof(s_next));
  s_swap_waiting = false;
  prv_notify(ShopEventChanged, NULL);
}

static void prv_load_ended(void) {
  s_load_req = 0;
  if (s_load_again) {
    s_load_again = false;
    shop_load(true);
  }
}

static void prv_load_failed(uint8_t code, const char *text) {
  Shop *s = &s_data.shop;
  prv_free(&s_next);
  s_swap_waiting = false;
  if (s->state == ShopReady) {
    s->reloading = false;
    prv_notify(ShopEventChanged, NULL);
    prv_notify(ShopEventError, text);
  } else {
    s->state = ShopFailed;
    s->error = code ? code : ERR_SERVER;
    ui_copy(s->error_text, sizeof(s->error_text), text);
    prv_notify(ShopEventChanged, NULL);
  }
}

void shop_load(bool from_copy) {
  if (s_load_req) {
    // Whatever changed since that request goes into the next list.
    s_load_again = true;
    return;
  }
  prv_free(&s_next);
  s_swap_waiting = false;
  s_load_req = comm_request_shopping(from_copy);
  if (!s_load_req) {
    prv_load_failed(ERR_OFFLINE, "Too many requests at once. Try again.");
    return;
  }
  Shop *s = &s_data.shop;
  if (s->state == ShopReady) {
    s->reloading = true;
  } else {
    s->state = ShopLoading;
  }
  prv_notify(ShopEventChanged, NULL);
}

void shop_on_items(uint32_t req, uint32_t list, const char *data, bool done, uint8_t flags, int32_t loaded_at) {
  if (!req || req != s_load_req) {
    return;
  }
  prv_add_chunk(&s_next, data);
  if (!done) {
    return;
  }
  Shop *next = &s_next.shop;
  next->state = ShopReady;
  next->list = list;
  next->loaded_at = loaded_at;
  next->offline = (flags & FLAG_OFFLINE) != 0;
  next->unsynced = (flags & FLAG_UNSYNCED) != 0;
  if (s_hold > 0) {
    s_swap_waiting = true;
  } else {
    prv_swap();
  }
  prv_load_ended();
}

void shop_on_error(uint32_t req, uint8_t code, const char *text) {
  if (!req || req != s_load_req) {
    return;
  }
  prv_load_failed(code, text);
  prv_load_ended();
}

void shop_hold(void) {
  s_hold++;
}

void shop_release(void) {
  if (s_hold > 0) {
    s_hold--;
  }
  if (s_hold == 0 && s_swap_waiting) {
    prv_swap();
  }
}

void shop_close(void) {
  prv_free(&s_data);
  prv_free(&s_next);
  s_load_req = 0;
  s_load_again = false;
  s_hold = 0;
  s_swap_waiting = false;
  memset(s_acts, 0, sizeof(s_acts));
}

// Changes -----------------------------------------------------------------------------------------

static void prv_track(uint32_t req, ShopAct act, uint16_t row, uint32_t list) {
  int slot = 0;
  for (int i = 0; i < MAX_ACTS; i++) {
    if (s_acts[i].req == 0) {
      slot = i;
      break;
    }
    // All taken: replace the oldest.
    if (s_acts[i].req < s_acts[slot].req) {
      slot = i;
    }
  }
  s_acts[slot] = (Pending){.req = req, .act = (uint8_t)act, .row = row, .list = list};
}

ShopTarget shop_row_target(uint16_t row) {
  const Shop *s = &s_data.shop;
  return (ShopTarget){.list = s->list, .index = row < s->row_count ? s->rows[row].row : NO_ROW};
}

ShopTarget shop_recipe_target(uint8_t recipe) {
  const Shop *s = &s_data.shop;
  return (ShopTarget){.list = s->list, .index = recipe < s->recipe_count ? s->recipes[recipe].index : NO_ROW};
}

void shop_toggle(uint16_t row) {
  Shop *s = &s_data.shop;
  if (s->state != ShopReady || row >= s->row_count) {
    return;
  }
  ShopRow *r = &s->rows[row];
  r->checked = !r->checked;
  const ShopAct act = r->checked ? ShopActCheck : ShopActUncheck;
  const uint32_t req = comm_send_shop_act((uint8_t)act, s->list, r->row, 0);
  if (!req) {
    r->checked = !r->checked;
    prv_notify(ShopEventError, "Too many changes at once. Try again.");
    return;
  }
  prv_track(req, act, row, s->list);
}

void shop_act(ShopAct act, ShopTarget target, int32_t value) {
  const uint32_t req = comm_send_shop_act((uint8_t)act, target.list, target.index, value);
  if (!req) {
    prv_notify(ShopEventError, "Too many requests at once. Try again.");
    return;
  }
  prv_track(req, act, NO_ROW, target.list);
  if (act != ShopActStore && act != ShopActFilter) {
    prv_notify(ShopEventBusy, "Saving\u2026");
  }
}

static const char *prv_done_text(uint8_t act) {
  switch (act) {
    case ShopActLater: return "Moved to Later";
    case ShopActNow: return "Back on the list";
    case ShopActDelete: return "Deleted";
    case ShopActIgnore: return "Won\u2019t be added again";
    case ShopActCategory: return "Category changed";
    case ShopActList: return "List changed";
    case ShopActServings: return "Servings changed";
    case ShopActRemove: return "Removed from the list";
    default: return "Done";
  }
}

void shop_on_result(uint32_t req, uint8_t code, const char *text) {
  Pending act = {0};
  for (int i = 0; req && i < MAX_ACTS; i++) {
    if (s_acts[i].req == req) {
      act = s_acts[i];
      s_acts[i].req = 0;
    }
  }
  if (!act.req) {
    return;
  }
  const bool check = act.act == ShopActCheck || act.act == ShopActUncheck;
  if (code == 0) {
    if (check) {
      return;
    }
    if (act.act != ShopActStore && act.act != ShopActFilter) {
      prv_notify(ShopEventDone, prv_done_text(act.act));
    }
    shop_load(true);
    return;
  }
  Shop *s = &s_data.shop;
  if (check && act.list == s->list && act.row < s->row_count) {
    s->rows[act.row].checked = act.act == ShopActUncheck;
    prv_notify(ShopEventChanged, NULL);
  }
  prv_notify(ShopEventError, text[0] ? text : "That didn\u2019t work. Try again.");
  if (code == ERR_STALE) {
    shop_load(true);
  }
}

void shop_on_sync(uint8_t code, const char *text, uint8_t flags) {
  Shop *s = &s_data.shop;
  if (s->state != ShopReady) {
    return;
  }
  const bool unsynced = (flags & SYNC_PENDING) != 0;
  if (code) {
    // Tandoor refused a check made earlier: say so, and show the list as Tandoor has it.
    s->unsynced = unsynced;
    vibes_long_pulse();
    prv_notify(ShopEventError, text[0] ? text : "Tandoor didn\u2019t take a change.");
    shop_load(true);
    return;
  }
  if (unsynced != s->unsynced) {
    s->unsynced = unsynced;
    prv_notify(ShopEventChanged, NULL);
  }
}

// Queries -----------------------------------------------------------------------------------------

uint16_t shop_to_buy(void) {
  const Shop *s = &s_data.shop;
  uint16_t n = 0;
  for (uint16_t i = 0; i < s->row_count; i++) {
    const ShopRow *r = &s->rows[i];
    if (!r->checked && s->sections[r->section].kind == SHOP_SECTION_BUY) {
      n++;
    }
  }
  return n;
}

const ShopOption *shop_selected(const ShopOption *options, uint8_t count) {
  for (uint8_t i = 0; i < count; i++) {
    if (options[i].selected) {
      return &options[i];
    }
  }
  return count > 0 ? &options[0] : NULL;
}
