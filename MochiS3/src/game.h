// Phone games over Wi-Fi: MOCHI serves a page at http://mochi.local (or its IP).
// Rock-paper-scissors (first to 3) and tic-tac-toe; the screen shows the game,
// the head looks at MOCHI's move and the eyes react. Included by main.cpp.
#pragma once
#include <ESPmDNS.h>
#include <WebServer.h>

WebServer web(80);
bool webOn = false;
uint32_t gameTouched = 0;
#define GAME_SCREEN_MS 60000 // back to the eyes after a minute without a move

static const char GAME_PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no"><title>MOCHI games</title>
<style>
body{margin:0;font-family:-apple-system,system-ui,sans-serif;background:#efe7d6;color:#1e1b18;text-align:center}
h1{margin:18px 0 4px;font-size:30px}.tabs{display:flex;flex-wrap:wrap;gap:8px;justify-content:center;margin:12px}
.tabs button{border:0;border-radius:14px;padding:12px 18px;font-size:17px;font-weight:700;background:#ddd2bd;color:#1e1b18}
.tabs button.on{background:#1c1c1e;color:#fff}.card{background:#fffdf8;margin:12px;border-radius:24px;padding:18px;box-shadow:0 8px 24px #0001}
.big{font-size:22px;font-weight:800;min-height:30px;margin:10px 0}.score{font-size:18px;color:#6b6155}
.hands{display:flex;gap:10px;justify-content:center}.hands button{font-size:42px;width:min(92px,26vw);height:min(92px,26vw);border-radius:22px;border:0;background:#1c1c1e}
.board{display:grid;grid-template-columns:repeat(3,min(92px,26vw));gap:8px;justify-content:center;margin:12px auto}
.board button{width:100%;aspect-ratio:1;font-size:52px;font-weight:900;border:0;border-radius:18px;background:#1c1c1e;color:#fff}
.board button.o{color:#ff8a3d}.small{border:0;border-radius:12px;padding:10px 16px;font-size:16px;font-weight:700;background:#ff8a3d;color:#fff;margin:6px}
.hide{display:none}
</style></head><body>
<h1>Play with MOCHI</h1>
<div class="tabs"><button id="t1" class="on" onclick="tab(1)">Rock Paper Scissors</button><button id="t2" onclick="tab(2)">Tic-tac-toe</button></div>
<div id="g1" class="card"><div class="score" id="rs">You 0 : 0 MOCHI · first to 3</div>
<div class="big" id="rr">Pick one!</div>
<div class="hands"><button onclick="rps('rock')">✊</button><button onclick="rps('paper')">✋</button><button onclick="rps('scissors')">✌️</button></div>
<button class="small" onclick="get('/rps/reset').then(showR)">New match</button></div>
<div id="g2" class="card hide"><div class="big" id="tr">You are X. Your turn!</div><div class="board" id="b"></div>
<button class="small" onclick="tnew('you')">New game (you start)</button><button class="small" onclick="tnew('mochi')">MOCHI starts</button></div>
<script>
const E={rock:'✊',paper:'✋',scissors:'✌️'};let busy=0;
function get(u){return fetch(u).then(r=>r.json())}
function tab(n){g1.className='card'+(n==1?'':' hide');g2.className='card'+(n==2?'':' hide');t1.className=n==1?'on':'';t2.className=n==2?'on':'';if(n==2)get('/ttt').then(showT)}
function showR(j){rs.textContent='You '+j.you+' : '+j.me+' MOCHI · first to 3';rr.textContent=j.text||'Pick one!'}
function rps(p){if(busy)return;busy=1;get('/rps?p='+p).then(j=>{showR(j);rr.textContent=E[p]+' vs '+E[j.mochi]+'  '+j.text}).finally(()=>busy=0)}
function showT(j){b.innerHTML='';[...j.board].forEach((c,i)=>{let x=document.createElement('button');x.textContent=c==' '?'':c;if(c=='O')x.className='o';x.onclick=()=>move(i);b.appendChild(x)});tr.textContent=j.text}
function move(i){if(busy)return;busy=1;get('/ttt/move?c='+i).then(showT).finally(()=>busy=0)}
function tnew(f){get('/ttt/new?first='+f).then(showT)}
</script></body></html>)HTML";

// ---------------------------------------------------------------- talking
// Gemini can say a short line about the game; XiaoZhi only chimes and reacts.
void gameSay(const String &what) {
  if (!gemini || !ready || chat || speaking || recording || alertNow.active)
    return;
  JsonDocument d;
  d["realtimeInput"]["text"] = "[Mochi event] Game on the phone: " + what +
                               " Say one short playful sentence about it. Do not call any tool.";
  muteUntil = 0;
  gemMute = false;
  sendDoc(d);
  replyDueAt = millis();
}

void gameShow(uint8_t mode, const char *board, const char *l1, const char *l2) {
  guessStop();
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
  String s;
  serializeJson(d, s);
  web.send(200, "application/json", s);
}

void rpsPlay() {
  String p = web.arg("p");
  int you = p == "rock" ? 0 : p == "paper" ? 1 : p == "scissors" ? 2 : -1;
  if (you < 0)
    return web.send(400, "application/json", "{\"error\":\"pick rock, paper or scissors\"}");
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
  faceReact(r == 0 ? G_CONFUSED : r == 1 ? (match ? G_SAD : G_SURPRISED) : (match ? G_EXCITED : G_HAPPY), SRC_LOCAL);
  if (!speaking) {
    playTone(r == 2 ? 1175 : r == 1 ? 523 : 784, 90, 7000);
    playTone(r == 2 ? 1568 : r == 1 ? 392 : 784, 120, 7000);
    spkClear();
  }
  Serial.printf("GAME rps you=%s mochi=%s -> %d (%d-%d)\n", RPS[you], RPS[me], r, rpsYou, rpsMe);
  if (match)
    gameSay(String(rpsYou >= 3 ? "the person beat you at rock-paper-scissors " : "you beat the person at rock-paper-scissors ") +
            String(max(rpsYou, rpsMe)) + "-" + String(min(rpsYou, rpsMe)) + ".");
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

void tttEnd() {
  char w = tttWinner(ttt);
  if (w == ' ')
    return;
  faceReact(w == 'X' ? G_SAD : w == 'O' ? G_EXCITED : G_CONFUSED, SRC_LOCAL);
  Serial.printf("GAME ttt over: %c\n", w);
  gameSay(w == 'X' ? "the person beat you at tic-tac-toe." : w == 'O' ? "you beat the person at tic-tac-toe." : "tic-tac-toe ended in a draw.");
}

void tttNew() {
  memset(ttt, ' ', 9);
  int m = -1;
  if (web.arg("first") == "mochi")
    m = tttMochiTurn();
  faceReact(G_CURIOUS, SRC_LOCAL);
  tttSend(m);
}

void tttMove() {
  int c = web.hasArg("c") ? web.arg("c").toInt() : -1;
  if (c < 0 || c > 8 || ttt[c] != ' ' || tttWinner(ttt) != ' ')
    return tttSend(-1); // ignore taps on a taken cell or after the end
  ttt[c] = 'X';
  int m = -1;
  if (tttWinner(ttt) == ' ')
    m = tttMochiTurn();
  tttEnd();
  tttSend(m);
}

// ---------------------------------------------------------------- server
String gameAddress() {
  return "http://mochi.local or http://" + WiFi.localIP().toString();
}

void gameBegin() {
  if (webOn || WiFi.status() != WL_CONNECTED)
    return;
  MDNS.begin("mochi");
  MDNS.addService("http", "tcp", 80);
  web.on("/", [] { web.send_P(200, "text/html", GAME_PAGE); });
  web.on("/rps", rpsPlay);
  web.on("/rps/reset", [] { rpsYou = rpsMe = 0; rpsJson(nullptr, "Pick one!"); });
  web.on("/ttt", [] { tttSend(-1); });
  web.on("/ttt/new", tttNew);
  web.on("/ttt/move", tttMove);
  web.onNotFound([] { web.send(404, "text/plain", "not found"); });
  web.begin();
  webOn = true;
  Serial.printf("GAMES at %s\n", gameAddress().c_str());
}

// Voice: "let's play a game" shows the address on the screen.
String gameInvite() {
  gameBegin();
  if (!webOn)
    return "Wi-Fi is not connected";
  String ip = WiFi.localIP().toString();
  gameShow(3, nullptr, "PLAY ON YOUR PHONE", ip.c_str());
  return "Tell the person to open " + gameAddress() +
         " on a phone on the same Wi-Fi. Games: rock-paper-scissors and tic-tac-toe.";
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
  web.handleClient();
  if (gameTouched && millis() - gameTouched > GAME_SCREEN_MS) {
    gameTouched = 0;
    faceGame(0, nullptr, nullptr, nullptr);
  }
}
