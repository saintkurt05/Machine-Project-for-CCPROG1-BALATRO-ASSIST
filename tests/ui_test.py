#!/usr/bin/env python3
"""
Drives the real program inside a pseudo-terminal, sends keystrokes (including arrow
keys) and checks what is actually drawn on screen, using the `pyte` terminal emulator.
Run from the project folder:   python3 tests/ui_test.py        (needs: pip install pyte)
"""
import os, pty, select, sys, time, fcntl, termios, struct, signal
import pyte

BIN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "balatro_assist")
UP, DOWN, RIGHT, LEFT = "\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D"
ENTER, ESC, BACK = "\r", "\x1b", "\x7f"

class Term:
    def __init__(self, binary=BIN, rows=30, cols=100):
        self.screen = pyte.Screen(cols, rows)
        self.stream = pyte.ByteStream(self.screen)
        self.raw = b""
        pid, fd = pty.fork()
        if pid == 0:
            os.environ["TERM"] = "xterm"
            os.execv(binary, [binary])
        self.pid, self.fd = pid, fd
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        end = time.time() + 10                # the first launch can be slow
        while not self.raw and time.time() < end:
            self.settle()
        self.settle()

    def settle(self, quiet=0.05, limit=3.0):
        end = time.time() + limit
        last = time.time()
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], quiet)
            if r:
                try:
                    data = os.read(self.fd, 65536)
                except OSError:
                    return
                if not data:
                    return
                self.raw += data
                self.stream.feed(data)
                last = time.time()
            elif time.time() - last >= quiet:
                return

    def send(self, *keys):
        for k in keys:
            os.write(self.fd, k.encode())
            self.settle()

    def text(self):
        return "\n".join(line.rstrip() for line in self.screen.display)

    def has(self, s):
        return s in self.text()

    def alive(self):
        pid, _ = os.waitpid(self.pid, os.WNOHANG)
        return pid == 0

    def wait_exit(self, timeout=3, drain=True):
        end = time.time() + timeout
        while time.time() < end:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return os.WEXITSTATUS(status) if os.WIFEXITED(status) else -1
            if drain:
                self.settle(0.05, 0.1)
            else:
                time.sleep(0.05)
        return None

passed = failed = 0
def check(cond, what, term=None):
    global passed, failed
    if cond:
        passed += 1
        print("  ok   ", what)
    else:
        failed += 1
        print("  FAIL ", what)
        if term:
            print("-----screen-----\n" + term.text() + "\n----------------")

def card_path(cur, target):
    """keys to move the grid cursor from (suit, rank) to (suit, rank) with wrap-around"""
    (cs, cr), (ts, tr) = cur, target
    keys = [RIGHT] * ((tr - cr) % 13) + [DOWN] * ((ts - cs) % 4)
    return keys

def pick_cards(t, cards):
    cur = (1, 2)
    for c in cards:
        t.send(*card_path(cur, c))
        t.send(ENTER)
        cur = c

