# Tandoor for Pebble

A Pebble Time 2 and Pebble Round 2 app for [Tandoor](https://tandoor.dev), the self-hosted recipe manager. It browses recipes (meal plan, voice search, recent, books, keywords, all), shows a recipe with a servings stepper and an ingredient checklist, and cooks it step by step with timers that ring on the watch even after the app closes. `README.md` describes what users see. `docs/design.md` describes the screens, the look, the timers, the message protocol and storage. When a change alters something `docs/design.md` describes, update it in the same commit.

It targets emery (Pebble Time 2: 200×228, speaker) and gabbro (Pebble Round 2: 260×260 round, no speaker). Both have touch and a microphone. Round layouts sit behind `if (UI_ROUND)` (`ui.h`, from `PBL_ROUND`), so both layouts compile on every build; a change to a round branch must leave the emery screens as they were. Speaker calls sit inside `#if defined(PBL_SPEAKER)`. "Round screens" in `docs/design.md` lists what differs.

## Layout

| Path | Runs in | Job |
| --- | --- | --- |
| `src/c/` | watch | Windows: `home_win.c`, `list_win.c`, `recipe_win.c`, `cook_win.c` (steps and the Done page), `timers_win.c`, `alert_win.c`, `msg_win.c`, `shop_win.c` (the shopping list), `shop_recipes_win.c` (recipes on the list), `stepper_win.c` (servings), `confirm_win.c` (yes or no). State: `model.c` (settings, session, the loaded recipe), `timers.c` (timers, ticks, Wakeup), `shop.c` (the shopping list on the watch, its loads and changes). Other: `comm.c` (AppMessage), `alert.c` (vibration and speaker), `glance.c`, `ui.c` (colours, fonts, icons, formatting, status bar, toasts). |
| `src/pkjs/index.js` | PebbleKit JS on the phone | XHR to Tandoor, the AppMessage queue, the settings page's requests, `localStorage`. |
| `src/pkjs/tandoor.js` | PebbleKit JS and Node | Pure functions: URLs, records, HTML to text, durations, truncation, chunking, errors. |
| `src/pkjs/shopping.js` | PebbleKit JS and Node | Pure functions for the shopping list: Tandoor entries to rows and records, the phone's copy, the queue of checks. |
| `src/config.html` | bundled settings page | One file with inline script. Talks to PKJS through `Pebble.sendMessage('pkjs', …)`. |
| `test/` | Node | Tests of `tandoor.js` and `shopping.js`. |
| `tools/mock-tandoor/` | Python | A fake Tandoor server with fixture recipes and a shopping list, for the emulator. |
| `docs/screenshots/` | | README screenshots (`pebble screenshot --scale 2`) taken in the emulator against the mock server, never a real account; `round-*.png` are gabbro's. Retake the affected ones after a visible UI change; `oxipng -o max --strip safe` them. |
| `appstore/` | Node | Appstore listing: `description.txt` (keep it equal to the store's text), the store icons, `screenshots/<platform>_<n>-<screen>.png` (five per platform at display size, `pebble screenshot` without `--scale`) and `banners/<platform>.png` (720×320), which `banners.cjs` renders around each platform's `<platform>_3-step.png`. |
| `resources/icons/` | | SVG sources of the icons. `icons` (devenv script, runs `tools/icons.sh`) renders them to `resources/images/` and `appstore/`. |
| `devenv.nix`, `devenv.yaml`, `.envrc` | | Dev shell: Node.js, pebble-tool, the emulator's libraries, linters, git hooks, the icon renderer. |
| `.clang-tidy`, `biome.json` | | Linter settings for the C and the JS, HTML and CSS. |

## Commands

`devenv.nix` provides Node.js, pebble-tool 5.3.0 in a Python 3.12 venv, and the shared libraries that the emulator (qemu-pebble) loads through nix-ld. `.envrc` loads it with direnv, so run commands directly in this directory. pebble-tool keeps the SDK (4.44) in `~/.local/share/pebble-sdk`; on a new machine run `pebble sdk install latest` once.

The shell has no host C compiler and unsets `CC` and `AR`, because waf would use them instead of the SDK's ARM compiler (`gcc: error: unrecognized command-line option '-mthumb'`). Don't add a C compiler to `devenv.nix`.

`git commit` runs these hooks through prek: ripsecrets, treefmt (nixfmt), Biome on staged JS, JSON and HTML files, and clang-tidy when a file in `src/c` changes. Run them on every file with `prek run --all-files`.

```sh
pebble build                                  # emery and gabbro; prints the free heap of each
npm test                                      # node --test test/*.test.cjs
lint                                          # clang-tidy on src/c, then Biome
icons                                         # re-render the PNG icons from resources/icons/*.svg
python3 tools/mock-tandoor/server.py          # fake Tandoor on :8765, token mock-token
pebble install --emulator emery --vnc
pebble screenshot --emulator emery --vnc --no-open --scale 2 /tmp/shot.png
pebble emu-button --emulator emery --vnc click select   # back, up, select, down
pebble emu-app-config --emulator emery --vnc --uuid 261a265f-72a5-40a7-911d-1809026156c0
pebble kill && pebble wipe                    # stop a stuck emulator and clear its storage
pebble doctor                                 # finds display sizes and features fixed at build time
```

Setup problems seen on this machine:

- The first install after the emulator starts often fails with `Connection refused`. Retry every 10 seconds until it prints `App install succeeded`.
- `pebble logs --emulator emery` prints nothing through a pipe. Run it under a pty: `script -q -f -c "pebble logs --emulator emery" /tmp/logs.txt`.
- After changing `messageKeys`, run `pebble clean` before building. waf doesn't regenerate `message_keys.auto.h`.
- `emu-app-config` opens the page in a browser. Without one, open `http://localhost:<port>/config/<uuid>/`, where the port is the platform's `pypkjs` port in `/tmp/pb-emulator.json` (`jq '.gabbro["4.44"].pypkjs.port'`). After reinstalling the app, reload the page: its PKJS connection goes stale.
- Opening Search in the emulator shows the firmware's dictation screen; the emulator has no microphone, so voice search ends in an error there.
- For gabbro, swap `--emulator emery` for `--emulator gabbro`. Starting an emulator with `--vnc` kills the other `--vnc` emulators. To run gabbro next to another emulator, leave out `--vnc` and give it no window: `export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy`, then pass `--emulator gabbro` to every command.
- `pebble doctor` warns that `alert.c` decides `PBL_SPEAKER` at build time. That matters for flexible binaries, which run on several watches; this project builds one binary per platform with waf, so the warning doesn't apply. Its other findings do: take display sizes from the window's bounds, never from `PBL_DISPLAY_*`.

## Verifying a change

- PKJS logic: run `npm test`, and add or change a test in `test/tandoor.test.cjs` or `test/shopping.test.cjs` for new behaviour.
- Watch app: start `tools/mock-tandoor/server.py`, point the settings page at `http://127.0.0.1:8765` with token `mock-token`, then build, install, take screenshots and press through the changed screens. `--delay MS` on the mock slows every answer, to see loading states.
- Timers: a step whose text says "5 seconds" gets a 5-second timer, which is the quickest way to see the alert. To test the Wakeup, start a timer, press Back until the app closes, and wait.
- Watch the heap line `pebble logs` prints when the app closes: `Still allocated <0B>` means every window and layer was freed.
- The emulator plays neither the speaker nor the vibration motor, has no microphone and no touchscreen. Sound needs a Pebble Time 2; vibration, voice search and touch navigation need either watch. Report them as unverified.
- Layout changes: take screenshots on emery and gabbro. A change meant for one shape must leave the other's screenshots identical. Retake the affected README and store screenshots; after a new `<platform>_3-step.png`, run `node appstore/banners.cjs`.
- Screenshots and banners are in Git LFS (`.gitattributes`). The watch app's images in `resources/images/` stay in plain git, so the app builds without Git LFS.

## Rules that are easy to break

### Watch and phone contract

- `Cmd` numbers, list kinds, error codes and record fields are defined in three places: `src/c/comm.h` and `comm.c` (and `shop.h` for the shopping list), `src/pkjs/tandoor.js`, `shopping.js` and `index.js`, and the Messages section of `docs/design.md`. Change all three together.
- String limits are in `model.h` (buffer sizes, one byte more than PKJS sends) and in `tandoor.js` (cut sizes); the shopping list's are in `shopping.js` (`LIMIT`) and its counts in `shop.c` (`MAX_*`). PKJS cuts every string on a UTF-8 character boundary.
- Records use `\x1f` between fields and `\x1e` after each record. PKJS removes control characters from fields, so these never appear inside text.
- The watch holds its messages until PKJS sends `READY`, or for 6 seconds. PKJS sends one AppMessage at a time, because a second one in flight is rejected.
- Every request carries `Req`; answers echo it. The watch drops answers it no longer waits for. A request without an answer for 25 seconds shows "Your phone didn't answer".

### Timers

- `timers.c` owns persist keys 10 to 15; `model.c` owns 1 and 2. `KEY_LAST` in `model.c` must cover every key, because a storage version change deletes keys 2 to `KEY_LAST`.
- While the app runs, the tick fires timers and no Wakeup is scheduled (`timers_init` cancels them). `timers_deinit` schedules one Wakeup for the earliest running timer, trying earlier times first when the system refuses one.
- Ringing timers stay ringing until dismissed, snoozed or cancelled; a timer left ringing for 10 minutes is dropped at the next launch.

### Windows

- One recipe is loaded at a time (`model_recipe()`). `recipe_win_push` closes the cooking window, the servings stepper and the old recipe window before loading another recipe.
- Windows that need a second tick register with `timers_observe` in `.appear` and unregister in `.disappear`, so a covered window doesn't redraw.
- `ui_icon_draw` repaints an icon's palette on every call; never hand an icon bitmap to a layer that draws it later (ActionBarLayer, BitmapLayer).

### Shopping list

- A `SHOP_ACT` names a row or recipe by the list number (`Id`) and index of the `SHOP` it came from. PKJS keeps the last two lists; an older number gets error 7 and the watch reloads.
- Only ticks are answered before Tandoor answers: PKJS queues them in `shoppingQueue`. Every other change waits for Tandoor, then changes the phone's copy the same way.
- Action menus show strings from the shopping list. Call `shop_hold` before opening one and `shop_release` when it closes, so a list that arrives meanwhile waits.

### Appstore

- The store shows each watch the banner and screenshots of its own platform: the listing API takes `hardware=<platform>`, and without it serves basalt's. Every target platform needs its own screenshots and banner.
- `pebble publish` makes a release live at once, with no review; run it only when the user asks. It can't upload banners; upload them in the Developer Dashboard, one per platform.

## Conventions

- C: `#pragma once`; static functions start with `prv_`; public functions start with their module name. `-Werror` is on: keep `printf` format strings literal.
- PKJS: `var` and function declarations, no arrow functions. `pebble build` bundles `src/pkjs` with the SDK's webpack 1.15, whose parser accepts ES2015 only: no `async`/`await`, no `**` and no `catch {}` without a binding.
- Tests: CommonJS `*.test.cjs` files using `node:test`.
- Commits: Conventional Commits, with a scope where one fits (`fix(watch): …`).

## Documentation

- Pebble SDK: https://developer.repebble.com/llms.txt indexes every page. Add `.md` to a page URL to get Markdown. Speaker, touch and dictation: the emery SDK's `pebble.h`.
- Tandoor API: `<server>/openapi/` on any instance; the source is github.com/TandoorRecipes/recipes (`cookbook/serializer.py`, `cookbook/views/api.py`).
- Pebble app behaviour (permissions, the settings page, PKJS engines): github.com/coredevices/mobileapp, `libpebble3/src/commonMain/kotlin/io/rebble/libpebblecommon/{js,permissions}/`.
