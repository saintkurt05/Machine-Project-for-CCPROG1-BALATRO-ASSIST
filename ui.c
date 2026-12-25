/*
    Description : Drawing toolkit for Balatro Assist (see ui.h).
                  Standard C99 and ANSI escape codes only, no libraries.
                  balatro_assist_v2.c includes this file directly, the same way
                  it includes interface.c, so one gcc command still builds it.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #include <windows.h>
    #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
        #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
    #endif
#else
    #include <unistd.h>
    #include <sys/ioctl.h>
#endif

#include "ui.h"

#define UI_MAX_W 240
#define UI_MAX_H 80

enum { UI_MODE_NONE = 0, UI_MODE_256, UI_MODE_TRUE };

/* One character on screen: a UTF-8 glyph, its colors and its weight. */
typedef struct {
    char glyph[5];
    int fg;
    int bg;
    int bold;
} UiCell;

static UiCell uiCanvas[UI_MAX_H][UI_MAX_W];     /* the frame being drawn */
static UiCell uiShown[UI_MAX_H][UI_MAX_W];      /* what the terminal shows */
static int uiCols = UI_W;
static int uiRows = UI_H_ROWS;
static int uiOffX = 0;
static int uiOffY = 0;
static int uiMode = UI_MODE_256;
static int uiFullRedraw = 1;
static int uiStarted = 0;

#ifdef _WIN32
static DWORD uiOldConsoleMode = 0;
static UINT uiOldCodePage = 0;
#endif

/* ------------------------------------------------------------------ */
/*                         TERMINAL SET-UP                            */
/* ------------------------------------------------------------------ */

/*
    This function asks the terminal how large it is.
    @param (int *) cols: where the width is stored
    @param (int *) rows: where the height is stored
    @return (int) 1 if the size is known, 0 otherwise.
*/
static int uiGetSize(int *cols, int *rows)
{
    int known;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;

    known = GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info) != 0;
    if (known)
    {
        *cols = info.srWindow.Right - info.srWindow.Left + 1;
        *rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
#else
    struct winsize ws;

    known = ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0;
    if (known)
    {
        *cols = ws.ws_col;
        *rows = ws.ws_row;
    }
#endif
    if (known)
    {
        if (*cols > UI_MAX_W) *cols = UI_MAX_W;
        if (*rows > UI_MAX_H) *rows = UI_MAX_H;
    }

    return known;
}

/*
    This function picks how many colors to use. BALATRO_COLOR (24bit, 256 or
    none) wins, then NO_COLOR, then what the terminal says about itself.
    @return (int) a UI_MODE_ value.
*/
static int uiDetectMode(void)
{
    const char *want = getenv("BALATRO_COLOR");
    const char *noColor = getenv("NO_COLOR");
    const char *colorTerm = getenv("COLORTERM");
    const char *term = getenv("TERM");
    int mode;

    mode = UI_MODE_256;
#ifdef _WIN32
    mode = UI_MODE_TRUE;
#endif
    if (term != NULL && strcmp(term, "dumb") == 0)
        mode = UI_MODE_NONE;
    if (colorTerm != NULL && (strstr(colorTerm, "truecolor") || strstr(colorTerm, "24bit")))
        mode = UI_MODE_TRUE;
    if (noColor != NULL && noColor[0] != '\0')
        mode = UI_MODE_NONE;
    if (want != NULL)
    {
        if (strcmp(want, "24bit") == 0)     mode = UI_MODE_TRUE;
        else if (strcmp(want, "256") == 0)  mode = UI_MODE_256;
        else if (strcmp(want, "none") == 0) mode = UI_MODE_NONE;
    }

    return mode;
}

/*
    This function switches to a separate screen, so the player's scrollback is
    left alone, and turns on UTF-8 and ANSI codes on Windows.
*/
void uiInit(void)
{
    int cols, rows;
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);

    uiOldCodePage = GetConsoleOutputCP();
    SetConsoleOutputCP(65001);
    if (GetConsoleMode(out, &uiOldConsoleMode))
        SetConsoleMode(out, uiOldConsoleMode | ENABLE_PROCESSED_OUTPUT |
                            ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
    uiMode = uiDetectMode();
    setvbuf(stdout, NULL, _IOFBF, 1 << 16);
    printf("\033[?1049h\033[?25l");
    if (uiGetSize(&cols, &rows) && (cols < UI_W || rows < UI_H_ROWS))
        printf("\033[8;%d;%dt", rows < UI_H_ROWS ? UI_H_ROWS : rows,
               cols < UI_W ? UI_W : cols);
    fflush(stdout);
    uiStarted = 1;
}

