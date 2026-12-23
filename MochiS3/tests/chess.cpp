// Chess rules (known move counts) and the player: c++ -std=c++11 -O2 tests/chess.cpp -o /tmp/chess-test && /tmp/chess-test
#include "../src/chess.h"
#include <assert.h>
#include <stdio.h>
using namespace chess;
static long perft(const Pos &p, int d) {
  Move m[MAX_MOVES];
  int n = legal(p, m);
  if (d == 1)
    return n;
  long t = 0;
  for (int i = 0; i < n; i++) {
    Pos q = p;
    apply(q, m[i]);
    t += perft(q, d - 1);
  }
  return t;
}
static void count(const char *fen, int d, long want) {
  Pos p;
  assert(fromFen(p, fen));
  long got = perft(p, d);
  printf("depth %d: %ld (expected %ld)\n", d, got, want);
  assert(got == want);
}
static uint32_t seed = 1;
static uint32_t rnd() { return seed = seed * 1664525u + 1013904223u, seed >> 8; }
static uint32_t budget;
static bool up() { return budget ? --budget == 0 : false; }
static Move lists[Player::PLIES][MAX_MOVES];
static Player pl;
static Move play(const char *fen, int level) {
  Pos p;
  assert(fromFen(p, fen));
  Move m;
  budget = 400;
  assert(pl.best(p, level, rnd, nullptr, 0, m));
  return m;
}
static int game(int white, int black) { // 1 white wins, -1 black, 0 draw
  static Pos past[400];
  Pos p;
  start(p);
  for (int n = 0; n < 300; n++) {
    Move m[MAX_MOVES];
    if (!legal(p, m))
      return inCheck(p, p.side) ? -p.side : 0;
    if (p.half >= 100 || bareDraw(p))
      return 0;
    past[n] = p;
    Move b;
    budget = 60;
    assert(pl.best(p, p.side > 0 ? white : black, rnd, past, n, b));
    apply(p, b);
  }
  return 0;
}
int main() {
  count("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq -", 4, 197281);
  count("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq -", 3, 97862);
  count("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - -", 5, 674624);
  count("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq -", 4, 422333);
  count("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ -", 3, 62379);
  pl.lists = lists;
  pl.timeUp = up;
  Move m = play("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - -", 3); // mate in one: a1a8
  assert(m.from == 56 && m.to == 0);
  m = play("k7/8/8/3q4/4P3/8/8/K7 w - -", 3); // takes the queen
  assert(m.from == 36 && m.to == 27);
  m = play("k7/8/8/3q4/4P3/8/8/K7 w - -", 2);
  assert(m.to == 27);
  int hard = 0, easy = 0;
  for (int g = 0; g < 10; g++) {
    int r = game(g & 1 ? 3 : 1, g & 1 ? 1 : 3) * (g & 1 ? 1 : -1);
    hard += r > 0;
    easy += r < 0;
  }
  printf("hard beats easy %d : %d in 10 games\n", hard, easy);
  assert(hard >= 7);
  puts("chess tests passed");
}
