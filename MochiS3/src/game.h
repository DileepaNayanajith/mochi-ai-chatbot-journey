// Phone page: chess, tic-tac-toe, rock-paper-scissors and the live camera. MOCHI serves
// it on its own Wi-Fi and on the home Wi-Fi; the screen shows the game, the head looks at
// MOCHI's move and the eyes react. Included by main.cpp.
#pragma once
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <WebServer.h>
#include "chess.h"
#include "page.h"

WebServer web(80);
bool webOn = false;
uint32_t gameTouched = 0;
#define GAME_SCREEN_MS 60000 // back to the eyes after a minute without a move


// ---------------------------------------------------------------- talking
// MOCHI says something about the big moments. Gemini is told what happened; XiaoZhi only
// takes words from the person, so it hears a short sentence in their name.
void gameSay(const String &what, const char *asPerson) {
  if (!ready || chat || speaking || recording || replyDueAt || alertNow.active)
    return;
  Serial.printf("GAME talk: %s\n", asPerson);
  JsonDocument d;
  if (!gemini) {
    d["session_id"] = sid;
    d["type"] = "listen";
    d["state"] = "detect";
    d["text"] = asPerson;
    muteUntil = 0;
    sendDoc(d);
    replyDueAt = millis();
    return;
  }
  d["realtimeInput"]["text"] = "[Mochi event] Game on the phone: " + what +
                               " Say one short playful sentence about it. Do not call any tool.";
  muteUntil = 0;
  gemMute = false;
  sendDoc(d);
  replyDueAt = millis();
}

// Every game moment: the face and head, a noise, and a line for the phone page.
String gameLine;
Gesture gameMood = G_NEUTRAL;
uint32_t gameWait = 0; // the person's turn began, 0 = nobody is waiting
uint8_t gameNudges = 0;

void gameFeel(Gesture g, const char *line, Sound s = SND_NONE) {
  gameLine = line;
  gameMood = g;
  gameFeltAt = millis();
  faceReact(g, SRC_LOCAL);
  sfxAsk(s != SND_NONE ? s : gestureSound(g), false);
}
void gameFeel2(Gesture a, const char *la, Sound sa, Gesture b, const char *lb, Sound sb) { // either one
  esp_random() & 1 ? gameFeel(a, la, sa) : gameFeel(b, lb, sb);
}
void gameQuiet(const char *line = "") {
  gameLine = line;
  gameMood = G_NEUTRAL;
}
void gameJson(JsonDocument &d) {
  d["say"] = gameLine;
  d["mood"] = GESTURE_NAMES[gameMood];
}
void gameWaiting(bool on) {
  gameWait = on ? millis() | 1 : 0;
  gameNudges = 0;
}
// A person who takes long gets a look, and then a yawn.
void gameNudge() {
  if (!gameWait || gameNudges > 1 || speaking || recording || replyDueAt || chat)
    return;
  if (int32_t(millis() - gameWait) < (gameNudges ? 50000 : 25000))
    return;
  if (gameNudges++)
    gameFeel(G_YAWN, "Yaaawn. Are you still there?");
  else
    gameFeel(G_CURIOUS, "It's your turn!", SND_HMM);
}

// Continuous chat listens again after every sound, which cleared the reactions and cut
// their noises. A move in a game ends it; "Jarvis" and the button still work.
void webExtras(); // dance.h
uint32_t inviteUntil = 0;

void gameFocus() {
  if (!chat)
    return;
  chatStop("game");
  muteUntil = millis() + 10000; // what it heard so far gets no late answer
}

extern uint32_t inviteUntil;
void gameShow(uint8_t mode, const char *board, const char *l1, const char *l2) {
  inviteUntil = 0;
  gameTouched = millis();
  faceGame(mode, board, l1, l2);
  faceWake();
}

// ---------------------------------------------------------------- rock paper scissors
static const char *const RPS[] = {"rock", "paper", "scissors"};
static const char *const RPS_UP[] = {"ROCK", "PAPER", "SCISSORS"};
int rpsYou = 0, rpsMe = 0;

void rpsJson(const char *mochi, const String &text) {
  JsonDocument d;
  d["you"] = rpsYou;
  d["me"] = rpsMe;
  if (mochi)
    d["mochi"] = mochi;
  d["text"] = text;
  gameJson(d);
  String s;
  serializeJson(d, s);
  web.send(200, "application/json", s);
}