/*
    This function returns the codes that put the terminal back to normal. It is
    a constant string so that a signal handler can use it safely.
    @return (const char *) the escape codes.
*/
const char *uiResetSequence(void)
{
    return "\033[0m\033[?1049l\033[0m\033[?25h";
}

/*
    This function leaves the separate screen and restores the terminal. Calling
    it twice is harmless.
*/
void uiShutdown(void)
{
    if (uiStarted)
    {
        printf("%s", uiResetSequence());
        fflush(stdout);
#ifdef _WIN32
        if (uiOldConsoleMode != 0)
            SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), uiOldConsoleMode);
        if (uiOldCodePage != 0)
            SetConsoleOutputCP(uiOldCodePage);
#endif
        uiStarted = 0;
    }
}

/*
    This function tells whether the terminal changed size since the last frame.
    @return (int) 1 if the screen should be drawn again, 0 otherwise.
*/
int uiResized(void)
{
    int cols, rows;

    return uiGetSize(&cols, &rows) && (cols != uiCols || rows != uiRows);
}

/* ------------------------------------------------------------------ */
/*                              COLORS                                */
/* ------------------------------------------------------------------ */

/*
    This function mixes two colors.
    @param (int) a: first color
    @param (int) b: second color
    @param (int) percent: how much of b to use (0 to 100)
    @return (int) the mixed color.
*/
int uiMix(int a, int b, int percent)
{
    int i, ca, cb, result;

    result = 0;
    for (i = 16; i >= 0; i -= 8)
    {
        ca = (a >> i) & 255;
        cb = (b >> i) & 255;
        result = (result << 8) | (ca + (cb - ca) * percent / 100);
    }

    return result;
}

/*
    This function finds the closest color in the 256-color palette. Grays are
    skipped for colors with a clear hue, or the dark felt would turn gray.
    @param (int) color: a 0xRRGGBB color
    @return (int) palette index (16 to 255).
*/
static int uiTo256(int color)
{
    static const int level[6] = {0, 95, 135, 175, 215, 255};
    int r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
    int i, cr, cg, cb, hi, lo, dist, best, bestDist;

    hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    best = 16;
    bestDist = 1 << 30;

    for (i = 16; i < 256; i++)
    {
        if (i < 232)
        {
            cr = level[(i - 16) / 36];
            cg = level[(i - 16) / 6 % 6];
            cb = level[(i - 16) % 6];
        }
        else
            cr = cg = cb = 8 + (i - 232) * 10;

        dist = (r - cr) * (r - cr) + (g - cg) * (g - cg) + (b - cb) * (b - cb);
        if (dist < bestDist && !(hi > 60 && hi - lo > 40 && cr == cg && cg == cb))
        {
            best = i;
            bestDist = dist;
        }
    }

    return best;
}

/*
    This function sends the code for one color.
    @param (int) color: a 0xRRGGBB color
    @param (int) base: 38 for text, 48 for background
*/
static void uiSendColor(int color, int base)
{
    if (uiMode == UI_MODE_TRUE)
        printf("\033[%d;2;%d;%d;%dm", base, (color >> 16) & 255, (color >> 8) & 255, color & 255);
    else if (uiMode == UI_MODE_256)
        printf("\033[%d;5;%dm", base, uiTo256(color));
}

/* ------------------------------------------------------------------ */
/*                              CANVAS                                */
/* ------------------------------------------------------------------ */

/*
    This function finds a canvas cell from layout coordinates.
    @param (int) x: column
    @param (int) y: row
    @return (UiCell *) the cell, or NULL if it is outside the terminal.
*/
static UiCell *uiAt(int x, int y)
{
    UiCell *cell;

    x += uiOffX;
    y += uiOffY;
    cell = NULL;
    if (x >= 0 && x < uiCols && y >= 0 && y < uiRows)
        cell = &uiCanvas[y][x];

    return cell;
}

/*
    This function writes one glyph to the canvas.
    @param (int) x: column
    @param (int) y: row
    @param (int) fg: text color
    @param (int) bg: background color, or UI_KEEP
    @param (int) bold: 1 for bold
    @param (const char *) glyph: the UTF-8 bytes
    @param (int) len: how many bytes (1 to 4)
*/
static void uiPut(int x, int y, int fg, int bg, int bold, const char *glyph, int len)
{
    UiCell *cell = uiAt(x, y);

    if (cell != NULL)
    {
        memset(cell->glyph, 0, sizeof(cell->glyph));
        memcpy(cell->glyph, glyph, (size_t)len);
        cell->fg = fg;
        cell->bold = bold;
        if (bg != UI_KEEP)
            cell->bg = bg;
    }
}

