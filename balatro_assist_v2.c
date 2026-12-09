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

/* ------------------------------------------------------------------ */
/*                         CONSTANTS AND TYPES                        */
/* ------------------------------------------------------------------ */

#define HAND_SIZE   8
#define MAX_PLAY    5
#define MAX_JOKERS  5
#define MAX_STEPS   64
#define SCREEN_W    78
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
       KB_ESC, KB_BACKSPACE, KB_TAB };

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
/*                    TERMINAL, KEYBOARD AND DRAWING                  */
/* ------------------------------------------------------------------ */

#ifndef _WIN32
static struct termios gSavedTerm;
static int gRawOn = 0;
#endif

static int gRow = 0;    /* the row the next screen line is drawn on */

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
    static const char reset[] = "\033[0m\033[?25h\n";
    ssize_t ignored;

    (void)sig;
    if (gRawOn)
        tcsetattr(STDIN_FILENO, TCSANOW, &gSavedTerm);
    ignored = write(STDOUT_FILENO, reset, sizeof(reset) - 1);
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
#ifdef _WIN32
    SetConsoleOutputCP(65001);      /* UTF-8, so the suit symbols display */
#else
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
    @return (int) the key.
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
    c = readByte(-1);
    while (c == -1)
        c = readByte(-1);

    if (c == -2)
        exit(0);

    if (c == 27)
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

/*
    This function clears the whole screen.
*/
static void clearScreen(void)
{
#ifdef _WIN32
    system("cls");
#else
    printf("\033[2J\033[H");
#endif
    fflush(stdout);
}

/* ---- Screen lines. Every screen is drawn row by row from the top, so it can
        be redrawn in place after each key press without flicker. ---- */

/*
    This function starts a new frame: draw from the top and hide the cursor.
*/
static void frameBegin(void)
{
    gRow = 0;
    iHideCursor();
}

/*
    This function ends a frame and makes sure it is shown.
*/
static void frameEnd(void)
{
    iSetColor(I_COLOR_WHITE);
    iMoveCursor(0, gRow);
    fflush(stdout);
}

/*
    This function clears the current row and puts the cursor at its start.
*/
static void rowBegin(void)
{
    iClear(0, gRow, SCREEN_W, 1);
    iSetColor(I_COLOR_WHITE);
}

/*
    This function finishes the current row.
*/
static void rowEnd(void)
{
    iSetColor(I_COLOR_WHITE);
    gRow++;
}

/*
    This function draws an empty row.
*/
static void rowBlank(void)
{
    rowBegin();
    rowEnd();
}

/*
    This function draws a row of text in one color.
    @param (int) color: an I_COLOR_ value
    @param (const char *) text: the text to show
*/
static void rowPrint(int color, const char *text)
{
    rowBegin();
    iSetColor(color);
    printf("%s", text);
    rowEnd();
}

/*
    This function draws a thick horizontal line.
*/
static void rowBorder(void)
{
    rowPrint(I_COLOR_PURPLE,
        "==============================================================================");
}

/*
    This function draws a thin horizontal line.
*/
static void rowDivider(void)
{
    rowPrint(I_COLOR_BLUE,
        "------------------------------------------------------------------------------");
}

/*
    This function draws a screen title between two thick lines.
    @param (const char *) title: the title, shown centered
*/
static void rowTitle(const char *title)
{
    rowBorder();
    rowBegin();
    iSetColor(I_COLOR_YELLOW);
    printf("%*s%s", (SCREEN_W - (int)strlen(title)) / 2, "", title);
    rowEnd();
    rowBorder();
}

/* ---- Cards on screen ---- */

enum { CELL_NORMAL = 0, CELL_CURSOR, CELL_SELECTED, CELL_BOTH, CELL_DIM,
       CELL_BLOCKED, CELL_ACTIVE };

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
    This function returns the color a suit is drawn in.
    @param (int) suit: SPADES to CLUBS
    @return (int) red for Hearts and Diamonds, white otherwise.
