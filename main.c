// FNAF Fighters: 1P vs CPU for Nintendo DS (libnds)
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dswifi9.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include "sprites.h"

#define FLOOR 172
#define C(r,g,b) (RGB15(r,g,b) | BIT(15))
enum { IDLE, WALK, PUNCH, KICK, BLOCK, HURT, DOWN, CROUCH, GETUP, JUMP, RUN, SP1, SP2, WIN };

typedef struct { int x, y, vy, hp, who, face, act, t, len, cool, meter, hit, shot, sx, sdir; } Fighter;

static u16 frame[256 * 192], stage[256 * 192];
static u16 *buf = frame;
static int foe = 1;     // the other side's fighter
static const char *names[] = { "Bonnie", "Foxy  ", "Spring", "Chica ", "Freddy" };

static void rect(int x, int y, int w, int h, u16 c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < 256 && j >= 0 && j < 192) buf[j * 256 + i] = c;
}

static int map = 0;
static const char *maps[NMAPS] = { "Main Stage", "Pizzeria Hallway", "Security Office",
    "Prize Corner", "Dining Area", "FNAF 2 Hallway", "Withered Room", "Nightmare Stage", "Phantom Realm" };

static void makeStage(void) {
    for (int i = 0; i < 256 * 192; i++) stage[i] = bgpals[map][bgpixs[map][i]];
}

static void act(Fighter *f, int a, int len) { f->act = a; f->t = 0; f->len = len; f->hit = 0; }

static void reset(Fighter *p, Fighter *c, int who) {
    *p = (Fighter){ .x = 60, .y = FLOOR, .hp = 100, .who = who, .face = 1 };
    *c = (Fighter){ .x = 196, .y = FLOOR, .hp = 100, .who = foe, .face = -1 };
}

// ready to start something new
static int isFree(const Fighter *f) {
    return f->act == IDLE || f->act == WALK || f->act == RUN || f->act == CROUCH || f->act == BLOCK;
}

static void attack(Fighter *f, int a) {
    if (!isFree(f) || f->cool || f->y < FLOOR) return;
    if (a >= SP1) {
        if (f->meter < 180) return;
        f->meter = 0;
        act(f, a, 40);
    } else act(f, a, a == KICK ? 22 : 18);
    f->cool = f->len + 8;
}

static void update(Fighter *a, Fighter *d) {
    if (isFree(a)) a->face = d->x > a->x ? 1 : -1;
    a->t++;
    a->y += a->vy;
    if (a->y < FLOOR) a->vy++;
    else {
        a->y = FLOOR;
        a->vy = 0;
        if (a->act == JUMP) act(a, IDLE, 0);
    }
    if (a->cool) a->cool--;
    if (a->meter < 180) a->meter++;

    int sp = a->act == SP1 || a->act == SP2;
    // Chica throws her cupcake (Y), Freddy throws a pizza (R)
    int thrower = (a->who == 3 && a->act == KICK) || (a->who == 4 && a->act == SP2);
    if (thrower && !a->hit && a->t >= a->len / 2) {
        a->hit = 1;
        a->shot = 1;
        a->sdir = a->face;
        a->sx = a->x + 24 * a->face;
    }
    if (a->shot) {
        a->sx += 5 * a->sdir;
        int big = a->who == 4;
        int dodged = d->act == DOWN || d->act == GETUP || d->y < FLOOR - 25 || (!big && d->act == CROUCH);
        if (!dodged && abs(a->sx - d->x) < 16) {
            a->shot = 0;
            if (d->act == BLOCK) d->hp -= big ? 6 : 2;
            else {
                d->hp -= big ? 20 : 10;
                if (d->hp > 0) act(d, big ? DOWN : HURT, big ? 45 : 18);
            }
            if (d->hp <= 0) { d->hp = 0; act(d, DOWN, 45); }
        }
        if (a->sx < -16 || a->sx > 272) a->shot = 0;
    }
    int shift = a->who == 2 && a->act == SP2;       // Springtrap's Phantom Shift
    if (shift && !a->hit && a->t > 6) {
        int gap = (d->x - a->x) * a->face;
        int dodged = d->act == DOWN || d->act == GETUP || abs(a->y - d->y) >= 40;
        if (!dodged && gap >= 0 && gap <= 40) {     // touched: stop right here
            a->hit = 1;
            a->t = a->len - 12;
            if (d->act == BLOCK) { d->hp -= 6; d->x += a->face * 8; }
            else {
                d->hp -= 22;
                act(d, DOWN, 75);                   // up, down, then GETUP
                d->vy = -11;
                d->y--;
            }
            if (d->hp <= 0) { d->hp = 0; if (d->act != DOWN) act(d, DOWN, 45); }
        } else a->x += 8 * a->face;
    }
    if (sp && !shift && !thrower && a->t > 10 && abs(a->x - d->x) > 30 && !(a->who == 1 && a->act == SP2) && !(a->who == 2 && a->act == SP1)) a->x += 4 * a->face;

    if (!shift && !thrower && (sp || a->act == PUNCH || a->act == KICK) && !a->hit && a->t >= a->len / 2) {
        int reach = sp ? 62 : a->act == KICK ? 52 : 44;
        int dodged = d->act == DOWN || d->act == GETUP || (a->act == PUNCH && d->act == CROUCH);
        if (!dodged && (d->x - a->x) * a->face >= 0 && abs(a->x - d->x) < reach && abs(a->y - d->y) < 40) {
            a->hit = 1;
            int guard = d->act == BLOCK;
            d->hp -= guard ? (sp ? 6 : 2) : sp ? 22 : a->act == KICK ? 12 : 8;
            d->x += a->face * (guard ? 4 : 10);
            if (d->hp <= 0) { d->hp = 0; act(d, DOWN, 45); }
            else if (!guard) act(d, sp ? DOWN : HURT, sp ? 45 : 18);
        }
    }

    if (a->len && a->t >= a->len) {
        if (a->act == DOWN) { if (a->hp) act(a, GETUP, 24); }
        else act(a, IDLE, 0);
    }
    if (a->x < 24) a->x = 24;
    if (a->x > 232) a->x = 232;
}