void rpsPlay() {
  String p = web.arg("p");
  int you = p == "rock" ? 0 : p == "paper" ? 1 : p == "scissors" ? 2 : -1;
  if (you < 0)
    return web.send(400, "application/json", "{\"error\":\"pick rock, paper or scissors\"}");
  gameFocus();
  int me = esp_random() % 3;
  int r = (you - me + 3) % 3; // 0 draw, 1 you win, 2 MOCHI wins
  String text = r == 0 ? "Draw!" : r == 1 ? "You win this one!" : "MOCHI wins this one!";
  if (r == 1)
    rpsYou++;
  if (r == 2)
    rpsMe++;
  char l1[24], l2[24];
  snprintf(l1, sizeof(l1), "%s v %s", RPS_UP[you], RPS_UP[me]);
  bool match = rpsYou >= 3 || rpsMe >= 3;
  if (match) {
    text = rpsYou >= 3 ? "You won the match!" : "MOCHI won the match!";
    snprintf(l2, sizeof(l2), "%s %d-%d", rpsYou >= 3 ? "YOU WIN" : "MOCHI WINS", rpsYou, rpsMe);
  } else
    snprintf(l2, sizeof(l2), "%s  %d-%d", r == 0 ? "DRAW" : r == 1 ? "YOU" : "MOCHI", rpsYou, rpsMe);
  gameShow(1, nullptr, l1, l2);
  gameWaiting(false);
  if (match && r == 1)
    gameFeel2(G_CRYING, "Waaah! You beat me!", SND_NONE, G_SULKY, "Hmph. I let you win.", SND_NONE);
  else if (match)
    gameFeel2(G_EXCITED, "I'm the champion!", SND_CHEER, G_LAUGHING, "Ha ha ha! I win!", SND_NONE);
  else if (r == 0)
    gameFeel2(G_CONFUSED, "Hey, stop copying me!", SND_HMM, G_SURPRISED, "Same again?!", SND_GASP);
  else if (r == 1)
    gameFeel2(G_ANGRY, "Grrr! Again!", SND_NONE, G_SAD, "Aww, not fair.", SND_NONE);
  else
    gameFeel2(G_LAUGHING, "Ha ha! Got you!", SND_NONE, G_HAPPY, "Point for me!", SND_CHEER);
  Serial.printf("GAME rps you=%s mochi=%s -> %d (%d-%d)\n", RPS[you], RPS[me], r, rpsYou, rpsMe);
  if (match)
    gameSay(String(rpsYou >= 3 ? "the person beat you at rock-paper-scissors " : "you beat the person at rock-paper-scissors ") +
            String(max(rpsYou, rpsMe)) + "-" + String(min(rpsYou, rpsMe)) + ".",
            rpsYou >= 3 ? "I beat you at rock paper scissors" : "You beat me at rock paper scissors");
  rpsJson(RPS[me], text);
  if (match)
    rpsYou = rpsMe = 0;
}

// ---------------------------------------------------------------- tic-tac-toe
char ttt[10] = "         "; // X = person, O = MOCHI
static const uint8_t LINES[8][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6},
                                    {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};
char tttWinner(const char *b) { // 'X', 'O', 'D' draw, ' ' playing
  for (auto &l : LINES)
    if (b[l[0]] != ' ' && b[l[0]] == b[l[1]] && b[l[1]] == b[l[2]])
      return b[l[0]];
  return strchr(b, ' ') ? ' ' : 'D';
}

int tttScore(char *b, char turn, int depth) {
  char w = tttWinner(b);
  if (w == 'O')
    return 10 - depth;
  if (w == 'X')
    return depth - 10;
  if (w == 'D')
    return 0;
  int best = turn == 'O' ? -100 : 100;
  for (int i = 0; i < 9; i++)
    if (b[i] == ' ') {
      b[i] = turn;
      int s = tttScore(b, turn == 'O' ? 'X' : 'O', depth + 1);
      b[i] = ' ';
      best = turn == 'O' ? max(best, s) : min(best, s);
    }
  return best;
}

// Plays well most of the time, so a careful person can still win.
int tttMochiMove() {
  int free[9], n = 0;
  for (int i = 0; i < 9; i++)
    if (ttt[i] == ' ')
      free[n++] = i;
  if (!n)
    return -1;
  if (esp_random() % 100 < 25)
    return free[esp_random() % n];
  int best = free[0], bestScore = -100;
  for (int k = 0; k < n; k++) {
    ttt[free[k]] = 'O';
    int s = tttScore(ttt, 'X', 1);
    ttt[free[k]] = ' ';
    if (s > bestScore || (s == bestScore && esp_random() % 2)) {
      best = free[k];
      bestScore = s;
    }
  }
  return best;
}

