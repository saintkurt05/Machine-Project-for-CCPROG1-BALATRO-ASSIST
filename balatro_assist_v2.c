/*
    Description : Balatro Assist (Enhanced Edition) is a terminal companion for
                  the poker-themed game Balatro. It keeps track of your hand,
                  deck, Jokers and money, previews the score of the cards you
                  select, and shows how every score is computed step by step.
    Author : Kurt Alvin G. Encarnacion
    Origin : This began as a CCPROG1 machine project at De La Salle University.
             This enhanced edition was built afterwards, once the course
             submission had already been graded, with the help of an AI
             assistant (Claude, by Anthropic).
    Last Modified : December 9, 2026
    Acknowledgments : https://www.playbalatro.com/ | the game this tool assists
                      https://balatrowiki.org/ | Joker effects and money rules
                      interface.c by Thomas Tiam-Lee (DLSU) | colors and cursor
                          control, used unmodified
                      ui.c | colors, panels and cards drawn on every screen
*/

/* Needed on Linux/macOS for termios and select() when compiling with -std=c99 */
#ifndef _WIN32
    #define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#ifdef _WIN32
    #include <conio.h>
#else
    #include <errno.h>
    #include <unistd.h>
    #include <termios.h>
    #include <sys/select.h>
    #include <time.h>
#endif

#include "interface.c"
#include "ui.c"

/* ------------------------------------------------------------------ */
/*                         CONSTANTS AND TYPES                        */
/* ------------------------------------------------------------------ */

#define HAND_SIZE   8
#define MAX_PLAY    5
#define MAX_JOKERS  5
#define MAX_STEPS   64
#define MAX_MONEY   999999
#define MAX_TOTAL   2000000000

/* Poker hands, strongest first (same order as Table 1 of the spec). */
enum { STRAIGHT_FLUSH = 1, FOUR_OF_A_KIND, FULL_HOUSE, FLUSH, STRAIGHT,
       THREE_OF_A_KIND, TWO_PAIR, PAIR, HIGH_CARD };

enum { SPADES = 1, HEARTS, DIAMONDS, CLUBS };

enum { LEVEL_NONE = 0, LEVEL_CARD, LEVEL_HAND, LEVEL_SPECIAL };

enum { STEP_BASE = 0, STEP_CARD, STEP_CARD_JOKER, STEP_HAND_JOKER };

/* Jokers. The first eleven in the original course spec are marked (spec). */
enum {
    JK_NONE = 0,
    JK_GREEDY,          /* (spec) */
    JK_LUSTY,           /* (spec) */
    JK_WRATHFUL,
    JK_GLUTTONOUS,
    JK_SCARY_FACE,      /* (spec) */
    JK_EVEN_STEVEN,     /* (spec) */
    JK_ODD_TODD,
    JK_WALKIE_TALKIE,   /* (spec) */
    JK_FIBONACCI,
    JK_SCHOLAR,
    JK_PHOTOGRAPH,
    JK_JOKER,           /* (spec) */
    JK_JOLLY,           /* (spec) */
    JK_ZANY,
    JK_MAD,             /* (spec) */
    JK_CRAZY,
    JK_DROLL,
    JK_SLY,
    JK_WILY,
    JK_CLEVER,
    JK_DEVIOUS,
    JK_CRAFTY,
    JK_DUO,             /* (spec) */
    JK_TRIO,            /* (spec) */
    JK_FAMILY,
    JK_ORDER,
    JK_TRIBE,
    JK_HALF,
    JK_ABSTRACT,
    JK_BLUEPRINT,       /* (spec) */
    JK_COUNT
};

/* Special keys returned by readKey(). Letters come back as UPPERCASE chars. */
enum { KB_NONE = 0, KB_UP = 1001, KB_DOWN, KB_LEFT, KB_RIGHT, KB_ENTER,
       KB_ESC, KB_BACKSPACE, KB_TAB,
       KB_RESIZE /* not a key: the window changed size, so draw again */ };

/* Actions the hand screen can ask for. */
enum { ACT_PLAY = 1, ACT_DISCARD, ACT_MENU, ACT_DRAW };

typedef struct { int rank; int suit; } Card;

/* What one Joker does to the score when it triggers. */
typedef struct { int addChips; int addMult; int xMult; } Effect;

typedef struct {
    int hand;                   /* poker hand (STRAIGHT_FLUSH ... HIGH_CARD) */
    int scoring[MAX_PLAY];      /* 1 if the card at that position scores */
    int containsPair;
    int containsTwoPair;
    int containsThree;
    int containsFour;
    int containsStraight;
    int containsFlush;
} HandInfo;

/* One line of the score computation, used by the animation. */
typedef struct {
    int kind;
    int cardIdx;                /* which played card, or -1 */
    int jokerPos;               /* which Joker slot, or -1 */
    int jokerId;                /* the Joker whose effect was applied */
    int viaBlueprint;           /* 1 if a Blueprint copied it */
    Effect fx;
    int chips;                  /* running Chips after this step */
    int mult;                   /* running Mult after this step */
} Step;

typedef struct { int count; Step steps[MAX_STEPS]; } Trace;

typedef struct {
    HandInfo info;
    int baseChips;
    int baseMult;
    int chips;
    int mult;
    int score;
} ScoreResult;

typedef struct {
    int scoreAll;               /* 1 = every played card scores (course spec) */
    int animSpeed;              /* 0 off, 1 fast, 2 normal, 3 slow */
    int unicode;                /* 1 = suit symbols, 0 = S H D C */
    int startSlots;             /* Joker slots at the start of a session */
    int sortMode;               /* 0 rank, 1 suit, 2 manual */
} Settings;

typedef struct {
    Card hand[HAND_SIZE];
    int handCount;
    int used[5][15];            /* [suit][rank] played or discarded cards */
    int jokers[MAX_JOKERS];
    int numJokers;
    int total;                  /* running total score */
    int money;
    int rounds;
} Session;

typedef struct { const char *name; int level; const char *desc; } JokerInfo;

static const JokerInfo JOKER_TABLE[JK_COUNT] = {
    /*  0 */ {"(empty)",          LEVEL_NONE,    ""},
    /*  1 */ {"Greedy Joker",     LEVEL_CARD,    "+3 Mult for each scored Diamond"},
    /*  2 */ {"Lusty Joker",      LEVEL_CARD,    "+3 Mult for each scored Heart"},
    /*  3 */ {"Wrathful Joker",   LEVEL_CARD,    "+3 Mult for each scored Spade"},
    /*  4 */ {"Gluttonous Joker", LEVEL_CARD,    "+3 Mult for each scored Club"},
    /*  5 */ {"Scary Face",       LEVEL_CARD,    "+30 Chips for each scored face card (J, Q, K)"},
    /*  6 */ {"Even Steven",      LEVEL_CARD,    "+4 Mult for each scored even rank (2, 4, 6, 8, 10)"},
    /*  7 */ {"Odd Todd",         LEVEL_CARD,    "+31 Chips for each scored odd rank (A, 3, 5, 7, 9)"},
    /*  8 */ {"Walkie Talkie",    LEVEL_CARD,    "+10 Chips and +4 Mult for each scored 10 or 4"},
    /*  9 */ {"Fibonacci",        LEVEL_CARD,    "+8 Mult for each scored Ace, 2, 3, 5 or 8"},
    /* 10 */ {"Scholar",          LEVEL_CARD,    "+20 Chips and +4 Mult for each scored Ace"},
    /* 11 */ {"Photograph",       LEVEL_CARD,    "x2 Mult on the first scored face card"},
    /* 12 */ {"Joker",            LEVEL_HAND,    "+4 Mult (always triggers)"},
    /* 13 */ {"Jolly Joker",      LEVEL_HAND,    "+8 Mult if the hand contains a Pair"},
    /* 14 */ {"Zany Joker",       LEVEL_HAND,    "+12 Mult if the hand contains a Three of a Kind"},
    /* 15 */ {"Mad Joker",        LEVEL_HAND,    "+10 Mult if the hand contains a Two Pair"},
    /* 16 */ {"Crazy Joker",      LEVEL_HAND,    "+12 Mult if the hand contains a Straight"},
    /* 17 */ {"Droll Joker",      LEVEL_HAND,    "+10 Mult if the hand contains a Flush"},
    /* 18 */ {"Sly Joker",        LEVEL_HAND,    "+50 Chips if the hand contains a Pair"},
    /* 19 */ {"Wily Joker",       LEVEL_HAND,    "+100 Chips if the hand contains a Three of a Kind"},
    /* 20 */ {"Clever Joker",     LEVEL_HAND,    "+80 Chips if the hand contains a Two Pair"},
    /* 21 */ {"Devious Joker",    LEVEL_HAND,    "+100 Chips if the hand contains a Straight"},
    /* 22 */ {"Crafty Joker",     LEVEL_HAND,    "+80 Chips if the hand contains a Flush"},
    /* 23 */ {"The Duo",          LEVEL_HAND,    "x2 Mult if the hand contains a Pair"},
    /* 24 */ {"The Trio",         LEVEL_HAND,    "x3 Mult if the hand contains a Three of a Kind"},
    /* 25 */ {"The Family",       LEVEL_HAND,    "x4 Mult if the hand contains a Four of a Kind"},
    /* 26 */ {"The Order",        LEVEL_HAND,    "x3 Mult if the hand contains a Straight"},
    /* 27 */ {"The Tribe",        LEVEL_HAND,    "x2 Mult if the hand contains a Flush"},
    /* 28 */ {"Half Joker",       LEVEL_HAND,    "+20 Mult if the hand has 3 or fewer cards"},
    /* 29 */ {"Abstract Joker",   LEVEL_HAND,    "+3 Mult for each Joker you hold (counts itself)"},
    /* 30 */ {"Blueprint",        LEVEL_SPECIAL, "Copies the Joker immediately to its right"}
};

static const char *HAND_NAMES[10] = {
    "None", "Straight Flush", "Four of a Kind", "Full House", "Flush", "Straight",
    "Three of a Kind", "Two Pair", "Pair", "High Card"
};

/* Indexed by poker hand (Table 1 of the spec). */
static const int BASE_CHIPS[10] = {0, 100, 60, 40, 35, 30, 30, 20, 10, 5};
static const int BASE_MULT[10]  = {0,   8,  7,  4,  4,  4,  3,  2,  2, 1};

static const char *SPEED_NAMES[4] = {"Off", "Fast", "Normal", "Slow"};
static const int   SPEED_MS[4]    = {0, 120, 380, 800};
static const char *SORT_NAMES[3]  = {"Rank", "Suit", "Manual"};

/* ------------------------------------------------------------------ */
/*                         SCORING ENGINE                             */
/*   Pure logic: no printing, no input. Everything here is unit-tested. */
/* ------------------------------------------------------------------ */

/*
    This function builds an Effect from its three parts.
    @param (int) chips: Chips to add
    @param (int) mult: Mult to add
    @param (int) x: factor to multiply the Mult by (1 = no change)
    @return (Effect) the Effect.
*/
static Effect makeEffect(int chips, int mult, int x)
{
    Effect fx;

    fx.addChips = chips;
    fx.addMult = mult;
    fx.xMult = x;

    return fx;
}

/*
    This function tells whether an Effect changes the score at all.
    @param (Effect) fx: the Effect to check
    @return (int) 1 if it changes Chips or Mult, 0 otherwise.
*/
static int isActive(Effect fx)
{
    return fx.addChips != 0 || fx.addMult != 0 || fx.xMult != 1;
}

/*
    This function applies an Effect: add Chips, add Mult, then multiply Mult.
    @param (Effect) fx: the Effect to apply
    @param (int *) chips: pointer to the current Chips
    @param (int *) mult: pointer to the current Mult
*/
static void applyEffect(Effect fx, int *chips, int *mult)
{
    *chips += fx.addChips;
    *mult += fx.addMult;
    *mult *= fx.xMult;
}

/*
    This function returns the Chips a scored card adds: 2 to 10 are worth their
    rank, J/Q/K are worth 10, Ace is worth 11.
    @param (int) rank: card rank (2 to 14, 14 = Ace)
    @return (int) the chip value of the card.
*/
static int getCardChips(int rank)
{
    int chips;

    if (rank == 14)
        chips = 11;
    else if (rank >= 11)
        chips = 10;
    else
        chips = rank;

    return chips;
}

/*
    This function tells whether a rank is a face card.
    @param (int) rank: card rank
    @return (int) 1 for Jack, Queen or King, 0 otherwise.
*/
static int isFaceRank(int rank)
{
    return rank >= 11 && rank <= 13;
}