static void draw(const Fighter *f) {
    int a = f->act, n = counts[f->who][a], i;
    if (f->len) i = f->t * n / f->len;                  // one-shot moves
    else if (a == JUMP) i = (f->vy + 12) * n / 24;
    else if (a == CROUCH || a == BLOCK) i = f->t / 5;   // hold last pose
    else i = f->t / (a == RUN ? 5 : a == WIN ? 20 : 9);
    if (a == IDLE || a == WALK || a == RUN || a == WIN) i %= n;
    if (a == CROUCH && i > 1) i = 1;
    if (i >= n) i = n - 1;
    if (i < 0) i = 0;
    const Frame *s = &sprites[f->who][a][i];

    for (int j = 0; j < 5; j++)                             // shadow
        rect(f->x - 20 + abs(j - 2) * 4, FLOOR - 3 + j, 40 - abs(j - 2) * 8, 1, C(2, 2, 3));

    int left = f->x - (f->face > 0 ? s->ax : s->w - s->ax), top = f->y - s->h;
    for (int y = 0; y < s->h; y++) {
        if (top + y < 0 || top + y >= 192) continue;
        for (int x = 0; x < s->w; x++) {
            u8 px = s->p[y * s->w + (f->face > 0 ? x : s->w - 1 - x)];
            if (px && left + x >= 0 && left + x < 256) buf[(top + y) * 256 + left + x] = pals[f->who][px];
        }
    }
}

static void drawShot(const Fighter *f) {
    if (!f->shot) return;
    const Frame *s = f->who == 3 ? &frame_shot3 : &frame_shot4;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            u8 px = s->p[y * s->w + (f->sdir > 0 ? x : s->w - 1 - x)];
            int dx = f->sx - s->w / 2 + x, dy = FLOOR - 55 + y;
            if (px && dx >= 0 && dx < 256) buf[dy * 256 + dx] = pals[f->who][px];
        }
}

static void bars(const Fighter *f, int x) {
    rect(x - 2, 6, 104, 12, C(31, 31, 31));
    rect(x, 8, 100, 8, C(8, 0, 0));
    rect(x, 8, f->hp, 8, f->hp > 30 ? C(4, 28, 6) : C(31, 8, 0));
    rect(x, 20, 100, 3, C(3, 3, 6));
    rect(x, 20, f->meter * 100 / 180, 3, f->meter == 180 ? C(31, 29, 0) : C(8, 16, 31));
}