/*
    This function returns how many bytes the UTF-8 character at p uses.
    @param (const char *) p: start of a character
    @return (int) 1 to 4, never reading past the end of the string.
*/
static int uiGlyphLen(const char *p)
{
    unsigned char c = (unsigned char)p[0];
    int len, i;

    len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    for (i = 1; i < len; i++)
        if (p[i] == '\0')
            len = i;

    return len;
}

/*
    This function approximates sine without the math library (so no -lm).
    @param (double) x: angle in radians
    @return (double) roughly sin(x).
*/
static double uiSin(double x)
{
    const double pi = 3.14159265358979;
    double turns, a;

    turns = x / (2 * pi);
    turns -= (double)(long)turns;
    if (turns < 0) turns += 1.0;
    x = turns * 2 * pi;
    a = x > pi ? x - pi : x;
    a = 16 * a * (pi - a) / (5 * pi * pi - 4 * a * (pi - a));

    return x > pi ? -a : a;
}

/*
    This function starts a new frame and paints the marbled table behind it.
    @param (int) theme: a UI_THEME_ value
*/
void uiBegin(int theme)
{
    static const int felt[5]  = {0x0A3A29, 0x0D4430, 0x104E37, 0x14593F, 0x196548};
    static const int title[5] = {0x7A1D2B, 0x5A1A30, 0x2B1A33, 0x17305A, 0x1B4C86};
    static const char *grain[5] = {"\xE2\x96\x92", "\xE2\x96\x91", " ", "\xE2\x96\x91", "\xE2\x96\x92"};
    int cols, rows, x, y, shade;
    double v, cx, cy;
    UiCell *cell;

    if (uiGetSize(&cols, &rows) && (cols != uiCols || rows != uiRows))
    {
        uiCols = cols;
        uiRows = rows;
        uiFullRedraw = 1;
    }
    uiOffX = uiCols > UI_W ? (uiCols - UI_W) / 2 : 0;
    uiOffY = uiRows > UI_H_ROWS ? (uiRows - UI_H_ROWS) / 2 : 0;

    for (y = 0; y < uiRows; y++)
        for (x = 0; x < uiCols; x++)
        {
            cx = (x - uiOffX) * 0.075;
            cy = (y - uiOffY) * 0.16;
            v = uiSin(cx + 1.9 * uiSin(cy * 0.9 + 0.7)) + uiSin(cy * 1.1 + 1.7 * uiSin(cx * 0.8 + cy * 0.4));
            shade = (int)((v + 2.0) * 1.25);
            if (shade < 0) shade = 0;
            if (shade > 4) shade = 4;

            cell = &uiCanvas[y][x];
            memset(cell, 0, sizeof(*cell));
            if (theme == UI_THEME_TITLE)
            {
                cell->bg = title[shade];
                cell->fg = uiMix(title[shade], 0x000000, 35);
                strcpy(cell->glyph, grain[shade]);
            }
            else
            {
                cell->bg = felt[shade];
                cell->fg = uiMix(felt[shade], 0x000000, 25);
                strcpy(cell->glyph, shade == 0 ? "\xE2\x96\x91" : " ");
                if (uiMode == UI_MODE_256)
                {
                    /* This palette has one dark green, so shade it with dots */
                    cell->bg = 0x005F00;
                    cell->fg = shade == 4 ? 0x008700 : 0x000000;
                    strcpy(cell->glyph, shade == 2 || shade == 3 ? " " : grain[shade]);
                }
            }
            if (uiMode == UI_MODE_NONE)
                strcpy(cell->glyph, " ");
        }
}

/*
    This function sends the changed cells to the terminal. If the window is too
    small for the layout, it shows a short notice instead.
*/
void uiEnd(void)
{
    int x, y, fg, bg, bold, penX, penY, tooSmall;
    char line[64];
    UiCell *want, *have;

    tooSmall = uiCols < UI_W || uiRows < UI_H_ROWS;
    if (tooSmall)
    {
        uiFill(0, 0, uiCols, uiRows, UI_PANEL);
        uiTextIn(0, uiRows / 2 - 1, uiCols, 0, UI_GOLD, UI_KEEP, "Please enlarge this window");
        snprintf(line, sizeof(line), "Needs %dx%d, now %dx%d", UI_W, UI_H_ROWS, uiCols, uiRows);
        uiTextIn(0, uiRows / 2, uiCols, 0, UI_WHITE, UI_KEEP, line);
    }

    fg = bg = bold = -1;
    penX = penY = -1;
    printf("\033[0m\033[?25l");
    if (uiFullRedraw)
        printf("\033[2J");

    for (y = 0; y < uiRows; y++)
        for (x = 0; x < uiCols; x++)
        {
            want = &uiCanvas[y][x];
            have = &uiShown[y][x];
            if (uiFullRedraw || memcmp(want, have, sizeof(*want)) != 0)
            {
                if (penX != x || penY != y)
                    printf("\033[%d;%dH", y + 1, x + 1);
                if (want->bold != bold)
                {
                    printf("%s", want->bold ? "\033[1m" : "\033[22m");
                    bold = want->bold;
                }
                if (want->fg != fg)
                {
                    uiSendColor(want->fg, 38);
                    fg = want->fg;
                }
                if (want->bg != bg)
                {
                    uiSendColor(want->bg, 48);
                    bg = want->bg;
                }
                fputs(want->glyph, stdout);
                *have = *want;
                penY = y;
                penX = x + 1;
                /* Some fonts draw suit symbols two columns wide, so the cursor
                   is placed again after them to keep the row lined up. */
                if (strncmp(want->glyph, "\xE2\x99", 2) == 0)
                    penX = -1;
            }
        }

    uiFullRedraw = 0;
    printf("\033[0m");
    fflush(stdout);
}