// The person sees the board from the front, so their left is MOCHI's right.
LookDir cellLook(int c) {
  static const LookDir L[9] = {LOOK_UP_RIGHT, LOOK_UP, LOOK_UP_LEFT, LOOK_RIGHT, LOOK_CENTER,
                               LOOK_LEFT, LOOK_DOWN_RIGHT, LOOK_DOWN, LOOK_DOWN_LEFT};
  return L[c];
}

void tttSend(int mochi) {
  char w = tttWinner(ttt);
  const char *text = w == 'X' ? "You win! Well played." : w == 'O' ? "MOCHI wins!" : w == 'D' ? "It's a draw." : "Your turn!";
  const char *l2 = w == 'X' ? "YOU WIN" : w == 'O' ? "MOCHI WINS" : w == 'D' ? "DRAW" : "YOUR TURN";
  gameShow(2, ttt, "TIC TAC TOE", l2);
  JsonDocument d;
  d["board"] = ttt;
  d["text"] = text;
  d["over"] = w != ' ';
  if (mochi >= 0)
    d["mochi"] = mochi;
  gameJson(d);
  String s;
  serializeJson(d, s);
  web.send(200, "application/json", s);
}

int tttMochiTurn() {
  int m = tttMochiMove();
  if (m >= 0) {
    ttt[m] = 'O';
    faceLook(cellLook(m));
  }
  return m;
}

// The cell where this side would complete a line, or -1.
int tttThreat(char side) {
  for (auto &l : LINES) {
    int mine = 0, gap = -1;
    for (int c : l)
      if (ttt[c] == side)
        mine++;
      else if (ttt[c] == ' ')
        gap = c;
    if (mine == 2 && gap >= 0)
      return gap;
  }
  return -1;
}

void tttEnd() {
  char w = tttWinner(ttt);
  gameWaiting(w == ' ');
  if (w == ' ')
    return;
  if (w == 'X')
    gameFeel2(G_CRYING, "Noooo! You won!", SND_NONE, G_ANGRY, "Grrr! One more game!", SND_NONE);
  else if (w == 'O')
    gameFeel2(G_LAUGHING, "Ha ha! Three in a row!", SND_NONE, G_EXCITED, "Yes! I won!", SND_CHEER);
  else
    gameFeel(G_CONFUSED, "Nobody won? Again!", SND_HMM);
  Serial.printf("GAME ttt over: %c\n", w);
  gameSay(w == 'X' ? "the person beat you at tic-tac-toe." : w == 'O' ? "you beat the person at tic-tac-toe." : "tic-tac-toe ended in a draw.",
          w == 'X' ? "I beat you at tic tac toe" : w == 'O' ? "You beat me at tic tac toe" : "Our tic tac toe game was a draw");
}

void tttNew() {
  gameFocus();
  memset(ttt, ' ', 9);
  int m = -1;
  if (web.arg("first") == "mochi")
    m = tttMochiTurn();
  gameFeel(G_EXCITED, "Let's play!", SND_CHEER);
  gameWaiting(true);
  tttSend(m);
}

void tttMove() {
  gameFocus();
  int c = web.hasArg("c") ? web.arg("c").toInt() : -1;
  if (c < 0 || c > 8 || ttt[c] != ' ' || tttWinner(ttt) != ' ')
    return tttSend(-1); // ignore taps on a taken cell or after the end
  bool blocked = tttThreat('O') == c; // the person stopped MOCHI's line
  ttt[c] = 'X';
  int m = -1, danger = tttThreat('X');
  if (tttWinner(ttt) == ' ')
    m = tttMochiTurn();
  if (tttWinner(ttt) != ' ')
    ; // tttEnd() shows how that feels
  else if (blocked)
    gameFeel2(G_ANGRY, "Hey! You blocked me!", SND_NONE, G_SAD, "Aww, I wanted that one.", SND_NONE);
  else if (danger >= 0 && danger == m)
    gameFeel2(G_LAUGHING, "Ha! I saw that!", SND_NONE, G_SURPRISED, "Phew! That was close.", SND_GASP);
  else if (tttThreat('O') >= 0)
    gameFeel(G_EXCITED, "Watch out, I have two!", SND_CHEER);
  else
    gameQuiet("Hmm, there!"); // the head just looks at the chosen cell
  tttEnd();
  tttSend(m);
}

