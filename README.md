<div align="center">

<img src="docs/title.png" alt="Balatro Assist title screen: a block-letter logo, five playing cards and a menu on a red and blue swirl" width="760">

# Balatro Assist

**A terminal companion that scores poker hands the way Balatro does, written in plain C.**

![C99](https://img.shields.io/badge/C99-no_libraries-1272D3)
![Checks](https://img.shields.io/badge/scoring_checks-84_passing-2E8B57)
![Jokers](https://img.shields.io/badge/Jokers-30-D62A28)
![License](https://img.shields.io/badge/license-MIT-F7C84A)

[**Play it in your browser**](https://kurt-encarnacion.pages.dev/#balatro) · [Build it](#build-and-run) · [How a turn works](#how-a-turn-works) · [How scoring works](#how-scoring-works)

</div>

You tell it your Jokers and the 8 cards you were dealt. It previews every selection live, points out the best
play, and shows how Chips × Mult adds up, step by step.

It began as a first-year machine project (CCPROG1, De La Salle University) and was extended after grading.

<div align="center">
<img src="docs/demo.gif" alt="A short game: choosing Jokers, picking 8 cards, selecting the best play and watching it score 240" width="720">
</div>

## Features

- **Best Play.** Checks every choice of 1 to 5 cards and shows the highest-scoring one, why it wins, and the next best hands.
- **Live preview.** The hand name, Chips, Mult and score update as you select.
- **Step-by-step scoring.** Cards lift and Jokers light up as they trigger. The speed is adjustable.
- **30 Jokers.** Hold 1 to 5 of them, and edit them mid-session.
- **Deck tracking.** Cards you played or discarded are marked, so you know what is left.
- **Money tracker.** Blind rewards, leftover hands, and interest (capped at $5).
- **A real card table.** 24-bit color, drop shadows and four suit colors, using only ANSI codes.

| Choose Jokers | Pick your cards |
| --- | --- |
| ![The Joker list with a detail card for Abstract Joker](docs/jokers.png) | ![The 52-card grid with six cards picked](docs/cards.png) |
| **Preview and Best Play** | **Scoring** |
| ![A hand of eight cards with a pair of fives selected](docs/hand.png) | ![The step-by-step log ending in a final score of 240](docs/scoring.png) |

## Build and run

You need a C compiler. There is nothing else to install.

```sh
git clone https://github.com/saintkurt05/Machine-Project-for-CCPROG1-BALATRO-ASSIST.git
cd Machine-Project-for-CCPROG1-BALATRO-ASSIST
make            # or: gcc -Wall -std=c99 balatro_assist_v2.c -o balatro_assist
./balatro_assist
```

Use a UTF-8 terminal of at least **80 columns × 30 rows**. If the window is smaller, the program asks the terminal
to grow, and shows a notice if it cannot.

## How a turn works

```mermaid
flowchart TD
    A([Start session]) --> B[Choose 1 to 5 Jokers]
    B --> C[Enter the 8 cards you were dealt]
    C --> D{{Your hand}}
    D -->|Space or 1-8| E[Select up to 5 cards]
    D -->|B| F[Take the best play]
    E --> G[Live preview:<br>hand, Chips x Mult, score]
    F --> G
    G -->|change your mind| D
    G -->|Enter| H[Score it step by step]
    G -->|D| I[Discard the selected cards]
    H --> J[Add to the running total]
    J --> K[Enter the cards you drew<br>to get back to 8]
    I --> K
    K --> D
    D -->|M| L[Pause menu:<br>Jokers, money, new blind, quit]
    L -->|Resume| D
    L -->|Quit| M([Main menu])

    classDef gold fill:#F7C84A,stroke:#B97A1C,color:#10181D
    classDef blue fill:#1272D3,stroke:#0B4A8A,color:#fff
    classDef red fill:#D62A28,stroke:#8A1A19,color:#fff
    class D,A,M gold
    class E,F,G blue
    class H,J red
```

## How scoring works

**Score = Chips × Mult.** Both start from the poker hand's base values and grow in a fixed order.

```mermaid
flowchart TD
    A[Find the<br>poker hand] --> B[Base<br>Chips x Mult]
    B --> C[Next scoring card,<br>left to right]
    C --> D[Add its Chips]
    D --> E[Card-level Jokers<br>trigger on it]
    E -->|more cards| C
    E -->|no cards left| F[Hand-level Jokers<br>trigger once each]
    F --> G([Chips x Mult<br>= Score])

    classDef gold fill:#F7C84A,stroke:#B97A1C,color:#10181D
    classDef blue fill:#1272D3,stroke:#0B4A8A,color:#fff
    classDef red fill:#D62A28,stroke:#8A1A19,color:#fff
    class A,B,C,D blue
    class E,F red
    class G gold
```

### Worked example

Playing **5♥ 5♦** with Greedy Joker, Lusty Joker and Joker, as in the demo above:

| Step | What it adds | Chips | Mult |
| --- | --- | ---: | ---: |
| Pair | base values | 10 | 2 |
| 5♥ scores | +5 Chips | 15 | 2 |
| Lusty Joker on 5♥ | +3 Mult | 15 | 5 |
| 5♦ scores | +5 Chips | 20 | 5 |
| Greedy Joker on 5♦ | +3 Mult | 20 | 8 |
| Joker | +4 Mult | 20 | 12 |
| **Score** | **20 × 12** | | **240** |

### Base values

| Hand | Chips | Mult | | Hand | Chips | Mult |
| --- | ---: | ---: | --- | --- | ---: | ---: |
| Straight Flush | 100 | 8 | | Three of a Kind | 30 | 3 |
| Four of a Kind | 60 | 7 | | Two Pair | 20 | 2 |
| Full House | 40 | 4 | | Pair | 10 | 2 |
| Flush | 35 | 4 | | High Card | 5 | 1 |
| Straight | 30 | 4 | | | | |

Cards 2 to 10 add their rank in Chips. J, Q and K add 10, and an Ace adds 11.

### Two scoring rules

Switch between them in Settings:

- **Real Balatro (default):** only the cards that form the hand score. A Pair scores just the two paired cards.
- **Course spec:** every selected card scores, as in the original assignment.

"Contains" follows the spec: a Full House contains a Pair, Two Pair and Three of a Kind. Four of a Kind contains a
Pair and Three of a Kind, but not Two Pair.

### Jokers

| Type | When it triggers | Jokers |
| --- | --- | --- |
| Card-level | After each scored card | Greedy, Lusty, Wrathful, Gluttonous, Scary Face, Even Steven, Odd Todd, Walkie Talkie, Fibonacci, Scholar, Photograph |
| Hand-level | Once, after all cards | Joker, Jolly, Zany, Mad, Crazy, Droll, Sly, Wily, Clever, Devious, Crafty, The Duo, The Trio, The Family, The Order, The Tribe, Half Joker, Abstract Joker |
| Special | As the Joker it copies | Blueprint copies the nearest non-Blueprint Joker to its right |

Highlight a Joker in the game to see its exact effect.

### How Best Play chooses

It scores all the selections your hand allows (up to 218 from 8 cards) with the same engine that scores your real
plays. The highest score wins, and a tie goes to the play that uses fewer cards. It looks only at the current hand,
not at discards or future draws.

## Controls

| Where | Keys |
| --- | --- |
| Menus | <kbd>↑</kbd> <kbd>↓</kbd> move, <kbd>Enter</kbd> select, number keys jump, <kbd>Esc</kbd> back |
| Card grid | Arrows move, <kbd>Enter</kbd> or <kbd>Space</kbd> pick, <kbd>Backspace</kbd> undo, <kbd>C</kbd> confirm |
| Your hand | <kbd>←</kbd> <kbd>→</kbd> move, <kbd>Space</kbd> or <kbd>1</kbd>-<kbd>8</kbd> select, <kbd>B</kbd> best play, <kbd>Enter</kbd> play, <kbd>D</kbd> discard |
| | <kbd>E</kbd> fix a card, <kbd>S</kbd> sort, <kbd>J</kbd> Jokers, <kbd>N</kbd> draw, <kbd>M</kbd> menu, <kbd>H</kbd> help |
| Scoring | Any key skips the animation |

## How the code fits together

```mermaid
flowchart TB
    subgraph main [balatro_assist_v2.c]
        S[Screens<br>menus, hand, scoring] --> K[Keyboard]
        S --> B[Best Play search]
        S --> E[Scoring engine<br>no input or output]
        B --> E
    end
    S --> U[ui.c / ui.h<br>panels, cards, meters]
    U --> V[Off-screen canvas] -->|only the cells that changed| T[(Terminal)]
    I[interface.c<br>course console helper] --> S
    X[tests/test_engine.c] -.checks.-> E
    Y[tests/ui_test.py] -.drives and reads.-> T

    classDef gold fill:#F7C84A,stroke:#B97A1C,color:#10181D
    classDef blue fill:#1272D3,stroke:#0B4A8A,color:#fff
    classDef red fill:#D62A28,stroke:#8A1A19,color:#fff
    class E,B red
    class U,V blue
    class T gold
```

| File | What it does |
| --- | --- |
| `balatro_assist_v2.c` | Scoring engine, Best Play search, keyboard, then screens |
| `ui.c`, `ui.h` | Drawing toolkit. It is `#include`d, so one `gcc` command still builds everything |
| `interface.c` | Course-provided console helper by Thomas Tiam-Lee, used unmodified |
| `tests/` | Engine and terminal tests |

## Tests

```sh
python3 -m pip install pyte   # once, for the terminal tests
make test
```

- `tests/test_engine.c`: 84 checks on scoring (spec examples, "contains" rules, every Joker, edge cases).
- `tests/ui_test.py`: 51 checks that drive the real program in a pseudo-terminal and read the screen, including
  whether the panels and cards line up.
- The scoring engine was also compared against the original graded version on 500,578 random hands, with identical
  results. Best Play was compared against a separate brute-force search on 20,000 random hands, with no mismatches.
- The program was run under AddressSanitizer and UBSan with random keys and window sizes.

## Terminal compatibility

| System | Notes |
| --- | --- |
| macOS | Tested. |
| Linux | An earlier version was tested. The new interface uses the same system calls but has not been run there yet. |
| Windows 10 or later | **Not compiled or tested yet.** The code turns on UTF-8 and ANSI processing itself. Use Windows Terminal. |

24-bit color is used when the terminal announces it (`COLORTERM=truecolor`) and on Windows. Otherwise the program uses
the 256-color palette. To choose yourself:

```sh
BALATRO_COLOR=24bit ./balatro_assist     # or 256, or none
```

`NO_COLOR=1` also turns colors off. Selected cards are raised and the cursor has markers, so the game stays playable
without color. If the suits do not display properly, switch to letters in Settings.

## Credits

- **Author:** Kurt Alvin G. Encarnacion
- **Console helper:** `interface.c` by Thomas Tiam-Lee (DLSU)
- **Rules reference:** [Balatro Wiki](https://balatrowiki.org/)
- **AI assistance:** the original graded submission was written without AI. After the course ended, this version was
  refactored and extended, including the new interface, with help from Claude (Anthropic) and the instructor's
  permission for AI use.

Released under the [MIT License](LICENSE). [Balatro](https://www.playbalatro.com/) belongs to its makers. This is a fan
project and is not affiliated with them.