/*
    This function finds which Joker really triggers at a slot. A Blueprint
    copies the nearest non-Blueprint Joker to its right; if there is none, it
    does nothing.
    @param (const int *) jokers: the Joker ids from left to right
    @param (int) numJokers: how many Jokers are held
    @param (int) pos: the slot to resolve (0-based)
    @return (int) the Joker id that triggers, or JK_NONE.
*/
static int resolveJoker(const int *jokers, int numJokers, int pos)
{
    int right;
    int result;

    result = jokers[pos];

    if (jokers[pos] == JK_BLUEPRINT)
    {
        right = pos + 1;
        while (right < numJokers && jokers[right] == JK_BLUEPRINT)
            right++;

        if (right < numJokers)
            result = jokers[right];
        else
            result = JK_NONE;
    }

    return result;
}

/*
    This function returns what a card-level Joker does for one scored card.
    @param (int) joker: the Joker id (a Blueprint must be resolved first)
    @param (Card) card: the scored card
    @param (int) isFirstFace: 1 if this is the first scored face card
    @return (Effect) the effect (no change if the Joker does not trigger).
*/
static Effect getCardEffect(int joker, Card card, int isFirstFace)
{
    Effect fx;
    int r;

    fx = makeEffect(0, 0, 1);
    r = card.rank;

    switch (joker)
    {
        case JK_GREEDY:
            if (card.suit == DIAMONDS) fx.addMult = 3;
            break;
        case JK_LUSTY:
            if (card.suit == HEARTS) fx.addMult = 3;
            break;
        case JK_WRATHFUL:
            if (card.suit == SPADES) fx.addMult = 3;
            break;
        case JK_GLUTTONOUS:
            if (card.suit == CLUBS) fx.addMult = 3;
            break;
        case JK_SCARY_FACE:
            if (isFaceRank(r)) fx.addChips = 30;
            break;
        case JK_EVEN_STEVEN:
            if (r <= 10 && r % 2 == 0) fx.addMult = 4;
            break;
        case JK_ODD_TODD:
            if (r == 14 || (r >= 3 && r <= 9 && r % 2 == 1)) fx.addChips = 31;
            break;
        case JK_WALKIE_TALKIE:
            if (r == 10 || r == 4)
            {
                fx.addChips = 10;
                fx.addMult = 4;
            }
            break;
        case JK_FIBONACCI:
            if (r == 14 || r == 2 || r == 3 || r == 5 || r == 8) fx.addMult = 8;
            break;
        case JK_SCHOLAR:
            if (r == 14)
            {
                fx.addChips = 20;
                fx.addMult = 4;
            }
            break;
        case JK_PHOTOGRAPH:
            if (isFirstFace) fx.xMult = 2;
            break;
        default:
            break;
    }

    return fx;
}

/*
    This function returns what a hand-level Joker does for the whole hand.
    @param (int) joker: the Joker id (a Blueprint must be resolved first)
    @param (const HandInfo *) info: what the played hand contains
    @param (int) numCards: how many cards were played
    @param (int) numJokers: how many Jokers are held
    @return (Effect) the effect (no change if the Joker does not trigger).
*/
static Effect getHandEffect(int joker, const HandInfo *info, int numCards,
                            int numJokers)
{
    Effect fx;

    fx = makeEffect(0, 0, 1);

    switch (joker)
    {
        case JK_JOKER:
            fx.addMult = 4;
            break;
        case JK_JOLLY:
            if (info->containsPair) fx.addMult = 8;
            break;
        case JK_ZANY:
            if (info->containsThree) fx.addMult = 12;
            break;
        case JK_MAD:
            if (info->containsTwoPair) fx.addMult = 10;
            break;
        case JK_CRAZY:
            if (info->containsStraight) fx.addMult = 12;
            break;
        case JK_DROLL:
            if (info->containsFlush) fx.addMult = 10;
            break;
        case JK_SLY:
            if (info->containsPair) fx.addChips = 50;
            break;
        case JK_WILY:
            if (info->containsThree) fx.addChips = 100;
            break;
        case JK_CLEVER:
            if (info->containsTwoPair) fx.addChips = 80;
            break;
        case JK_DEVIOUS:
            if (info->containsStraight) fx.addChips = 100;
            break;
        case JK_CRAFTY:
            if (info->containsFlush) fx.addChips = 80;
            break;
        case JK_DUO:
            if (info->containsPair) fx.xMult = 2;
            break;
        case JK_TRIO:
            if (info->containsThree) fx.xMult = 3;
            break;
        case JK_FAMILY:
            if (info->containsFour) fx.xMult = 4;
            break;
        case JK_ORDER:
            if (info->containsStraight) fx.xMult = 3;
            break;
        case JK_TRIBE:
            if (info->containsFlush) fx.xMult = 2;
            break;
        case JK_HALF:
            if (numCards <= 3) fx.addMult = 20;
            break;
        case JK_ABSTRACT:
            fx.addMult = 3 * numJokers;
            break;
        default:
            break;
    }

    return fx;
}

/*
    This function works out which poker hand 1 to 5 played cards make, what the
    hand contains, and which cards score.
    @param (const Card *) cards: the played cards, left to right
    @param (int) n: how many cards were played (1 to 5)
    @param (int) scoreAll: 1 = every played card scores (course spec),
                           0 = only the cards that form the hand score (Balatro)
    @param (HandInfo *) info: where the result is stored
*/
static void analyzeHand(const Card *cards, int n, int scoreAll, HandInfo *info)
{
    int count[15] = {0};
    int i, maxCount, pairRanks, flush, straight, distinct, lo, hi, highIdx;
    int hasAce, aceLow;

    maxCount = 0;
    pairRanks = 0;
    distinct = 0;
    lo = 99;
    hi = 0;
    hasAce = 0;

    for (i = 0; i < n; i++)
        count[cards[i].rank]++;

    for (i = 2; i <= 14; i++)
    {
        if (count[i] > maxCount) maxCount = count[i];
        if (count[i] >= 2) pairRanks++;
        if (count[i] >= 1)
        {
            distinct++;
            if (i < lo) lo = i;
            if (i > hi) hi = i;
        }
    }

    flush = (n == 5);
    for (i = 1; i < n; i++)
        if (cards[i].suit != cards[0].suit)
            flush = 0;

    hasAce = count[14] > 0;
    aceLow = hasAce && count[2] && count[3] && count[4] && count[5];
    straight = (n == 5 && distinct == 5 && (hi - lo == 4 || aceLow));

    if (straight && flush)          info->hand = STRAIGHT_FLUSH;
    else if (maxCount >= 4)         info->hand = FOUR_OF_A_KIND;
    else if (maxCount == 3 && pairRanks >= 2) info->hand = FULL_HOUSE;
    else if (flush)                 info->hand = FLUSH;
    else if (straight)              info->hand = STRAIGHT;
    else if (maxCount == 3)         info->hand = THREE_OF_A_KIND;
    else if (pairRanks >= 2)        info->hand = TWO_PAIR;
    else if (pairRanks == 1)        info->hand = PAIR;
    else                            info->hand = HIGH_CARD;

    info->containsPair = pairRanks >= 1;
    info->containsTwoPair = pairRanks >= 2;
    info->containsThree = maxCount >= 3;
    info->containsFour = maxCount >= 4;
    info->containsStraight = (info->hand == STRAIGHT || info->hand == STRAIGHT_FLUSH);
    info->containsFlush = (info->hand == FLUSH || info->hand == STRAIGHT_FLUSH);

    /* Which cards score */
    highIdx = 0;
    for (i = 0; i < n; i++)
        if (cards[i].rank > cards[highIdx].rank)
            highIdx = i;

    for (i = 0; i < MAX_PLAY; i++)
        info->scoring[i] = 0;

    for (i = 0; i < n; i++)
    {
        if (scoreAll)
            info->scoring[i] = 1;
        else if (info->hand == HIGH_CARD)
            info->scoring[i] = (i == highIdx);
        else if (info->hand == PAIR || info->hand == TWO_PAIR)
            info->scoring[i] = (count[cards[i].rank] >= 2);
        else if (info->hand == THREE_OF_A_KIND)
            info->scoring[i] = (count[cards[i].rank] >= 3);
        else if (info->hand == FOUR_OF_A_KIND)
            info->scoring[i] = (count[cards[i].rank] >= 4);
        else
            info->scoring[i] = 1;   /* Straight, Flush, Full House, Straight Flush */
    }
}

/*
    This function records one step of the computation for the animation.
    @param (Trace *) trace: the trace to add to (does nothing if NULL)
    @param (int) kind: STEP_BASE, STEP_CARD, STEP_CARD_JOKER or STEP_HAND_JOKER
    @param (int) cardIdx: the played card involved, or -1
    @param (int) jokerPos: the Joker slot involved, or -1
    @param (int) jokerId: the Joker whose effect was applied
    @param (int) viaBlueprint: 1 if a Blueprint copied that Joker
    @param (Effect) fx: the effect applied
    @param (int) chips: running Chips after the step
    @param (int) mult: running Mult after the step
*/
static void addStep(Trace *trace, int kind, int cardIdx, int jokerPos, int jokerId,
                    int viaBlueprint, Effect fx, int chips, int mult)
{
    Step *s;

    if (trace != NULL && trace->count < MAX_STEPS)
    {
        s = &trace->steps[trace->count];
        s->kind = kind;
        s->cardIdx = cardIdx;
        s->jokerPos = jokerPos;
        s->jokerId = jokerId;
        s->viaBlueprint = viaBlueprint;
        s->fx = fx;
        s->chips = chips;
        s->mult = mult;
        trace->count++;
    }
}

/*
    This function computes the full score of a played hand following the course
    spec: base values, each scored card left to right (card-level Jokers right
    after each card), then hand-level Jokers, then Score = Chips x Mult.
    @param (const Card *) cards: the played cards, left to right
    @param (int) n: how many cards were played (1 to 5)
    @param (const int *) jokers: the held Jokers, left to right
    @param (int) numJokers: how many Jokers are held
    @param (int) scoreAll: 1 = every played card scores, 0 = only hand cards
    @param (ScoreResult *) res: where the result is stored
    @param (Trace *) trace: optional step-by-step record (NULL to skip)
*/
static void calculateScore(const Card *cards, int n, const int *jokers,
                           int numJokers, int scoreAll, ScoreResult *res,
                           Trace *trace)
{
    int i, p, eff, chips, mult, firstFace;
    Effect fx;

    analyzeHand(cards, n, scoreAll, &res->info);
    res->baseChips = BASE_CHIPS[res->info.hand];
    res->baseMult = BASE_MULT[res->info.hand];
    chips = res->baseChips;
    mult = res->baseMult;

    if (trace != NULL)
        trace->count = 0;
    addStep(trace, STEP_BASE, -1, -1, JK_NONE, 0, makeEffect(0, 0, 1), chips, mult);

    firstFace = -1;
    for (i = 0; i < n; i++)
        if (firstFace < 0 && res->info.scoring[i] && isFaceRank(cards[i].rank))
            firstFace = i;

    for (i = 0; i < n; i++)
    {
        if (res->info.scoring[i])
        {
            chips += getCardChips(cards[i].rank);
            addStep(trace, STEP_CARD, i, -1, JK_NONE, 0,
                    makeEffect(getCardChips(cards[i].rank), 0, 1), chips, mult);

            for (p = 0; p < numJokers; p++)
            {
                eff = resolveJoker(jokers, numJokers, p);
                fx = getCardEffect(eff, cards[i], i == firstFace);
                if (isActive(fx))
                {
                    applyEffect(fx, &chips, &mult);
                    addStep(trace, STEP_CARD_JOKER, i, p, eff,
                            jokers[p] == JK_BLUEPRINT, fx, chips, mult);
                }
            }
        }
    }

    for (p = 0; p < numJokers; p++)
    {
        eff = resolveJoker(jokers, numJokers, p);
        fx = getHandEffect(eff, &res->info, n, numJokers);
        if (isActive(fx))
        {
            applyEffect(fx, &chips, &mult);
            addStep(trace, STEP_HAND_JOKER, -1, p, eff,
                    jokers[p] == JK_BLUEPRINT, fx, chips, mult);
        }
    }

    res->chips = chips;
    res->mult = mult;
    res->score = chips * mult;
}

/*
    This function adds a score to a running total without overflowing.
    @param (int) total: the current total
    @param (int) score: the score to add
    @return (int) the new total, capped at MAX_TOTAL.
*/
static int addToTotal(int total, int score)
{
    int result;

    if (total > MAX_TOTAL - score)
        result = MAX_TOTAL;
    else
        result = total + score;

    return result;
}