// ---------- controls ----------
static void human(Fighter *f, int held, int down) {
    if (down & KEY_A) attack(f, PUNCH);
    if (down & KEY_Y) attack(f, KICK);
    if (down & KEY_X) attack(f, SP1);
    if (down & KEY_R) attack(f, SP2);
    int dir = !!(held & KEY_RIGHT) - !!(held & KEY_LEFT);
    if (isFree(f) && f->y == FLOOR) {
        int next = IDLE;
        if (held & KEY_B) next = BLOCK;
        else if (held & KEY_DOWN) next = CROUCH;
        else if (dir) next = (held & KEY_L) ? RUN : WALK;
        if (next != f->act) act(f, next, 0);
        if (next == WALK || next == RUN) f->x += dir * (next == RUN ? 3 : 2);
        if (down & KEY_UP) { f->vy = -12; f->y--; act(f, JUMP, 0); }
    } else if (f->act == JUMP) f->x += 2 * dir;
}

static int level = 1;   // 0 easy, 1 normal, 2 hard
static const char *levels[] = { "Easy  ", "Normal", "Hard  " };

static void cpu(Fighter *c, const Fighter *p) {
    //                              easy normal hard
    static const int react[3]   = {  12,    7,   3 };  // frames before it notices a move
    static const int defend[3]  = {  15,   45,  80 };  // % chance to defend a move
    static const int rate[3]    = {  55,   26,  11 };  // lower attacks more often
    static const int special[3] = { 150,   60,  15 };
    static int seen = 0, plan = IDLE;
    if (!isFree(c)) return;
    int gap = abs(c->x - p->x), next = IDLE;
    int threat = p->act == PUNCH || p->act == KICK || p->act == SP1 || p->act == SP2;

    // decide once per incoming move, after the reaction time
    if (!threat) { seen = 0; plan = IDLE; }
    else if (++seen == react[level] && gap < 80 && rand() % 100 < defend[level])
        plan = (level > 0 && p->act == PUNCH) ? CROUCH : BLOCK;

    int away = c->x > p->x ? 1 : -1;
    if (p->shot && abs(p->sx - c->x) < 30 && rand() % 100 < defend[level] / 4) plan = BLOCK;
    else if (!threat && !p->shot) plan = IDLE;
    if (plan != IDLE) next = plan;
    else if (level > 0 && c->meter < 180 && c->hp < p->hp && p->meter == 180 && gap < 70
             && c->x > 40 && c->x < 216) {          // back off from a charged special
        next = WALK;
        c->x += away;
    } else if (gap > 100) next = level ? RUN : WALK;
    else if (gap > 42) next = WALK;

    if (next != c->act) act(c, next, 0);
    if ((next == WALK || next == RUN) && gap > 42) c->x -= away * (next == RUN ? 2 : 1);

    if (gap < 80 && c->meter == 180 && rand() % special[level] == 0) attack(c, SP1 + rand() % 2);
    else if (gap < 50) {
        // hard punishes a player who is recovering from a miss
        int opening = level == 2 && threat && p->t > p->len / 2;
        if (opening || rand() % rate[level] == 0) attack(c, gap < 42 && rand() % 2 ? PUNCH : KICK);
    }
}

// ---------- drawing toolkit for both screens ----------
static const u8 font[59][5] = {{0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},{0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},{0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},{0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},{0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},{0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},{0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},{0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43}};
static u16 ui[256 * 192];
static int mainBg, subBg, uiPending, tx = -1, ty = -1;

#define WHITE C(31, 31, 31)
#define GOLD  C(31, 27, 4)
#define GREY  C(15, 15, 18)

static void text(int x, int y, const char *s, u16 col, int k) {
    for (; *s; s++, x += 6 * k) {
        int ch = *s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 90) ch = 32;
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 7; j++)
                if (font[ch - 32][i] >> j & 1) rect(x + i * k, y + j * k, k, k, col);
    }
}

static void textC(int cx, int y, const char *s, u16 col, int k) {
    int x = cx - (int)strlen(s) * 3 * k;
    text(x + 1, y + 1, s, C(0, 0, 0), k);     // drop shadow
    text(x, y, s, col, k);
}