/* ------------------------------------------------------------------ */
/*                               TEXT                                 */
/* ------------------------------------------------------------------ */

/*
    This function counts how many columns a text needs.
    @param (const char *) text: UTF-8 text
    @return (int) the number of characters.
*/
int uiTextWidth(const char *text)
{
    int width;

    for (width = 0; *text != '\0'; width++)
        text += uiGlyphLen(text);

    return width;
}

/*
    This function draws at most w characters of a text.
    @param (int) x, y: where to start
    @param (int) w: the most columns to use
    @param (int) fg, bg: colors
    @param (int) bold: 1 for bold
    @param (const char *) text: UTF-8 text
*/
static void uiTextClip(int x, int y, int w, int fg, int bg, int bold, const char *text)
{
    int i, len;

    for (i = 0; i < w && *text != '\0'; i++)
    {
        len = uiGlyphLen(text);
        uiPut(x + i, y, fg, bg, bold, text, len);
        text += len;
    }
}

/*
    This function draws text.
    @param (int) x, y: where to start
    @param (int) fg, bg: colors (bg can be UI_KEEP)
    @param (const char *) text: UTF-8 text
*/
void uiText(int x, int y, int fg, int bg, const char *text)
{
    uiTextClip(x, y, UI_MAX_W, fg, bg, 0, text);
}

/*
    This function draws bold text. The parameters are the same as uiText().
*/
void uiBold(int x, int y, int fg, int bg, const char *text)
{
    uiTextClip(x, y, UI_MAX_W, fg, bg, 1, text);
}

/*
    This function draws bold text inside a fixed width, cutting off what does
    not fit.
    @param (int) x, y, w: the area
    @param (int) align: -1 left, 0 center, 1 right
    @param (int) fg, bg: colors
    @param (const char *) text: UTF-8 text
*/
void uiTextIn(int x, int y, int w, int align, int fg, int bg, const char *text)
{
    int space = w - uiTextWidth(text);

    if (space > 0 && align == 0)
        x += space / 2;
    else if (space > 0 && align > 0)
        x += space;
    uiTextClip(x, y, w, fg, bg, 1, text);
}

/*
    This function draws text over several lines, breaking at spaces.
    @param (int) x, y, w: where to start and the width to fill
    @param (int) maxLines: the most lines to draw
    @param (int) fg, bg: colors
    @param (const char *) text: UTF-8 text
    @return (int) how many lines were used.
*/
int uiWrap(int x, int y, int w, int maxLines, int fg, int bg, const char *text)
{
    const char *p;
    const char *lastSpace;
    int lines, width, take, breakAt;

    lines = 0;
    while (*text != '\0' && lines < maxLines)
    {
        while (*text == ' ')
            text++;
        p = text;
        lastSpace = NULL;
        breakAt = 0;
        for (width = 0; width < w && *p != '\0'; width++)
        {
            if (*p == ' ')
            {
                lastSpace = p;
                breakAt = width;
            }
            p += uiGlyphLen(p);
        }

        take = width;
        if (*p != '\0' && *p != ' ' && lastSpace != NULL)
        {
            take = breakAt;
            p = lastSpace;
        }
        if (take > 0)
        {
            uiTextClip(x, y + lines, take, fg, bg, 0, text);
            lines++;
        }
        text = p;
    }

    return lines;
}

/* ------------------------------------------------------------------ */
/*                              SHAPES                                */
/* ------------------------------------------------------------------ */

/*
    This function fills a rectangle with one color.
    @param (int) x, y, w, h: the rectangle
    @param (int) bg: the color
*/
void uiFill(int x, int y, int w, int h, int bg)
{
    int i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            uiPut(x + i, y + j, UI_WHITE, bg, 0, " ", 1);
}

