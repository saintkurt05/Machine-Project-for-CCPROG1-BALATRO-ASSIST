/*
    Unit tests for the scoring engine of Balatro Assist (Enhanced Edition).
    Build and run from the project folder:   make test
    The engine is pure logic, so it can be tested without touching the terminal.
*/
#define main app_main
#include "../balatro_assist_v2.c"
#undef main

static int gChecks = 0;
static int gFailed = 0;

static void check(int ok, const char *what)
{
    gChecks++;
    if (!ok)
    {
        gFailed++;
        if (gFailed <= 25)
            printf("FAIL: %s\n", what);
    }
}

/* "9S" style shorthand: rank char(s) + suit letter. */
static Card C(const char *s)
{
    int len = (int)strlen(s), rank, suit;
    char r = s[0];
    char su = s[len - 1];

    if (len == 3) rank = 10;
    else if (r == 'J') rank = 11;
    else if (r == 'Q') rank = 12;
    else if (r == 'K') rank = 13;
    else if (r == 'A') rank = 14;
    else rank = r - '0';

    suit = su == 'S' ? SPADES : su == 'H' ? HEARTS : su == 'D' ? DIAMONDS : CLUBS;
    return makeCard(rank, suit);
}

/* ---------- 1. The five worked examples from the course spec ---------- */
static void testSpecExamples(void)
{
    ScoreResult r;
    Trace t;
    Card e1[5] = {C("9S"), C("9H"), C("KD"), C("KC"), C("4H")};
    int j1[3] = {JK_JOKER, JK_SCARY_FACE, JK_EVEN_STEVEN};
    Card e2[5] = {C("3H"), C("6H"), C("8H"), C("JH"), C("KH")};
    int j2[3] = {JK_LUSTY, JK_TRIO, JK_MAD};
    Card e3[5] = {C("8S"), C("8H"), C("8D"), C("8C"), C("2H")};
    int j3[3] = {JK_EVEN_STEVEN, JK_DUO, JK_TRIO};
    Card e4[5] = {C("4D"), C("5D"), C("6D"), C("7D"), C("8D")};
    int j4[3] = {JK_BLUEPRINT, JK_WALKIE_TALKIE, JK_GREEDY};
    Card e5[5] = {C("2S"), C("5H"), C("9D"), C("JC"), C("AH")};
    int j5[3] = {JK_JOKER, JK_JOLLY, JK_DUO};

    calculateScore(e1, 5, j1, 3, 1, &r, NULL);
    check(r.info.hand == TWO_PAIR && r.chips == 122 && r.mult == 10 && r.score == 1220, "spec example 1 (Two Pair) = 1220");
    calculateScore(e2, 5, j2, 3, 1, &r, NULL);
    check(r.info.hand == FLUSH && r.chips == 72 && r.mult == 19 && r.score == 1368, "spec example 2 (Flush) = 1368");
    calculateScore(e3, 5, j3, 3, 1, &r, NULL);
    check(r.info.hand == FOUR_OF_A_KIND && r.chips == 94 && r.mult == 162 && r.score == 15228, "spec example 3 (Four of a Kind) = 15228");
    calculateScore(e4, 5, j4, 3, 1, &r, &t);
    check(r.info.hand == STRAIGHT_FLUSH && r.chips == 150 && r.mult == 31 && r.score == 4650, "spec example 4 (Straight Flush, Blueprint) = 4650");
    check(t.count == 13, "example 4 trace has 13 steps (base + 5 cards + 7 triggers)");
    check(t.steps[t.count - 1].chips == 150 && t.steps[t.count - 1].mult == 31, "example 4 trace ends on the final Chips and Mult");
    calculateScore(e5, 5, j5, 3, 1, &r, NULL);
    check(r.info.hand == HIGH_CARD && r.chips == 42 && r.mult == 5 && r.score == 210, "spec example 5 (High Card) = 210");
}