/*
    This function computes the interest paid at the end of a blind:
    $1 for every $5 held, up to $5.
    @param (int) money: the money held
    @return (int) the interest.
*/
static int getInterest(int money)
{
    int interest;

    interest = money / 5;
    if (interest > 5)
        interest = 5;
    if (interest < 0)
        interest = 0;

    return interest;
}

/* ------------------------------------------------------------------ */
/*                       CARDS, HAND AND DECK                         */
/* ------------------------------------------------------------------ */

/*
    This function builds a Card.
    @param (int) rank: card rank (2 to 14)
    @param (int) suit: card suit (SPADES to CLUBS)
    @return (Card) the card.
*/
static Card makeCard(int rank, int suit)
{
    Card c;

    c.rank = rank;
    c.suit = suit;

    return c;
}

/*
    This function tells whether card a should come before card b when sorting.
    @param (Card) a: first card
    @param (Card) b: second card
    @param (int) mode: 0 = by rank (high to low), 1 = by suit then rank
    @return (int) 1 if a comes first, 0 otherwise.
*/
static int cardComesFirst(Card a, Card b, int mode)
{
    int first;

    if (mode == 1 && a.suit != b.suit)
        first = a.suit < b.suit;
    else if (a.rank != b.rank)
        first = a.rank > b.rank;
    else
        first = a.suit < b.suit;

    return first;
}

/*
    This function sorts the hand. Manual mode (2) leaves the order alone.
    @param (Card *) hand: the cards to sort
    @param (int) n: how many cards
    @param (int) mode: 0 rank, 1 suit, 2 manual
*/
static void sortHand(Card *hand, int n, int mode)
{
    int i, j;
    Card key;

    if (mode != 2)
    {
        for (i = 1; i < n; i++)
        {
            key = hand[i];
            j = i - 1;
            while (j >= 0 && cardComesFirst(key, hand[j], mode))
            {
                hand[j + 1] = hand[j];
                j--;
            }
            hand[j + 1] = key;
        }
    }
}

/*
    This function counts the played or discarded cards that are not back in the
    deck yet.
    @param (const Session *) s: the session
    @return (int) how many cards are marked used.
*/
static int countUsed(const Session *s)
{
    int suit, rank, total;

    total = 0;
    for (suit = 1; suit <= 4; suit++)
        for (rank = 2; rank <= 14; rank++)
            total += s->used[suit][rank];

    return total;
}

/*
    This function tells how many cards are left in the deck.
    @param (const Session *) s: the session
    @return (int) 52 minus the hand and the used cards.
*/
static int deckLeft(const Session *s)
{
    return 52 - s->handCount - countUsed(s);
}

/* ------------------------------------------------------------------ */
/*                            BEST PLAY                               */
/*   Tries every selection with the scoring engine above. It reads the */
/*   session but never changes it, and has no input or output.        */
/* ------------------------------------------------------------------ */

typedef struct {
    int found;                  /* 0 if the hand is empty */
    int picks[HAND_SIZE];       /* 1 for each hand position to select */
    Card cards[MAX_PLAY];
    int n;
    ScoreResult res;
    Trace trace;
    int nextHand[2];            /* the best other poker hands, or 0 */
    int nextScore[2];
} BestPlay;

/*
    This function finds the selection of 1 to 5 cards that scores the most right
    now. When two selections tie, the one that uses fewer cards wins. Cards are
    scored in hand order, exactly as they would be played.
    @param (const Session *) s: the session
    @param (int) scoreAll: the scoring rule, as in calculateScore()
    @param (BestPlay *) best: where the result is stored
*/
static void findBestPlay(const Session *s, int scoreAll, BestPlay *best)
{
    Card cards[MAX_PLAY];
    ScoreResult res;
    int byHand[10] = {0};
    int mask, bestMask, i, k, n;

    memset(best, 0, sizeof(*best));
    bestMask = 0;

    for (mask = 1; mask < (1 << s->handCount); mask++)
    {
        n = 0;
        for (i = 0; i < s->handCount; i++)
            if (mask & (1 << i))
            {
                if (n < MAX_PLAY)
                    cards[n] = s->hand[i];
                n++;
            }

        if (n <= MAX_PLAY)
        {
            calculateScore(cards, n, s->jokers, s->numJokers, scoreAll, &res, NULL);
            if (res.score > byHand[res.info.hand])
                byHand[res.info.hand] = res.score;
            if (bestMask == 0 || res.score > best->res.score ||
                (res.score == best->res.score && n < best->n))
            {
                bestMask = mask;
                best->n = n;
                best->res = res;
            }
        }
    }

    if (bestMask != 0)
    {
        best->found = 1;
        n = 0;
        for (i = 0; i < s->handCount; i++)
            if (bestMask & (1 << i))
            {
                best->picks[i] = 1;
                best->cards[n++] = s->hand[i];
            }
        calculateScore(best->cards, best->n, s->jokers, s->numJokers, scoreAll,
                       &best->res, &best->trace);

        byHand[best->res.info.hand] = 0;
        for (k = 0; k < 2; k++)
        {
            for (i = STRAIGHT_FLUSH; i <= HIGH_CARD; i++)
                if (byHand[i] > best->nextScore[k])
                {
                    best->nextScore[k] = byHand[i];
                    best->nextHand[k] = i;
                }
            byHand[best->nextHand[k]] = 0;
        }
    }
}

/* ------------------------------------------------------------------ */
/*                       TERMINAL AND KEYBOARD                        */
/* ------------------------------------------------------------------ */

#ifndef _WIN32
static struct termios gSavedTerm;
static int gRawOn = 0;
#endif

/*
    This function puts the terminal back the way it was: normal key handling,
    default color and a visible cursor. It runs automatically when the program
    ends, so the player's terminal is never left in a broken state.
*/
static void restoreTerminal(void)
{
#ifndef _WIN32
    if (gRawOn)
    {
        tcsetattr(STDIN_FILENO, TCSANOW, &gSavedTerm);
        gRawOn = 0;
    }
#endif
    uiShutdown();
    iSetColor(I_COLOR_WHITE);
    iShowCursor();
    fflush(stdout);
}

/*
    This function runs when the player presses Ctrl+C. It restores the terminal
    and then ends the program.
    @param (int) sig: the signal number (unused)
*/
static void onInterrupt(int sig)
{
#ifdef _WIN32
    (void)sig;
    restoreTerminal();
    exit(130);
#else
    const char *reset = uiResetSequence();
    ssize_t ignored;

    (void)sig;
    if (gRawOn)
        tcsetattr(STDIN_FILENO, TCSANOW, &gSavedTerm);
    ignored = write(STDOUT_FILENO, reset, strlen(reset));
    (void)ignored;
    _exit(130);
#endif
}

/*
    This function prepares the terminal: it reads single key presses without
    waiting for Enter, and sets up the clean-up for when the program ends.
*/
static void initTerminal(void)
{
#ifndef _WIN32
    struct termios raw;

    if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &gSavedTerm) == 0)
    {
        raw = gSavedTerm;
        raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        gRawOn = 1;
    }
#endif
    uiInit();
    atexit(restoreTerminal);
    signal(SIGINT, onInterrupt);
    signal(SIGTERM, onInterrupt);
}

#ifndef _WIN32
/*
    This function reads one byte from the keyboard.
    @param (int) timeoutMs: how long to wait in milliseconds (-1 = forever)
    @return (int) the byte (0 to 255), -1 on timeout, or -2 if input has ended.
*/
static int readByte(int timeoutMs)
{
    fd_set set;
    struct timeval tv;
    unsigned char ch;
    ssize_t r;
    int result;

    result = -1;
    r = 1;

    if (timeoutMs >= 0)
    {
        FD_ZERO(&set);
        FD_SET(STDIN_FILENO, &set);
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        r = select(STDIN_FILENO + 1, &set, NULL, NULL, &tv);
    }

    if (r > 0)
    {
        r = read(STDIN_FILENO, &ch, 1);
        if (r == 1)
            result = ch;
        else if (r == 0 || errno != EINTR)
            result = -2;
    }

    return result;
}
#endif

/*
    This function checks whether a key press is waiting, without waiting for one.
    @return (int) 1 if a key is waiting, 0 otherwise.
*/
static int keyWaiting(void)
{
#ifdef _WIN32
    return _kbhit() != 0;
#else
    fd_set set;
    struct timeval tv;

    FD_ZERO(&set);
    FD_SET(STDIN_FILENO, &set);
    tv.tv_sec = 0;
    tv.tv_usec = 0;

    return select(STDIN_FILENO + 1, &set, NULL, NULL, &tv) > 0;
#endif
}

/*
    This function waits for one key press and translates it. Arrow keys become
    KB_UP, KB_DOWN, KB_LEFT and KB_RIGHT; letters come back in UPPERCASE. If the
    input ends (for example, piped input runs out), the program ends cleanly.
    @return (int) the key, or KB_RESIZE if the window changed size meanwhile.
*/
static int readKey(void)
{
    int c, c2, c3, key;

    fflush(stdout);
    key = KB_NONE;

#ifdef _WIN32
    c = _getch();
    if (c == 0 || c == 224)
    {
        c2 = _getch();
        if (c2 == 72) key = KB_UP;
        else if (c2 == 80) key = KB_DOWN;
        else if (c2 == 75) key = KB_LEFT;
        else if (c2 == 77) key = KB_RIGHT;
    }
    else if (c == 13) key = KB_ENTER;
    else if (c == 27) key = KB_ESC;
    else if (c == 8) key = KB_BACKSPACE;
    else if (c == 9) key = KB_TAB;
    else if (c >= 'a' && c <= 'z') key = c - 'a' + 'A';
    else if (c >= 32 && c < 127) key = c;
    (void)c3;
#else
    c = readByte(200);
    while (c == -1 && !uiResized())
        c = readByte(200);

    if (c == -2)
        exit(0);

    if (c == -1)
        key = KB_RESIZE;
    else if (c == 27)
    {
        c2 = readByte(40);
        if (c2 == '[' || c2 == 'O')
        {
            c3 = readByte(40);
            while ((c3 >= '0' && c3 <= '9') || c3 == ';')
                c3 = readByte(40);

            if (c3 == 'A') key = KB_UP;
            else if (c3 == 'B') key = KB_DOWN;
            else if (c3 == 'C') key = KB_RIGHT;
            else if (c3 == 'D') key = KB_LEFT;
        }
        else
            key = KB_ESC;
    }
    else if (c == '\n' || c == '\r') key = KB_ENTER;
    else if (c == 127 || c == 8) key = KB_BACKSPACE;
    else if (c == 9) key = KB_TAB;
    else if (c >= 'a' && c <= 'z') key = c - 'a' + 'A';
    else if (c >= 32 && c < 127) key = c;
#endif

    return key;
}