/*
    This function draws the drop shadow of a rectangle by darkening the cells
    to its right and below it.
    @param (int) x, y, w, h: the rectangle that casts the shadow
*/
void uiShadow(int x, int y, int w, int h)
{
    int i;
    UiCell *cell;

    for (i = 1; i <= w + h - 1; i++)
    {
        cell = i <= w ? uiAt(x + i, y + h) : uiAt(x + w, y + i - w);
        if (cell != NULL)
        {
            cell->bg = uiMix(cell->bg, 0x000000, 55);
            cell->fg = uiMix(cell->fg, 0x000000, 55);
        }
    }
}

/*
    This function draws a frame from eight border glyphs.
    @param (int) x, y, w, h: the rectangle
    @param (int) fg, bg: colors
    @param (const char **) set: corners TL TR BL BR, then horizontal, vertical
*/
static void uiFrame(int x, int y, int w, int h, int fg, int bg, const char **set)
{
    int i;

    for (i = 1; i < w - 1; i++)
    {
        uiText(x + i, y, fg, bg, set[4]);
        uiText(x + i, y + h - 1, fg, bg, set[4]);
    }
    for (i = 1; i < h - 1; i++)
    {
        uiText(x, y + i, fg, bg, set[5]);
        uiText(x + w - 1, y + i, fg, bg, set[5]);
    }
    uiText(x, y, fg, bg, set[0]);
    uiText(x + w - 1, y, fg, bg, set[1]);
    uiText(x, y + h - 1, fg, bg, set[2]);
    uiText(x + w - 1, y + h - 1, fg, bg, set[3]);
}

static const char *UI_ROUND[6]  = {"╭", "╮", "╰", "╯", "─", "│"};
static const char *UI_DOUBLE[6] = {"╔", "╗", "╚", "╝", "═", "║"};

/*
    This function draws a charcoal panel with rounded corners and a shadow.
    @param (int) x, y, w, h: the rectangle
    @param (int) edge: border color
    @param (const char *) title: shown on the top border ("" for none)
*/
void uiPanel(int x, int y, int w, int h, int edge, const char *title)
{
    uiShadow(x, y, w, h);
    uiFill(x, y, w, h, UI_PANEL);
    uiFrame(x, y, w, h, edge, UI_PANEL, UI_ROUND);
    if (title[0] != '\0')
    {
        uiText(x + 2, y, edge, UI_PANEL, " ");
        uiBold(x + 3, y, edge == UI_EDGE ? UI_WHITE : edge, UI_PANEL, title);
        uiText(x + 3 + uiTextWidth(title), y, edge, UI_PANEL, " ");
    }
}

/*
    This function draws a panel with a double border and a shadow.
    @param (int) x, y, w, h: the rectangle
    @param (int) edge: border color
*/
void uiDoublePanel(int x, int y, int w, int h, int edge)
{
    uiShadow(x, y, w, h);
    uiFill(x, y, w, h, UI_PANEL_LO);
    uiFrame(x, y, w, h, edge, UI_PANEL_LO, UI_DOUBLE);
}

/*
    This function draws a colored box, three rows tall, with a small label and
    a value. The bottom edge is darker so the box looks raised.
    @param (int) x, y, w: position and width
    @param (int) bg, fg: colors
    @param (const char *) label: the small text
    @param (const char *) value: the main text
*/
void uiPill(int x, int y, int w, int bg, int fg, const char *label, const char *value)
{
    int i;

    uiFill(x, y, w, 2, bg);
    uiTextIn(x, y, w, 0, uiMix(fg, bg, 25), UI_KEEP, label);
    uiTextIn(x, y + 1, w, 0, fg, UI_KEEP, value);
    for (i = 0; i < w; i++)
        uiText(x + i, y + 2, uiMix(bg, 0x000000, 40), UI_KEEP, "▀");
}

/*
    This function draws a bar that fills up from left to right.
    @param (int) x, y, w: position and width
    @param (int) value: how much is filled
    @param (int) max: the value of a full bar
    @param (int) from, to: the gradient colors
*/
void uiMeter(int x, int y, int w, int value, int max, int from, int to)
{
    int i, halves, color;
    double part;

    part = max > 0 ? (double)value / max : 0.0;
    if (part > 1.0) part = 1.0;
    if (part < 0.0) part = 0.0;
    halves = (int)(part * w * 2 + 0.5);
    if (value > 0 && halves == 0)
        halves = 1;

    for (i = 0; i < w; i++)
    {
        color = uiMix(from, to, w > 1 ? i * 100 / (w - 1) : 100);
        if (halves >= 2 * i + 2)
            uiText(x + i, y, color, UI_PANEL_LO, "█");
        else if (halves == 2 * i + 1)
            uiText(x + i, y, color, UI_PANEL_LO, "▓");
        else
            uiText(x + i, y, UI_PANEL_HI, UI_PANEL_LO, "░");
    }
}