/* ---------- 2. Independent reference for hand detection ---------- */
static int refHand(const Card *c, int n)
{
    int cnt[15] = {0}, i, k, nr = 0, groups[5] = {0}, ng = 0;
    int flush = (n == 5), straight = 0;

    for (i = 0; i < n; i++) cnt[c[i].rank]++;
    for (i = 1; i < n; i++) if (c[i].suit != c[0].suit) flush = 0;
    for (i = 2; i <= 14; i++)
    {
        if (cnt[i] > 0) { nr++; groups[ng++] = cnt[i]; }
    }
    if (n == 5 && nr == 5)
    {
        for (k = 1; k <= 10 && !straight; k++)   /* k = 1 means Ace low */
        {
            int ok = 1;
            for (i = 0; i < 5; i++)
            {
                int need = k + i;
                if (need == 1) need = 14;
                if (!cnt[need]) ok = 0;
            }
            if (ok) straight = 1;
        }
    }
    /* sort groups descending */
    for (i = 0; i < ng; i++)
        for (k = i + 1; k < ng; k++)
            if (groups[k] > groups[i]) { int t = groups[i]; groups[i] = groups[k]; groups[k] = t; }

    if (straight && flush) return STRAIGHT_FLUSH;
    if (groups[0] == 4) return FOUR_OF_A_KIND;
    if (groups[0] == 3 && ng > 1 && groups[1] == 2) return FULL_HOUSE;
    if (flush) return FLUSH;
    if (straight) return STRAIGHT;
    if (groups[0] == 3) return THREE_OF_A_KIND;
    if (groups[0] == 2 && ng > 1 && groups[1] == 2) return TWO_PAIR;
    if (groups[0] == 2) return PAIR;
    return HIGH_CARD;
}

/* Which cards score in real Balatro, written from the game's rules. */
static void refScoring(const Card *c, int n, int hand, int scoreAll, int *out)
{
    int cnt[15] = {0}, i, hi = 0;

    for (i = 0; i < n; i++) cnt[c[i].rank]++;
    for (i = 0; i < n; i++) if (c[i].rank > c[hi].rank) hi = i;

    for (i = 0; i < n; i++)
    {
        if (scoreAll) out[i] = 1;
        else if (hand == HIGH_CARD) out[i] = (i == hi);
        else if (hand == PAIR || hand == TWO_PAIR) out[i] = cnt[c[i].rank] == 2;
        else if (hand == THREE_OF_A_KIND) out[i] = cnt[c[i].rank] == 3;
        else if (hand == FOUR_OF_A_KIND) out[i] = cnt[c[i].rank] == 4;
        else out[i] = 1;
    }
}

static Card gDeck[52];

static void checkOneHand(const Card *c, int n, long *bad)
{
    HandInfo info;
    int ref, i, sc[5], mode, ok = 1;

    ref = refHand(c, n);
    for (mode = 0; mode <= 1; mode++)
    {
        analyzeHand(c, n, mode, &info);
        refScoring(c, n, ref, mode, sc);
        if (info.hand != ref) ok = 0;
        for (i = 0; i < n; i++) if (info.scoring[i] != sc[i]) ok = 0;
        for (i = n; i < MAX_PLAY; i++) if (info.scoring[i] != 0) ok = 0;
    }
    if (!ok && *bad < 5)
        printf("  mismatch on %d-card hand starting %d/%d\n", n, c[0].rank, c[0].suit);
    if (!ok) (*bad)++;
}

static void testAllHands(void)
{
    int a, b, c, d, e, n = 0, suit, rank;
    long bad = 0, total = 0;
    Card h[5];

    for (suit = 1; suit <= 4; suit++)
        for (rank = 2; rank <= 14; rank++)
            gDeck[n++] = makeCard(rank, suit);

    for (a = 0; a < 52; a++) { h[0] = gDeck[a]; checkOneHand(h, 1, &bad); total++;
     for (b = a + 1; b < 52; b++) { h[1] = gDeck[b]; checkOneHand(h, 2, &bad); total++;
      for (c = b + 1; c < 52; c++) { h[2] = gDeck[c]; checkOneHand(h, 3, &bad); total++;
       for (d = c + 1; d < 52; d++) { h[3] = gDeck[d]; checkOneHand(h, 4, &bad); total++;
        for (e = d + 1; e < 52; e++) { h[4] = gDeck[e]; checkOneHand(h, 5, &bad); total++; } } } } }

    printf("  hand detection + scoring cards: %ld hands (1 to 5 cards), %ld mismatches\n", total, bad);
    check(bad == 0, "hand detection and scoring-card selection match the reference for every possible hand");
}