static void box(int x, int y, int w, int h, u16 col) {
    rect(x, y, w, 2, col);
    rect(x, y + h - 2, w, 2, col);
    rect(x, y, 2, h, col);
    rect(x + w - 2, y, 2, h, col);
}

static void button(int x, int y, int w, int h, const char *label, int on) {
    rect(x, y, w, h, on ? C(17, 3, 5) : C(5, 4, 10));
    box(x, y, w, h, on ? GOLD : C(12, 10, 18));
    textC(x + w / 2, y + (h - 7) / 2, label, on ? GOLD : WHITE, 1);
}

// head of a fighter, cut from the first idle frame
static void portrait(int who, int x, int y, int w, int h) {
    const Frame *s = &sprites[who][IDLE][0];
    for (int j = 0; j < h && j < s->h; j++)
        for (int i = 0; i < w; i++) {
            int sx = s->ax - w / 2 + i;
            if (sx < 0 || sx >= s->w) continue;
            u8 px = s->p[j * s->w + sx];
            if (px) rect(x + i, y + j, 1, 1, pals[who][px]);
        }
}

// starts a new bottom screen, but only when something on it has changed
static int uiBegin(const int *state, int n) {
    static int last[16], count = -1;
    if (n == count && !memcmp(last, state, n * sizeof(int))) return 0;
    count = n;
    memcpy(last, state, n * sizeof(int));
    buf = ui;
    for (int y = 0; y < 192; y++) rect(0, y, 256, 1, C(2, 1, 4 + y / 40));
    for (int x = 0; x < 256; x += 16) {                 // checkered trim
        int odd = (x / 16) & 1;
        rect(x, 0, 16, 4, odd ? C(20, 20, 21) : C(5, 5, 6));
        rect(x, 188, 16, 4, odd ? C(5, 5, 6) : C(20, 20, 21));
    }
    return 1;
}

static void uiEnd(void) { buf = frame; uiPending = 1; }

static void flushBottom(void) {
    if (!uiPending) return;
    DC_FlushRange(ui, sizeof(ui));
    dmaCopy(ui, bgGetGfxPtr(subBg), sizeof(ui));
    uiPending = 0;
}

static void show(void) {
    swiWaitForVBlank();
    DC_FlushRange(frame, sizeof(frame));
    dmaCopy(frame, bgGetGfxPtr(mainBg), sizeof(frame));
    flushBottom();
}

// reads buttons and the touch screen
static int readInput(void) {
    scanKeys();
    int down = keysDown();
    tx = ty = -1;
    if (down & KEY_TOUCH) {
        touchPosition t;
        touchRead(&t);
        tx = t.px;
        ty = t.py;
    }
    return down;
}

static int hit(int x, int y, int w, int h) { return tx >= x && tx < x + w && ty >= y && ty < y + h; }

// ---------- same-Wi-Fi play ----------
#define PORT 8765
#define MAGIC 0x464E4146
#define TIMEOUT 300

enum { SOLO, HOST, JOIN };
typedef struct { int magic, held, down; } Input;
typedef struct { int magic, map; Fighter p, c; } State;

static int sock = -1, online = 0;
static struct sockaddr_in peer;

static int netOpen(int port) {
    if (!online) online = Wifi_InitDefault(WFC_CONNECT);
    if (!online) return 0;
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me = {0};
    me.sin_family = AF_INET;
    me.sin_port = htons(port);
    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    if (bind(sock, (struct sockaddr *)&me, sizeof(me)) < 0) return 0;
    ioctl(sock, FIONBIO, &yes);
    return 1;
}

static void netClose(void) {
    if (sock >= 0) closesocket(sock);
    sock = -1;
}

static int netRecv(void *data, int size, struct sockaddr_in *from) {
    socklen_t len = sizeof(*from);
    return recvfrom(sock, data, size, 0, (struct sockaddr *)from, &len) == size && *(int *)data == MAGIC;
}

static void netSend(const void *data, int size) {
    sendto(sock, data, size, 0, (struct sockaddr *)&peer, sizeof(peer));
}