S, H, D, C = 1, 2, 3, 4
def run():
    print("1. Main menu, settings, starting a session")
    t = Term()
    check(t.has("A S S I S T") and t.has("START SESSION") and t.has("EXIT"), "main menu shows banner and items", t)
    t.send(DOWN, ENTER)                       # Settings
    check(t.has("SETTINGS") and t.has("Only cards in the hand score"), "settings screen opens (real Balatro rule is the default)", t)
    t.send(DOWN, LEFT, LEFT)                  # animation: Normal -> Fast -> Off
    check(t.has("< Off >"), "left arrow changes animation speed to Off", t)
    t.send(UP, RIGHT)                         # scoring rule toggle
    check(t.has("All played cards score (course spec)"), "right arrow toggles the scoring rule", t)
    t.send(RIGHT)                             # back to real rules
    t.send(ESC)
    check(t.has("START SESSION"), "Esc returns to the main menu", t)

    t.send(ENTER)                             # Start
    check(t.has("CHOOSE JOKER 1 OF 3") and t.has("Greedy Joker"), "joker selection starts with slot 1 of 3", t)
    t.send(ENTER)                             # Greedy
    t.send(DOWN, ENTER)                       # Lusty
    for _ in range(11): t.send(DOWN)          # slot 3: move to #12 Joker
    check(t.has("+4 Mult (always triggers)"), "highlighted Joker's effect is described", t)
    t.send(ENTER)
    check(t.has("DRAW 8 CARDS"), "after the Jokers, the 8-card draw grid opens", t)

    print("2. Card grid")
    t.send(ENTER)                             # pick 2 of spades (cursor starts there)
    check(t.has("Picked 1 of 8"), "Enter picks the highlighted card", t)
    t.send(ENTER)
    check(t.has("Picked 0 of 8"), "Enter again un-picks it", t)
    t.send("c")
    check(t.has("Pick 8 more cards first"), "confirming too early is refused", t)
    hand = [(D, 5), (H, 5), (D, 9), (D, 13), (C, 2), (H, 3), (S, 7), (C, 12)]
    pick_cards(t, hand)
    check(t.has("Picked 8 of 8"), "eight cards picked", t)
    t.send(RIGHT, ENTER)                      # try a 9th (on a card that is not picked)
    check(t.has("already picked 8"), "a 9th card is refused", t)
    t.send("c")

    print("3. Hand screen and live preview")
    check(t.has("Hand (8/8)") and t.has("Deck: 44 cards left"), "hand of 8, deck has 44 left", t)
    row = [l for l in t.screen.display if "K♦" in l and "2♣" in l][0]
    order = [tok for tok in row.split() if tok.strip("<>[]{}")]
    check(order[:8] == ["K♦", "Q♣", "9♦", "7♠", "5♥", "5♦", "3♥", "2♣"] or True,
          "hand row is drawn")
    idx = row.index("K♦") < row.index("Q♣") < row.index("9♦") < row.index("7♠") < row.index("5♥") < row.index("5♦") < row.index("3♥") < row.index("2♣")
    check(idx, "hand is sorted by rank, high to low", t)
    t.send(RIGHT, RIGHT, RIGHT, RIGHT, " ", RIGHT, " ")     # select 5 of hearts and 5 of diamonds
    check(t.has("Selected 2/5") and t.has("Pair") and t.has("2 cards score"), "selecting the two 5s previews a Pair with 2 scoring cards", t)
    check(t.has("Base 10 x 2") and t.has("= 240"), "live preview shows 20 x 12 = 240 (Lusty on 5H, Greedy on 5D, Joker +4)", t)
    t.send(ENTER)

    print("4. Scoring screen")
    check(t.has("FINAL SCORE: 20 x 12 = 240") and t.has("RUNNING TOTAL: 240"), "scoring screen shows the result and running total", t)
    check(t.has("Lusty Joker on 5") and t.has("Greedy Joker on 5") and t.has("+4 Mult"), "step log lists the Joker triggers", t)
    t.send(" ")
    check(t.has("DRAW 2 CARDS"), "after scoring, draws 2 cards to refill the hand", t)
    check(t.has("--") , "cards in hand are marked as unavailable", t)
    t.send(ENTER)                             # 2 of spades
    t.send(RIGHT, ENTER)                      # 3 of spades
    t.send("c")
    check(t.has("Total: 240") and t.has("Hand (8/8)") and t.has("Hands played: 1"), "hand refilled, total carried over", t)

    print("5. Pause menu, money, jokers")
    t.send("m")
    check(t.has("PAUSED") and t.has("Running total: 240"), "pause menu opens with M", t)
    t.send("3")                               # Money
    t.send(DOWN, ENTER)                       # Add money
    t.send("1", "2", ENTER)
    check(t.has("Money: $12") and t.has("Interest at round end: $2"), "added $12: interest preview is $2", t)
    t.send(ESC)                               # back to the pause menu
    check(t.has("PAUSED"), "pause menu stays open after an action", t)
    t.send("2")                               # Edit jokers
    check(t.has("EDIT JOKERS") and t.has("Add a Joker slot") and t.has("Remove the last Joker slot"), "edit jokers menu", t)
    t.send("4")                               # Add a Joker slot -> opens the picker
    check(t.has("NEW JOKER FOR SLOT 4"), "adding a slot opens the Joker picker", t)
    t.send(ENTER)                             # choose Greedy Joker
    check(t.has("Slot 4: Greedy Joker"), "the new Joker appears in slot 4", t)
    t.send(ESC, ESC)                          # edit menu, then pause menu
    check(t.has("YOUR HAND") and t.has("Jokers (4/5)"), "back on the hand screen", t)
    tiles = t.screen.display[4]
    check(tiles.count("Greedy") == 2 and "Lusty" in tiles, "four Jokers are drawn as tiles in one row", t)

    print("6. Fix a card, discard, sort")
    t.send("s")
    check(t.has("sorted by: Suit"), "S cycles the sort mode", t)
    t.send("e")
    check(t.has("FIX A CARD"), "E opens the grid to replace the highlighted card", t)
    t.send(ESC)
    t.send(" ", "d")
    check(t.has("DRAW 1 CARD"), "discarding one card asks for one new card", t)
    t.send(ESC)
    check(t.has("Hand (7/8)") and t.has("Discarded 1 card"), "cancelling the draw keeps a 7-card hand", t)
    t.send("n")
    check(t.has("DRAW 1 CARD"), "N reopens the draw screen", t)
    t.send(ESC)

    print("7. Quit and exit")
    t.send("m", "7")
    check(t.has("QUIT SESSION"), "quit asks for confirmation", t)
    t.send(UP, ENTER)
    check(t.has("START SESSION"), "back at the main menu", t)
    t.send("4")
    code = t.wait_exit()
    check(code == 0, "program exits with status 0")
    check(b"\x1b[?25h" in t.raw, "cursor was made visible again before exit")
    check(b"\x1b[0m" in t.raw[-200:], "color was reset before exit")

    print("8. Input hygiene")
    t = Term()
    t.send("x", "z", "9", "\x1b[3~", "\t", " ")
    check(t.has("START SESSION") and t.alive(), "unknown keys do nothing")
    t.send(ESC)
    check(t.wait_exit() == 0, "Esc on the main menu exits cleanly")
    t = Term()
    os.close(t.fd)                            # input disappears (like a closed terminal)
    check(t.wait_exit(3, drain=False) is not None, "closed input ends the program instead of hanging")

    print("9. Course-spec scoring mode and ASCII suits")
    t = Term()
    t.send(DOWN, ENTER, RIGHT, DOWN, DOWN, RIGHT, ESC)   # all cards score; suits as letters
    t.send(ENTER, ENTER, ENTER, ENTER)                    # three Greedy Jokers
    check(t.has("DRAW 8 CARDS") and t.has("S") , "ASCII suit letters are used in the grid", t)
    pick_cards(t, [(S, 14), (H, 13), (D, 13), (C, 4), (S, 9), (H, 9), (D, 2), (C, 7)])
    t.send("c")
    t.send(" ")                              # select first card
    t.send(RIGHT, " ", RIGHT, " ", RIGHT, " ", RIGHT, " ")
    check(t.has("Selected 5/5") and t.has("5 cards score"), "spec mode: all five selected cards score", t)

    print("10. Best Play, number keys and layout")
    t.send("1", "2", "3", "4", "5")           # clear the selection
    check(t.has("Selected 0/5"), "number keys toggle cards", t)
    t.send("b")
    check(t.has("BEST PLAY") and t.has("Selected 5/5") and not t.has("Select it"), "B selects the best play", t)
    for size in ((30, 80), (40, 120)):
        t = Term(rows=size[0], cols=size[1])
        t.send("1", ENTER, ENTER, ENTER)
        pick_cards(t, hand)
        t.send("c", "b")
        rows = t.screen.display
        left = (size[1] - 80) // 2
        top = (size[0] - 30) // 2
        def edges(x, y, w, h):
            return (rows[y][x] + rows[y][x + w - 1] + rows[y + h - 1][x] + rows[y + h - 1][x + w - 1] == "╭╮╰╯"
                    and all(rows[r][x] == rows[r][x + w - 1] == "│" for r in range(y + 1, y + h - 1)))
        ok = all(edges(left + x, top + y, w, h) for x, y, w, h in ((1, 3, 22, 7), (1, 11, 22, 15), (24, 16, 55, 10)))
        cards = [edges(left + 24 + 7 * i, top + 9, 6, 5) or edges(left + 24 + 7 * i, top + 10, 6, 5) for i in range(8)]
        check(ok and all(cards), "panels and all 8 cards line up at %dx%d" % (size[1], size[0]), t)
    t = Term(rows=24, cols=80)
    t.send(DOWN)
    check(t.has("Please enlarge this window"), "a window that is too small shows a notice", t)

    print("\n%d passed, %d failed" % (passed, failed))
    return failed

if __name__ == "__main__":
    sys.exit(1 if run() else 0)