/* ---------- 3. Poker hand frequencies must match real poker ---------- */
static void testFrequencies(void)
{
    int a, b, c, d, e, n = 0, suit, rank;
    long freq[10] = {0};
    Card h[5];
    HandInfo info;

    for (suit = 1; suit <= 4; suit++)
        for (rank = 2; rank <= 14; rank++)
            gDeck[n++] = makeCard(rank, suit);

    for (a = 0; a < 52; a++) for (b = a + 1; b < 52; b++) for (c = b + 1; c < 52; c++)
     for (d = c + 1; d < 52; d++) for (e = d + 1; e < 52; e++)
     {
         h[0] = gDeck[a]; h[1] = gDeck[b]; h[2] = gDeck[c]; h[3] = gDeck[d]; h[4] = gDeck[e];
         analyzeHand(h, 5, 0, &info);
         freq[info.hand]++;
     }

    /* Known counts of 5-card hands (royal flushes are inside Straight Flush). */
    check(freq[STRAIGHT_FLUSH] == 40, "40 straight flushes");
    check(freq[FOUR_OF_A_KIND] == 624, "624 four of a kind");
    check(freq[FULL_HOUSE] == 3744, "3744 full houses");
    check(freq[FLUSH] == 5108, "5108 flushes");
    check(freq[STRAIGHT] == 10200, "10200 straights");
    check(freq[THREE_OF_A_KIND] == 54912, "54912 three of a kind");
    check(freq[TWO_PAIR] == 123552, "123552 two pair");
    check(freq[PAIR] == 1098240, "1098240 pair");
    check(freq[HIGH_CARD] == 1302540, "1302540 high card");
}

/* ---------- 4. "Contains" flags used by the hand-level Jokers ---------- */
static void testContains(void)
{
    HandInfo i;
    Card fh[5] = {C("7S"), C("7H"), C("7D"), C("KC"), C("KH")};
    Card fk[5] = {C("8S"), C("8H"), C("8D"), C("8C"), C("2H")};
    Card sf[5] = {C("AS"), C("2S"), C("3S"), C("4S"), C("5S")};
    Card tp[5] = {C("9S"), C("9H"), C("KD"), C("KC"), C("4H")};
    Card ac[5] = {C("10S"), C("JH"), C("QD"), C("KC"), C("AH")};

    analyzeHand(fh, 5, 0, &i);
    check(i.containsPair && i.containsTwoPair && i.containsThree && !i.containsFour, "Full House contains Pair, Two Pair and Three");
    analyzeHand(fk, 5, 0, &i);
    check(i.containsPair && !i.containsTwoPair && i.containsThree && i.containsFour, "Four of a Kind contains Pair, Three, Four but not Two Pair");
    analyzeHand(sf, 5, 0, &i);
    check(i.hand == STRAIGHT_FLUSH && i.containsStraight && i.containsFlush, "Ace-low straight flush contains Straight and Flush");
    analyzeHand(tp, 5, 0, &i);
    check(i.containsPair && i.containsTwoPair && !i.containsThree, "Two Pair contains Pair and Two Pair only");
    analyzeHand(ac, 5, 0, &i);
    check(i.hand == STRAIGHT && i.containsStraight && !i.containsFlush, "Ace-high straight (10-J-Q-K-A)");
}

/* ---------- 5. Every Joker, with hand-calculated scores ---------- */
typedef struct { const char *name; const char *cards; int jokers[5]; int numJokers; int scoreAll; int expect; } JokerCase;