// message on the bottom screen with one button; returns 0 once it is pressed
static void notice(const char *l1, const char *l2, const char *btn, int tag) {
    int s[] = { 90, tag };
    if (!uiBegin(s, 2)) return;
    textC(128, 50, l1, WHITE, 1);
    textC(128, 66, l2, GREY, 1);
    button(68, 120, 120, 34, btn, 1);
    uiEnd();
}

// returns 1 once two consoles have found each other, 0 if cancelled
static int lobby(int mode) {
    memcpy(frame, stage, sizeof(frame));
    textC(128, 50, "WI-FI MATCH", GOLD, 3);
    notice("CONNECTING...", "PLEASE WAIT", "...", 0);
    show();
    if (!netOpen(mode == HOST ? PORT : PORT + 1)) {
        notice("WI-FI FAILED", "CHECK SETTINGS AND RESTART", "BACK (B)", 1);
        while (pmMainLoop()) {
            int down = readInput();
            if ((down & KEY_B) || hit(68, 120, 120, 34)) break;
            show();
        }
        netClose();
        return 0;
    }
    struct in_addr mask, ip = Wifi_GetIPInfo(NULL, &mask, NULL, NULL);
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port = htons(PORT);
    peer.sin_addr.s_addr = ip.s_addr | ~mask.s_addr;   // broadcast
    int t = 0;
    while (pmMainLoop()) {
        int down = readInput();
        if ((down & KEY_B) || hit(68, 120, 120, 34)) break;
        notice(mode == HOST ? "WAITING FOR PLAYER 2" : "LOOKING FOR A HOST", "SAME WI-FI, SAME GAME FILE", "CANCEL (B)", 2 + mode);
        struct sockaddr_in from;
        if (mode == HOST) {
            Input in;
            if (netRecv(&in, sizeof(in), &from)) { peer = from; return 1; }
        } else {
            if (t++ % 20 == 0) { Input hello = { MAGIC, 0, 0 }; netSend(&hello, sizeof(hello)); }
            State s;
            // the host answers with the game state
            if (netRecv(&s, sizeof(s), &from)) { peer = from; return 1; }
        }
        show();
    }
    netClose();
    return 0;
}

// ---------- screens ----------
static void titleScreen(void) {
    Fighter f = { .y = FLOOR };
    int t = 0;
    map = 0;
    makeStage();
    while (pmMainLoop()) {
        int down = readInput();
        if ((down & (KEY_A | KEY_START)) || tx >= 0) return;
        memcpy(frame, stage, sizeof(frame));
        static const int order[5] = { 1, 3, 4, 0, 2 };   // Freddy in the middle
        f.t++;
        for (int i = 0; i < 5; i++) {
            f.who = order[i];
            f.x = 28 + i * 50;
            f.face = i > 2 ? -1 : 1;
            draw(&f);
        }
        textC(128, 8, "FNAF", GOLD, 5);
        textC(128, 46, "FIGHTERS", WHITE, 4);
        int blink = (t++ / 30) & 1;
        int s[] = { 1, blink };
        if (uiBegin(s, 2)) {
            textC(128, 30, "FNAF FIGHTERS", GOLD, 2);
            for (int i = 0; i < 5; i++) portrait(order[i], 8 + i * 49, 66, 44, 36);
            button(48, 120, 160, 36, "TAP OR PRESS START", blink);
            textC(128, 170, "A FAN GAME", GREY, 1);
            uiEnd();
        }
        show();
    }
}

// returns SOLO, HOST or JOIN, or -1 to go back to the title
static int mainMenu(int *who) {
    static const char *items[] = { "1 PLAYER VS CPU", "WI-FI: HOST A MATCH", "WI-FI: JOIN A MATCH" };
    Fighter a, b;
    reset(&a, &b, *who);
    int choice = 0;
    while (pmMainLoop()) {
        int down = readInput();
        if (down & KEY_UP) choice = (choice + 2) % 3;
        if (down & KEY_DOWN) choice = (choice + 1) % 3;
        for (int i = 0; i < 3; i++)
            if (hit(28, 34 + i * 44, 200, 36)) return i;
        if (down & KEY_A) return choice;
        if ((down & KEY_B) || hit(8, 166, 70, 20)) return -1;
        a.t++;
        b.t++;
        memcpy(frame, stage, sizeof(frame));
        draw(&a);
        draw(&b);
        textC(128, 16, "MAIN MENU", GOLD, 3);
        int s[] = { 2, choice };
        if (uiBegin(s, 2)) {
            textC(128, 14, "CHOOSE A MODE", WHITE, 1);
            for (int i = 0; i < 3; i++) button(28, 34 + i * 44, 200, 36, items[i], i == choice);
            button(8, 166, 70, 20, "BACK (B)", 0);
            uiEnd();
        }
        show();
    }
    return SOLO;
}