/*
    This function draws a row of keycap hints.
    @param (int) x, y: where to start
    @param (int) gap: columns between two hints
    @param (const char *) spec: "key=action" pairs separated by '|', for
                                example "Enter=Play|Esc=Menu"
*/
void uiKeys(int x, int y, int gap, const char *spec)
{
    char part[48];
    int len, isKey;

    isKey = 1;
    len = 0;
    for (;; spec++)
    {
        if (*spec == '=' || *spec == '|' || *spec == '\0')
        {
            part[len] = '\0';
            if (isKey)
            {
                uiText(x, y, UI_CREAM_LO, UI_PANEL_HI, "[");
                uiBold(x + 1, y, UI_GOLD, UI_PANEL_HI, part);
                x += 1 + uiTextWidth(part);
                uiText(x, y, UI_CREAM_LO, UI_PANEL_HI, "]");
                x += 2;
            }
            else
            {
                uiText(x, y, UI_WHITE, UI_KEEP, part);
                x += uiTextWidth(part) + gap;
            }
            isKey = *spec == '|';
            len = 0;
            if (*spec == '\0')
                break;
        }
        else if (len < (int)sizeof(part) - 1)
            part[len++] = *spec;
    }
}

/* ------------------------------------------------------------------ */
/*                              CARDS                                 */
/* ------------------------------------------------------------------ */

/*
    This function returns the ink color of a suit. Every suit has its own.
    @param (int) suit: 1 to 4 (Spades, Hearts, Diamonds, Clubs)
    @return (int) the color.
*/
int uiSuitColor(int suit)
{
    static const int ink[5] = {UI_INK, 0x1E2A7A, 0xD01F2E, 0xD96B00, 0x0B7F86};

    return ink[suit];
}

/*
    This function works out the colors of a card from its style.
    @param (int) suit: 1 to 4
    @param (int) style: a UI_CARD_ value
    @param (int *) face, edge, ink: where the colors are stored
*/
static void uiCardColors(int suit, int style, int *face, int *edge, int *ink)
{
    *face = UI_CREAM;
    *edge = UI_CREAM_LO;
    *ink = uiSuitColor(suit);

    if (style == UI_CARD_CURSOR)
    {
        *face = 0xD5F7F6;
        *edge = 0x0A9DA6;
    }
    else if (style == UI_CARD_SELECTED || style == UI_CARD_ACTIVE)
    {
        *face = 0xFFF3C4;
        *edge = 0xC98500;
    }
    else if (style == UI_CARD_BOTH)
    {
        *face = 0xFFF3C4;
        *edge = 0x0A9DA6;
    }
    else if (style == UI_CARD_DIM || style == UI_CARD_BLOCKED)
    {
        *face = 0x56666B;
        *edge = 0x7D8E92;
        *ink = 0x1B262B;
    }
}

/*
    This function draws a hand card, 6 columns by 5 rows.
    @param (int) x, y: top-left corner
    @param (const char *) rank: "2" to "10", "J", "Q", "K" or "A"
    @param (const char *) suitText: the suit symbol or letter
    @param (int) suit: 1 to 4
    @param (int) style: a UI_CARD_ value
*/
void uiCard(int x, int y, const char *rank, const char *suitText, int suit, int style)
{
    char label[16];
    int face, edge, ink;

    uiCardColors(suit, style, &face, &edge, &ink);
    snprintf(label, sizeof(label), "%s%s", rank, suitText);
    uiShadow(x, y, 6, 5);
    uiFill(x, y, 6, 5, face);
    uiFrame(x, y, 6, 5, edge, face, UI_ROUND);
    uiTextIn(x + 1, y + 1, 4, -1, ink, face, label);
    uiText(x + 2, y + 2, uiMix(ink, face, 60), face, suitText);
    uiText(x + 3, y + 2, uiMix(ink, face, 60), face, suitText);
    uiTextIn(x + 1, y + 3, 4, 1, ink, face, label);
}