static int parseCards(const char *s, Card *out)
{
    char buf[64], *tok;
    int n = 0;
    snprintf(buf, sizeof(buf), "%s", s);
    tok = strtok(buf, " ");
    while (tok) { out[n++] = C(tok); tok = strtok(NULL, " "); }
    return n;
}

static void testJokers(void)
{
    static const JokerCase cases[] = {
        /* Pair 5D 5H 9D KD 2C: base 10x2, scoring cards are the two 5s -> 20 chips */
        {"Greedy only scores the 5D (KD and 9D do not score)", "5D 5H 9D KD 2C", {JK_GREEDY}, 1, 0, 20 * 5},
        {"Lusty on the 5H",                                      "5D 5H 9D KD 2C", {JK_LUSTY}, 1, 0, 20 * 5},
        {"Wrathful: no spade",                                   "5D 5H 9D KD 2C", {JK_WRATHFUL}, 1, 0, 20 * 2},
        {"Gluttonous: club 2C does not score",                   "5D 5H 9D KD 2C", {JK_GLUTTONOUS}, 1, 0, 20 * 2},
        {"Scary Face: K does not score in real mode",            "5D 5H 9D KD 2C", {JK_SCARY_FACE}, 1, 0, 20 * 2},
        {"Scary Face: K scores when all cards score",            "5D 5H 9D KD 2C", {JK_SCARY_FACE}, 1, 1, 71 * 2},
        {"Odd Todd on two 5s",                                   "5D 5H 9D KD 2C", {JK_ODD_TODD}, 1, 0, 82 * 2},
        {"Fibonacci on two 5s",                                  "5D 5H 9D KD 2C", {JK_FIBONACCI}, 1, 0, 20 * 18},
        {"Scholar: no Aces",                                     "5D 5H 9D KD 2C", {JK_SCHOLAR}, 1, 0, 20 * 2},
        {"Even Steven: 2C scores only in spec mode (2 -> +4)",   "5D 5H 9D KD 2C", {JK_EVEN_STEVEN}, 1, 1, 41 * 6},
        {"Walkie Talkie: no 4 or 10",                            "5D 5H 9D KD 2C", {JK_WALKIE_TALKIE}, 1, 0, 20 * 2},
        /* Two Pair AS AH KD KC 4H: base 20x2, scoring = 4 cards -> 20 + 11+11+10+10 = 62 */
        {"Scholar: two Aces",                                    "AS AH KD KC 4H", {JK_SCHOLAR}, 1, 0, 102 * 10},
        {"Photograph: first scoring face card (KD) x2",          "AS AH KD KC 4H", {JK_PHOTOGRAPH}, 1, 0, 62 * 4},
        {"Blueprint + Photograph: both trigger on KD",           "AS AH KD KC 4H", {JK_BLUEPRINT, JK_PHOTOGRAPH}, 2, 0, 62 * 8},
        {"Fibonacci on both Aces",                               "AS AH KD KC 4H", {JK_FIBONACCI}, 1, 0, 62 * 18},
        {"Mad Joker",                                            "AS AH KD KC 4H", {JK_MAD}, 1, 0, 62 * 12},
        {"Clever Joker",                                         "AS AH KD KC 4H", {JK_CLEVER}, 1, 0, 142 * 2},
        {"The Duo",                                              "AS AH KD KC 4H", {JK_DUO}, 1, 0, 62 * 4},
        {"Jolly Joker",                                          "AS AH KD KC 4H", {JK_JOLLY}, 1, 0, 62 * 10},
        {"Sly Joker",                                            "AS AH KD KC 4H", {JK_SLY}, 1, 0, 112 * 2},
        {"Half Joker: five cards, no effect",                    "AS AH KD KC 4H", {JK_HALF}, 1, 0, 62 * 2},
        /* Three of a Kind 7S 7H 7D (3 cards): base 30x3, chips 30+21 = 51 */
        {"Half Joker with 3 cards",                              "7S 7H 7D", {JK_HALF}, 1, 0, 51 * 23},
        {"The Trio",                                             "7S 7H 7D", {JK_TRIO}, 1, 0, 51 * 9},
        {"Zany Joker",                                           "7S 7H 7D", {JK_ZANY}, 1, 0, 51 * 15},
        {"Wily Joker",                                           "7S 7H 7D", {JK_WILY}, 1, 0, 151 * 3},
        {"The Duo on three of a kind",                           "7S 7H 7D", {JK_DUO}, 1, 0, 51 * 6},
        {"The Family: needs four of a kind",                     "7S 7H 7D", {JK_FAMILY}, 1, 0, 51 * 3},
        {"Abstract Joker with 3 Jokers (+9) plus two Jokers",    "7S 7H 7D", {JK_ABSTRACT, JK_JOKER, JK_JOKER}, 3, 0, 51 * 20},
        /* Straight 5S 6H 7D 8C 9S: base 30x4, chips 30+35 = 65 */
        {"Crazy Joker",                                          "5S 6H 7D 8C 9S", {JK_CRAZY}, 1, 0, 65 * 16},
        {"Devious Joker",                                        "5S 6H 7D 8C 9S", {JK_DEVIOUS}, 1, 0, 165 * 4},
        {"The Order",                                            "5S 6H 7D 8C 9S", {JK_ORDER}, 1, 0, 65 * 12},
        {"Droll Joker: not a flush",                             "5S 6H 7D 8C 9S", {JK_DROLL}, 1, 0, 65 * 4},
        /* Flush 2H 5H 9H JH KH: base 35x4, chips 35+2+5+9+10+10 = 71 */
        {"Droll Joker",                                          "2H 5H 9H JH KH", {JK_DROLL}, 1, 0, 71 * 14},
        {"Crafty Joker",                                         "2H 5H 9H JH KH", {JK_CRAFTY}, 1, 0, 151 * 4},
        {"The Tribe",                                            "2H 5H 9H JH KH", {JK_TRIBE}, 1, 0, 71 * 8},
        /* Straight Flush 4D..8D: contains both */
        {"Straight Flush with Crazy + Droll",                    "4D 5D 6D 7D 8D", {JK_CRAZY, JK_DROLL}, 2, 0, 130 * 30},
        /* Four of a Kind 8S 8H 8D 8C 2H: real mode scores the four 8s: 60+32 = 92 */
        {"The Family on Four of a Kind (real mode)",             "8S 8H 8D 8C 2H", {JK_FAMILY}, 1, 0, 92 * 28},
        {"Jolly Joker on Four of a Kind",                        "8S 8H 8D 8C 2H", {JK_JOLLY}, 1, 0, 92 * 15},
        {"Zany Joker on Four of a Kind",                         "8S 8H 8D 8C 2H", {JK_ZANY}, 1, 0, 92 * 19},
        {"Mad Joker: Four of a Kind is not a Two Pair",          "8S 8H 8D 8C 2H", {JK_MAD}, 1, 0, 92 * 7},
        /* Full House 7S 7H 7D KC KH: 40x4, all score, 40+21+20 = 81 */
        {"Mad Joker on Full House",                              "7S 7H 7D KC KH", {JK_MAD}, 1, 0, 81 * 14},
        {"The Trio on Full House",                               "7S 7H 7D KC KH", {JK_TRIO}, 1, 0, 81 * 12},
        {"The Duo on Full House",                                "7S 7H 7D KC KH", {JK_DUO}, 1, 0, 81 * 8},
        /* Small hands */
        {"High Card AS: only one card, Half Joker",              "AS", {JK_HALF}, 1, 0, 16 * 21},
        {"Pair of 2s with Half Joker",                           "2S 2H", {JK_HALF}, 1, 0, 14 * 22},
        /* Joker order matters */
        {"Duo then Joker: (2x2)+4",                              "5D 5H 9D KD 2C", {JK_DUO, JK_JOKER}, 2, 0, 20 * 8},
        {"Joker then Duo: (2+4)x2",                              "5D 5H 9D KD 2C", {JK_JOKER, JK_DUO}, 2, 0, 20 * 12},
        /* Blueprint chains */
        {"Blueprint copies Joker",                               "7S 7H 7D", {JK_BLUEPRINT, JK_JOKER}, 2, 0, 51 * 11},
        {"Blueprint, Blueprint, Joker: both copy Joker",         "7S 7H 7D", {JK_BLUEPRINT, JK_BLUEPRINT, JK_JOKER}, 3, 0, 51 * 15},
        {"Joker then Blueprint: nothing to copy",                "7S 7H 7D", {JK_JOKER, JK_BLUEPRINT}, 2, 0, 51 * 7},
        {"Blueprint copies Abstract (2 Jokers: +6 twice)",       "7S 7H 7D", {JK_BLUEPRINT, JK_ABSTRACT}, 2, 0, 51 * 15},
        {"Five Jokers: Blueprint x4 then Duo = five x2 triggers",  "5D 5H 9D KD 2C", {JK_BLUEPRINT, JK_BLUEPRINT, JK_BLUEPRINT, JK_BLUEPRINT, JK_DUO}, 5, 0, 20 * 64},
        {"No Jokers at all",                                     "5D 5H 9D KD 2C", {JK_NONE}, 0, 0, 20 * 2}
    };
    int count = (int)(sizeof(cases) / sizeof(cases[0])), i;
    Card cards[5];
    ScoreResult r;

    for (i = 0; i < count; i++)
    {
        int n = parseCards(cases[i].cards, cards);
        calculateScore(cards, n, cases[i].jokers, cases[i].numJokers, cases[i].scoreAll, &r, NULL);
        if (r.score != cases[i].expect)
            printf("  %s: got %d, expected %d\n", cases[i].name, r.score, cases[i].expect);
        check(r.score == cases[i].expect, cases[i].name);
    }
    printf("  %d hand-calculated Joker cases\n", count);
}

