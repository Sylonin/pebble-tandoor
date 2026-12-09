# Design

Tandoor for Pebble has three parts:

- The watch app (`src/c/`) shows menus, the recipe, the cooking steps, the timers and the shopping list. It keeps the timers and the cooking session in persistent storage, so they survive the app closing.
- PebbleKit JS on the phone (`src/pkjs/`) talks to the Tandoor REST API and turns its JSON into small AppMessages. It keeps the server address, the API token, the settings and a copy of the shopping list in `localStorage`.
- The settings page (`src/config.html`) asks for the server address and the API token, tests them and saves them through PKJS.

The watch never talks to the network. PKJS never decides what the watch shows; it answers requests.

## Screens

| Screen | File | What it shows | Buttons |
| --- | --- | --- | --- |
| Home | `home_win.c` | A "Cooking" section with the session to resume and the running timers, a "Planning & shopping" section (Meal plan, Shopping list), then the ways to browse recipes: Search, Recent, Books, Keywords, All recipes, Surprise me. A setup card when PKJS reports no server. | Select opens a row. |
| List | `list_win.c` | One list of recipes, books, keywords or meal plan entries, loaded 20 at a time. The next page loads when the last row is reached. | Select opens the row: a recipe, a book, a keyword folder or a keyword. |
| Recipe | `recipe_win.c` | A header with the name, times and servings, a Start cooking row, a servings row, the ingredients (a checklist scaled to the servings) and the step list. | Select on Start starts at step 1; on Servings opens the servings stepper; on an ingredient ticks it; on a step starts cooking at that step. |
| Servings | `stepper_win.c` | A number between Up and Down arrows, used for a recipe's servings and for the servings of a recipe on the shopping list. | Up and Down change it, Select closes it. A recipe's servings change at once; a shopping list recipe's servings are only saved by Select, so Back cancels. |
| Cook | `cook_win.c` | One step: progress bar, step number and name, the instruction in large type, the step's ingredients and a timer card. | Up and Down scroll; past the top or bottom they move to the previous or next step. Select starts, pauses or resumes the step's timer, or moves on when the step has none. Long Select opens the step menu. |
| Done | `cook_win.c` | The last page after the last step. | Select logs the cook in Tandoor (once), Back returns. |
| Timers | `timers_win.c` | Every timer with a live countdown. | Select opens the timer menu: pause or resume, add a minute, go to the step, cancel. |
| Alert | `alert_win.c` | A finished timer: full screen, vibration and, on watches with a speaker, a chime until dismissed. | Up adds a minute, Select dismisses, Down opens the step. |
| Shopping | `shop_win.c` | The shopping list. Top rows: a summary (count to buy, when the list was loaded), the store and the list filter (when Tandoor has stores or lists) and the recipes on the list. Then one row per food, in sections: one per supermarket category, Later, Completed. | Select on a food ticks or unticks it; on the summary loads the list again; on Store or List opens a picker; on Recipes opens On the list. Long Select on a food opens its menu: Shop later or Shop now, Move to category, Move to list, Never auto-add, Delete (Uncheck and Delete on a ticked food). |
| On the list | `shop_recipes_win.c` | The recipes with items on the shopping list, with their servings and meal plan day. | Select opens the menu: Open recipe, Change servings, Remove from list. |
| Confirm | `confirm_win.c` | An icon, a question and what will happen, before Delete, Never auto-add and Remove from list. | Up confirms; Down and Back cancel. |

The status bar on every screen but the alert shows the time, and the next timer as an orange pill.

## Look

Tandoor's brand is charcoal with an orange and amber flame. The app uses a black background with white text, amber (`GColorChromeYellow`) for highlights and selection, orange (`GColorOrange`) for timers and alerts, and light grey for secondary text. Icons are 2-bit palette PNGs drawn as alpha masks; `ui_icon_draw` repaints their palette in the colour a row needs, so one file serves highlighted and plain rows.

