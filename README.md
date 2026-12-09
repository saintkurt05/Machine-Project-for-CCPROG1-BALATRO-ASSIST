# Balatro Assist

A terminal companion for scoring poker hands the way Balatro does. You tell it your Jokers and the
8 cards you were dealt, pick up to 5 cards to play, and it shows the Chips x Mult breakdown step by
step. Written in C99 as a first-year machine project (CCPROG1), then reworked into a keyboard-driven
interface.

## Build and run

```
make          # or: gcc -Wall -std=c99 balatro_assist_v2.c -o balatro_assist
./balatro_assist
```

Use a terminal of at least 80 columns x 30 rows with a UTF-8 font (Linux, macOS, Windows Terminal).
If your terminal does not show the card suits properly, switch to letters in Settings.
`interface.c` is the course-provided console helper and is included as is.
Linux and macOS were tested. The Windows code path (`_getch` / `_kbhit`) compiles in principle but has not been tested.

## Controls

| Where | Keys |
| --- | --- |
| Menus | Up/Down, Enter, number keys, Esc to go back |
| Card grid (4 x 13) | Arrows to move, Enter/Space to pick, Backspace to undo, C to confirm |
| Hand screen | Left/Right, Space select, Enter play, D discard, E fix a card, S sort, J Jokers, N draw, M or Esc menu, H help |
| Scoring screen | Any key skips the animation |

## What it does

- Choose 1 to 5 Jokers (3 by default, changeable in Settings) from 30 (effects listed below), and edit them mid-session.
- Pick your dealt cards on a grid; the deck tracks what is left, and a hand is refilled after each play.
- Live preview while you select: hand name, scoring cards, and the full Chips x Mult.
- Animated, step-by-step scoring log (adjustable speed or off).
- Running total, money tracker with blind rewards and interest (capped at $5), pause menu, new blind.
- Settings: animation speed, suit symbols or letters, and the scoring rule.

## Scoring rules

Score = Chips x Mult. Start from the base values of the hand (Straight Flush 100x8 down to High Card 5x1),
add the chips of each scoring card, then Jokers trigger. Card-level Jokers fire after each scored card
from left to right, hand-level Jokers fire once afterwards, and Blueprint copies the nearest non-Blueprint
Joker to its right.

Two scoring rules are available in Settings:

- **Real Balatro (default):** only the cards that form the hand score (for example a Pair scores just the two paired cards).
- **Course spec:** all selected cards score. This matches the original assignment.

"Contains" follows the spec: Full House contains a Pair, Two Pair and Three of a Kind. Four of a Kind contains a Pair
and Three of a Kind but not Two Pair.

### Jokers

| Type | Jokers |
| --- | --- |
| Card-level | Greedy, Lusty, Wrathful, Gluttonous, Scary Face, Even Steven, Odd Todd, Walkie Talkie, Fibonacci, Scholar, Photograph |
| Hand-level | Joker, Jolly, Zany, Mad, Crazy, Droll, Sly, Wily, Clever, Devious, Crafty, The Duo, The Trio, The Family, The Order, The Tribe, Half Joker, Abstract Joker |
| Special | Blueprint |

Pick a Joker in the game to see its exact effect.

## Tests

```
make test
```

- `tests/test_engine.c`: 84 checks on scoring (spec examples, "contains" rules, every Joker, edge cases).
- `tests/ui_test.py`: 46 checks that drive the real program in a pseudo-terminal and read the rendered screen (needs `pip install pyte`).
- The scoring engine was also compared against the original graded version on 500,578 random hands with identical results,
  and the program was run under AddressSanitizer and UBSan with random keystrokes.

## Code layout

`balatro_assist_v2.c` is a single file: scoring engine, terminal layer, then screens. The engine is pure
(no input or output) so it can be tested alone.

## AI assistance

This version was refactored and extended with help from Claude (Anthropic) after the course ended, with the
instructor's permission for AI use. The original graded submission was written without AI.