// returns 1 to go on, 0 to go back
static int selectScreen(int *who, int solo) {
    Fighter f = { .y = FLOOR };
    while (pmMainLoop()) {
        int down = readInput();
        if (down & KEY_LEFT) *who = (*who + NCHARS - 1) % NCHARS;
        if (down & KEY_RIGHT) *who = (*who + 1) % NCHARS;
        if (down & KEY_L) foe = (foe + NCHARS - 1) % NCHARS;
        if (down & KEY_R) foe = (foe + 1) % NCHARS;
        if (solo && (down & KEY_UP) && level < 2) level++;
        if (solo && (down & KEY_DOWN) && level > 0) level--;
        for (int i = 0; i < NCHARS; i++) {
            if (hit(3 + i * 50, 18, 48, 46)) *who = i;
            if (hit(3 + i * 50, 82, 48, 46)) foe = i;
        }
        for (int i = 0; solo && i < 3; i++)
            if (hit(8 + i * 82, 136, 76, 22)) level = i;
        if ((down & KEY_A) || hit(162, 164, 88, 22)) return 1;
        if ((down & KEY_B) || hit(6, 164, 88, 22)) return 0;
        f.t++;
        memcpy(frame, stage, sizeof(frame));
        f.who = *who; f.x = 56; f.face = 1; draw(&f);
        f.who = foe; f.x = 200; f.face = -1; draw(&f);
        textC(128, 8, "CHOOSE YOUR FIGHTER", GOLD, 2);
        textC(128, 100, "VS", WHITE, 4);
        textC(56, 180, names[*who], WHITE, 1);
        textC(200, 180, names[foe], WHITE, 1);
        int s[] = { 3, *who, foe, level, solo };
        if (uiBegin(s, 5)) {
            textC(128, 8, "YOU  (LEFT/RIGHT)", GOLD, 1);
            textC(128, 72, "RIVAL  (L/R)", WHITE, 1);
            for (int i = 0; i < NCHARS; i++)
                for (int row = 0; row < 2; row++) {
                    int y = row ? 82 : 18, on = i == (row ? foe : *who);
                    button(3 + i * 50, y, 48, 46, "", on);
                    portrait(i, 6 + i * 50, y + 3, 42, 31);
                    textC(27 + i * 50, y + 36, names[i], on ? GOLD : WHITE, 1);
                }
            if (solo)
                for (int i = 0; i < 3; i++) button(8 + i * 82, 136, 76, 22, levels[i], i == level);
            button(6, 164, 88, 22, "BACK (B)", 0);
            button(162, 164, 88, 22, "NEXT (A)", 1);
            uiEnd();
        }
        show();
    }
    return 0;
}

// returns 1 to fight, 0 to go back
static int mapScreen(void) {
    makeStage();
    while (pmMainLoop()) {
        int down = readInput(), old = map;
        if (down & KEY_LEFT) map = (map + NMAPS - 1) % NMAPS;
        if (down & KEY_RIGHT) map = (map + 1) % NMAPS;
        if (down & KEY_UP) map = (map + NMAPS - 3) % NMAPS;
        if (down & KEY_DOWN) map = (map + 3) % NMAPS;
        for (int i = 0; i < NMAPS; i++)
            if (hit(4 + i % 3 * 84, 18 + i / 3 * 48, 80, 44)) map = i;
        if (map != old) makeStage();
        if ((down & KEY_A) || hit(162, 164, 88, 22)) return 1;
        if ((down & KEY_B) || hit(6, 164, 88, 22)) return 0;
        memcpy(frame, stage, sizeof(frame));
        textC(128, 8, maps[map], GOLD, 2);
        int s[] = { 4, map };
        if (uiBegin(s, 2)) {
            textC(128, 8, "CHOOSE A MAP", GOLD, 1);
            for (int i = 0; i < NMAPS; i++) {
                int x = 4 + i % 3 * 84, y = 18 + i / 3 * 48;
                for (int j = 0; j < 44; j++)
                    for (int k = 0; k < 80; k++)
                        rect(x + k, y + j, 1, 1, bgpals[i][bgpixs[i][j * 192 / 44 * 256 + k * 256 / 80]]);
                if (i == map) box(x - 2, y - 2, 84, 48, GOLD);
            }
            button(6, 164, 88, 22, "BACK (B)", 0);
            button(162, 164, 88, 22, "FIGHT (A)", 1);
            uiEnd();
        }
        show();
    }
    return 0;
}

