# Kingdom Recomp design

The look of the installer window (`installer/web/`) and the in-game menu (`runtime/ui/theme.h`, `runtime/ui/theme.cpp`).
Both follow the same tokens so the setup and the game feel like one product; the menu's palette in `theme.h` is the
upstream 0.5.4 one (obsidian surfaces, gold title and primary action, Sheikah teal selection), close to the tokens below. The rules come from Emil Kowalski's design engineering
skills ([emilkowalski/skills](https://github.com/emilkowalski/skills), MIT); the reason for each rule is written next to
it so the next change keeps it.

No Nintendo artwork, logos or fonts are used: the "Sheikah" feel comes from colour, glass panels and thin lines only.

## Colour

| Token | Value | Use |
| --- | --- | --- |
| `bg` | `#0a1210` | window and page background |
| `bg-deep` | `#060b0a` | behind panels, the menu's dim layer |
| `panel` | `rgba(18, 30, 27, 0.78)` | glass cards and the menu window |
| `panel-line` | `rgba(61, 214, 198, 0.16)` | 1 px card and window borders (semi-transparent, never a solid grey) |
| `sheikah` | `#3dd6c6` | hover, selection, progress, focus ring |
| `sheikah-deep` | `#1f8f85` | pressed state, filled toggles |
| `gold` | `#e8c56a` | the active tab, the primary call to action, headings' accents |
| `ink` | `#f2efe6` | body text |
| `ink-soft` | `#a9b5ae` | secondary text |
| `ink-faint` | `#6c7a73` | hints, disabled text |
| `good` | `#5fd38a` | done steps |
| `bad` | `#ff6b6b` | failed steps, errors |

Gold is rare on purpose: it marks the one thing that matters on a screen (the active tab, Play / Build). Everything
interactive otherwise answers in Sheikah blue.

## Type

- Installer: the system UI font (`system-ui`, Segoe UI Variable, Cantarell, Inter), weights 400 / 600 / 700; the log in
  the system monospace. Display title 34 px, section labels 12 px upper case with 0.14 em tracking.
- In-game menu: the embedded Roboto Medium (licence in `runtime/ui/fonts/`), sizes from `menu.cpp` `menu_scale`.

## Shape

- Radius: cards and the menu window 14 px, buttons and fields 10 px, toggles fully round.
- Borders are 1 px `panel-line`; depth comes from a soft outer glow (`sheikah` at 6-10 % alpha), not a dark drop shadow.

## Motion

| What | How | Why |
| --- | --- | --- |
| Button press | `transform: scale(0.97)`, 140 ms `--ease-out` | a press must answer at once |
| Screen change in the installer | opacity 0 to 1 and `translateY(6px)` to 0, 220 ms `--ease-out` | rare, so it may move; never from `scale(0)` |
| Progress bar | width eased linearly | constant motion is linear |
| Hover colour | 150 ms `ease`, only under `(hover: hover) and (pointer: fine)` | touch screens fire hover on tap |
| In-game menu open | instant | the upstream 0.5.4 layout draws its dim and side rail at once; F1 must answer on the same frame |
| In-game menu close | instant | closing is a keyboard / pad action the player repeats; animating it makes the game feel slow to come back |
| Tab change, row focus, list navigation | no animation | seen tens of times a minute |

Curves: `--ease-out: cubic-bezier(0.23, 1, 0.32, 1)`, `--ease-in-out: cubic-bezier(0.77, 0, 0.175, 1)`. Never
`ease-in`, never `transition: all`; only `transform` and `opacity` animate. `prefers-reduced-motion` keeps the fades
and drops the movement.

## Installer layout

One column, 880 px wide content, like a game launcher:

1. Header: the Kingdom Recomp mark, the version chip, the update chip when a newer release is out.
2. Hero: "Tears of the Kingdom" display title and one line of what the setup does.
3. Cards: game files, install folder and language, options (DLSS / FSR), then the community cheats.
4. Footer: free space, status line, the primary button (Build / Update / Play) in gold.

The progress screen keeps the same header, shows the steps as a vertical list with a status dot each, one progress bar
and the log behind a "Details" toggle.

## Rules learned

Corrections from review land here, one line each with its reason (`learn-taste`).
