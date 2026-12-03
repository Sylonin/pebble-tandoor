# Mock Tandoor

A small stand-in for a Tandoor 2 server, so the watch app can be developed and tested without a real server. It uses only the Python 3 standard library and answers with the JSON shapes of Tandoor 2, copied from a live server and its OpenAPI schema.

## Run it

```sh
python3 tools/mock-tandoor/server.py
python3 tools/mock-tandoor/server.py --port 9000 --delay 800
python3 tools/mock-tandoor/server.py --host 0.0.0.0
```

- `--host` is the address to listen on. The default is `127.0.0.1`. Use `0.0.0.0` so a real phone on the same network can reach it.
- `--port` defaults to `8765`.
- `--delay MS` waits that long before every answer. Use it to look at the loading screens and the timeouts. The phone gives up on a list or a recipe after 22 seconds and the watch after 25.

The server prints one line per request. It never prints the `Authorization` header.

## Connect the app

Open the settings page of the app and enter:

- Server address: `http://127.0.0.1:8765` for the emulator, or `http://<address of your computer>:8765` for a real phone.
- API token: `mock-token`

Any other token gets a 401, which is a way to try the "token refused" messages. `mock-read-token` can read but gets a 403 on every change, like a Tandoor token with the `read` scope only. Stop the server to try the "can't reach the server" ones, and the shopping list's offline copy.

## What it serves

| Request | Notes |
| --- | --- |
| `GET /api/recipe/` | `page`, `page_size` (default 25, at most 100), `query`, `keywords`, `keywords_or`, `books`, `books_or`, `filter`, `include_children`, `random=true`, `sort_order=-lastviewed`. |
| `GET /api/recipe/<id>/` | The full recipe with steps, ingredients, nutrition, and a sub-recipe inside a step. |
| `GET /api/recipe-book/`, `GET /api/recipe-book/<id>/` | `page`, `page_size`, `query`. |
| `GET /api/keyword/`, `GET /api/keyword/<id>/` | `root=0` for the top level, `root=<id>` for the children of one keyword. An unknown root gives a 500, as Tandoor does. |
| `GET /api/meal-plan/` | `from_date`, `to_date`. Filters on the entry's end date, ordered by id like Tandoor. |
| `POST /api/cook-log/` | Needs `recipe` and optionally `servings`. Answers 201 and prints a `COOKED` line. Nothing is stored. |
| `GET /api/shopping-list-entry/` | `page`, `page_size` (default 50, at most 200). Unchecked entries and those checked in the last 7 days, ordered by id, with the food, unit, lists and the recipe and meal plan entry they came from. |
| `PATCH`, `DELETE /api/shopping-list-entry/<id>/` | `checked`, `delay_until`, `amount`. A delete answers 204. |
| `POST /api/shopping-list-entry/bulk/` | `ids` with `checked`, `shopping_lists_set`, `shopping_lists_add`, `shopping_lists_remove` or `shopping_lists_remove_all`. |
| `PATCH`, `DELETE /api/shopping-list-recipe/<id>/` | `servings` scales the recipe's entries. A delete removes its entries too. |
| `GET /api/supermarket/`, `/api/supermarket-category/`, `/api/shopping-list/` | The stores with their category order, the categories, the lists. |
| `GET /api/user-preference/` | A list with one user's preferences, as Tandoor answers it: `default_delay` (4 hours) and `shopping_recent_days`. |
| `PUT /api/food/batch_update/` | `foods` with `category` or `ignore_shopping`. |

Every change prints a `SHOPPING` or `FOODS` line. The shopping list keeps the changes until the server stops.

Lists use Tandoor's page number pagination: `count`, `next`, `previous` and `results`. A page past the end gives a 404 with `{"detail": "Invalid page."}`.

## The data

`fixtures.json` holds 30 recipes, 3 books, 19 keywords, a meal plan and a shopping list. The recipes cover what the app has to handle:

- Recipe 1 (Chicken Tikka Masala) has eight steps, one of them an included recipe (21, Garam Masala Blend), ingredient group headers, HTML entities, a step with a Tandoor `time` and steps whose only time is in the text.
- Recipe 2 (No-Knead Crusty Bread) has long waits: a rise of 12 to 18 hours and a rest of an hour.
- Recipe 3 has no times at all, and recipe 4 is a short one with two steps.
- Recipes 5, 17 and 22 have very long names, and recipes 11 to 14 have accents in their names.
- The keywords go three levels deep (Cuisine, Asian, Thai), and one is named with an emoji.
- Book 3 is a saved filter (id 7, keyword Quick) with no recipes of its own, so it checks the `filter` parameter.

The meal plan is built when you ask for it. It has nine entries from today to a week ahead, one of them without a recipe, plus one entry from yesterday and one from eight days ahead that the app must leave out.

The shopping list has 27 entries, with times relative to the server's start:

- Three recipes on the list: Chicken Tikka Masala (4 servings, today's dinner on the meal plan), Greek Salad and Garlic Butter Shrimp. Garlic is in two of them, so it adds up to one row.
- Onions from a recipe and onions added by hand in grams, so one row shows `1, 500 g`.
- An item with no category, items on the lists Weekly and Party, and two items postponed by 30 hours.
- Butter and eggs checked an hour or two ago, and bread flour checked 200 hours ago, which the list leaves out.
- Two stores: Lidl with every category in aisle order, and Farmers market with two.

Edit `fixtures.json` to try other shapes. The server reads it at start, so restart it after a change.