/*
    This function draws a large card, 9 columns by 7 rows, with one symbol per
    point of its rank, or a crest for face cards.
    @param (int) x, y: top-left corner
    @param (int) rankNo: 2 to 14 (14 = Ace)
    @param (const char *) rank: the rank text
    @param (const char *) suitText: the suit symbol or letter
    @param (int) suit: 1 to 4
    @param (int) style: a UI_CARD_ value
*/
void uiBigCard(int x, int y, int rankNo, const char *rank, const char *suitText,
               int suit, int style)
{
    /* symbols on each of the three middle rows, for ranks 2 to 10 */
    static const char *pips[11] = {"", "", "101", "111", "202", "212", "222",
                                   "232", "323", "333", "343"};
    char label[16];
    int face, edge, ink, row, i, n;

    uiCardColors(suit, style, &face, &edge, &ink);
    snprintf(label, sizeof(label), "%s%s", rank, suitText);
    uiShadow(x, y, 9, 7);
    uiFill(x, y, 9, 7, face);
    uiFrame(x, y, 9, 7, edge, face, UI_ROUND);
    uiTextIn(x + 1, y + 1, 7, -1, ink, face, label);
    uiTextIn(x + 1, y + 5, 7, 1, ink, face, label);

    if (rankNo <= 10)
    {
        for (row = 0; row < 3; row++)
        {
            n = pips[rankNo][row] - '0';
            for (i = 0; i < n; i++)
                uiBold(x + 5 - n + 2 * i, y + 2 + row, ink, face, suitText);
        }
    }
    else if (rankNo == 14)
    {
        uiText(x + 3, y + 2, uiMix(ink, face, 60), face, "░▒░");
        uiText(x + 3, y + 3, uiMix(ink, face, 60), face, "▒ ▒");
        uiText(x + 3, y + 4, uiMix(ink, face, 60), face, "░▒░");
        uiBold(x + 4, y + 3, ink, face, suitText);
    }
    else
    {
        uiText(x + 2, y + 2, ink, face, "▄▄▄▄▄");
        uiFill(x + 2, y + 3, 5, 1, ink);
        uiBold(x + 3, y + 3, face, ink, suitText);
        uiBold(x + 5, y + 3, face, ink, rank);
        uiText(x + 2, y + 4, ink, face, "▀▀▀▀▀");
    }
}

/*
    This function draws a small card for the 52-card grid: 4 columns wide, with
    half-block edges above and below. The columns on both sides are used for
    the cursor, so leave one column free between cards.
    @param (int) x, y: top-left corner (3 rows are used)
    @param (const char *) rank: the rank text
    @param (const char *) suitText: the suit symbol or letter
    @param (int) suit: 1 to 4
    @param (int) style: a UI_CARD_ value
*/
void uiMiniCard(int x, int y, const char *rank, const char *suitText, int suit, int style)
{
    char label[16];
    int face, edge, ink, i, cursor;

    uiCardColors(suit, style, &face, &edge, &ink);
    cursor = style == UI_CARD_CURSOR || style == UI_CARD_BOTH;
    if (style == UI_CARD_SELECTED || style == UI_CARD_BOTH)
    {
        face = UI_GOLD;
        ink = uiMix(ink, 0x000000, 50);
    }
    else if (style == UI_CARD_BLOCKED)
        face = 0x1F4A3B;
    if (style == UI_CARD_BLOCKED)
        snprintf(label, sizeof(label), " --");
    else
        snprintf(label, sizeof(label), "%s%s", rank, suitText);

    for (i = 0; i < 4; i++)
    {
        uiText(x + i, y, cursor ? UI_CYAN : face, UI_KEEP, "▄");
        uiText(x + i, y + 2, cursor ? UI_CYAN : face, UI_KEEP, "▀");
    }
    uiFill(x, y + 1, 4, 1, face);
    uiTextIn(x, y + 1, 4, -1, style == UI_CARD_BLOCKED ? UI_MUTED : ink, face, label);
    if (style == UI_CARD_SELECTED || style == UI_CARD_BOTH)
        uiBold(x + 3, y + 1, UI_INK, face, "*");
    if (cursor)
    {
        uiText(x - 1, y, UI_CYAN, UI_KEEP, "▗");
        uiText(x - 1, y + 1, UI_CYAN, UI_KEEP, "▐");
        uiText(x - 1, y + 2, UI_CYAN, UI_KEEP, "▝");
        uiText(x + 4, y, UI_CYAN, UI_KEEP, "▖");
        uiText(x + 4, y + 1, UI_CYAN, UI_KEEP, "▌");
        uiText(x + 4, y + 2, UI_CYAN, UI_KEEP, "▘");
    }
}

/*
    This function draws a one-row card, 5 columns wide, for use inside text.
    @param (int) x, y: position
    @param (const char *) rank: the rank text
    @param (const char *) suitText: the suit symbol or letter
    @param (int) suit: 1 to 4
*/
void uiChipCard(int x, int y, const char *rank, const char *suitText, int suit)
{
    char label[16];

    snprintf(label, sizeof(label), "%s%s", rank, suitText);
    uiFill(x, y, 5, 1, UI_CREAM);
    uiTextIn(x, y, 5, 0, uiSuitColor(suit), UI_CREAM, label);
}

