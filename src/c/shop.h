#pragma once

#include <pebble.h>

// Kinds of SHOP sections and flags of SHOP rows (docs/design.md, Shopping list).
#define SHOP_SECTION_BUY 0
#define SHOP_SECTION_LATER 1
#define SHOP_SECTION_DONE 2
#define SHOP_ROW_CHECKED 1
#define SHOP_ROW_LATER 2
// Option ids of the list filter besides list ids.
#define SHOP_FILTER_ALL 0
#define SHOP_FILTER_NONE (-1)

// SHOP_ACT kinds.
typedef enum {
  ShopActCheck = 1,
  ShopActUncheck = 2,
  ShopActLater = 3,
  ShopActNow = 4,
  ShopActDelete = 5,
  ShopActIgnore = 6,
  ShopActCategory = 7,
  ShopActList = 8,
  ShopActServings = 9,
  ShopActRemove = 10,
  ShopActStore = 11,
  ShopActFilter = 12,
} ShopAct;

// One food: the entries of that food in its section, as one row.
typedef struct {
  uint16_t row;  // the phone's number for it
  uint8_t flags;
  uint8_t section;
  bool checked;  // as shown: Select changes it before the phone answers
  uint32_t food;
  int32_t until;  // when "Shop later" ends, for rows in the Later section
  const char *name;
  const char *amount;
  const char *info;
} ShopRow;

typedef struct {
  uint8_t kind;
  uint16_t first;
  uint16_t count;
  const char *title;
} ShopSection;

// A recipe or meal plan entry with items on the list.
typedef struct {
  uint16_t index;  // the phone's number for it
  uint32_t recipe;  // 0 for none
  int32_t servings;  // ×100
  const char *name;
  const char *info;
} ShopRecipe;

// A store, a list filter or a category.
typedef struct {
  int32_t id;
  bool selected;
  const char *name;
} ShopOption;

typedef enum {
  ShopNone,
  ShopLoading,
  ShopReady,
  ShopFailed,
} ShopState;

typedef struct {
  ShopState state;
  bool reloading;  // a newer list is on its way; this one stays until it arrives
  bool offline;    // the phone's copy, because Tandoor was out of reach
  bool unsynced;   // checks wait on the phone until Tandoor takes them
  uint32_t list;   // the phone's number for this list
  int32_t loaded_at;
  uint8_t error;
  char error_text[96];
  ShopRow *rows;
  uint16_t row_count;
  ShopSection *sections;
  uint8_t section_count;
  ShopRecipe *recipes;
  uint8_t recipe_count;
  ShopOption *stores;
  uint8_t store_count;
  ShopOption *lists;
  uint8_t list_count;
  ShopOption *categories;
  uint8_t category_count;
} Shop;

// A row or a recipe as the phone numbered it, so an action still finds it after the list changed.
typedef struct {
  uint32_t list;
  uint16_t index;
} ShopTarget;

typedef enum {
  ShopEventChanged,  // the list, its state or a row changed
  ShopEventBusy,     // a change was sent; `text` says so until it is answered
  ShopEventDone,     // a change was made
  ShopEventError,    // something failed; `text` says what
} ShopEvent;

typedef void (*ShopListener)(ShopEvent event, const char *text);

const Shop *shop_get(void);
void shop_listen(ShopListener listener);
void shop_unlisten(ShopListener listener);

// Loads the list, from Tandoor or from the phone's copy.
void shop_load(bool from_copy);
// Forgets the list; for the shopping window's unload.
void shop_close(void);
// While held, a list that arrives waits, so strings shown in an action menu stay valid.
void shop_hold(void);
void shop_release(void);

// Ticks or unticks a row at once, then tells the phone.
void shop_toggle(uint16_t row);
ShopTarget shop_row_target(uint16_t row);
ShopTarget shop_recipe_target(uint8_t recipe);
void shop_act(ShopAct act, ShopTarget target, int32_t value);
// Rows to buy that aren't ticked.
uint16_t shop_to_buy(void);
const ShopOption *shop_selected(const ShopOption *options, uint8_t count);

// From comm.c.
void shop_on_items(uint32_t req, uint32_t list, const char *data, bool done, uint8_t flags, int32_t loaded_at);
void shop_on_error(uint32_t req, uint8_t code, const char *text);
void shop_on_result(uint32_t req, uint8_t code, const char *text);
void shop_on_sync(uint8_t code, const char *text, uint8_t flags);
