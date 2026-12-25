/*
    Description : Drawing toolkit for Balatro Assist. It knows about colors,
                  panels, meters and playing cards, but nothing about scoring.
    How it works: Everything is drawn on an off-screen canvas of character
                  cells first. uiEnd() then sends only the cells that changed,
                  so the screen never flickers and shapes can overlap (which is
                  how the drop shadows are made).
    Coordinates : x and y are 0-based inside a UI_W x UI_H area. That area is
                  centered when the terminal is larger.
*/

#ifndef UI_H
#define UI_H

#define UI_W 80
#define UI_H_ROWS 30

/* Colors are 0xRRGGBB. UI_KEEP leaves the background that is already there. */
#define UI_KEEP       (-1)

#define UI_INK        0x10181D      /* near-black text on light colors */
#define UI_PANEL      0x18242B      /* charcoal panel */
#define UI_PANEL_LO   0x0F171C      /* inset areas, empty meters */
#define UI_PANEL_HI   0x2A3B45      /* raised buttons */
#define UI_EDGE       0x4B6672      /* panel borders */
#define UI_WHITE      0xF4F7F5
#define UI_MUTED      0x9FB3BA
#define UI_CHIPS      0x1272D3      /* blue   : Chips */
#define UI_CHIPS_HI   0x5CB8FF
#define UI_MULT       0xD62A28      /* red    : Mult */
#define UI_MULT_HI    0xFF8078
#define UI_GOLD       0xF7C84A      /* gold   : score, selection */
#define UI_GOLD_LO    0xB97A1C
#define UI_CYAN       0x4FE3E8      /* cyan   : cursor glow */
#define UI_GREEN      0x5FD6A0
#define UI_PURPLE     0x7C55B5      /* purple : special Jokers */
#define UI_CREAM      0xF8F2E4      /* card face */
#define UI_CREAM_LO   0xB8AE90      /* card edge */

/* Backgrounds for uiBegin(). */
enum { UI_THEME_FELT = 0, UI_THEME_TITLE };

/* How a card is drawn. */
enum { UI_CARD_NORMAL = 0, UI_CARD_CURSOR, UI_CARD_SELECTED, UI_CARD_BOTH,
       UI_CARD_DIM, UI_CARD_BLOCKED, UI_CARD_ACTIVE };

/* Set-up */
void uiInit(void);
void uiShutdown(void);
const char *uiResetSequence(void);
int  uiResized(void);

/* Frames */
void uiBegin(int theme);
void uiEnd(void);

/* Text */
int  uiTextWidth(const char *text);
void uiText(int x, int y, int fg, int bg, const char *text);
void uiBold(int x, int y, int fg, int bg, const char *text);
void uiTextIn(int x, int y, int w, int align, int fg, int bg, const char *text);
int  uiWrap(int x, int y, int w, int maxLines, int fg, int bg, const char *text);

/* Shapes */
int  uiMix(int a, int b, int percent);
void uiFill(int x, int y, int w, int h, int bg);
void uiShadow(int x, int y, int w, int h);
void uiPanel(int x, int y, int w, int h, int edge, const char *title);
void uiDoublePanel(int x, int y, int w, int h, int edge);
void uiPill(int x, int y, int w, int bg, int fg, const char *label, const char *value);
void uiMeter(int x, int y, int w, int value, int max, int from, int to);
void uiKeys(int x, int y, int gap, const char *spec);

/* Cards and logos. suit is 1 to 4: Spades, Hearts, Diamonds, Clubs. */
int  uiSuitColor(int suit);
void uiCard(int x, int y, const char *rank, const char *suitText, int suit, int style);
void uiBigCard(int x, int y, int rankNo, const char *rank, const char *suitText,
               int suit, int style);
void uiMiniCard(int x, int y, const char *rank, const char *suitText, int suit, int style);
void uiChipCard(int x, int y, const char *rank, const char *suitText, int suit);
void uiHeader(const char *title);
void uiBigLogo(int x, int y);

#endif