/* ------------------------------------------------------------------ */
/*                              LOGOS                                 */
/* ------------------------------------------------------------------ */

/*
    This function returns the color of a logo column: red, gold, then blue.
    @param (int) i: the column
    @param (int) w: how many columns the logo has
    @return (int) the color.
*/
static int uiLogoColor(int i, int w)
{
    int at = i * 200 / (w > 1 ? w - 1 : 1);

    return at < 100 ? uiMix(0xFF5A54, 0xFFC84A, at) : uiMix(0xFFC84A, 0x4FC3FF, at - 100);
}

/*
    This function draws one row of a logo, leaving its spaces see-through.
    Solid blocks get the gradient; the outline is a darker shade of it.
    @param (int) x, y: position
    @param (const char *) row: the row of block characters
    @param (int) bright: how much white to mix in (0 to 100)
*/
static void uiLogoRow(int x, int y, const char *row, int bright)
{
    int i, w, len, color;

    w = uiTextWidth(row);
    for (i = 0; i < w; i++)
    {
        len = uiGlyphLen(row);
        color = uiMix(uiLogoColor(i, w), UI_WHITE, bright);
        if (strncmp(row, "\xE2\x95", 2) == 0)       /* box-drawing outline */
            color = uiMix(color, 0x000000, 55);
        if (*row != ' ')
            uiPut(x + i, y, color, UI_KEEP, 0, row, len);
        row += len;
    }
}

/*
    This function draws the three-row header: a small logo, the screen title and
    a glowing line.
    @param (const char *) title: the screen title
*/
void uiHeader(const char *title)
{
    /* "BALATRO ASSIST" as pixels, two per character cell from top to bottom */
    static const char *pixels[5] = {
        "##.  #  #    #  ### ##. ###    #  ### ### # ### ###",
        "#.# # # #   # #  #  # # # #   # # #   #   # #    # ",
        "##. ### #   ###  #  ##. # #   ### ### ### # ###  # ",
        "#.# # # #   # #  #  # # # #   # #   #   # #   #  # ",
        "##. # # ### # #  #  # # ###   # # ### ### # ###  # "
    };
    const int w = (int)strlen(pixels[0]);
    int i, row, top, bottom, color;

    uiFill(0, 0, UI_W, 3, UI_PANEL_LO);
    for (row = 0; row < 2; row++)
        for (i = 0; i < w; i++)
        {
            top = pixels[2 * row][i] == '#';
            bottom = pixels[2 * row + 1][i] == '#';
            color = uiMix(uiLogoColor(i, w), UI_WHITE, row == 0 ? 35 : 10);
            if (top || bottom)
                uiText(1 + i, row, color, UI_KEEP, top && bottom ? "█" : top ? "▀" : "▄");
        }

    /* The last pixel row shares its cells with the glowing line */
    for (i = 0; i < UI_W; i++)
    {
        color = uiLogoColor(i, UI_W);
        if (i >= 1 && i <= w && pixels[4][i - 1] == '#')
            uiText(i, 2, uiLogoColor(i - 1, w), uiMix(color, 0x000000, 45), "▀");
        else
            uiText(i, 2, uiMix(color, 0x000000, 45), UI_PANEL_LO, "▄");
    }
    uiTextIn(w + 2, 0, UI_W - w - 3, 1, UI_GOLD, UI_KEEP, title);
    uiTextIn(w + 2, 1, UI_W - w - 3, 1, UI_MUTED, UI_KEEP, "♠ ♥ ♦ ♣");
}

/*
    This function draws the large logo, 58 columns by 6 rows.
    @param (int) x, y: top-left corner
*/
void uiBigLogo(int x, int y)
{
    static const char *rows[6] = {
        "██████╗  █████╗ ██╗      █████╗ ████████╗██████╗  ██████╗ ",
        "██╔══██╗██╔══██╗██║     ██╔══██╗╚══██╔══╝██╔══██╗██╔═══██╗",
        "██████╔╝███████║██║     ███████║   ██║   ██████╔╝██║   ██║",
        "██╔══██╗██╔══██║██║     ██╔══██║   ██║   ██╔══██╗██║   ██║",
        "██████╔╝██║  ██║███████╗██║  ██║   ██║   ██║  ██║╚██████╔╝",
        "╚═════╝ ╚═╝  ╚═╝╚══════╝╚═╝  ╚═╝   ╚═╝   ╚═╝  ╚═╝ ╚═════╝ "
    };
    int i;

    for (i = 0; i < 6; i++)
        uiLogoRow(x, y + i, rows[i], i < 4 ? 45 - 15 * i : 0);
}