/* ---------- 6. Small helpers ---------- */
static void testHelpers(void)
{
    int jk[5] = {JK_BLUEPRINT, JK_BLUEPRINT, JK_BLUEPRINT, JK_GREEDY, JK_BLUEPRINT};
    Card hand[5] = {C("2S"), C("KH"), C("5D"), C("KS"), C("9C")};
    int i, ordered = 1;

    check(resolveJoker(jk, 5, 0) == JK_GREEDY, "Blueprint chain resolves to the first non-Blueprint on its right");
    check(resolveJoker(jk, 5, 2) == JK_GREEDY, "Blueprint next to a Joker copies it");
    check(resolveJoker(jk, 5, 4) == JK_NONE, "Blueprint in the last slot does nothing");
    check(resolveJoker(jk, 5, 3) == JK_GREEDY, "A normal Joker resolves to itself");

    check(getInterest(0) == 0 && getInterest(4) == 0 && getInterest(5) == 1 &&
          getInterest(24) == 4 && getInterest(25) == 5 && getInterest(500) == 5, "interest is $1 per $5, capped at $5");
    check(addToTotal(10, 5) == 15 && addToTotal(MAX_TOTAL - 1, 100) == MAX_TOTAL, "running total saturates instead of overflowing");

    sortHand(hand, 5, 0);
    for (i = 1; i < 5; i++) if (hand[i - 1].rank < hand[i].rank) ordered = 0;
    check(ordered && hand[0].rank == 13 && hand[0].suit == SPADES, "sort by rank: highest first, spades before hearts");
    sortHand(hand, 5, 1);
    check(hand[0].suit == SPADES && hand[1].suit == SPADES && hand[4].suit == CLUBS, "sort by suit groups the suits");
    check(getCardChips(2) == 2 && getCardChips(10) == 10 && getCardChips(11) == 10 && getCardChips(13) == 10 && getCardChips(14) == 11, "card chip values");
}

int main(void)
{
    printf("Running engine tests...\n");
    testSpecExamples();
    testContains();
    testJokers();
    testHelpers();
    testAllHands();
    testFrequencies();
    printf("%d checks, %d failed\n", gChecks, gFailed);
    printf(gFailed == 0 ? "ALL PASSED\n" : "SOME TESTS FAILED\n");
    return gFailed != 0;
}
