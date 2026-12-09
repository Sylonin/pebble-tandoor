# Tandoor for Pebble

A Pebble Time 2 and Pebble Round 2 app for [Tandoor](https://tandoor.dev), the self-hosted recipe manager. Browse your recipes on the watch, cook one step by step with timers that ring on your wrist, and tick off your shopping list in the shop.

<p>
  <img src="docs/screenshots/home.png" width="200" alt="Home: continue cooking, two timers running, and the ways to browse">
  <img src="docs/screenshots/plan.png" width="200" alt="Meal plan for the next seven days">
  <img src="docs/screenshots/recipe.png" width="200" alt="A recipe: name, time, servings, description and Start cooking">
  <img src="docs/screenshots/ingredients.png" width="200" alt="The ingredient checklist with one ingredient ticked">
  <img src="docs/screenshots/step.png" width="200" alt="A cooking step with its two-minute timer and another timer running in the status bar">
  <img src="docs/screenshots/alert.png" width="200" alt="A timer alert: time's up, with add a minute, dismiss and next step">
  <img src="docs/screenshots/done.png" width="200" alt="The last page: enjoy your meal, and log the cook in Tandoor">
  <img src="docs/screenshots/launcher.png" width="200" alt="The watch's app menu showing the next timer counting down">
  <img src="docs/screenshots/shopping.png" width="200" alt="The shopping list: 19 to buy, the store, the list filter and the recipes on the list">
  <img src="docs/screenshots/shopping-items.png" width="200" alt="Shopping list items in the Produce section, with amounts, recipes and one item ticked">
  <img src="docs/screenshots/shopping-recipes.png" width="200" alt="The recipes on the shopping list with their servings and meal plan day">
</p>

On Pebble Round 2, the same screens follow the circle:

<p>
  <img src="docs/screenshots/round-home.png" width="200" alt="Round home: continue cooking and a running timer, the selected row large in the middle">
  <img src="docs/screenshots/round-recipe.png" width="200" alt="A recipe on the round screen: name, time and servings above Start cooking">
  <img src="docs/screenshots/round-step.png" width="200" alt="A cooking step on the round screen, with its timer running in the cap at the bottom">
  <img src="docs/screenshots/round-alert.png" width="200" alt="A timer alert on the round screen, with the action bar along the right edge">
  <img src="docs/screenshots/round-shopping.png" width="200" alt="Shopping list items in the Dairy and Eggs section on the round screen">
</p>

- **Browse** your meal plan for the week, search by voice, or go through recent recipes, books, keywords or all recipes. Surprise me opens a random recipe.
- **Read a recipe**: its times and servings, an ingredient checklist for your mise en place, and the steps. Change the servings and every amount follows.
- **Cook** one step at a time in large type, with the step's ingredients below it and a peek at what comes next. Up and Down scroll, then move to the previous or next step.
- **Timers** come from the step's time in Tandoor, or from the first duration in its text ("simmer for 20 minutes"). Select starts, pauses and resumes them. Several can run at once. They ring with vibration, and on Pebble Time 2 with a chime on the speaker, also when the app is closed. The launcher shows the next one counting down.
- **Log the cook** in Tandoor from the last page.
- **Shop** with your Tandoor shopping list: one row per food with the amounts added up, grouped by aisle in your store's order. Tick items off, also with no signal in the shop: the ticks sync when Tandoor is back. Postpone an item with Shop later, move it to another category or list, delete it, or tell Tandoor never to add it again. Change the servings of a recipe on the list, and every amount follows, or take the recipe off the list.
- Leave and come back later: Home offers to continue where you stopped.

## Requirements

- A Pebble Time 2 or Pebble Round 2, and the Pebble app from Core Devices.
- A Tandoor server (version 2) that your phone can reach, and an API token for it.

## Getting started

1. In Tandoor, open your user menu, then **Settings → API tokens**, and create a token with the scope `read write`. Read is enough to browse, cook and see the shopping list; write lets the app log cooks and change the shopping list.
2. Install [Tandoor from the Pebble app store](https://apps.repebble.com/14758dadd8a747768273b82f). To install your own build instead, build `pebble-tandoor.pbw` as shown under Development, then open the file on your phone with the Pebble app, or run `pebble install --phone <phone IP>` with the Pebble app's developer connection turned on. Allow Internet access; allow local network access too if your server is on your home network.
3. Open Tandoor's settings in the Pebble app. Enter the server address (for example `https://recipes.example.com`) and the token, and press **Save**. The page checks them and shows how many recipes it found.
4. Open Tandoor on the watch.

## On the watch

| Screen | Buttons |
| --- | --- |
| Home | Select opens a row. Hold Select on **Continue cooking** to forget it. |
| Lists | Select opens a recipe, book or keyword. The next page loads when you reach the end. |
| Recipe | Select on **Start cooking** starts at step 1; on **Servings** opens the stepper; on an ingredient ticks it; on a step starts cooking there. |
| Cooking | Up and Down scroll, then change step. Select starts, pauses or resumes the step's timer, or goes to the next step when there is no timer. Hold Select for the step menu: timer actions, all timers, back to the recipe, finish. |
| Last page | Select logs the cook in Tandoor. |
| Shopping list | Select ticks or unticks an item. Hold Select on an item for Shop later or Shop now, Move to category, Move to list, Never auto-add and Delete. Select on the top row loads the list again; on **Store** or **List** picks the store order or the list to show; on **Recipes** shows the recipes on the list. |
| Recipes on the list | Select for Open recipe, Change servings and Remove from list. |
| Timer alert | Up adds a minute, Select dismisses, Down opens the next step. Back also dismisses. |

## Settings

| Setting | Default |
| --- | --- |
| Server address and API token | none |
| Keep the backlight on while cooking | On |
| Timer sound | On |

The watch's own settings come first: when it mutes its speaker (always, or in Quiet Time), timers only vibrate. Pebble Round 2 has no speaker, so its settings page leaves out Timer sound.

## Limits

- The app needs your phone nearby with the Pebble app running to load recipes. Timers run on the watch and ring without the phone.
- The shopping list needs the phone too. When Tandoor is out of reach, the phone shows the copy it saved last, and ticks wait on the phone until Tandoor is back.
- Items can't be added to the shopping list from the watch. The list shows at most 200 rows.
- Recipe images aren't shown.
- A recipe on the watch holds at most 40 steps and 80 ingredients, and a step's text is cut after about 1800 characters.
- Voice search needs the Pebble app's voice input.

## Development

You need the Pebble SDK 4.44 or later and Node.js. With Nix, `devenv shell` (or direnv with the bundled `.envrc`) provides Node.js, pebble-tool and the linters. Run `pebble sdk install latest` once to get the SDK. `lint` runs clang-tidy on the C code and Biome on the JS, HTML and CSS.

```sh
pebble build                             # emery (Pebble Time 2) and gabbro (Pebble Round 2)
npm test                                 # PKJS tests (node --test test/*.test.cjs)
python3 tools/mock-tandoor/server.py     # a fake Tandoor for the emulator
pebble install --emulator emery          # or --emulator gabbro
```

See `docs/design.md` for how the parts fit together, and `AGENTS.md` for the project's working notes.

The screenshots come from the emulator and the mock server, whose recipes are made up.

### Appstore listing

`appstore/` holds the store description, icons, screenshots and banners:

- `description.txt`: the listing text, which you change in the [Developer Dashboard](https://developer.repebble.com/dashboard);
- `icon-small.png` (80×80) and `icon-large.png` (144×144), rendered from `icon.svg` by `icons`;
- `screenshots/<platform>_<n>-<screen>.png`: five screens per platform at the watch's display size, taken with `pebble screenshot` (without `--scale`) in the emulator against the mock server;
- `banners/<platform>.png` (720×320): one banner per platform, each showing that platform's cooking step screenshot, rendered by `node appstore/banners.cjs [platform ...]` with `rsvg-convert`.

The store shows each watch the banner and screenshots of its own platform. `pebble publish` can't upload banners; upload them in the [Developer Dashboard](https://developer.repebble.com/dashboard). For a release, raise the version, then run `pebble publish --non-interactive --no-gif-all-platforms --release-notes "…"`. Add `--screenshots appstore/screenshots/*.png --replace-screenshots` when the screenshots changed. The release is live at once; the appstore has no review queue.

The screenshots and banners are stored with [Git LFS](https://git-lfs.com). Install it before cloning to get them; the app builds without them.

## Licence

Tandoor for Pebble is free software: you can redistribute it and modify it under the terms of the GNU General Public License, version 3 or any later version (see `LICENSE`).

Most icons are based on [Lucide](https://lucide.dev) and keep Lucide's ISC licence, and the MIT licence for icons Lucide took from Feather (see `resources/icons/LICENSE-lucide`). Tandoor for Pebble is not made by the Tandoor project or Core Devices.