static const char *moves[NCHARS][4] = {
    { "PUNCH", "KICK", "GUITAR SMASH", "CHARGE" },
    { "SLASH", "KICK", "PIRATE DASH", "JUMP SCARE" },
    { "CLAW", "LUNGE", "SPRINGLOCK", "PHANTOM" },
    { "BITE", "CUPCAKE", "PIZZA POWER", "DASH" },
    { "PUNCH", "KICK", "CHARGE", "PIZZA" },
};

// health, special bar and move list on the bottom screen
static void hud(const Fighter *p, const Fighter *c, int mode) {
    int s[] = { 5, p->who, c->who, p->hp, c->hp, p->meter * 20 / 180, c->meter * 20 / 180, mode };
    if (!uiBegin(s, 8)) return;
    for (int i = 0; i < 2; i++) {
        const Fighter *f = i ? c : p;
        int y = 8 + i * 42;
        box(6, y, 46, 38, i ? C(31, 8, 4) : C(6, 16, 31));
        portrait(f->who, 8, y + 2, 42, 34);
        char line[40];
        sprintf(line, "%s %s", i == 0 ? "P1" : mode == SOLO ? "CPU" : "P2", names[f->who]);
        text(58, y + 2, line, WHITE, 1);
        sprintf(line, "HP %d", f->hp);
        text(208, y + 2, line, WHITE, 1);
        rect(58, y + 13, 192, 12, C(8, 0, 0));
        rect(58, y + 13, f->hp * 192 / 100, 12, f->hp > 30 ? C(4, 26, 6) : C(31, 8, 0));
        rect(58, y + 29, 192, 6, C(5, 5, 8));
        rect(58, y + 29, f->meter * 192 / 180, 6, f->meter == 180 ? GOLD : C(8, 16, 31));
    }
    const Fighter *me = mode == JOIN ? c : p;
    static const char *keys[4] = { "A", "Y", "X", "R" };
    for (int i = 0; i < 4; i++) {
        int x = 6 + i % 2 * 124, y = 96 + i / 2 * 24;
        int ready = i < 2 || me->meter == 180;
        rect(x, y, 120, 20, C(5, 4, 10));
        textC(x + 10, y + 7, keys[i], GOLD, 1);
        text(x + 22, y + 7, moves[me->who][i], ready ? WHITE : GREY, 1);
    }
    textC(128, 148, "B BLOCK  DOWN CROUCH  UP JUMP  L RUN", GREY, 1);
    button(68, 162, 120, 24, mode == SOLO ? "PAUSE (START)" : "LEAVE (SELECT)", 0);
    uiEnd();
}