*/
static int suitColor(int suit)
{
    return (suit == HEARTS || suit == DIAMONDS) ? I_COLOR_RED : I_COLOR_WHITE;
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
    This function draws one card as a 5-column cell, for example "[A#] ".
    The brackets and color show its state.
    @param (Card) c: the card
    @param (int) style: a CELL_ value
    @param (int) unicode: 1 for symbols, 0 for letters
*/
static void printCardCell(Card c, int style, int unicode)
{
    const char *left;
    const char *right;
    int decorColor, bodyColor, width;

    left = " ";
    right = " ";
    decorColor = I_COLOR_WHITE;
    bodyColor = suitColor(c.suit);

    if (style == CELL_CURSOR)        { left = ">"; right = "<"; decorColor = I_COLOR_YELLOW; }
    else if (style == CELL_SELECTED) { left = "["; right = "]"; decorColor = I_COLOR_GREEN; }
    else if (style == CELL_BOTH)     { left = "{"; right = "}"; decorColor = I_COLOR_YELLOW; }
    else if (style == CELL_ACTIVE)   { left = ">"; right = "<"; decorColor = I_COLOR_GREEN; }
    else if (style == CELL_DIM || style == CELL_BLOCKED)
        bodyColor = I_COLOR_BLUE;

    iSetColor(decorColor);
    printf("%s", left);

    iSetColor(bodyColor);
    if (style == CELL_BLOCKED)
        printf("-- ");
    else
    {
        printf("%s%s", rankText(c.rank), suitText(c.suit, unicode));
        width = (int)strlen(rankText(c.rank)) + 1;
        printf("%*s", 3 - width, "");
    }

    iSetColor(decorColor);
    printf("%s", right);
    iSetColor(I_COLOR_WHITE);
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
    int sel, key, result, i;
    char line[160];

    sel = start;
    result = -2;
    clearScreen();

    while (result == -2)
    {
        frameBegin();
        rowTitle(title);
        rowBlank();
        rowPrint(I_COLOR_CYAN, subtitle);
        rowBlank();

        for (i = 0; i < count; i++)
        {
            snprintf(line, sizeof(line), "   %s %d. %s", i == sel ? ">" : " ", i + 1,
                     items[i]);
            rowPrint(i == sel ? I_COLOR_YELLOW : I_COLOR_GREEN, line);
        }

        rowBlank();
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Up/Down: move    Enter: select    1-9: quick pick    Esc: back");
        frameEnd();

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
    clearScreen();

    while (!done)
    {
        frameBegin();
        rowTitle(title);
        rowBlank();
        rowPrint(I_COLOR_CYAN, prompt);
        rowBlank();
        if (len == 0)
            snprintf(line, sizeof(line), "   > _");
        else
            snprintf(line, sizeof(line), "   > %d_", value);
        rowPrint(I_COLOR_YELLOW, line);
        snprintf(line, sizeof(line), "   (0 to %d)", maxValue);
        rowPrint(I_COLOR_BLUE, line);
        rowBlank();
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Type digits    Backspace: delete    Enter: confirm    Esc: cancel");
        frameEnd();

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

static Settings gSettings;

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
    This function writes the names of some of the held Jokers, separated by " | ".
    @param (const Session *) s: the session
    @param (int) from: first slot to include (0-based)
    @param (int) to: last slot to include (0-based, inclusive)
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
*/
static void buildJokerText(const Session *s, int from, int to, char *buf, size_t size)
{
    size_t len;
    int i, written;

    buf[0] = '\0';
    len = 0;

    for (i = from; i <= to && i < s->numJokers; i++)
    {
        written = snprintf(buf + len, size - len, "%s%s", i > from ? " | " : "",
                           jokerName(s->jokers[i]));
        if (written > 0)
            len += (size_t)written;
        if (len >= size)
            len = size - 1;
    }
}

/*
    This function shows the "how to play" screen.
*/
static void showHelp(void)
{
    static const char *lines[] = {
        " 1. Choose your Jokers. You start with 3; Settings changes that (1 to 5).",
        " 2. Enter the 8 cards you were dealt on the card grid.",
        " 3. Highlight cards and press Space to select 1 to 5 of them. The hand and",
        "    the score are previewed live as you select.",
        " 4. Press Enter to play. The score is shown step by step and added to the",
        "    running total. Then enter the cards you drew to refill your hand.",
        "",
        " SCORING   Score = Chips x Mult, starting from the poker hand's base values.",
        "  - Each scored card adds its Chips (2-10 = rank, J/Q/K = 10, Ace = 11).",
        "  - Card-level Jokers trigger right after each scored card, left to right.",
        "  - Hand-level Jokers trigger once, after all cards, left to right.",
        "  - Blueprint copies the nearest non-Blueprint Joker to its right.",
        "  - Settings: all played cards score (course spec) or only the cards that",
        "    form the hand score (real Balatro, the default).",
        "",
        " KEYS   Arrows move   Space select   Enter confirm/play   Esc back   H help"
    };
    int i, count;

    count = (int)(sizeof(lines) / sizeof(lines[0]));
    clearScreen();
    frameBegin();
    rowTitle("HOW TO PLAY");
    rowBlank();
    for (i = 0; i < count; i++)
        rowPrint(I_COLOR_WHITE, lines[i]);
    rowBlank();
    rowPrint(I_COLOR_GREEN, " Press any key to go back");
    frameEnd();
    readKey();
}

/*
    This function shows the settings screen. Up/Down picks a setting and
    Left/Right changes it.
*/
static void settingsScreen(void)
{
    int sel, key, done, i;
    char line[160];
    char value[80];

    sel = 0;
    done = 0;
    clearScreen();

    while (!done)
    {
        frameBegin();
        rowTitle("SETTINGS");
        rowBlank();

        for (i = 0; i < 6; i++)
        {
            if (i == 0)
            {
                snprintf(value, sizeof(value), "%s", gSettings.scoreAll
                    ? "All played cards score (course spec)"
                    : "Only cards in the hand score (real Balatro)");
                snprintf(line, sizeof(line), "   %s Scoring rule        < %s >", i == sel ? ">" : " ", value);
            }
            else if (i == 1)
                snprintf(line, sizeof(line), "   %s Score animation     < %s >", i == sel ? ">" : " ",
                         SPEED_NAMES[gSettings.animSpeed]);
            else if (i == 2)
                snprintf(line, sizeof(line), "   %s Card suits          < %s >", i == sel ? ">" : " ",
                         gSettings.unicode ? "Symbols (\xE2\x99\xA0 \xE2\x99\xA5 \xE2\x99\xA6 \xE2\x99\xA3)" : "Letters (S H D C)");
            else if (i == 3)
                snprintf(line, sizeof(line), "   %s Starting Jokers    < %d >", i == sel ? ">" : " ",
                         gSettings.startSlots);
            else if (i == 4)
                snprintf(line, sizeof(line), "   %s Hand sorting        < %s >", i == sel ? ">" : " ",
                         SORT_NAMES[gSettings.sortMode]);
            else
                snprintf(line, sizeof(line), "   %s Back", i == sel ? ">" : " ");

            rowPrint(i == sel ? I_COLOR_YELLOW : I_COLOR_GREEN, line);
        }

        rowBlank();
        rowPrint(I_COLOR_CYAN, " Settings apply to the next session you start (suits and animation apply at once).");
        rowBlank();
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Up/Down: choose    Left/Right: change    Esc or Enter on Back: return");
        frameEnd();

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
    scrolls, and the highlighted Joker's effect is described below it.
    @param (const char *) heading: the screen title
    @param (const char *) chosenLine: a line showing the Jokers chosen so far
    @param (int) current: the Joker highlighted first (JK_NONE for the first one)
    @return (int) the chosen Joker id, or -1 if the player pressed Esc.
*/
static int pickJoker(const char *heading, const char *chosenLine, int current)
{
    const int visible = 12;
    const int total = JK_COUNT - 1;
    int sel, top, key, result, i, idx, id;
    char line[160];
    const char *levelText;

    sel = (current >= 1 && current < JK_COUNT) ? current - 1 : 0;
    top = 0;
    result = -2;
    clearScreen();

    while (result == -2)
    {
        if (sel < top)
            top = sel;
        if (sel >= top + visible)
            top = sel - visible + 1;

        frameBegin();
        rowTitle(heading);
        rowPrint(I_COLOR_CYAN, chosenLine);

        for (i = 0; i < visible; i++)
        {
            idx = top + i;
            if (idx < total)
            {
                id = idx + 1;
                levelText = JOKER_TABLE[id].level == LEVEL_CARD ? "card-level"
                          : JOKER_TABLE[id].level == LEVEL_HAND ? "hand-level" : "special";
                snprintf(line, sizeof(line), "   %s %2d. %-18s %s", idx == sel ? ">" : " ",
                         id, JOKER_TABLE[id].name, levelText);
                rowPrint(idx == sel ? I_COLOR_YELLOW : I_COLOR_GREEN, line);
            }
            else
                rowBlank();
        }

        rowDivider();
        id = sel + 1;
        snprintf(line, sizeof(line), " %s   (%d of %d)", JOKER_TABLE[id].name, id, total);
        rowPrint(I_COLOR_YELLOW, line);
        snprintf(line, sizeof(line), " %s", JOKER_TABLE[id].desc);
        rowPrint(I_COLOR_WHITE, line);
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Up/Down: browse    Left/Right: jump 6    Enter: choose    Esc: back");
        frameEnd();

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
    char chosen[240];
    char names[200];

    s->numJokers = slots;
    for (i = 0; i < MAX_JOKERS; i++)
        s->jokers[i] = JK_NONE;

    slot = 0;
    while (slot >= 0 && slot < slots)
    {
        snprintf(heading, sizeof(heading), "SELECT JOKER FOR SLOT %d OF %d", slot + 1, slots);
        buildJokerText(s, 0, slots - 1, names, sizeof(names));
        snprintf(chosen, sizeof(chosen), " Your Jokers: %s", names);

        pick = pickJoker(heading, chosen, s->jokers[slot]);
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
    char chosen[240];
    char names[200];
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
            buildJokerText(s, 0, s->numJokers - 1, names, sizeof(names));
            snprintf(chosen, sizeof(chosen), " Your Jokers: %s", names);
            pick = pickJoker(heading, chosen, s->jokers[choice]);
            if (pick > 0)
                s->jokers[choice] = pick;
        }
        else if (choice == addIdx)
        {
            s->jokers[s->numJokers] = JK_NONE;
            s->numJokers++;
            snprintf(heading, sizeof(heading), "NEW JOKER FOR SLOT %d", s->numJokers);
            buildJokerText(s, 0, s->numJokers - 1, names, sizeof(names));
            snprintf(chosen, sizeof(chosen), " Your Jokers: %s", names);
            pick = pickJoker(heading, chosen, JK_NONE);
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

    for (i = 0; i < blockedCount; i++)
        isBlocked[blocked[i].suit][blocked[i].rank] = 1;

    selCount = 0;
    curSuit = 1;
    curRank = 2;
    done = 0;
    confirmed = 0;
    msg[0] = '\0';
    clearScreen();

    while (!done)
    {
        frameBegin();
        rowTitle(title);
        rowPrint(I_COLOR_CYAN, subtitle);
        rowBlank();

        for (suit = 1; suit <= 4; suit++)
        {
            rowBegin();
            iSetColor(suitColor(suit));
            printf("  %s ", suitText(suit, gSettings.unicode));
            for (rank = 2; rank <= 14; rank++)
            {
                if (isBlocked[suit][rank])
                    style = CELL_BLOCKED;
                else if (picked[suit][rank])
                    style = (suit == curSuit && rank == curRank) ? CELL_BOTH : CELL_SELECTED;
                else if (suit == curSuit && rank == curRank)
                    style = CELL_CURSOR;
                else if (s->used[suit][rank])
                    style = CELL_DIM;
                else
                    style = CELL_NORMAL;
                printCardCell(makeCard(rank, suit), style, gSettings.unicode);
            }
            rowEnd();
        }

        rowBlank();
        rowBegin();
        iSetColor(I_COLOR_WHITE);
        printf(" Picked %d of %d: ", selCount, need);
        for (i = 0; i < selCount; i++)
            printCardCell(sel[i], CELL_NORMAL, gSettings.unicode);
        rowEnd();
        rowPrint(I_COLOR_YELLOW, msg);
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Arrows: move   Enter/Space: pick   Backspace: undo   C: confirm   Esc: cancel");
        rowPrint(I_COLOR_BLUE, " -- = already in your hand      dim = played or discarded since the last reshuffle");
        frameEnd();

        key = readKey();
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
    This function writes one line of the score log for a step.
    @param (char *) buf: where the text is stored
    @param (size_t) size: size of buf
    @param (const Step *) st: the step
    @param (const Card *) played: the played cards
    @param (const ScoreResult *) res: the score result (for the base line)
*/
static void describeStep(char *buf, size_t size, const Step *st, const Card *played,
                         const ScoreResult *res)
{
    char card[16];
    char fx[80];

    effectText(st->fx, fx, sizeof(fx));

    if (st->kind == STEP_BASE)
        snprintf(buf, size, " %s: %d Chips x %d Mult", HAND_NAMES[res->info.hand],
                 res->baseChips, res->baseMult);
    else if (st->kind == STEP_CARD)
    {
        cardToText(card, sizeof(card), played[st->cardIdx], gSettings.unicode);
        snprintf(buf, size, " %s scores: +%d Chips", card, st->fx.addChips);
    }
    else if (st->kind == STEP_CARD_JOKER)
    {
        cardToText(card, sizeof(card), played[st->cardIdx], gSettings.unicode);
        snprintf(buf, size, "    %s%s on %s: %s", st->viaBlueprint ? "Blueprint > " : "",
                 jokerName(st->jokerId), card, fx);
    }
    else
        snprintf(buf, size, " %s%s: %s", st->viaBlueprint ? "Blueprint > " : "",
                 jokerName(st->jokerId), fx);
}

/*
    This function draws the scoring screen after a number of steps.
    @param (const Card *) played: the played cards
    @param (int) n: how many cards were played
    @param (const ScoreResult *) res: the score result
    @param (const Trace *) tr: the computation steps
    @param (int) shown: how many steps to show (1 to tr->count)
    @param (int) finished: 1 once the animation is over
    @param (int) newTotal: the running total including this hand
*/
static void drawScoring(const Card *played, int n, const ScoreResult *res,
                        const Trace *tr, int shown, int finished, int newTotal)
{
    const int logRows = 8;
    const Step *cur;
    int i, first, scoringCount, style, active;
    char line[200];

    cur = &tr->steps[shown - 1];
    active = (!finished && cur->cardIdx >= 0) ? cur->cardIdx : -1;
    scoringCount = 0;
    for (i = 0; i < n; i++)
        scoringCount += res->info.scoring[i];

    frameBegin();
    rowTitle("SCORING");

    rowBegin();
    printf(" Played : ");
    for (i = 0; i < n; i++)
    {
        if (i == active)
            style = CELL_ACTIVE;
        else if (!res->info.scoring[i])
            style = CELL_DIM;
        else
            style = finished || i < active || active < 0 ? CELL_SELECTED : CELL_NORMAL;
        printCardCell(played[i], style, gSettings.unicode);
        printf(" ");
    }
    rowEnd();

    snprintf(line, sizeof(line), " Hand   : %s   (%d of %d cards score)",
             HAND_NAMES[res->info.hand], scoringCount, n);
    rowPrint(I_COLOR_GREEN, line);
    rowPrint(I_COLOR_BLUE, scoringCount < n
        ? " Dim cards do not score: only the cards that form the hand count."
        : "");
    rowDivider();

    snprintf(line, sizeof(line), " Base   : %d Chips  x  %d Mult", res->baseChips, res->baseMult);
    rowPrint(I_COLOR_WHITE, line);
    snprintf(line, sizeof(line), " %s : %d Chips  x  %d Mult", finished ? "Final " : "Now   ",
             cur->chips, cur->mult);
    rowPrint(I_COLOR_YELLOW, line);
    rowDivider();

    first = shown > logRows ? shown - logRows : 0;
    for (i = 0; i < logRows; i++)
    {
        if (first + i < shown)
        {
            describeStep(line, sizeof(line), &tr->steps[first + i], played, res);
            rowPrint(first + i == shown - 1 ? I_COLOR_YELLOW : I_COLOR_CYAN, line);
        }
        else
            rowBlank();
    }

    rowDivider();
    if (finished)
    {
        snprintf(line, sizeof(line), " FINAL SCORE: %d x %d = %d      RUNNING TOTAL: %d",
                 res->chips, res->mult, res->score, newTotal);
        rowPrint(I_COLOR_YELLOW, line);
        rowPrint(I_COLOR_GREEN, " Press any key to continue");
    }
    else
    {
        rowBlank();
        rowPrint(I_COLOR_BLUE, " Press any key to skip the animation");
    }
    frameEnd();
}

/*
    This function shows the score of a played hand step by step.
    @param (const Card *) played: the played cards
    @param (int) n: how many cards were played
    @param (const ScoreResult *) res: the score result
    @param (const Trace *) tr: the computation steps
    @param (int) newTotal: the running total including this hand
*/
static void showScoring(const Card *played, int n, const ScoreResult *res,
                        const Trace *tr, int newTotal)
{
    int shown, ms, skipped;

    ms = SPEED_MS[gSettings.animSpeed];
    skipped = (ms == 0);
    clearScreen();

    for (shown = 1; shown <= tr->count && !skipped; shown++)
    {
        drawScoring(played, n, res, tr, shown, 0, newTotal);
        skipped = waitOrSkip(ms);
    }

    drawScoring(played, n, res, tr, tr->count, 1, newTotal);
    readKey();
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
    char line[320];
    char a[16];
    char b[16];
    char names[200];
    int key, result, i, n, needClear, nb, style;

    result = 0;
    needClear = 1;

    while (result == 0)
    {
        if (needClear)
        {
            clearScreen();
            needClear = 0;
        }

        n = 0;
        for (i = 0; i < s->handCount; i++)
            if (selected[i] && n < MAX_PLAY)
                played[n++] = s->hand[i];
        if (n > 0)
            calculateScore(played, n, s->jokers, s->numJokers, gSettings.scoreAll, &res, NULL);

        frameBegin();
        rowTitle("YOUR HAND");

        snprintf(line, sizeof(line), " Total: %d     Money: $%d     Deck: %d cards left     Hands played: %d",
                 s->total, s->money, deckLeft(s), s->rounds);
        rowPrint(I_COLOR_YELLOW, line);

        buildJokerText(s, 0, 2, names, sizeof(names));
        snprintf(line, sizeof(line), " Jokers : %s", names);
        rowPrint(I_COLOR_CYAN, line);
        buildJokerText(s, 3, 4, names, sizeof(names));
        if (s->numJokers > 3)
        {
            snprintf(line, sizeof(line), "          %s", names);
            rowPrint(I_COLOR_CYAN, line);
        }
        else
            rowBlank();
        rowDivider();

        snprintf(line, sizeof(line), " Hand (%d/%d)      sorted by: %s", s->handCount, HAND_SIZE,
                 SORT_NAMES[gSettings.sortMode]);
        rowPrint(I_COLOR_WHITE, line);

        rowBegin();
        printf(" ");
        for (i = 0; i < s->handCount; i++)
        {
            if (i == *cursor && selected[i])
                style = CELL_BOTH;
            else if (i == *cursor)
                style = CELL_CURSOR;
            else if (selected[i])
                style = CELL_SELECTED;
            else
                style = CELL_NORMAL;
            printCardCell(s->hand[i], style, gSettings.unicode);
            printf(" ");
        }
        rowEnd();
        rowBlank();
        rowDivider();

        if (n > 0)
        {
            nb = 0;
            for (i = 0; i < n; i++)
                nb += res.info.scoring[i];
            snprintf(line, sizeof(line), " Selected %d/%d: %s     (%d card%s score)", n, MAX_PLAY,
                     HAND_NAMES[res.info.hand], nb, nb == 1 ? "" : "s");
            rowPrint(I_COLOR_GREEN, line);
            snprintf(line, sizeof(line), " Base %d x %d   ->   Final %d x %d   =   %d",
                     res.baseChips, res.baseMult, res.chips, res.mult, res.score);
            rowPrint(I_COLOR_YELLOW, line);
        }
        else
        {
            rowPrint(I_COLOR_WHITE, " Select 1 to 5 cards with Space to preview the hand and score.");
            rowBlank();
        }

        rowPrint(I_COLOR_RED, notice);
        rowDivider();
        rowPrint(I_COLOR_WHITE, " Left/Right: move  Space: select  Enter: PLAY  D: discard  E: fix a card");
        snprintf(line, sizeof(line), " S: sort (%s)  J: Jokers  N: draw cards  M or Esc: menu  H: help",
                 SORT_NAMES[gSettings.sortMode]);
        rowPrint(I_COLOR_WHITE, line);
        frameEnd();

        key = readKey();
        notice[0] = '\0';

        if (key == KB_LEFT && s->handCount > 0)
            *cursor = (*cursor + s->handCount - 1) % s->handCount;
        else if (key == KB_RIGHT && s->handCount > 0)
            *cursor = (*cursor + 1) % s->handCount;
        else if (key == ' ' && s->handCount > 0)
        {
            if (selected[*cursor])
                selected[*cursor] = 0;
            else if (n >= MAX_PLAY)
                snprintf(notice, noticeSize, " You can play or discard at most 5 cards.");
            else
                selected[*cursor] = 1;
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
            needClear = 1;
        }
        else if (key == 'J')
        {
            editJokers(s);
            needClear = 1;
        }
        else if (key == 'N')
        {
            if (s->handCount < HAND_SIZE)
                result = ACT_DRAW;
            else
                snprintf(notice, noticeSize, " Your hand is already full.");
        }
        else if (key == 'H')
        {
            showHelp();
            needClear = 1;
        }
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
                showScoring(played, n, &res, &trace, newTotal);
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
    char line[100];

    sel = 0;
    result = -2;
    clearScreen();

    while (result == -2)
    {
        frameBegin();
        rowBlank();
        rowPrint(I_COLOR_YELLOW, " ____      _     _         _     _____  ____    ___  ");
        rowPrint(I_COLOR_YELLOW, "| __ )    / \\   | |       / \\   |_   _||  _ \\  / _ \\ ");
        rowPrint(I_COLOR_YELLOW, "|  _ \\   / _ \\  | |      / _ \\    | |  | |_) || | | |");
        rowPrint(I_COLOR_YELLOW, "| |_) | / ___ \\ | |___  / ___ \\   | |  |  _ < | |_| |");
        rowPrint(I_COLOR_YELLOW, "|____/ /_/   \\_\\|_____|/_/   \\_\\  |_|  |_| \\_\\ \\___/ ");
        rowBlank();
        rowPrint(I_COLOR_CYAN, "                     A S S I S T");
        rowPrint(I_COLOR_CYAN, "      - THE POKER SCORING COMPANION  |  ENHANCED EDITION -");
        rowBorder();

        for (i = 0; i < 4; i++)
        {
            snprintf(line, sizeof(line), "                     %s  %s", i == sel ? ">" : " ", items[i]);
            rowPrint(i == sel ? I_COLOR_YELLOW : I_COLOR_GREEN, line);
        }

        rowBorder();
        rowPrint(I_COLOR_WHITE, " Up/Down: move    Enter: select    1-4: quick pick    Esc: exit");
        frameEnd();

        key = readKey();
        if (key == KB_UP)
            sel = (sel + 3) % 4;
        else if (key == KB_DOWN)
            sel = (sel + 1) % 4;
        else if (key == KB_ENTER)
            result = sel;
        else if (key == KB_ESC)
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

    clearScreen();
    iSetColor(I_COLOR_CYAN);
    printf("\n  Thanks for using Balatro Assist. Good luck on your run!\n\n");
    iSetColor(I_COLOR_WHITE);
    iShowCursor();

    return 0;
}