// ---------------------------------------------------------------- chess
// The rules and the player are in chess.h. MOCHI thinks in its own task, so voice,
// eyes and head keep working meanwhile.
#define CHESS_THINK_MS 2500
#define CHESS_MAX 400
chess::Pos *chessPast = nullptr; // every position of this game, for take back and repetition
int chessN = 0;                  // the current position is chessPast[chessN]
chess::Move chessLast;
bool chessHasLast = false, chessOver = false, chessPosted = true;
int8_t chessYou = 1;
int chessLevel = 2;
String chessText;
chess::Player chessPlayer;
volatile uint8_t chessThink = 0; // 0 idle, 1 thinking, 2 has a move
volatile bool chessStop = false;
chess::Move chessReply;
uint32_t chessStart = 0;

String moveText(const chess::Move &m) {
  char t[6] = {char('a' + (m.from & 7)), char('8' - (m.from >> 3)), char('a' + (m.to & 7)), char('8' - (m.to >> 3)), 0, 0};
  if (m.promo)
    t[4] = " pnbrq"[m.promo];
  return t;
}

void chessTask(void *) {
  chess::Move m;
  uint32_t t0 = millis();
  bool ok = chessPlayer.best(chessPast[chessN], chessLevel, esp_random, chessPast, chessN, m);
  Serial.printf("CHESS thought %u ms, %u positions, stack left %u\n", unsigned(millis() - t0), (unsigned)chessPlayer.nodes,
                (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  chessReply = m;
  chessThink = ok && !chessStop ? 2 : 0;
  vTaskDelete(nullptr);
}

void chessHalt() {
  chessStop = true;
  while (chessThink == 1)
    delay(5);
  chessThink = 0;
}

void chessGo() {
  chessStop = false;
  chessStart = millis();
  chessPlayer.timeUp = [] {
    static uint8_t n = 0;
    if (++n % 8 == 0)
      vTaskDelay(1); // let everything else run
    return bool(chessStop) || millis() - chessStart > CHESS_THINK_MS;
  };
  chessThink = 1;
  if (xTaskCreatePinnedToCore(chessTask, "chess", 16384, nullptr, 1, nullptr, 0) != pdPASS) {
    chessThink = 0;
    chessText = "MOCHI is out of memory. Start a new game.";
    chessOver = true;
  }
}

// After every move: who won, or whose turn it is.
void chessJudge() {
  static chess::Move list[chess::MAX_MOVES];
  const chess::Pos &p = chessPast[chessN];
  bool you = p.side == chessYou, check = chess::inCheck(p, p.side);
  int seen = 0;
  for (int i = 0; i <= chessN; i++)
    seen += chess::same(chessPast[i], p);
  chessOver = true;
  if (!chess::legal(p, list)) {
    chessText = !check ? "Stalemate. It's a draw." : you ? "Checkmate. MOCHI wins!" : "Checkmate. You win!";
    if (!check)
      gameFeel(G_CONFUSED, "Stuck! Nobody wins.", SND_HMM);
    else if (you)
      gameFeel2(G_LAUGHING, "Checkmate! Ha ha ha!", SND_NONE, G_EXCITED, "Checkmate! I won!", SND_CHEER);
    else
      gameFeel2(G_CRYING, "Waaah! My king!", SND_NONE, G_SULKY, "Hmph. You were lucky.", SND_NONE);
    gameSay(!check ? "chess ended in a stalemate." : you ? "you beat the person at chess." : "the person beat you at chess.",
            !check ? "Our chess game was a draw" : you ? "You beat me at chess" : "I beat you at chess");
    gameShow(1, nullptr, "CHESS", !check ? "DRAW" : you ? "MOCHI WINS" : "YOU WIN");
  } else if (p.half >= 100 || chess::bareDraw(p) || seen >= 3 || chessN >= CHESS_MAX - 2) {
    chessText = "It's a draw.";
    gameFeel(G_CONFUSED, "A draw? Let's play again!", SND_HMM);
    gameShow(1, nullptr, "CHESS", "DRAW");
  } else {
    chessOver = false;
    chessText = you ? (check ? "Check! Your turn." : "Your turn.") : "MOCHI is thinking…";
    gameShow(1, nullptr, check ? "CHECK!" : "CHESS",
             !chessHasLast ? "YOUR TURN" : ((you ? "MOCHI: " : "YOU: ") + moveText(chessLast)).c_str());
    if (!you)
      chessGo();
  }
  gameWaiting(!chessOver && you);
  if (chessOver)
    Serial.printf("CHESS over: %s\n", chessText.c_str());
}

// How MOCHI feels about a move: lost and won pieces first, then checks, then the outlook.
void chessFeel(int took, bool mochi, bool check, bool castled, bool queened) {
  static int before = 0; // MOCHI's outlook at its last move
  int now = chessPlayer.score, change = now - before;
  if (mochi)
    before = now;
  if (mochi) {
    if (took == chess::Q)
      gameFeel(G_LAUGHING, "Your queen is mine! Ha ha!");
    else if (check)
      gameFeel2(G_EXCITED, "Check! Watch your king!", SND_CHEER, G_LAUGHING, "Check! He he he!", SND_NONE);
    else if (took > chess::P)
      gameFeel2(G_EXCITED, "Yes! I got one!", SND_CHEER, G_LAUGHING, "Ha ha, thank you!", SND_NONE);
    else if (queened)
      gameFeel(G_EXCITED, "Look, a new queen!", SND_CHEER);
    else if (took)
      gameFeel(G_HAPPY, "Yum, a pawn.", SND_CHEER);
    else if (now > 25000)
      gameFeel(G_LOVE, "I see something you don't...", SND_HMM);
    else if (change > 300)
      gameFeel(G_LAUGHING, "Are you sure about that move?");
    else if (change < -300)
      gameFeel(G_CONFUSED, "Oh no, I don't like this.", SND_HMM);
    else
      gameQuiet(castled ? "My king is safe now." : "Your turn!");
    if (took == chess::Q)
      gameSay("you just took the person's queen in chess.", "You just took my queen in chess");
    return;
  }
  if (took == chess::Q) {
    gameFeel(G_CRYING, "My queen! Nooooo!");
    gameSay("the person just took your queen in chess.", "I just took your queen in chess");
  } else if (check)
    gameFeel(G_SURPRISED, "Uh-oh! My king!", SND_GASP);
  else if (took == chess::R)
    gameFeel(G_ANGRY, "Grrr! That was my rook!");
  else if (took > chess::P)
    gameFeel2(G_SAD, "Aww, I liked that one.", SND_NONE, G_ANGRY, "Hey! Give it back!", SND_NONE);
  else if (queened)
    gameFeel(G_SURPRISED, "Another queen?!", SND_GASP);
  else if (took)
    gameFeel(G_SURPRISED, "Hey, my little pawn!", SND_GASP);
  else
    gameFeel(G_THINKING, castled ? "Hiding your king, hmm?" : "Hmm, let me think...", esp_random() % 3 ? SND_COUNT : SND_HMM);
}

void chessPlay(const chess::Move &m) {
  const chess::Pos &was = chessPast[chessN];
  bool mochi = was.side != chessYou, pawn = abs(int(was.b[m.from])) == chess::P;
  int took = pawn && (m.from & 7) != (m.to & 7) && !was.b[m.to] ? int(chess::P) : abs(int(was.b[m.to]));
  bool castled = abs(int(was.b[m.from])) == chess::K && abs(int(m.to) - m.from) == 2;
  chessPast[chessN + 1] = chessPast[chessN];
  chess::apply(chessPast[++chessN], m);
  chessLast = m;
  chessHasLast = true;
  Serial.printf("CHESS %s %s\n", mochi ? "MOCHI" : "you", moveText(m).c_str());
  chessJudge();
  if (!chessOver)
    chessFeel(took, mochi, chess::inCheck(chessPast[chessN], chessPast[chessN].side), castled, m.promo);
  if (!chessOver && mochi && gameMood == G_NEUTRAL) { // nothing special: look towards the square
    int x = m.to & 7;
    faceLook((x > 3) == (chessYou > 0) ? LOOK_LEFT : LOOK_RIGHT);
    if (!sfxBusy && !speaking && !recording) {
      playTone(880, 60, 6000);
      spkClear();
    }
  }
}

bool chessBegin(int8_t you, int level) {
  if (!chessPast)
    chessPast = (chess::Pos *)ps_malloc(CHESS_MAX * sizeof(chess::Pos));
  if (!chessPlayer.lists)
    chessPlayer.lists = (chess::Move(*)[chess::MAX_MOVES])ps_malloc(chess::Player::PLIES * chess::MAX_MOVES * sizeof(chess::Move));
  if (!chessPast || !chessPlayer.lists)
    return false;
  chessHalt();
  chess::start(chessPast[0]);
  chessN = 0;
  chessHasLast = false;
  chessYou = you;
  chessLevel = constrain(level, 1, 3);
  gameQuiet();
  chessJudge();
  return true;
}

void chessSend() {
  if (!chessPast && !chessBegin(1, 2))
    return web.send(500, "application/json", "{\"error\":\"out of memory\"}");
  static chess::Move list[chess::MAX_MOVES];
  const chess::Pos &p = chessPast[chessN];
  JsonDocument d;
  char b[65];
  for (int i = 0; i < 64; i++)
    b[i] = p.b[i] > 0 ? ".PNBRQK"[p.b[i]] : ".pnbrqk"[-p.b[i]];
  b[64] = 0;
  d["board"] = b;
  d["you"] = chessYou > 0 ? "w" : "b";
  d["text"] = chessText;
  d["over"] = chessOver;
  d["thinking"] = chessThink != 0;
  gameJson(d);
  if (chessHasLast)
    d["last"] = moveText(chessLast);
  auto l = d["legal"].to<JsonArray>();
  if (!chessOver && p.side == chessYou)
    for (int i = 0, n = chess::legal(p, list); i < n; i++)
      if (!list[i].promo || list[i].promo == chess::Q) // a pawn on the last row becomes a queen
        l.add(moveText(list[i]));
  String s;
  serializeJson(d, s);
  web.send(200, "application/json", s);
}

void chessNew() {
  gameFocus();
  chessBegin(web.arg("side") == "b" ? -1 : 1, web.arg("level").toInt());
  gameFeel(G_EXCITED, "Let's play! I'm ready.", SND_CHEER);
  chessSend();
}

void chessMove() {
  gameFocus();
  static chess::Move list[chess::MAX_MOVES];
  if (chessPast && !chessOver && !chessThink && chessPast[chessN].side == chessYou)
    for (int i = 0, n = chess::legal(chessPast[chessN], list); i < n; i++)
      if (moveText(list[i]) == web.arg("m")) {
        chessPlay(chess::Move(list[i]));
        break;
      }
  chessSend();
}

void chessUndo() { // back to the person's previous turn
  gameFocus();
  if (chessPast) {
    chessHalt();
    int n = chessN - 1;
    while (n >= 0 && chessPast[n].side != chessYou)
      n--;
    if (n >= 0)
      chessN = n;
    chessHasLast = false;
    chessJudge();
    gameFeel2(G_LAUGHING, "Changed your mind? He he!", SND_NONE, G_CONFUSED, "Again? Okay, okay.", SND_HMM);
  }
  chessSend();
}

void chessLoop() {
  // Never answers instantly: the feeling about the person's move is seen first.
  if (chessThink != 2 || millis() - chessStart < (gameMood == G_THINKING ? 1500 : 2800))
    return;
  chessThink = 0;
  chessPlay(chess::Move(chessReply));
}

// ---------------------------------------------------------------- live camera
// The camera is only on MOCHI's own Wi-Fi, so MOCHI passes its pictures on, from a task
// of its own at port 81. It waits while a person or MOCHI is talking.
#define LIVE_MAX (96 * 1024)
bool liveBusy() { return recording || speaking || replyDueAt || photoCount; }

void liveTask(void *) {
  static WiFiServer srv(81);
  srv.begin();
  uint8_t *buf = nullptr;
  uint32_t oldCam = 0; // when the camera last said it has no fast pictures
  for (;;) {
    WiFiClient c = srv.accept();
    if (!c) {
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    c.setTimeout(500);
    String line = c.readStringUntil('\n');
    for (uint32_t t0 = millis(); millis() - t0 < 500 && c.connected();) { // skip the headers
      String h = c.readStringUntil('\n');
      if (h.length() < 2)
        break;
    }
    if (!buf)
      buf = (uint8_t *)ps_malloc(LIVE_MAX);
    size_t n = 0;
    if (line.startsWith("GET /live.jpg") && buf && !liveBusy() && WiFi.softAPgetStationNum()) {
      if (!oldCam || millis() - oldCam > 60000) {
        n = camGet("/live", buf, LIVE_MAX, 2000);
        oldCam = n ? 0 : millis();
      }
      if (!n)
        n = camGet("/photo", buf, LIVE_MAX, 3000);
    }
    if (n) {
      c.printf("HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\nCache-Control: no-store\r\n"
               "Connection: close\r\n\r\n", (unsigned)n);
      c.write(buf, n);
    } else
      c.print("HTTP/1.1 503 Busy\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    c.stop();
  }
}

// ---------------------------------------------------------------- server
DNSServer portal; // on MOCHI's own Wi-Fi every address leads here, so the page opens by itself
bool linkOn() { return strlen(LINK_NAME) && WiFi.softAPIP() != IPAddress(0, 0, 0, 0); }

String gameAddress() {
  return "http://" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP() : WiFi.softAPIP()).toString();
}

void gameBegin() {
  if (webOn || !(linkOn() || WiFi.status() == WL_CONNECTED))
    return;
  MDNS.begin("mochi");
  MDNS.addService("http", "tcp", 80);
  web.on("/", [] { web.send_P(200, "text/html", GAME_PAGE); });
  web.on("/rps", rpsPlay);
  web.on("/rps/reset", [] { rpsYou = rpsMe = 0; rpsJson(nullptr, "Pick one!"); });
  web.on("/ttt", [] { tttSend(-1); });
  web.on("/ttt/new", tttNew);
  web.on("/ttt/move", tttMove);
  web.on("/chess", chessSend);
  web.on("/chess/new", chessNew);
  web.on("/chess/move", chessMove);
  web.on("/chess/undo", chessUndo);
  web.on("/status", [] {
    web.send(200, "application/json", String("{\"camera\":") + (camLinked() ? "true" : "false") +
                                          ",\"busy\":" + (liveBusy() ? "true" : "false") + "}");
  });
  webExtras();
  web.onNotFound([] { // a phone that just joined asks for its own test page: show ours
    web.sendHeader("Location", "http://" + web.client().localIP().toString() + "/");
    web.send(302, "text/plain", "");
  });
  web.begin();
  if (linkOn()) {
    portal.start(53, "*", WiFi.softAPIP());
    xTaskCreatePinnedToCore(liveTask, "live", 6144, nullptr, 1, nullptr, 0);
  }
  webOn = true;
  Serial.printf("GAMES at %s\n", gameAddress().c_str());
}

uint32_t inviteNextAt = 0;
bool inviteOwn = false;

// Two codes in turn: the page for a phone on the same Wi-Fi (or the phone that is the
// hotspot), and MOCHI's own Wi-Fi for any other phone.
void inviteLoop() {
  if (!inviteUntil || int32_t(millis() - inviteNextAt) < 0)
    return;
  if (int32_t(millis() - inviteUntil) >= 0) {
    inviteUntil = 0;
    return;
  }
  inviteNextAt = millis() + 9000;
  bool home = WiFi.status() == WL_CONNECTED;
  inviteOwn = linkOn() && (!home || !inviteOwn);
  gameTouched = millis();
  if (inviteOwn)
    faceQr(String("WIFI:T:WPA;S:") + LINK_NAME + ";P:" + LINK_PASS + ";;", home ? "Any other" : "Scan to", home ? "phone:" : "join", "MOCHI Wi-Fi");
  else
    faceQr(gameAddress() + "/", "Hotspot", "phone:", "scan me");
}

// Voice: "let's play a game" shows the codes on the screen.
String gameInvite() {
  gameBegin();
  if (!webOn)
    return "Wi-Fi is not connected";
  inviteUntil = millis() + 90000;
  inviteNextAt = millis();
  inviteOwn = true;
  inviteLoop();
  faceWake();
  return "Two codes take turns on Mochi's screen. Tell the person briefly to scan one with the phone camera. "
         "The page has chess, tic-tac-toe, rock-paper-scissors and the live camera.";
}

void gameLoop() {
  if (!webOn) {
    static uint32_t tried = 0;
    if (millis() - tried > 3000) {
      tried = millis();
      gameBegin();
    }
    return;
  }
#if ESP_ARDUINO_VERSION_MAJOR < 3
  portal.processNextRequest();
#endif
  web.handleClient();
  chessLoop();
  gameNudge();
  inviteLoop();
  if (gameTouched && millis() - gameTouched > GAME_SCREEN_MS) {
    gameTouched = 0;
    faceGame(0, nullptr, nullptr, nullptr);
  }
}