int main(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    mainBg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    subBg = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    makeStage();

    Fighter p, c;
    int who = 0, mode = SOLO, inMenu = 1, paused = 0, choice = 0, silent = 0, over = 0;
    int remoteHeld = 0, recent[3] = {0};
    titleScreen();

    while (pmMainLoop()) {
        if (inMenu) {
            netClose();
            mode = mainMenu(&who);
            if (mode < 0) { titleScreen(); continue; }
            if (mode != JOIN) {
                // B on the map screen goes back to the fighters
                int picked;
                while ((picked = selectScreen(&who, mode == SOLO)) && !mapScreen()) {}
                if (!picked) continue;
            }
            if (mode != SOLO && !lobby(mode)) continue;
            reset(&p, &c, who);
            inMenu = paused = silent = remoteHeld = over = 0;
        }
        int down = readInput(), held = keysHeld();
        struct sockaddr_in from;

        if (mode != SOLO && ((down & KEY_SELECT) || (!over && hit(68, 162, 120, 24)))) { inMenu = 1; continue; }

        // result screen: wait a moment so mashing A does not skip it
        int done = !p.hp || !c.hp;
        over = done ? over + 1 : 0;
        if (over > 90) {
            if ((down & KEY_B) || hit(134, 120, 110, 34)) { inMenu = 1; continue; }
            if (mode != JOIN && ((down & (KEY_A | KEY_START)) || hit(12, 120, 110, 34))) {
                reset(&p, &c, who);
                over = down = 0;
            }
        }

        if (mode == SOLO && !over) {
            int toggle = (down & KEY_START) || (!paused && hit(68, 162, 120, 24));
            if (toggle) { paused = !paused; choice = 0; }
            else if (paused) {
                int pick = -1;
                if (down & KEY_UP) choice = (choice + 3) % 4;
                if (down & KEY_DOWN) choice = (choice + 1) % 4;
                for (int i = 0; i < 4; i++)
                    if (hit(48, 34 + i * 36, 160, 30)) pick = i;
                if (down & KEY_A) pick = choice;
                if (pick >= 0) {
                    paused = down = 0;
                    if (pick == 3) { inMenu = 1; continue; }
                    if (pick == 2) who = (who + 1) % NCHARS;
                    if (pick) reset(&p, &c, who);
                }
            }
            if (paused) {
                static const char *items[] = { "RESUME", "RESTART", "SWAP FIGHTER", "MAIN MENU" };
                int s[] = { 6, choice };
                if (uiBegin(s, 2)) {
                    textC(128, 12, "PAUSED", GOLD, 2);
                    for (int i = 0; i < 4; i++) button(48, 34 + i * 36, 160, 30, items[i], i == choice);
                    uiEnd();
                }
                swiWaitForVBlank();
                flushBottom();
                continue;
            }
        }

        if (mode == JOIN) {
            // send buttons, then draw whatever the host says happened
            recent[2] = recent[1];
            recent[1] = recent[0];
            recent[0] = down;       // repeated so a lost packet does not eat a press
            Input in = { MAGIC, held, recent[0] | recent[1] | recent[2] };
            netSend(&in, sizeof(in));
            State s;
            silent++;
            while (netRecv(&s, sizeof(s), &from)) {
                p = s.p;
                c = s.c;
                silent = 0;
                if (s.map != map) { map = s.map; makeStage(); }   // host picks the map
            }
        } else {
            if (mode == HOST) {
                if (down & KEY_START) reset(&p, &c, who);
                Input in;
                int remoteDown = 0;
                silent++;
                while (netRecv(&in, sizeof(in), &from)) {
                    remoteHeld = in.held;
                    remoteDown |= in.down;
                    silent = 0;
                }
                if (p.hp && c.hp) {
                    human(&p, held, down);
                    human(&c, remoteHeld, remoteDown);
                }
            } else if (p.hp && c.hp) {
                human(&p, held, down);
                cpu(&c, &p);
            }
            update(&p, &c);
            update(&c, &p);
            if (!c.hp && isFree(&p) && p.y == FLOOR) act(&p, WIN, 0);
            if (!p.hp && isFree(&c) && c.y == FLOOR) act(&c, WIN, 0);
            if (mode == HOST) {
                State s = { MAGIC, map, p, c };
                netSend(&s, sizeof(s));
            }
        }
        if (silent > TIMEOUT) { inMenu = 1; continue; }

        memcpy(frame, stage, sizeof(frame));
        bars(&p, 6);
        bars(&c, 150);
        draw(&c);
        draw(&p);
        drawShot(&p);
        drawShot(&c);

        const char *result = !c.hp ? "P1 WINS!" : mode == SOLO ? "CPU WINS" : "P2 WINS!";
        if (over > 90) {
            textC(128, 44, result, GOLD, 4);
            int s[] = { 7, mode, !c.hp };
            if (uiBegin(s, 3)) {
                textC(128, 50, result, GOLD, 3);
                if (mode != JOIN) button(12, 120, 110, 34, "REMATCH (A)", 1);
                else textC(70, 134, "HOST CAN REMATCH", GREY, 1);
                button(134, 120, 110, 34, "MENU (B)", 0);
                uiEnd();
            }
        } else hud(&p, &c, mode);
        show();
    }
    netClose();
    return 0;
}