/*
    This function pauses the program for a number of milliseconds.
    @param (int) ms: how long to wait
*/
static void sleepMs(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;

    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

/*
    This function waits for a delay, but ends early if the player presses a key.
    @param (int) ms: how long to wait
    @return (int) 1 if the player pressed a key to skip, 0 otherwise.
*/
static int waitOrSkip(int ms)
{
    int waited, skipped;

    waited = 0;
    skipped = 0;

    while (waited < ms && !skipped)
    {
        if (keyWaiting())
        {
            readKey();
            skipped = 1;
        }
        else
        {
            sleepMs(20);
            waited += 20;
        }
    }

    return skipped;
}

/* ------------------------------------------------------------------ */
/*                     SHARED PIECES OF THE SCREENS                   */
/*   Built on ui.c. The left column shows the run and the calculator, */
/*   the right column the cards, and the bottom rows the controls.    */
/* ------------------------------------------------------------------ */

#define SIDE_X   1      /* left column */
#define SIDE_W   22
#define MAIN_X   24     /* right column */
#define MAIN_W   55
#define KEYS_Y   28     /* controls */
#define GRID_X   10     /* the 52-card grid */

static Settings gSettings;

/*
    This function returns the text for a rank.
    @param (int) rank: card rank (2 to 14)
    @return (const char *) "2" to "10", "J", "Q", "K" or "A".
*/
static const char *rankText(int rank)
{
    static const char *names[15] = {"?", "?", "2", "3", "4", "5", "6", "7", "8",
                                    "9", "10", "J", "Q", "K", "A"};

    return names[rank];
}

/*
    This function returns the text for a suit.
    @param (int) suit: SPADES to CLUBS
    @param (int) unicode: 1 for symbols, 0 for letters (S H D C)
    @return (const char *) the suit text.
*/
static const char *suitText(int suit, int unicode)
{
    static const char *symbols[5] = {"?", "\xE2\x99\xA0", "\xE2\x99\xA5",
                                     "\xE2\x99\xA6", "\xE2\x99\xA3"};
    static const char *letters[5] = {"?", "S", "H", "D", "C"};

    return unicode ? symbols[suit] : letters[suit];
}

/*
    This function writes a card such as "K" + suit as text, for messages.
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
    @param (Card) c: the card
    @param (int) unicode: 1 for symbols, 0 for letters
*/
static void cardToText(char *buf, size_t size, Card c, int unicode)
{
    snprintf(buf, size, "%s%s", rankText(c.rank), suitText(c.suit, unicode));
}

/*
    This function gives the name of a Joker, or "(empty)".
    @param (int) id: a JK_ value
    @return (const char *) the name.
*/
static const char *jokerName(int id)
{
    return JOKER_TABLE[id].name;
}

/*
    This function draws the keycap hints at the bottom of the screen.
    @param (const char *) first: the upper row, in the format of uiKeys()
    @param (const char *) second: the lower row ("" for none)
*/
static void drawControls(const char *first, const char *second)
{
    int i;

    for (i = 0; i < UI_W; i++)
        uiText(i, KEYS_Y - 1, UI_PANEL_LO, UI_KEEP, "▄");
    uiFill(0, KEYS_Y, UI_W, 2, UI_PANEL_LO);
    uiKeys(2, KEYS_Y, 2, first);
    if (second[0] != '\0')
        uiKeys(2, KEYS_Y + 1, 2, second);
}

/*
    This function draws a one-line message in a colored strip. An empty message
    draws nothing.
    @param (int) x, y, w: position and width
    @param (const char *) text: the message
*/
static void drawNotice(int x, int y, int w, const char *text)
{
    if (text[0] != '\0')
    {
        uiFill(x, y, w, 1, UI_MULT);
        uiTextIn(x, y, w, 0, UI_WHITE, UI_KEEP, text);
    }
}

/*
    This function draws a menu button with a darker lower edge.
    @param (int) x, y, w: position and width
    @param (int) active: 1 if it is highlighted
    @param (const char *) text: the label
*/
static void drawButton(int x, int y, int w, int active, const char *text)
{
    int i, bg;

    bg = active ? UI_GOLD : UI_PANEL_HI;
    uiFill(x, y, w, 1, bg);
    uiBold(x + 1, y, UI_MULT, UI_KEEP, active ? ">" : " ");
    uiTextIn(x + 3, y, w - 4, -1, active ? UI_INK : UI_WHITE, UI_KEEP, text);
    for (i = 0; i < w; i++)
        uiText(x + i, y + 1, uiMix(bg, 0x000000, 45), UI_KEEP, "▀");
}

/*
    This function returns the color that stands for a Joker's level.
    @param (int) id: a JK_ value
    @return (int) blue for card-level, red for hand-level, purple for special.
*/
static int jokerColor(int id)
{
    int color;

    color = UI_PANEL_HI;
    if (JOKER_TABLE[id].level == LEVEL_CARD)
        color = UI_CHIPS;
    else if (JOKER_TABLE[id].level == LEVEL_HAND)
        color = UI_MULT;
    else if (JOKER_TABLE[id].level == LEVEL_SPECIAL)
        color = UI_PURPLE;

    return color;
}

/*
    This function writes a Joker's effect in at most 10 characters, for its
    tile. It is a label only: the real values are in the scoring engine.
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
    @param (int) id: a JK_ value
*/
static void jokerTag(char *buf, size_t size, int id)
{
    static const char *tags[JK_COUNT] = {
        "", "", "", "", "",
        "+30 Chips", "+4 Mult", "+31 Chips", "+10c +4m", "+8 Mult", "+20c +4m",
        "x2 Mult", "+4 Mult", "+8 Mult", "+12 Mult", "+10 Mult", "+12 Mult",
        "+10 Mult", "+50 Chips", "+100 Chips", "+80 Chips", "+100 Chips",
        "+80 Chips", "x2 Mult", "x3 Mult", "x4 Mult", "x3 Mult", "x2 Mult",
        "+20 Mult", "+3m each", "copies >"
    };
    static const int suits[5] = {0, DIAMONDS, HEARTS, SPADES, CLUBS};

    if (id >= JK_GREEDY && id <= JK_GLUTTONOUS)
        snprintf(buf, size, "+3 Mult %s", suitText(suits[id], gSettings.unicode));
    else
        snprintf(buf, size, "%s", tags[id]);
}

/*
    This function draws one Joker as a colored tile, 10 columns by 3 rows.
    @param (int) x, y: top-left corner
    @param (int) id: a JK_ value (JK_NONE draws an empty slot)
    @param (int) active: 1 if this slot is being chosen
*/
static void drawJokerTile(int x, int y, int id, int active)
{
    char first[24];
    char tag[24];
    const char *rest;
    int bg, len;

    bg = jokerColor(id);
    uiShadow(x, y, 10, 3);
    uiFill(x, y, 10, 3, bg);

    if (id == JK_NONE)
        uiTextIn(x, y + 1, 10, 0, active ? UI_GOLD : UI_MUTED, UI_KEEP, active ? "choosing" : "empty");
    else
    {
        rest = strchr(jokerName(id), ' ');
        len = rest != NULL ? (int)(rest - jokerName(id)) : (int)strlen(jokerName(id));
        snprintf(first, sizeof(first), "%.*s", len, jokerName(id));
        uiTextIn(x, y, 10, 0, UI_WHITE, UI_KEEP, first);
        if (rest != NULL)
            uiTextIn(x, y + 1, 10, 0, UI_WHITE, UI_KEEP, rest + 1);
        jokerTag(tag, sizeof(tag), id);
        uiFill(x, y + 2, 10, 1, uiMix(bg, 0x000000, 45));
        uiTextIn(x, y + 2, 10, 0, UI_GOLD, UI_KEEP, tag);
    }
    if (active)
    {
        uiBold(x, y + 1, UI_GOLD, UI_KEEP, ">");
        uiBold(x + 9, y + 1, UI_GOLD, UI_KEEP, "<");
    }
}

/*
    This function draws the row of held Jokers with a heading.
    @param (const Session *) s: the session
    @param (int) x, y: top-left corner (4 rows are used)
    @param (int) active: the slot being chosen, or -1
*/
static void drawJokerRow(const Session *s, int x, int y, int active)
{
    char line[40];
    int i;

    snprintf(line, sizeof(line), "Jokers (%d/%d)", s->numJokers, MAX_JOKERS);
    uiBold(x, y, UI_WHITE, UI_KEEP, line);
    for (i = 0; i < s->numJokers; i++)
        drawJokerTile(x + 11 * i, y + 1, s->jokers[i], i == active);
}

/*
    This function draws the panel with the total, money and deck.
    @param (const Session *) s: the session
*/
static void drawRunPanel(const Session *s)
{
    char line[60];

    uiPanel(SIDE_X, 3, SIDE_W, 7, UI_EDGE, "RUN");
    snprintf(line, sizeof(line), "Total: %d", s->total);
    uiBold(SIDE_X + 1, 4, UI_GOLD, UI_KEEP, line);
    snprintf(line, sizeof(line), "Money: $%d", s->money);
    uiBold(SIDE_X + 1, 5, UI_GREEN, UI_KEEP, line);
    snprintf(line, sizeof(line), "Hands played: %d", s->rounds);
    uiText(SIDE_X + 1, 6, UI_WHITE, UI_KEEP, line);
    snprintf(line, sizeof(line), "Deck: %d cards left", deckLeft(s));
    uiText(SIDE_X + 1, 7, UI_WHITE, UI_KEEP, line);
    uiMeter(SIDE_X + 1, 8, SIDE_W - 2, deckLeft(s), 52, 0x1F8A7C, UI_CYAN);
}

/* What the calculator panel shows. The max values are what full bars mean. */
typedef struct {
    const char *hand;
    const char *note;
    int baseChips, baseMult;
    int chips, mult, score;
    int maxChips, maxMult, maxScore;
    const char *barTitle;
} Calculator;

/*
    This function draws the Chips x Mult calculator.
    @param (const Calculator *) c: the values to show
*/
static void drawCalculator(const Calculator *c)
{
    const int x = SIDE_X + 1;
    const int y = 11;
    const int w = SIDE_W - 2;
    char line[60];

    uiPanel(SIDE_X, y, SIDE_W, 15, UI_EDGE, "SCORE");
    uiTextIn(x, y + 1, w, 0, UI_WHITE, UI_KEEP, c->hand);
    uiTextIn(x, y + 2, w, 0, UI_MUTED, UI_KEEP, c->note);

    snprintf(line, sizeof(line), "%d", c->chips);
    uiPill(x, y + 3, 9, UI_CHIPS, UI_WHITE, "CHIPS", line);
    uiTextIn(x + 9, y + 4, 2, 0, UI_GOLD, UI_KEEP, "x");
    snprintf(line, sizeof(line), "%d", c->mult);
    uiPill(x + 11, y + 3, 9, UI_MULT, UI_WHITE, "MULT", line);
    snprintf(line, sizeof(line), "Base %d x %d", c->baseChips, c->baseMult);
    if (c->baseChips > 0)
        uiTextIn(x, y + 6, w, 0, UI_MUTED, UI_KEEP, line);

    snprintf(line, sizeof(line), "= %d", c->score);
    uiPill(x, y + 7, w, UI_GOLD, UI_INK, "SCORE", line);

    uiTextIn(x, y + 10, w, 0, UI_MUTED, UI_KEEP, c->barTitle);
    uiText(x, y + 11, UI_CHIPS_HI, UI_KEEP, "Chips");
    uiMeter(x + 6, y + 11, w - 6, c->chips, c->maxChips, UI_CHIPS, UI_CHIPS_HI);
    uiText(x, y + 12, UI_MULT_HI, UI_KEEP, "Mult");
    uiMeter(x + 6, y + 12, w - 6, c->mult, c->maxMult, UI_MULT, UI_MULT_HI);
    uiText(x, y + 13, UI_GOLD, UI_KEEP, "Score");
    uiMeter(x + 6, y + 13, w - 6, c->score, c->maxScore, UI_GOLD_LO, UI_GOLD);
}

/* ---- Reusable screens ---- */

/*
    This function shows a menu the player picks from with the arrow keys. Number
    keys 1 to 9 jump straight to an item.
    @param (const char *) title: the screen title
    @param (const char *) subtitle: a line shown under the title ("" for none)
    @param (const char **) items: the menu items
    @param (int) count: how many items
    @param (int) start: the item highlighted first
    @return (int) the chosen item (0-based), or -1 if the player pressed Esc.
*/
static int menuLoop(const char *title, const char *subtitle, const char **items,
                    int count, int start)
{
    const int x = 10;
    const int w = 60;
    int sel, key, result, i, h, y;
    char line[160];

    sel = start;
    result = -2;
    h = count * 2 + 6;
    y = 3 + (24 - h) / 2;

    while (result == -2)
    {
        uiBegin(UI_THEME_FELT);
        uiHeader(title);
        uiPanel(x, y, w, h, UI_GOLD, title);
        uiWrap(x + 3, y + 2, w - 6, 2, UI_WHITE, UI_KEEP, subtitle);

        for (i = 0; i < count; i++)
        {
            snprintf(line, sizeof(line), "%d. %s", i + 1, items[i]);
            drawButton(x + 3, y + 5 + 2 * i, w - 6, i == sel, line);
        }

        drawControls("↑↓=Move|Enter=Select|1-9=Quick pick|Esc=Back", "");
        uiEnd();

        key = readKey();
        if (key == KB_UP)
            sel = (sel + count - 1) % count;
        else if (key == KB_DOWN)
            sel = (sel + 1) % count;
        else if (key == KB_ENTER)
            result = sel;
        else if (key == KB_ESC)
            result = -1;
        else if (key >= '1' && key <= '9' && key - '1' < count)
            result = key - '1';
    }

    return result;
}

/*
    This function asks a yes/no question. It starts on "No" so a stray Enter
    never confirms something destructive.
    @param (const char *) title: the screen title
    @param (const char *) question: the question
    @return (int) 1 for Yes, 0 for No or Esc.
*/
static int confirmBox(const char *title, const char *question)
{
    const char *items[2] = {"Yes", "No"};

    return menuLoop(title, question, items, 2, 1) == 0;
}

/*
    This function shows a message and waits for the player to continue.
    @param (const char *) title: the screen title
    @param (const char *) text: the message
*/
static void messageBox(const char *title, const char *text)
{
    const char *items[1] = {"OK"};

    menuLoop(title, text, items, 1, 0);
}

/*
    This function asks the player to type a whole number. Digits are typed,
    Backspace deletes, Enter confirms and Esc cancels. Anything else is ignored.
    @param (const char *) title: the screen title
    @param (const char *) prompt: what to ask for
    @param (int) maxValue: the largest value allowed
    @param (int *) out: where the number is stored
    @return (int) 1 if the player confirmed a number, 0 if cancelled.
*/
static int readNumber(const char *title, const char *prompt, int maxValue, int *out)
{
    int value, len, key, done, confirmed;
    char line[100];

    value = 0;
    len = 0;
    done = 0;
    confirmed = 0;

    while (!done)
    {
        uiBegin(UI_THEME_FELT);
        uiHeader(title);
        uiPanel(10, 9, 60, 11, UI_GOLD, title);
        uiWrap(13, 11, 54, 2, UI_WHITE, UI_KEEP, prompt);
        if (len == 0)
            snprintf(line, sizeof(line), " > _");
        else
            snprintf(line, sizeof(line), " > %d_", value);
        uiFill(13, 14, 54, 3, UI_PANEL_LO);
        uiBold(14, 15, UI_GOLD, UI_KEEP, line);
        snprintf(line, sizeof(line), "(0 to %d)", maxValue);
        uiText(13, 18, UI_MUTED, UI_KEEP, line);
        drawControls("0-9=Type|Backspace=Delete|Enter=Confirm|Esc=Cancel", "");
        uiEnd();

        key = readKey();
        if (key >= '0' && key <= '9')
        {
            if (value == 0)
                len = 0;
            if ((long)value * 10 + (key - '0') <= maxValue)
            {
                value = value * 10 + (key - '0');
                len++;
            }
        }
        else if (key == KB_BACKSPACE && len > 0)
        {
            value /= 10;
            len--;
        }
        else if (key == KB_ENTER && len > 0)
        {
            confirmed = 1;
            done = 1;
        }
        else if (key == KB_ESC)
            done = 1;
    }

    if (confirmed)
        *out = value;

    return confirmed;
}

/* ------------------------------------------------------------------ */
/*                              SCREENS                               */
/* ------------------------------------------------------------------ */

/*
    This function sets the settings to their defaults.
*/
static void initSettings(void)
{
    gSettings.scoreAll = 0;
    gSettings.animSpeed = 2;
    gSettings.unicode = 1;
    gSettings.startSlots = 3;
    gSettings.sortMode = 0;
}

/*
    This function shows the "how to play" screen.
*/
static void showHelp(void)
{
    static const char *lines[] = {
        "1. Choose your Jokers. You start with 3; Settings changes that (1 to 5).",
        "2. Enter the 8 cards you were dealt on the card grid.",
        "3. Select 1 to 5 cards with Space or the number keys. The hand and the",
        "   score are previewed live. Best Play shows the highest-scoring choice.",
        "4. Press Enter to play. The score is shown step by step and added to the",
        "   running total. Then enter the cards you drew to refill your hand.",
        "",
        "SCORING   Score = Chips x Mult, starting from the poker hand's base values.",
        " - Each scored card adds its Chips (2-10 = rank, J/Q/K = 10, Ace = 11).",
        " - Card-level Jokers trigger right after each scored card, left to right.",
        " - Hand-level Jokers trigger once, after all cards, left to right.",
        " - Blueprint copies the nearest non-Blueprint Joker to its right.",
        " - Settings: all played cards score (course spec) or only the cards that",
        "   form the hand score (real Balatro, the default).",
        "",
        "KEYS   Arrows move   Space or 1-8 select   B best play   Enter play",
        "       D discard   Esc back   H help"
    };
    int i, count, heading;

    count = (int)(sizeof(lines) / sizeof(lines[0]));
    do
    {
        uiBegin(UI_THEME_FELT);
        uiHeader("HOW TO PLAY");
        uiPanel(1, 4, 78, count + 4, UI_GOLD, "HOW TO PLAY");
        for (i = 0; i < count; i++)
        {
            heading = strncmp(lines[i], "SCORING", 7) == 0 || strncmp(lines[i], "KEYS", 4) == 0;
            uiText(3, 6 + i, heading ? UI_CYAN : UI_WHITE, UI_KEEP, lines[i]);
        }
        drawControls("Any key=Go back", "");
        uiEnd();
    } while (readKey() == KB_RESIZE);
}

/*
    This function shows the settings screen. Up/Down picks a setting and
    Left/Right changes it.
*/
static void settingsScreen(void)
{
    static const char *labels[6] = {"Scoring rule", "Score animation", "Card suits",
                                    "Starting Jokers", "Hand sorting", "Back"};
    int sel, key, done, i;
    char line[160];
    char value[80];

    sel = 0;
    done = 0;

    while (!done)
    {
        uiBegin(UI_THEME_FELT);
        uiHeader("SETTINGS");
        uiPanel(3, 5, 74, 19, UI_GOLD, "SETTINGS");

        for (i = 0; i < 6; i++)
        {
            value[0] = '\0';
            if (i == 0)
                snprintf(value, sizeof(value), "< %s >", gSettings.scoreAll
                    ? "All played cards score (course spec)"
                    : "Only cards in the hand score (real Balatro)");
            else if (i == 1)
                snprintf(value, sizeof(value), "< %s >", SPEED_NAMES[gSettings.animSpeed]);
            else if (i == 2)
                snprintf(value, sizeof(value), "< %s >", gSettings.unicode
                    ? "Symbols (\xE2\x99\xA0 \xE2\x99\xA5 \xE2\x99\xA6 \xE2\x99\xA3)" : "Letters (S H D C)");
            else if (i == 3)
                snprintf(value, sizeof(value), "< %d >", gSettings.startSlots);
            else if (i == 4)
                snprintf(value, sizeof(value), "< %s >", SORT_NAMES[gSettings.sortMode]);

            snprintf(line, sizeof(line), "%-17s%s", labels[i], value);
            drawButton(5, 7 + 2 * i, 70, i == sel, line);
        }

        uiWrap(6, 20, 68, 2, UI_MUTED, UI_KEEP,
               "Settings apply to the next session you start (suits and animation apply at once).");
        drawControls("↑↓=Choose|←→=Change|Esc=Back", "");
        uiEnd();

        key = readKey();
        if (key == KB_UP)
            sel = (sel + 5) % 6;
        else if (key == KB_DOWN)
            sel = (sel + 1) % 6;
        else if (key == KB_ESC || (key == KB_ENTER && sel == 5))
            done = 1;
        else if (key == KB_LEFT || key == KB_RIGHT || key == KB_ENTER)
        {
            i = (key == KB_LEFT) ? -1 : 1;
            if (sel == 0)
                gSettings.scoreAll = !gSettings.scoreAll;
            else if (sel == 1)
                gSettings.animSpeed = (gSettings.animSpeed + 4 + i) % 4;
            else if (sel == 2)
                gSettings.unicode = !gSettings.unicode;
            else if (sel == 3)
            {
                gSettings.startSlots += i;
                if (gSettings.startSlots < 1) gSettings.startSlots = 1;
                if (gSettings.startSlots > MAX_JOKERS) gSettings.startSlots = MAX_JOKERS;
            }
            else if (sel == 4)
                gSettings.sortMode = (gSettings.sortMode + 3 + i) % 3;
        }
    }
}

/*
    This function lets the player choose a Joker from the full list. The list
    scrolls, and the highlighted Joker's effect is described beside it.
    @param (const char *) heading: the screen title
    @param (const Session *) s: the session, to show the Jokers chosen so far
    @param (int) slot: the slot being filled (0-based)
    @param (int) current: the Joker highlighted first (JK_NONE for the first one)
    @return (int) the chosen Joker id, or -1 if the player pressed Esc.
*/
static int pickJoker(const char *heading, const Session *s, int slot, int current)
{
    const int visible = 16;
    const int total = JK_COUNT - 1;
    int sel, top, key, result, i, id, bg;
    char line[160];
    const char *levelText;

    sel = (current >= 1 && current < JK_COUNT) ? current - 1 : 0;
    top = 0;
    result = -2;

    while (result == -2)
    {
        if (sel < top)
            top = sel;
        if (sel >= top + visible)
            top = sel - visible + 1;

        uiBegin(UI_THEME_FELT);
        uiHeader(heading);
        drawJokerRow(s, 2, 3, slot);

        uiPanel(1, 8, 45, visible + 2, UI_EDGE, "JOKERS");
        for (i = 0; i < visible; i++)
        {
            id = top + i + 1;
            levelText = JOKER_TABLE[id].level == LEVEL_CARD ? "card-level"
                      : JOKER_TABLE[id].level == LEVEL_HAND ? "hand-level" : "special";
            if (id - 1 == sel)
                uiFill(2, 9 + i, 42, 1, UI_GOLD);
            uiText(3, 9 + i, jokerColor(id), UI_KEEP, "█");
            snprintf(line, sizeof(line), "%s %2d. %-18s %s", id - 1 == sel ? ">" : " ",
                     id, jokerName(id), levelText);
            uiText(5, 9 + i, id - 1 == sel ? UI_INK : UI_WHITE, UI_KEEP, line);
            uiText(44, 9 + i, i == sel * (visible - 1) / (total - 1) ? UI_GOLD : UI_PANEL_HI,
                   UI_KEEP, "█");
        }

        id = sel + 1;
        bg = jokerColor(id);
        snprintf(line, sizeof(line), "%d OF %d", id, total);
        uiPanel(48, 8, 31, visible + 2, bg == UI_CHIPS ? UI_CHIPS_HI : bg == UI_MULT ? UI_MULT_HI : UI_CYAN, line);
        uiShadow(55, 10, 17, 7);
        uiFill(55, 10, 17, 7, bg);
        for (i = 0; i < 17; i++)
        {
            uiText(55 + i, 10, uiMix(bg, UI_WHITE, 35), UI_KEEP, i % 2 ? "▀" : "▄");
            uiText(55 + i, 16, uiMix(bg, 0x000000, 40), UI_KEEP, i % 2 ? "▄" : "▀");
        }
        uiTextIn(55, 12, 17, 0, UI_WHITE, UI_KEEP, jokerName(id));
        jokerTag(line, sizeof(line), id);
        uiFill(57, 14, 13, 1, uiMix(bg, 0x000000, 45));
        uiTextIn(57, 14, 13, 0, UI_GOLD, UI_KEEP, line);
        uiWrap(50, 19, 27, 3, UI_WHITE, UI_KEEP, JOKER_TABLE[id].desc);
        uiText(50, 23, UI_MUTED, UI_KEEP, JOKER_TABLE[id].level == LEVEL_CARD ? "Triggers per scored card"
               : JOKER_TABLE[id].level == LEVEL_HAND ? "Triggers once per hand" : "Takes on that Joker's level");

        drawControls("↑↓=Browse|←→=Jump 6|Enter=Choose|Esc=Back", "");
        uiEnd();

        key = readKey();
        if (key == KB_UP)
            sel = (sel + total - 1) % total;
        else if (key == KB_DOWN)
            sel = (sel + 1) % total;
        else if (key == KB_LEFT)
            sel = (sel - 6 < 0) ? 0 : sel - 6;
        else if (key == KB_RIGHT)
            sel = (sel + 6 >= total) ? total - 1 : sel + 6;
        else if (key == KB_ENTER)
            result = sel + 1;
        else if (key == KB_ESC)
            result = -1;
    }

    return result;
}

/*
    This function asks for the Joker of every slot, one at a time. Esc goes back
    to the previous slot, and Esc on the first slot cancels.
    @param (Session *) s: the session whose Jokers are filled in
    @param (int) slots: how many Jokers to choose (1 to MAX_JOKERS)
    @return (int) 1 if every slot was chosen, 0 if cancelled.
*/
static int selectJokers(Session *s, int slots)
{
    int slot, pick, i;
    char heading[80];

    s->numJokers = slots;
    for (i = 0; i < MAX_JOKERS; i++)
        s->jokers[i] = JK_NONE;

    slot = 0;
    while (slot >= 0 && slot < slots)
    {
        snprintf(heading, sizeof(heading), "CHOOSE JOKER %d OF %d", slot + 1, slots);
        pick = pickJoker(heading, s, slot, s->jokers[slot]);
        if (pick < 0)
            slot--;
        else
        {
            s->jokers[slot] = pick;
            slot++;
        }
    }

    return slot == slots;
}

/*
    This function lets the player replace Jokers, and add or remove slots.
    @param (Session *) s: the session whose Jokers are edited
*/
static void editJokers(Session *s)
{
    char labels[MAX_JOKERS + 3][80];
    const char *items[MAX_JOKERS + 3];
    char heading[80];
    int count, sel, choice, done, addIdx, remIdx, doneIdx, pick, i;

    sel = 0;
    done = 0;

    while (!done)
    {
        count = 0;
        for (i = 0; i < s->numJokers; i++)
        {
            snprintf(labels[count], sizeof(labels[count]), "Slot %d: %s", i + 1,
                     jokerName(s->jokers[i]));
            items[count] = labels[count];
            count++;
        }

        addIdx = -1;
        remIdx = -1;
        if (s->numJokers < MAX_JOKERS)
        {
            snprintf(labels[count], sizeof(labels[count]), "Add a Joker slot");
            items[count] = labels[count];
            addIdx = count++;
        }
        if (s->numJokers > 1)
        {
            snprintf(labels[count], sizeof(labels[count]), "Remove the last Joker slot");
            items[count] = labels[count];
            remIdx = count++;
        }
        snprintf(labels[count], sizeof(labels[count]), "Done");
        items[count] = labels[count];
        doneIdx = count++;

        choice = menuLoop("EDIT JOKERS", "Pick a slot to replace its Joker.", items, count, sel);
        sel = choice < 0 ? 0 : choice;

        if (choice < 0 || choice == doneIdx)
            done = 1;
        else if (choice < s->numJokers)
        {
            snprintf(heading, sizeof(heading), "REPLACE JOKER IN SLOT %d", choice + 1);
            pick = pickJoker(heading, s, choice, s->jokers[choice]);
            if (pick > 0)
                s->jokers[choice] = pick;
        }
        else if (choice == addIdx)
        {
            s->jokers[s->numJokers] = JK_NONE;
            s->numJokers++;
            snprintf(heading, sizeof(heading), "NEW JOKER FOR SLOT %d", s->numJokers);
            pick = pickJoker(heading, s, s->numJokers - 1, JK_NONE);
            if (pick > 0)
                s->jokers[s->numJokers - 1] = pick;
            else
                s->numJokers--;
        }
        else if (choice == remIdx)
        {
            s->numJokers--;
            sel = 0;
        }
    }
}

/*
    This function shows the 52-card grid and lets the player pick cards with the
    arrow keys. Cards already in the hand cannot be picked, so a duplicate card
    is impossible. Cards played or discarded earlier are shown dim.
    @param (const char *) title: the screen title
    @param (const char *) subtitle: instructions shown under the title
    @param (int) need: how many cards to pick (1 to HAND_SIZE)
    @param (const Card *) blocked: cards that cannot be picked
    @param (int) blockedCount: how many blocked cards
    @param (const Session *) s: the session (for the played/discarded cards)
    @param (Card *) out: where the picked cards are stored, in the order picked
    @return (int) 1 if the player confirmed, 0 if cancelled.
*/
static int pickCards(const char *title, const char *subtitle, int need,
                     const Card *blocked, int blockedCount, const Session *s,
                     Card *out)
{
    int isBlocked[5][15] = {{0}};
    int picked[5][15] = {{0}};
    Card sel[HAND_SIZE];
    int selCount, curSuit, curRank, key, done, confirmed, i, suit, rank, style;
    int found;
    char msg[120];
    char line[40];

    for (i = 0; i < blockedCount; i++)
        isBlocked[blocked[i].suit][blocked[i].rank] = 1;

    selCount = 0;
    curSuit = 1;
    curRank = 2;
    done = 0;
    confirmed = 0;
    msg[0] = '\0';

    while (!done)
    {
        uiBegin(UI_THEME_FELT);
        uiHeader(title);
        uiTextIn(0, 4, UI_W, 0, UI_WHITE, UI_KEEP, subtitle);

        for (suit = 1; suit <= 4; suit++)
        {
            uiFill(4, 7 + 3 * (suit - 1), 3, 1, UI_CREAM);
            uiTextIn(4, 7 + 3 * (suit - 1), 3, 0, uiSuitColor(suit), UI_KEEP,
                     suitText(suit, gSettings.unicode));
            for (rank = 2; rank <= 14; rank++)
            {
                if (isBlocked[suit][rank])
                    style = UI_CARD_BLOCKED;
                else if (picked[suit][rank])
                    style = UI_CARD_SELECTED;
                else if (s->used[suit][rank])
                    style = UI_CARD_DIM;
                else
                    style = UI_CARD_NORMAL;
                uiMiniCard(GRID_X + 5 * (rank - 2), 6 + 3 * (suit - 1), rankText(rank),
                           suitText(suit, gSettings.unicode), suit, style);
            }
        }

        /* The highlighted card goes last, so its glow is on top */
        if (picked[curSuit][curRank])
            style = UI_CARD_BOTH;
        else
            style = UI_CARD_CURSOR;
        uiMiniCard(GRID_X + 5 * (curRank - 2), 6 + 3 * (curSuit - 1),
                   isBlocked[curSuit][curRank] ? "--" : rankText(curRank),
                   isBlocked[curSuit][curRank] ? "" : suitText(curSuit, gSettings.unicode),
                   curSuit, style);

        snprintf(line, sizeof(line), "Picked %d of %d", selCount, need);
        uiPanel(4, 19, 72, 4, selCount == need ? UI_GOLD : UI_EDGE, line);
        for (i = 0; i < need; i++)
        {
            if (i < selCount)
                uiChipCard(7 + 6 * i, 20, rankText(sel[i].rank),
                           suitText(sel[i].suit, gSettings.unicode), sel[i].suit);
            else
                uiText(7 + 6 * i, 20, UI_EDGE, UI_KEEP, "░░░░░");
        }
        uiMeter(7, 21, 66, selCount, need, UI_GOLD_LO, UI_GOLD);
        drawNotice(4, 24, 72, msg);
        uiTextIn(0, 25, UI_W, 0, UI_WHITE, UI_KEEP,
                 "-- in your hand     * picked     gray = played or discarded");
        drawControls("←→↑↓=Move|Enter/Space=Pick|Backspace=Undo|C=Confirm|Esc=Cancel", "");
        uiEnd();

        key = readKey();
        if (key != KB_RESIZE)
            msg[0] = '\0';

        if (key == KB_LEFT)
            curRank = (curRank == 2) ? 14 : curRank - 1;
        else if (key == KB_RIGHT)
            curRank = (curRank == 14) ? 2 : curRank + 1;
        else if (key == KB_UP)
            curSuit = (curSuit == 1) ? 4 : curSuit - 1;
        else if (key == KB_DOWN)
            curSuit = (curSuit == 4) ? 1 : curSuit + 1;
        else if (key == KB_ENTER || key == ' ')
        {
            if (isBlocked[curSuit][curRank])
                snprintf(msg, sizeof(msg), " That card is already in your hand.");
            else if (picked[curSuit][curRank])
            {
                picked[curSuit][curRank] = 0;
                found = 0;
                for (i = 0; i < selCount; i++)
                {
                    if (sel[i].suit == curSuit && sel[i].rank == curRank)
                        found = 1;
                    if (found && i + 1 < selCount)
                        sel[i] = sel[i + 1];
                }
                selCount--;
            }
            else if (selCount < need)
            {
                sel[selCount++] = makeCard(curRank, curSuit);
                picked[curSuit][curRank] = 1;
            }
            else
                snprintf(msg, sizeof(msg), " You already picked %d. Press C to confirm or Backspace to undo.", need);
        }
        else if (key == KB_BACKSPACE && selCount > 0)
        {
            selCount--;
            picked[sel[selCount].suit][sel[selCount].rank] = 0;
        }
        else if (key == 'C')
        {
            if (selCount == need)
            {
                confirmed = 1;
                done = 1;
            }
            else
            {
                snprintf(msg, sizeof(msg), " Pick %d more card%s first.", need - selCount,
                         need - selCount == 1 ? "" : "s");
            }
        }
        else if (key == KB_ESC)
            done = 1;
    }

    if (confirmed)
        for (i = 0; i < need; i++)
            out[i] = sel[i];

    return confirmed;
}

/*
    This function asks the player for the cards needed to refill the hand to
    HAND_SIZE, and adds them.
    @param (Session *) s: the session
    @return (int) 1 if the hand was refilled (or already full), 0 if cancelled.
*/
static int fillHand(Session *s)
{
    Card drawn[HAND_SIZE];
    int need, i, ok;
    char title[60];
    char sub[120];

    need = HAND_SIZE - s->handCount;
    ok = 1;

    if (need > 0)
    {
        snprintf(title, sizeof(title), "DRAW %d CARD%s", need, need == 1 ? "" : "S");
        snprintf(sub, sizeof(sub), " Pick the card%s you were dealt, in any order, then press C.",
                 need == 1 ? "" : "s");
        ok = pickCards(title, sub, need, s->hand, s->handCount, s, drawn);

        if (ok)
        {
            for (i = 0; i < need; i++)
            {
                s->hand[s->handCount++] = drawn[i];
                s->used[drawn[i].suit][drawn[i].rank] = 0;
            }
            sortHand(s->hand, s->handCount, gSettings.sortMode);
        }
    }

    return ok;
}

/*
    This function takes the selected cards out of the hand. They are marked as
    used, because they are no longer in the deck.
    @param (Session *) s: the session
    @param (int *) selected: 1 for each selected position; cleared afterwards
*/
static void removeSelected(Session *s, int *selected)
{
    int i, j;

    j = 0;
    for (i = 0; i < s->handCount; i++)
    {
        if (selected[i])
            s->used[s->hand[i].suit][s->hand[i].rank] = 1;
        else
            s->hand[j++] = s->hand[i];
    }
    s->handCount = j;

    for (i = 0; i < HAND_SIZE; i++)
        selected[i] = 0;
}

/*
    This function describes an Effect in words, such as "+30 Chips".
    @param (Effect) fx: the effect
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
*/
static void effectText(Effect fx, char *buf, size_t size)
{
    size_t len;
    int written;

    buf[0] = '\0';
    len = 0;

    if (fx.addChips != 0)
    {
        written = snprintf(buf + len, size - len, "+%d Chips", fx.addChips);
        if (written > 0) len += (size_t)written;
    }
    if (fx.addMult != 0 && len < size)
    {
        written = snprintf(buf + len, size - len, "%s+%d Mult", len > 0 ? ", " : "", fx.addMult);
        if (written > 0) len += (size_t)written;
    }
    if (fx.xMult != 1 && len < size)
        snprintf(buf + len, size - len, "%sx%d Mult", len > 0 ? ", " : "", fx.xMult);
}

/*
    This function writes one line of the score log for a step, in two parts: what
    triggered, and what it added.
    @param (char *) what: where the first part is stored
    @param (size_t) whatSize: size of what
    @param (char *) fx: where the second part is stored
    @param (size_t) fxSize: size of fx
    @param (const Step *) st: the step
    @param (const Card *) played: the played cards
    @param (const ScoreResult *) res: the score result (for the base line)
*/
static void describeStep(char *what, size_t whatSize, char *fx, size_t fxSize,
                         const Step *st, const Card *played, const ScoreResult *res)
{
    char card[16];

    effectText(st->fx, fx, fxSize);
    if (st->cardIdx >= 0)
        cardToText(card, sizeof(card), played[st->cardIdx], gSettings.unicode);

    if (st->kind == STEP_BASE)
    {
        snprintf(what, whatSize, "%s", HAND_NAMES[res->info.hand]);
        snprintf(fx, fxSize, "%d Chips x %d Mult", res->baseChips, res->baseMult);
    }
    else if (st->kind == STEP_CARD)
        snprintf(what, whatSize, "%s scores", card);
    else if (st->kind == STEP_CARD_JOKER)
        snprintf(what, whatSize, "  %s%s on %s", st->viaBlueprint ? "Blueprint > " : "",
                 jokerName(st->jokerId), card);
    else
        snprintf(what, whatSize, "%s%s", st->viaBlueprint ? "Blueprint > " : "",
                 jokerName(st->jokerId));
}

/*
    This function returns the color an effect is shown in.
    @param (Effect) fx: the effect
    @param (int) onDark: 1 for text on a dark panel, 0 for a filled box
    @return (int) red if it changes Mult, blue if it only adds Chips.
*/
static int effectColor(Effect fx, int onDark)
{
    int isMult = fx.addMult != 0 || fx.xMult != 1;

    return isMult ? (onDark ? UI_MULT_HI : UI_MULT) : (onDark ? UI_CHIPS_HI : UI_CHIPS);
}

/*
    This function draws the scoring screen after a number of steps.
    @param (const Session *) s: the session, for the held Jokers
    @param (const Card *) played: the played cards
    @param (int) n: how many cards were played
    @param (const ScoreResult *) res: the score result
    @param (const Trace *) tr: the computation steps
    @param (int) shown: how many steps to show (1 to tr->count)
    @param (int) finished: 1 once the animation is over
    @param (int) newTotal: the running total including this hand
*/
static void drawScoring(const Session *s, const Card *played, int n,
                        const ScoreResult *res, const Trace *tr, int shown,
                        int finished, int newTotal)
{
    const int logRows = 8;
    const Step *cur;
    const Step *st;
    Calculator calc;
    int i, x, w, first, scoringCount, style, active;
    char line[200];
    char fx[80];
    char note[40];

    cur = &tr->steps[shown - 1];
    active = (!finished && cur->cardIdx >= 0) ? cur->cardIdx : -1;
    scoringCount = 0;
    for (i = 0; i < n; i++)
        scoringCount += res->info.scoring[i];

    uiBegin(UI_THEME_FELT);
    uiHeader("SCORING");

    /* Left column: the Jokers, lit up as they trigger, and the calculator */
    uiPanel(SIDE_X, 3, SIDE_W, 7, UI_EDGE, "JOKERS");
    for (i = 0; i < s->numJokers; i++)
    {
        if (!finished && cur->jokerPos == i)
            uiFill(SIDE_X + 1, 4 + i, SIDE_W - 2, 1, UI_GOLD);
        uiText(SIDE_X + 1, 4 + i, jokerColor(s->jokers[i]), UI_KEEP, "█");
        uiBold(SIDE_X + 3, 4 + i, !finished && cur->jokerPos == i ? UI_INK : UI_WHITE,
               UI_KEEP, jokerName(s->jokers[i]));
    }

    snprintf(note, sizeof(note), "%d of %d cards score", scoringCount, n);
    calc.hand = HAND_NAMES[res->info.hand];
    calc.note = note;
    calc.baseChips = res->baseChips;
    calc.baseMult = res->baseMult;
    calc.chips = cur->chips;
    calc.mult = cur->mult;
    calc.score = cur->chips * cur->mult;
    calc.maxChips = res->chips;
    calc.maxMult = res->mult;
    calc.maxScore = res->score;
    calc.barTitle = finished ? "Final" : "Counting up";
    drawCalculator(&calc);

    /* Right column: the played cards, the log and the result */
    for (i = 0; i < n; i++)
    {
        if (i == active)
            style = UI_CARD_ACTIVE;
        else if (!res->info.scoring[i])
            style = UI_CARD_DIM;
        else
            style = finished || i < active || active < 0 ? UI_CARD_SELECTED : UI_CARD_NORMAL;
        uiBigCard(MAIN_X + 1 + 11 * i, i == active ? 4 : 5, played[i].rank,
                  rankText(played[i].rank), suitText(played[i].suit, gSettings.unicode),
                  played[i].suit, style);
    }
    if (active >= 0)
    {
        effectText(cur->fx, fx, sizeof(fx));
        w = uiTextWidth(fx) + 2;
        x = MAIN_X + 1 + 11 * active + (9 - w) / 2;
        if (x < MAIN_X) x = MAIN_X;
        if (x + w > MAIN_X + MAIN_W) x = MAIN_X + MAIN_W - w;
        uiFill(x, 3, w, 1, effectColor(cur->fx, 0));
        uiBold(x + 1, 3, UI_WHITE, UI_KEEP, fx);
    }
    if (scoringCount < n)
        uiText(MAIN_X + 1, 13, UI_WHITE, UI_KEEP, "Gray cards do not score: they are not part of the hand.");

    uiPanel(MAIN_X, 14, MAIN_W, logRows + 2, UI_EDGE, "STEP BY STEP");
    first = shown > logRows ? shown - logRows : 0;
    for (i = first; i < shown; i++)
    {
        st = &tr->steps[i];
        describeStep(line, sizeof(line), fx, sizeof(fx), st, played, res);
        if (i == shown - 1 && !finished)
            uiFill(MAIN_X + 1, 15 + i - first, MAIN_W - 2, 1, UI_PANEL_HI);
        uiTextIn(MAIN_X + 1, 15 + i - first, MAIN_W - 2, 1,
                 st->kind == STEP_BASE ? UI_GOLD : effectColor(st->fx, 1), UI_KEEP, fx);
        uiText(MAIN_X + 1, 15 + i - first, UI_WHITE, UI_KEEP, line);
    }

    if (finished)
    {
        snprintf(line, sizeof(line), "FINAL SCORE: %d x %d = %d", res->chips, res->mult, res->score);
        snprintf(fx, sizeof(fx), "RUNNING TOTAL: %d", newTotal);
        uiPill(MAIN_X, 24, MAIN_W, UI_GOLD, UI_INK, fx, line);
        drawControls("Any key=Continue", "");
    }
    else
        drawControls("Any key=Skip the animation", "");
    uiEnd();
}

/*
    This function shows the score of a played hand step by step.
    @param (const Session *) s: the session, for the held Jokers
    @param (const Card *) played: the played cards
    @param (int) n: how many cards were played
    @param (const ScoreResult *) res: the score result
    @param (const Trace *) tr: the computation steps
    @param (int) newTotal: the running total including this hand
*/
static void showScoring(const Session *s, const Card *played, int n,
                        const ScoreResult *res, const Trace *tr, int newTotal)
{
    int shown, ms, skipped;

    ms = SPEED_MS[gSettings.animSpeed];
    skipped = (ms == 0);

    for (shown = 1; shown <= tr->count && !skipped; shown++)
    {
        drawScoring(s, played, n, res, tr, shown, 0, newTotal);
        skipped = waitOrSkip(ms);
    }

    do
        drawScoring(s, played, n, res, tr, tr->count, 1, newTotal);
    while (readKey() == KB_RESIZE);
}

/*
    This function lists the Jokers that trigger in a play, with what each one
    adds over the whole hand.
    @param (const Session *) s: the session
    @param (const Trace *) tr: the steps of the play
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
*/
static void buildReason(const Session *s, const Trace *tr, char *buf, size_t size)
{
    char fx[80];
    Effect sum;
    size_t len;
    int p, i, written;

    len = 0;
    snprintf(buf, size, "No Joker triggers on this play.");

    for (p = 0; p < s->numJokers; p++)
    {
        sum = makeEffect(0, 0, 1);
        for (i = 0; i < tr->count; i++)
            if (tr->steps[i].jokerPos == p)
            {
                sum.addChips += tr->steps[i].fx.addChips;
                sum.addMult += tr->steps[i].fx.addMult;
                sum.xMult *= tr->steps[i].fx.xMult;
            }

        if (isActive(sum) && len < size)
        {
            effectText(sum, fx, sizeof(fx));
            written = snprintf(buf + len, size - len, "%s%s %s", len > 0 ? "; " : "Jokers: ",
                               jokerName(s->jokers[p]), fx);
            if (written > 0)
                len += (size_t)written;
        }
    }
}

/*
    This function draws the Best Play panel under the hand.
    @param (const Session *) s: the session
    @param (const BestPlay *) best: the result of findBestPlay()
    @param (int) isSelected: 1 if the player already selected these cards
*/
static void drawBestPlay(const Session *s, const BestPlay *best, int isSelected)
{
    const int x = MAIN_X + 2;
    const int y = 16;
    const int w = MAIN_W - 4;
    char line[320];
    int i, count;
    size_t len;

    uiPanel(MAIN_X, y, MAIN_W, 10, UI_GOLD, "BEST PLAY");
    if (!best->found)
        uiText(x, y + 2, UI_WHITE, UI_KEEP, "Your hand is empty. Press N to enter your cards.");
    else
    {
        uiBold(x, y + 1, UI_GOLD, UI_KEEP, HAND_NAMES[best->res.info.hand]);
        snprintf(line, sizeof(line), "%d x %d = %d", best->res.chips, best->res.mult, best->res.score);
        uiTextIn(x, y + 1, w, 1, UI_GOLD, UI_KEEP, line);

        for (i = 0; i < best->n; i++)
            uiChipCard(x + 6 * i, y + 2, rankText(best->cards[i].rank),
                       suitText(best->cards[i].suit, gSettings.unicode), best->cards[i].suit);
        if (isSelected)
            uiTextIn(x, y + 2, w, 1, UI_GREEN, UI_KEEP, "Selected");
        else
            uiKeys(x + w - 13, y + 2, 0, "B=Select it");

        count = 0;
        for (i = 0; i < best->n; i++)
            count += best->res.info.scoring[i];
        snprintf(line, sizeof(line), "Why: base %d x %d, and %d card%s score%s.",
                 best->res.baseChips, best->res.baseMult, count, count == 1 ? "" : "s",
                 count == 1 ? "s" : "");
        uiText(x, y + 4, UI_WHITE, UI_KEEP, line);
        buildReason(s, &best->trace, line, sizeof(line));
        uiWrap(x, y + 5, w, 3, UI_CYAN, UI_KEEP, line);

        if (best->nextHand[0] != 0)
        {
            snprintf(line, sizeof(line), "Next best: %s %d", HAND_NAMES[best->nextHand[0]],
                     best->nextScore[0]);
            len = strlen(line);
            if (best->nextHand[1] != 0)
                snprintf(line + len, sizeof(line) - len, ", %s %d",
                         HAND_NAMES[best->nextHand[1]], best->nextScore[1]);
            uiText(x, y + 8, UI_MUTED, UI_KEEP, line);
        }
    }
}

/*
    This function lets the player track money: add, spend, set, or calculate
    the payout at the end of a blind.
    @param (Session *) s: the session whose money is changed
*/
static void moneyMenu(Session *s)
{
    const char *items[5] = {"Cash out calculator", "Add money", "Spend money",
                            "Set money", "Back"};
    const char *blinds[3] = {"Small Blind  (pays $3)", "Big Blind  (pays $4)",
                             "Boss Blind  (pays $5)"};
    char sub[120];
    char text[160];
    int choice, done, sel, amount, blind, hands, interest, payout;

    done = 0;
    sel = 0;

    while (!done)
    {
        snprintf(sub, sizeof(sub), "Money: $%d      Interest at round end: $%d (max $5)",
                 s->money, getInterest(s->money));
        choice = menuLoop("MONEY", sub, items, 5, sel);
        sel = choice < 0 ? 0 : choice;

        if (choice < 0 || choice == 4)
            done = 1;
        else if (choice == 0)
        {
            blind = menuLoop("CASH OUT", "Which blind did you just beat?", blinds, 3, 0);
            if (blind >= 0 && readNumber("CASH OUT", "How many hands did you have left?", 99, &hands))
            {
                interest = getInterest(s->money);
                payout = 3 + blind + hands + interest;
                snprintf(text, sizeof(text), "$%d blind + $%d hands + $%d interest = $%d. Add it to your money?",
                         3 + blind, hands, interest, payout);
                if (confirmBox("CASH OUT", text))
                {
                    s->money += payout;
                    if (s->money > MAX_MONEY) s->money = MAX_MONEY;
                }
            }
        }
        else if (choice == 1)
        {
            if (s->money >= MAX_MONEY)
                messageBox("ADD MONEY", "You already have the maximum amount.");
            else if (readNumber("ADD MONEY", "How much money did you gain?", MAX_MONEY - s->money, &amount))
                s->money += amount;
        }
        else if (choice == 2)
        {
            if (s->money <= 0)
                messageBox("SPEND MONEY", "You have no money to spend.");
            else if (readNumber("SPEND MONEY", "How much did you spend?", s->money, &amount))
                s->money -= amount;
        }
        else if (choice == 3)
        {
            if (readNumber("SET MONEY", "What is your money now?", MAX_MONEY, &amount))
                s->money = amount;
        }
    }
}

/*
    This function shows the pause menu during a session. It stays open until the
    player resumes, re-enters the hand, or quits.
    @param (Session *) s: the session
    @param (int *) needDraw: set to 1 if the hand should be redrawn
    @return (int) 1 if the player chose to quit the session, 0 otherwise.
*/
static int pauseMenu(Session *s, int *needDraw)
{
    const char *items[7] = {"Resume", "Edit Jokers", "Money and cash out",
                            "Re-enter the whole hand", "New blind (reshuffle the deck)",
                            "Reset running total", "Quit to the main menu"};
    char sub[120];
    int choice, quit, done, i, j;

    quit = 0;
    done = 0;
    choice = 0;

    while (!done)
    {
        snprintf(sub, sizeof(sub), "Running total: %d      Money: $%d", s->total, s->money);
        choice = menuLoop("PAUSED", sub, items, 7, choice < 0 ? 0 : choice);

        if (choice <= 0)
            done = 1;
        else if (choice == 1)
            editJokers(s);
        else if (choice == 2)
            moneyMenu(s);
        else if (choice == 3)
        {
            if (confirmBox("RE-ENTER HAND", "Clear your hand and enter all 8 cards again?"))
            {
                s->handCount = 0;
                *needDraw = 1;
                done = 1;
            }
        }
        else if (choice == 4)
        {
            if (confirmBox("NEW BLIND", "Return all played and discarded cards to the deck?"))
                for (i = 0; i < 5; i++)
                    for (j = 0; j < 15; j++)
                        s->used[i][j] = 0;
        }
        else if (choice == 5)
        {
            if (confirmBox("RESET TOTAL", "Set the running total back to 0?"))
                s->total = 0;
        }
        else if (choice == 6)
        {
            quit = confirmBox("QUIT SESSION", "Quit to the main menu? The running total will be lost.");
            done = quit;
        }
    }

    return quit;
}

/*
    This function shows the hand and lets the player move, select, sort, edit
    and choose what to do next. It previews the hand and score of the selection.
    @param (Session *) s: the session
    @param (int *) cursor: the highlighted card (kept between calls)
    @param (int *) selected: 1 for each selected card (kept between calls)
    @param (char *) notice: a message to show once (cleared on the next key)
    @param (size_t) noticeSize: size of notice
    @return (int) ACT_PLAY, ACT_DISCARD, ACT_MENU or ACT_DRAW.
*/
static int handScreen(Session *s, int *cursor, int *selected, char *notice,
                      size_t noticeSize)
{
    Card played[MAX_PLAY];
    Card blocked[HAND_SIZE];
    Card replacement[1];
    ScoreResult res;
    BestPlay best;
    Calculator calc;
    char line[320];
    char a[16];
    char b[16];
    int key, result, i, n, nb, style, toggle, isBest;

    result = 0;

    while (result == 0)
    {
        n = 0;
        for (i = 0; i < s->handCount; i++)
            if (selected[i] && n < MAX_PLAY)
                played[n++] = s->hand[i];
        if (n > 0)
            calculateScore(played, n, s->jokers, s->numJokers, gSettings.scoreAll, &res, NULL);

        findBestPlay(s, gSettings.scoreAll, &best);
        isBest = best.found;
        for (i = 0; i < s->handCount; i++)
            if (selected[i] != best.picks[i])
                isBest = 0;

        uiBegin(UI_THEME_FELT);
        uiHeader("YOUR HAND");
        drawRunPanel(s);

        memset(&calc, 0, sizeof(calc));
        calc.hand = "No cards yet";
        calc.note = "Select 1 to 5";
        calc.barTitle = "Against best play";
        if (n > 0)
        {
            nb = 0;
            for (i = 0; i < n; i++)
                nb += res.info.scoring[i];
            snprintf(line, sizeof(line), "%d card%s score%s", nb, nb == 1 ? "" : "s", nb == 1 ? "s" : "");
            calc.hand = HAND_NAMES[res.info.hand];
            calc.note = line;
            calc.baseChips = res.baseChips;
            calc.baseMult = res.baseMult;
            calc.chips = res.chips;
            calc.mult = res.mult;
            calc.score = res.score;
            calc.maxChips = best.res.chips;
            calc.maxMult = best.res.mult;
            calc.maxScore = best.res.score;
        }
        drawCalculator(&calc);
        drawJokerRow(s, MAIN_X, 3, -1);

        snprintf(line, sizeof(line), "Hand (%d/%d)", s->handCount, HAND_SIZE);
        uiBold(MAIN_X, 8, UI_WHITE, UI_KEEP, line);
        snprintf(line, sizeof(line), "sorted by: %s", SORT_NAMES[gSettings.sortMode]);
        uiTextIn(MAIN_X, 8, MAIN_W, 0, UI_WHITE, UI_KEEP, line);
        snprintf(line, sizeof(line), "Selected %d/%d", n, MAX_PLAY);
        uiTextIn(MAIN_X, 8, MAIN_W, 1, n > 0 ? UI_GOLD : UI_WHITE, UI_KEEP, line);

        for (i = 0; i < s->handCount; i++)
        {
            if (i == *cursor && selected[i])
                style = UI_CARD_BOTH;
            else if (i == *cursor)
                style = UI_CARD_CURSOR;
            else if (selected[i])
                style = UI_CARD_SELECTED;
            else
                style = UI_CARD_NORMAL;
            uiCard(MAIN_X + 7 * i, selected[i] ? 9 : 10, rankText(s->hand[i].rank),
                   suitText(s->hand[i].suit, gSettings.unicode), s->hand[i].suit, style);
        }
        for (i = 0; i < s->handCount; i++)
        {
            snprintf(line, sizeof(line), i == *cursor ? "▲ %d ▲" : "%d", i + 1);
            uiTextIn(MAIN_X + 7 * i, 15, 6, 0, i == *cursor ? UI_CYAN : UI_WHITE, UI_KEEP, line);
        }

        drawBestPlay(s, &best, isBest);
        drawNotice(MAIN_X, 26, MAIN_W, notice);
        snprintf(line, sizeof(line), "S=Sort (%s)|E=Fix card|J=Jokers|N=Draw|M=Menu|H=Help",
                 SORT_NAMES[gSettings.sortMode]);
        drawControls("←→=Move|Space=Select|1-8=Toggle|B=Best|Enter=PLAY|D=Discard", line);
        uiEnd();

        key = readKey();
        if (key != KB_RESIZE)
            notice[0] = '\0';

        toggle = -1;
        if (key == ' ' && s->handCount > 0)
            toggle = *cursor;
        else if (key >= '1' && key < '1' + s->handCount)
            toggle = key - '1';

        if (key == KB_LEFT && s->handCount > 0)
            *cursor = (*cursor + s->handCount - 1) % s->handCount;
        else if (key == KB_RIGHT && s->handCount > 0)
            *cursor = (*cursor + 1) % s->handCount;
        else if (toggle >= 0)
        {
            *cursor = toggle;
            if (selected[toggle])
                selected[toggle] = 0;
            else if (n >= MAX_PLAY)
                snprintf(notice, noticeSize, " You can play or discard at most 5 cards.");
            else
                selected[toggle] = 1;
        }
        else if (key == 'B' && best.found)
        {
            for (i = 0; i < HAND_SIZE; i++)
                selected[i] = best.picks[i];
        }
        else if (key == KB_ENTER)
        {
            if (n >= 1)
                result = ACT_PLAY;
            else
                snprintf(notice, noticeSize, " Select 1 to 5 cards with Space first.");
        }
        else if (key == 'D')
        {
            if (n >= 1)
                result = ACT_DISCARD;
            else
                snprintf(notice, noticeSize, " Select the cards to discard with Space first.");
        }
        else if (key == 'S')
        {
            gSettings.sortMode = (gSettings.sortMode + 1) % 3;
            sortHand(s->hand, s->handCount, gSettings.sortMode);
            for (i = 0; i < HAND_SIZE; i++)
                selected[i] = 0;
        }
        else if (key == 'E' && s->handCount > 0)
        {
            nb = 0;
            for (i = 0; i < s->handCount; i++)
                if (i != *cursor)
                    blocked[nb++] = s->hand[i];

            if (pickCards("FIX A CARD", " Pick the card that should be in this spot instead, then press C.",
                          1, blocked, nb, s, replacement))
            {
                cardToText(a, sizeof(a), s->hand[*cursor], gSettings.unicode);
                cardToText(b, sizeof(b), replacement[0], gSettings.unicode);
                s->hand[*cursor] = replacement[0];
                s->used[replacement[0].suit][replacement[0].rank] = 0;
                sortHand(s->hand, s->handCount, gSettings.sortMode);
                for (i = 0; i < HAND_SIZE; i++)
                    selected[i] = 0;
                snprintf(notice, noticeSize, " Replaced %s with %s.", a, b);
            }
        }
        else if (key == 'J')
            editJokers(s);
        else if (key == 'N')
        {
            if (s->handCount < HAND_SIZE)
                result = ACT_DRAW;
            else
                snprintf(notice, noticeSize, " Your hand is already full.");
        }
        else if (key == 'H')
            showHelp();
        else if (key == 'M' || key == KB_ESC)
            result = ACT_MENU;
    }

    return result;
}

/*
    This function runs one session: choose Jokers, enter the hand, then play
    hands until the player quits.
*/
static void playSession(void)
{
    Session s;
    Card played[MAX_PLAY];
    ScoreResult res;
    Trace trace;
    int selected[HAND_SIZE] = {0};
    char notice[120];
    int cursor, action, running, needDraw, n, i, j, newTotal;

    memset(&s, 0, sizeof(s));
    notice[0] = '\0';
    cursor = 0;

    if (selectJokers(&s, gSettings.startSlots))
    {
        running = 1;
        needDraw = 1;

        while (running)
        {
            if (needDraw)
            {
                fillHand(&s);
                needDraw = 0;
                cursor = 0;
            }
            if (cursor >= s.handCount)
                cursor = s.handCount > 0 ? s.handCount - 1 : 0;

            action = handScreen(&s, &cursor, selected, notice, sizeof(notice));

            if (action == ACT_PLAY)
            {
                n = 0;
                for (i = 0; i < s.handCount; i++)
                    if (selected[i])
                        played[n++] = s.hand[i];

                calculateScore(played, n, s.jokers, s.numJokers, gSettings.scoreAll, &res, &trace);
                newTotal = addToTotal(s.total, res.score);
                showScoring(&s, played, n, &res, &trace, newTotal);
                s.total = newTotal;
                s.rounds++;
                removeSelected(&s, selected);
                needDraw = 1;
            }
            else if (action == ACT_DISCARD)
            {
                n = 0;
                for (i = 0; i < s.handCount; i++)
                    n += selected[i];
                removeSelected(&s, selected);
                snprintf(notice, sizeof(notice), " Discarded %d card%s.", n, n == 1 ? "" : "s");
                needDraw = 1;
            }
            else if (action == ACT_DRAW)
                needDraw = 1;
            else if (action == ACT_MENU)
            {
                if (pauseMenu(&s, &needDraw))
                    running = 0;
                for (j = 0; j < HAND_SIZE; j++)
                    selected[j] = 0;
            }
        }
    }
}

/*
    This function draws the main menu with the title banner and returns the
    player's choice.
    @return (int) 0 Start, 1 Settings, 2 How to play, 3 Exit.
*/
static int mainMenu(void)
{
    const char *items[4] = {"START SESSION", "SETTINGS", "HOW TO PLAY", "EXIT"};
    int sel, key, result, i;

    sel = 0;
    result = -2;

    while (result == -2)
    {
        uiBegin(UI_THEME_TITLE);
        uiDoublePanel(9, 1, 62, 8, UI_GOLD);
        uiBigLogo(11, 2);
        uiFill(31, 8, 17, 1, UI_GOLD);
        uiTextIn(31, 8, 17, 0, UI_INK, UI_KEEP, "A S S I S T");
        uiTextIn(0, 10, UI_W, 0, UI_WHITE, UI_KEEP,
                 "THE POKER SCORING COMPANION  |  ENHANCED EDITION");

        for (i = 0; i < 5; i++)
            uiCard(22 + 7 * i, i == 2 ? 11 : i % 4 == 0 ? 13 : 12, rankText(10 + i),
                   suitText(i % 4 + 1, gSettings.unicode), i % 4 + 1,
                   i == 2 ? UI_CARD_SELECTED : UI_CARD_NORMAL);

        for (i = 0; i < 4; i++)
            drawButton(22, 19 + 2 * i, 34, i == sel, items[i]);

        drawControls("↑↓=Move|Enter=Select|1-4=Quick pick|Q/Esc=Quit", "");
        uiEnd();

        key = readKey();
        if (key == KB_UP)
            sel = (sel + 3) % 4;
        else if (key == KB_DOWN)
            sel = (sel + 1) % 4;
        else if (key == KB_ENTER)
            result = sel;
        else if (key == KB_ESC || key == 'Q')
            result = 3;
        else if (key >= '1' && key <= '4')
            result = key - '1';
    }

    return result;
}

int main(void)
{
    int choice;
    int running;

    initSettings();
    initTerminal();
    running = 1;

    while (running)
    {
        choice = mainMenu();

        if (choice == 0)
            playSession();
        else if (choice == 1)
            settingsScreen();
        else if (choice == 2)
            showHelp();
        else
            running = 0;
    }

    uiShutdown();
    iSetColor(I_COLOR_CYAN);
    printf("\n  Thanks for using Balatro Assist. Good luck on your run!\n\n");
    iSetColor(I_COLOR_WHITE);
    iShowCursor();

    return 0;
}