Fonts: Gothic 24 Bold for titles, Gothic 18 Bold and Gothic 14 for menu rows, Gothic 24 for step text (it is read at arm's length), and LECO numbers for timers.

### Round screens

Pebble Round 2 (gabbro, 260×260) runs the same windows as Pebble Time 2 (emery, 200×228). `UI_ROUND` in `ui.h` is true on round screens. Windows test it with a plain `if`, so both layouts compile on every build and the emery layout stays as it was.

- Status bar: the time or the next timer, centred, with no title. Lists name themselves in a header instead: the list's title and count, Timers, On the list, Shopping list.
- Menus keep the selected row in the middle of the screen. It is drawn large, with up to three lines of title and the subtitle under them. The other rows are one centred line, 32 px high. `ui_body_frame` leaves 22 px at the bottom as well as at the top, so the middle row is the screen's middle.
- Recipe: the header is a row above Start cooking that is never highlighted. The window opens on Start cooking; moving up to the header shows the description.
- Cook: the step text is centred and flows inside the circle (`graphics_text_attributes_enable_screen_text_flow`). It turns a page at a time (`graphics_text_attributes_enable_paging`), and small arrows above and below the page show that there is more. The progress bar is shorter and centred. The timer card is the cap of the circle below the page.
- Alert and Confirm draw their action bar as a crescent along the right edge (`ui_draw_action_bar`).
- Pebble Round 2 has no speaker. Timers only vibrate there, and the settings page hides Timer sound.

## Timers

- `timers.c` keeps up to `MAX_TIMERS` (6) timers. A timer has a recipe id, a step index, a label, its duration, and either an end time (running) or the seconds left (paused). Each timer is one persist key.
- While the app runs, a second tick updates the status bar and fires timers that reached their end.
- When the app closes, `timers.c` schedules one Wakeup for the earliest running timer. If the system refuses that time (`E_RANGE`: another Wakeup within a minute), it tries up to a minute earlier, then later; an early launch shows the timer still counting and alerts on time. A Wakeup launch opens the alert, and the app schedules the next Wakeup when it closes again.
- The alert repeats vibration and a chime every few seconds for up to two minutes. The speaker obeys the watch's mute and Quiet Time (`speaker_is_muted`).
- The launcher glance shows the next running timer as a countdown.

## Cooking session

`model.c` stores the recipe id, the name, the step and the servings of the last recipe cooked. Home offers to resume it; the recipe is fetched again, since a recipe doesn't fit in persistent storage. The session ends on the Done page or after 12 hours.

## Shopping list

PKJS loads every unchecked entry, plus the entries checked in the last days that Tandoor returns (`GET /api/shopping-list-entry/`, 200 per page, up to 5 pages), with the stores, the lists, the categories and the user's "Shop later" delay. `shopping.js` turns them into rows, the way Tandoor's web list shows them:

- One row per food and section. Amounts are summed per unit (`1, 500 g`). A lone `1` without a unit isn't shown. The food's plural name is used when the amount is above 1.
- To buy: one section per supermarket category. Entries without a category come first, then the categories in the selected store's order, then the others by name.
- Later: entries whose `delay_until` is in the future, with the time it ends.
- Completed: checked entries, the 30 most recent first.
- The list filter keeps the entries on one list, or those on no list. The store and the filter are phone preferences; Tandoor doesn't store them.
- At most 200 rows. The recipes come from the unchecked entries, each once.

Ticking is offline-first. The watch ticks the row at once, and PKJS updates its copy, queues `{ids, checked}` and answers at once. The queue goes to `POST /api/shopping-list-entry/bulk/` oldest first: before each load, on `READY`, and every 30 seconds while checks wait. When Tandoor is out of reach (no answer, 429 or 5xx), checks stay queued and the summary says "Waiting to sync". When Tandoor refuses one, PKJS drops it and sends `SHOP_SYNC` with the error. The watch vibrates, shows the error and loads the list again. When Tandoor can't be reached, PKJS sends its copy with the offline flag, and the summary says "Offline · saved <time>".

The other changes need Tandoor to answer. Once it has, PKJS changes its copy the same way and the watch reloads the list from the copy:

| Change | Tandoor request |
| --- | --- |
| Shop later / Shop now | `PATCH /api/shopping-list-entry/<id>/` with `delay_until` now plus the user's `default_delay` hours, or `null` |
| Delete | `DELETE /api/shopping-list-entry/<id>/` for each entry (404 counts as done) |
| Never auto-add | `PUT /api/food/batch_update/` `{foods: [id], ignore_shopping: true}`, then the entries are checked |
| Move to category | `PUT /api/food/batch_update/` `{foods: [id], category}` |
| Move to list | `POST /api/shopping-list-entry/bulk/` with `shopping_lists_set: [id]`, or `shopping_lists_remove_all` for No list |
| Change servings | `PATCH /api/shopping-list-recipe/<id>/` `{servings}`. Tandoor scales the entries, so the next list comes from Tandoor. |
| Remove from list | `DELETE /api/shopping-list-recipe/<id>/`, which deletes its entries too |

There is no way to add items from the watch.

## Messages

Every message has `Cmd`. Requests from the watch carry `Req`, a number that grows with each request; PKJS copies it into every answer. The watch drops answers whose `Req` is not the one it waits for, so a list the user left doesn't fill the next one.

PKJS sends one AppMessage at a time (a second one in flight is rejected). The watch holds its requests until PKJS sends `READY`, or for 6 seconds.

### Watch to phone

| Cmd | Name | Keys | Answer |
| --- | --- | --- | --- |
| 1 | HELLO | | `STATUS`, then `SETTINGS` |
| 2 | LIST | `Req`, `Kind`, `Id`, `Page` (from 1), `Query` (search only) | `ITEMS` chunks, or `ERROR` |
| 3 | RECIPE | `Req`, `Id` (0: a random recipe) | `RECIPE`, `INGREDIENTS` chunks, one `STEP` per step, `DONE`; or `ERROR` |
| 4 | COOKED | `Req`, `Id`, `Servings` (×100) | `RESULT`. PKJS posts `{recipe, servings}` to `/api/cook-log/`, leaving out `servings` when it is 0. |
| 5 | SHOPPING | `Req`, `Flags` (bit 0: from the phone's copy, without asking Tandoor) | `SHOP` chunks, or `ERROR` |
| 6 | SHOP_ACT | `Req`, `Kind`, `Id` (the list number of the `SHOP` it refers to), `Index` (row or recipe index in that list), `Value` | `RESULT`, at once for ticks; see Shopping list |

### Phone to watch

| Cmd | Name | Keys |
| --- | --- | --- |
| 10 | READY | |
| 11 | STATUS | `State` (0 ready, 1 not set up), `Text` (the server's host name) |
| 12 | SETTINGS | `Backlight` (0 or 1), `Sound` (0 or 1) |
| 13 | ITEMS | `Req`, `Index` (position of the chunk's first record in the whole list), `Data` (records), `Done` (1 on the page's last chunk), `More` (1 when another page exists and the list holds fewer than 200 records), `Total` (Tandoor's count of the whole list, or -1) |
| 14 | RECIPE | `Req`, `Id`, `Name`, `Desc`, `Servings` (×100), `ServText`, `Time1` (working minutes), `Time2` (waiting minutes), `Rating` (0 to 5), `Count` (steps), `Total` (ingredients), `Sub` (keywords, comma separated) |
| 15 | INGREDIENTS | `Req`, `Index` (position of the chunk's first ingredient), `Data` (records) |
| 16 | STEP | `Req`, `Index`, `Name`, `Text`, `Time1` (timer seconds, 0 for none), `Flags` (bit 0: the time was read from the text) |
| 17 | DONE | `Req` |
| 18 | ERROR | `Req`, `State` (error code), `Text` (one sentence for the user) |
| 19 | RESULT | `Req`, `State` (0 or an error code), `Text` |
| 20 | SHOP | `Req`, `Id` (list number), `Data` (records), `Done` (1 on the last chunk), `Flags` (bit 0: offline copy, bit 1: checks wait to sync), `Time1` (when the list was loaded from Tandoor, Unix seconds) |
| 21 | SHOP_SYNC | `State` (0 or the error code of a refused check), `Text`, `Flags` (bit 0: checks still wait) |

Error codes: 1 not set up, 2 server unreachable, 3 token refused (401 or 403; a 403 on a change says the token is read-only), 4 not found, 5 server error or unreadable answer, 6 voice search failed (watch only), 7 the shopping list changed (an action named a list or row PKJS no longer has). A 404 on a list page after the first means the list ended: PKJS answers an empty last page.

SHOP_ACT kinds and their `Value`:

| Kind | Name | `Value` |
| --- | --- | --- |
| 1, 2 | CHECK, UNCHECK | |
| 3, 4 | LATER, NOW | |
| 5 | DELETE | |
| 6 | IGNORE (never auto-add) | |
| 7 | CATEGORY | category id |
| 8 | LIST | list id, 0 for no list |
| 9 | SERVINGS (recipe index) | servings ×100 |
| 10 | REMOVE (recipe index) | |
| 11 | STORE | store id, 0 for any store |
| 12 | FILTER | list id, 0 for all lists, -1 for entries on no list |

PKJS keeps the last two lists it sent, so an action on a list that was just replaced still finds its entries.

### List kinds

| Kind | Name | `Id` | Tandoor request |
| --- | --- | --- | --- |
| 1 | PLAN | | `GET /api/meal-plan/?from_date=<today>&to_date=<today+6>` (phone's local date) |
| 2 | RECENT | | `GET /api/recipe/?sort_order=-lastviewed` |
| 3 | ALL | | `GET /api/recipe/?sort_order=name` |
| 4 | BOOKS | | `GET /api/recipe-book/` |
| 5 | BOOK | book id | `GET /api/recipe/?books=<id>`, or `?filter=<filter id>` for a book defined by a saved filter |
| 6 | KEYWORDS | parent id, 0 for the top level | `GET /api/keyword/?root=<id>` |
| 7 | KEYWORD | keyword id | `GET /api/recipe/?keywords=<id>` |
| 8 | SEARCH | | `GET /api/recipe/?query=<Query>` |

Lists use `page_size=20`, except the meal plan: Tandoor orders it by id, so PKJS fetches the whole week (`page_size=200`), sorts it by day, meal type and time, keeps it for 10 minutes, and pages it by 20 itself. For `KEYWORDS` with a parent, the first record of page 1 is "All <parent>", a keyword record with the parent's id, and `Total` counts it.

### Records

`Data` holds records joined without separators. Each record ends with `\x1e`; its fields are separated by `\x1f`. Strings never contain control characters.

List record: `type`, `id`, `title`, `subtitle`.

| type | Meaning | Select opens |
| --- | --- | --- |
| `r` | recipe | Recipe |
| `b` | book | List, kind BOOK |
| `f` | keyword with children | List, kind KEYWORDS |
| `k` | keyword without children | List, kind KEYWORD |
| `n` | meal plan entry without a recipe | nothing |

Recipe subtitles: total time and servings (`25 min · 4 servings`). Meal plan subtitles: day and meal type (`Today · Dinner`, `Tomorrow · Lunch`, `Fri 21 · Dinner`). Book and keyword records have an empty subtitle.

Ingredient record: `step`, `flags`, `amount`, `unit`, `unit plural`, `food`, `food plural`, `note`.

- `step`: index of the step that uses it, empty when none.
- `flags`: bit 0 header (only `food` holds its text: Tandoor's `note`, else the food's name), bit 1 no amount.
- `amount`: the amount ×1000, rounded. The watch scales it to the chosen servings and formats it.
- Plural fields are empty when Tandoor has none.

Shopping records, in `SHOP`'s `Data`, first letter is the type:

| type | Fields |
| --- | --- |
| `m` | store: `id` (0 "Any store"), `name`, `selected` (0 or 1) |
| `l` | list filter: `id` (0 "All lists", -1 "No list"), `name`, `selected` |
| `c` | category: `id`, `name` |
| `r` | recipe on the list: `index`, `recipe id`, `name`, `servings` (×100), `info` (`Today · Dinner` for a meal plan entry) |
| `s` | section: `kind` (0 to buy, 1 later, 2 completed), `title` |
| `f` | food: `row`, `food id`, `flags` (bit 0 checked, bit 1 later), `until` (Unix seconds, for later), `name`, `amount`, `info` (the recipes it is for) |

Food rows follow their section. Stores and lists are only sent when Tandoor has some.

### Limits

PKJS cuts every string to these sizes in bytes on a UTF-8 character boundary, so the watch's buffers (in `model.h`, which hold one more byte for the terminator) always fit.

| Field | Bytes |
| --- | --- |
| list title / subtitle | 63 / 47 |
| recipe name / description / servings text / keywords | 63 / 255 / 23 / 63 |
| step name / step text | 47 / 1799 |
| unit / food / note | 23 / 47 / 47 |
| records per list | 200 |
| steps / ingredients per recipe | 40 / 80 |
| `Data` per message | 1400 |
| ERROR and RESULT text / STATUS host | 95 / 47 |
| shopping food / amount / info / section / option / recipe | 47 / 31 / 47 / 31 / 31 / 63 |
| shopping rows / completed rows / recipes / categories / stores / lists | 200 / 30 / 30 / 40 / 10 / 10 |

The watch's inbox is 2400 bytes.

### Steps

PKJS flattens the steps: a step that includes another recipe (`step_recipe_data`) is replaced by that recipe's steps, named `<recipe> · <step name>`. Step text comes from `instructions_markdown` (Tandoor's rendered HTML, with ingredient templates filled in), converted to plain text: paragraphs become blank lines, list items become `• ` lines, entities are decoded.

A step's timer is Tandoor's `time` (minutes) when set. Otherwise PKJS reads the first duration in the text and sets flag bit 0: `5 minutes`, `1-2 hours` (the lower end of a range), `30 sec`, `half an hour`, `1 hour 30 minutes`. The watch caps a timer at 24 hours.

## Storage

### Watch (persist keys)

| Key | Holds |
| --- | --- |
| 1 | `Settings` and the storage version |
| 2 | `Session` (last recipe cooked) |
| 10 to 15 | one `Timer` each |

Bump `STORAGE_VERSION` in `model.c` when a stored struct changes; older data is then dropped.

### Phone (`localStorage`)

| Key | Holds |
| --- | --- |
| `server` | Base URL without a trailing slash |
| `token` | API token |
| `settings` | JSON `{backlight, sound}` |
| `shopping` | The shopping list copy: entries trimmed to what the app uses, stores, lists, categories, the "Shop later" delay, when it was loaded, and whether it is stale |
| `shoppingQueue` | Ticks Tandoor hasn't confirmed: `[{ids, checked, at}]` |
| `shoppingPrefs` | JSON `{store, filter}` |

Saving another server address forgets the three shopping keys.

### Settings page requests (`Pebble.sendMessage('pkjs', …)`)

| type | Fields | Answer |
| --- | --- | --- |
| `status` | | `{ok, server, hasToken, settings, speaker}`. `speaker` is false on Pebble Round 2, which has no speaker; the page then hides Timer sound. |
| `save` | `server`, `token`, `settings` | Tests the server with `GET /api/recipe/?page_size=1`, then saves. An empty token keeps the saved one when the host is unchanged; a pasted `Bearer ` prefix is dropped. `{ok, message, count, server}`, where `server` is the normalised address. |
| `signout` | | Forgets the token. `{ok}` |

After `save` and `signout`, PKJS sends `STATUS` and `SETTINGS` to the watch.
