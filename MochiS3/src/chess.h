#pragma once
// Chess rules and a small chess player. Pure logic: tested on a computer by tests/chess.cpp.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace chess {
enum { P = 1, N, B, R, Q, K }; // white pieces are positive, black negative
struct Move {
  uint8_t from = 0, to = 0;
  int8_t promo = 0;
};
struct Pos {
  int8_t b[64];     // square 0 = a8, 7 = h8, 56 = a1, 63 = h1
  int8_t side = 1;  // 1 white to move, -1 black
  uint8_t castle = 15; // 1 K, 2 Q, 4 k, 8 q
  int8_t ep = -1;   // square behind a pawn that just moved two
  uint8_t half = 0; // half moves since a capture or pawn move
};
static const int MAX_MOVES = 220;

inline bool fromFen(Pos &p, const char *f) {
  memset(p.b, 0, 64);
  int s = 0;
  for (; *f && *f != ' '; f++) {
    if (*f == '/')
      continue;
    if (*f >= '1' && *f <= '8') {
      s += *f - '0';
      continue;
    }
    static const char L[] = "pnbrqk";
    char low = *f | 32;
    const char *k = strchr(L, low);
    if (!k || s > 63)
      return false;
    p.b[s++] = int8_t((k - L + 1) * (*f == low ? -1 : 1));
  }
  if (s != 64 || !*f)
    return false;
  p.side = f[1] == 'w' ? 1 : -1;
  p.castle = 0;
  p.ep = -1;
  p.half = 0;
  for (f += 3; *f && *f != ' '; f++)
    p.castle |= *f == 'K' ? 1 : *f == 'Q' ? 2 : *f == 'k' ? 4 : *f == 'q' ? 8 : 0;
  if (*f == ' ' && f[1] >= 'a' && f[1] <= 'h')
    p.ep = int8_t((8 - (f[2] - '0')) * 8 + f[1] - 'a');
  return true;
}
inline void start(Pos &p) { fromFen(p, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq -"); }

static const int8_t DIRS[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
static const int8_t JUMPS[8][2] = {{1, 2}, {2, 1}, {-1, 2}, {-2, 1}, {1, -2}, {2, -1}, {-1, -2}, {-2, -1}};
inline bool on(int x, int y) { return x >= 0 && x < 8 && y >= 0 && y < 8; }

inline bool attacked(const Pos &p, int sq, int by) { // by: the attacking side
  int x = sq & 7, y = sq >> 3;
  for (int dx = -1; dx <= 1; dx += 2)
    if (on(x + dx, y + by) && p.b[(y + by) * 8 + x + dx] == by * P)
      return true;
  for (auto &j : JUMPS)
    if (on(x + j[0], y + j[1]) && p.b[(y + j[1]) * 8 + x + j[0]] == by * N)
      return true;
  for (int d = 0; d < 8; d++)
    for (int n = 1, cx = x + DIRS[d][0], cy = y + DIRS[d][1]; on(cx, cy); n++, cx += DIRS[d][0], cy += DIRS[d][1]) {
      int q = p.b[cy * 8 + cx] * by;
      if (!q)
        continue;
      if (q == Q || (q == K && n == 1) || (q == R && d < 4) || (q == B && d >= 4))
        return true;
      break;
    }
  return false;
}
inline int kingSq(const Pos &p, int side) {
  for (int i = 0; i < 64; i++)
    if (p.b[i] == side * K)
      return i;
  return -1;
}
inline bool inCheck(const Pos &p, int side) {
  int k = kingSq(p, side);
  return k >= 0 && attacked(p, k, -side);
}

// Moves by the rules of the pieces; the king may still be left in check.
inline int pseudo(const Pos &p, Move *out, bool captures = false) {
  int n = 0, s = p.side;
  auto add = [&](int f, int t, int pr = 0) {
    if (n < MAX_MOVES) {
      out[n].from = uint8_t(f);
      out[n].to = uint8_t(t);
      out[n++].promo = int8_t(pr);
    }
  };
  for (int f = 0; f < 64; f++) {
    int k = p.b[f] * s;
    if (k <= 0)
      continue;
    int x = f & 7, y = f >> 3;
    if (k == P) {
      int ny = y - s;
      if (!on(x, ny))
        continue;
      auto pawn = [&](int t) {
        if (ny == 0 || ny == 7) {
          add(f, t, Q);
          if (!captures)
            for (int pr = N; pr <= R; pr++)
              add(f, t, pr);
        } else
          add(f, t);
      };
      int t = ny * 8 + x;
      if (!p.b[t]) {
        if (!captures || ny == 0 || ny == 7)
          pawn(t);
        if (!captures && y == (s > 0 ? 6 : 1) && !p.b[t - 8 * s])
          add(f, t - 8 * s);
      }
      for (int dx = -1; dx <= 1; dx += 2)
        if (on(x + dx, ny) && (p.b[t + dx] * s < 0 || (p.ep == t + dx && !p.b[t + dx])))
          pawn(t + dx);
      continue;
    }
    if (k == N) {
      for (auto &j : JUMPS)
        if (on(x + j[0], y + j[1])) {
          int t = (y + j[1]) * 8 + x + j[0], q = p.b[t] * s;
          if (q < 0 || (!q && !captures))
            add(f, t);
        }
      continue;
    }
    for (int d = k == B ? 4 : 0; d < (k == R ? 4 : 8); d++)
      for (int cx = x + DIRS[d][0], cy = y + DIRS[d][1]; on(cx, cy); cx += DIRS[d][0], cy += DIRS[d][1]) {
        int t = cy * 8 + cx, q = p.b[t] * s;
        if (q < 0 || (!q && !captures))
          add(f, t);
        if (q || k == K)
          break;
      }
    if (k == K && !captures) {
      int home = s > 0 ? 60 : 4, c = s > 0 ? p.castle : p.castle >> 2;
      if (f == home && (c & 3) && !attacked(p, f, -s)) {
        if ((c & 1) && p.b[f + 3] == s * R && !p.b[f + 1] && !p.b[f + 2] && !attacked(p, f + 1, -s))
          add(f, f + 2);
        if ((c & 2) && p.b[f - 4] == s * R && !p.b[f - 1] && !p.b[f - 2] && !p.b[f - 3] && !attacked(p, f - 1, -s))
          add(f, f - 2);
      }
    }
  }
  return n;
}

inline void apply(Pos &p, const Move &m) {
  int s = p.side, k = p.b[m.from] * s;
  bool quiet = !p.b[m.to] && k != P;
  if (k == P && m.to == p.ep && !p.b[m.to])
    p.b[m.to + 8 * s] = 0; // en passant
  p.b[m.to] = int8_t(m.promo ? m.promo * s : p.b[m.from]);
  p.b[m.from] = 0;
  p.ep = k == P && abs(int(m.to) - m.from) == 16 ? int8_t((m.to + m.from) / 2) : int8_t(-1);
  if (k == K) {
    if (m.to == m.from + 2) {
      p.b[m.from + 1] = p.b[m.from + 3];
      p.b[m.from + 3] = 0;
    } else if (m.from == m.to + 2) {
      p.b[m.from - 1] = p.b[m.from - 4];
      p.b[m.from - 4] = 0;
    }
  }
  auto touch = [&](int q) {
    p.castle &= uint8_t(q == 60 ? ~3 : q == 63 ? ~1 : q == 56 ? ~2 : q == 4 ? ~12 : q == 7 ? ~4 : q == 0 ? ~8 : ~0);
  };
  touch(m.from);
  touch(m.to);
  p.half = quiet ? uint8_t(p.half < 250 ? p.half + 1 : 250) : 0;
  p.side = int8_t(-s);
}

inline int legal(const Pos &p, Move *out) {
  int n = pseudo(p, out), k = 0;
  for (int i = 0; i < n; i++) {
    Pos q = p;
    apply(q, out[i]);
    if (!inCheck(q, p.side))
      out[k++] = out[i];
  }
  return k;
}

inline bool same(const Pos &a, const Pos &b) {
  return a.side == b.side && a.castle == b.castle && a.ep == b.ep && !memcmp(a.b, b.b, 64);
}
inline bool bareDraw(const Pos &p) { // not enough pieces left to give mate
  int minor = 0;
  for (int8_t v : p.b) {
    int k = abs(int(v));
    if (k == P || k == R || k == Q)
      return false;
    minor += k == N || k == B;
  }
  return minor <= 1;
}

// ---------------------------------------------------------------- the player
static const int VALUE[7] = {0, 100, 320, 330, 500, 900, 0};
inline int placed(int k, int x, int y, bool endgame) { // y: rows from the own side, 0-7
  int cx = x < 4 ? x : 7 - x, cy = y < 4 ? y : 7 - y, c = cx + cy; // 0 corner, 6 centre
  switch (k) {
  case P: return y * y * 2 + (cx == 3 && y >= 3 ? 14 : 0) - (cx == 3 && y == 1 ? 12 : 0);
  case N: return c * 9 - 30 - (y == 0 ? 10 : 0);
  case B: return c * 4 - 12 - (y == 0 ? 10 : 0);
  case R: return y == 6 ? 20 : cx == 3 ? 6 : 0;
  case Q: return c * 2 - 4;
  case K: return endgame ? c * 8 - 24 : (y == 0 ? 0 : -25 * y) + (y == 0 && (x <= 2 || x == 6) ? 30 : 0) - (cx == 3 ? 5 : 0);
  }
  return 0;
}

struct Player {
  Move (*lists)[MAX_MOVES] = nullptr; // one list for each depth
  static const int PLIES = 16;
  uint32_t nodes = 0;
  int score = 0; // how good the chosen move looks, in hundredths of a pawn
  bool stop = false;
  bool (*timeUp)() = nullptr; // asked every 512 positions

  static int eval(const Pos &p) {
    int big = 0, s = 0;
    for (int8_t v : p.b)
      big += abs(int(v)) >= N && abs(int(v)) <= Q ? VALUE[abs(int(v))] : 0;
    for (int i = 0; i < 64; i++)
      if (int v = p.b[i]) {
        int k = abs(v), y = v > 0 ? 7 - (i >> 3) : i >> 3, e = VALUE[k] + placed(k, i & 7, y, big < 2600);
        s += v > 0 ? e : -e;
      }
    return s * p.side;
  }
  static void sort(const Pos &p, Move *m, int n) { // best captures first
    int16_t key[MAX_MOVES];
    for (int i = 0; i < n; i++) {
      int v = abs(int(p.b[m[i].to]));
      key[i] = int16_t(v ? 1000 + VALUE[v] - VALUE[abs(int(p.b[m[i].from]))] / 10 : 0);
      if (m[i].promo == Q)
        key[i] = int16_t(key[i] + 1900);
    }
    for (int i = 1; i < n; i++) {
      Move t = m[i];
      int16_t k = key[i];
      int j = i;
      for (; j && key[j - 1] < k; j--) {
        m[j] = m[j - 1];
        key[j] = key[j - 1];
      }
      m[j] = t;
      key[j] = k;
    }
  }
  int search(const Pos &p, int depth, int alpha, int beta, int ply) {
    if ((++nodes & 511) == 0 && timeUp && timeUp())
      stop = true;
    if (stop)
      return 0;
    if (p.half >= 100 || bareDraw(p))
      return 0;
    bool check = inCheck(p, p.side), quiet = depth <= 0 && !check;
    if (ply >= PLIES - 1)
      return eval(p);
    if (quiet) {
      int e = eval(p);
      if (e >= beta)
        return e;
      if (e > alpha)
        alpha = e;
    }
    Move *m = lists[ply];
    int n = pseudo(p, m, quiet), tried = 0;
    sort(p, m, n);
    for (int i = 0; i < n; i++) {
      Pos q = p;
      apply(q, m[i]);
      if (inCheck(q, p.side))
        continue;
      tried++;
      int s = -search(q, depth - 1, -beta, -alpha, ply + 1);
      if (stop)
        return 0;
      if (s >= beta)
        return s;
      if (s > alpha)
        alpha = s;
    }
    if (!tried && !quiet)
      return check ? ply - 30000 : 0;
    return alpha;
  }
  // level 1-3. rnd gives random numbers; past lists earlier positions, to avoid repeating.
  bool best(const Pos &p, int level, uint32_t (*rnd)(), const Pos *past, int nPast, Move &out) {
    Move *m = lists[0];
    int n = legal(p, m);
    if (!n)
      return false;
    sort(p, m, n);
    nodes = 0;
    stop = false;
    int noise = level <= 1 ? 140 : level == 2 ? 30 : 4, last = level <= 1 ? 1 : level == 2 ? 2 : 8;
    out = m[0];
    for (int depth = 1; depth <= last && !stop; depth++) {
      int bestScore = -32000, bi = 0;
      for (int i = 0; i < n; i++) {
        Pos q = p;
        apply(q, m[i]);
        // the wider window keeps scores exact enough for the random part
        int s = -search(q, depth - 1, -32000, -(bestScore - 2 * noise - 1), 1);
        if (stop)
          break;
        for (int k = 0; k < nPast; k++)
          if (same(past[k], q)) {
            s = s > 0 ? s / 4 : s;
            break;
          }
        s += int(rnd() % (2 * noise + 1)) - noise;
        if (s > bestScore) {
          bestScore = s;
          bi = i;
        }
      }
      if (stop)
        break; // an unfinished depth is not trusted
      out = m[bi];
      score = bestScore;
      for (int j = bi; j; j--) // look at the best one first next time
        m[j] = m[j - 1];
      m[0] = out;
    }
    return true;
  }
};
} // namespace chess
