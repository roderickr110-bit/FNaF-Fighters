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

typedef struct { int x, y, vy, hp, who, face, act, t, len, cool, meter, hit; } Fighter;

static u16 frame[256 * 192], stage[256 * 192];
static u16 *buf;
static int foe = 1;     // the other side's fighter
static const char *names[] = { "Bonnie", "Foxy  ", "Spring" };

static void rect(int x, int y, int w, int h, u16 c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < 256 && j >= 0 && j < 192) buf[j * 256 + i] = c;
}

static void showStage(void) {
    buf = stage;
    for (int y = 0; y < 150; y++) rect(0, y, 256, 1, C(2 + y / 30, 1 + y / 60, 5 + y / 20));
    for (int x = 14; x < 256; x += 76) {                    // red curtains
        for (int i = 0; i < 24; i++) rect(x + i, 24, 1, 126, i % 8 < 4 ? C(14, 1, 3) : C(9, 0, 2));
        rect(x - 3, 21, 30, 5, C(24, 18, 5));
    }
    for (int y = 150; y < 192; y += 11)                     // checkered floor
        for (int x = 0; x < 256; x += 16)
            rect(x, y, 16, 11, ((x / 16 + y / 11) & 1) ? C(5, 5, 6) : C(17, 17, 18));
    buf = frame;
}

static int map = 0;
static const char *maps[] = { "Show Stage ", "Pirate Cove", "Back Alley " };

static void makeStage(void) {
    if (map == 0) { showStage(); return; }
    buf = stage;
    if (map == 1) {                                         // Pirate Cove
        for (int y = 0; y < 150; y++) rect(0, y, 256, 1, C(4, 1, 6 + y / 25));
        for (int x = 0; x < 256; x++) {                     // purple curtains, parted in the middle
            int edge = x < 128 ? x : 255 - x;
            if (edge < 62) rect(x, 0, 1, 150 - edge, edge % 12 < 6 ? C(13, 3, 18) : C(8, 1, 12));
        }
        for (int i = 0; i < 24; i++)                        // stars
            rect(70 + (i * 47) % 116, 14 + (i * 29) % 110, 2, 2, C(31, 29, 10));
        for (int y = 150; y < 192; y += 7) {                // wooden deck
            rect(0, y, 256, 7, C(14, 8, 3));
            rect(0, y, 256, 1, C(7, 4, 1));
            for (int x = (y * 3) % 50; x < 256; x += 50) rect(x, y, 1, 7, C(7, 4, 1));
        }
    } else {                                                // Back Alley at night
        for (int y = 0; y < 150; y++) rect(0, y, 256, 1, C(1, 2 + y / 40, 6 + y / 18));
        for (int i = 0; i < 16; i++)
            rect((i * 61) % 256, (i * 23) % 50, 1, 1, C(31, 31, 31));
        rect(206, 16, 18, 26, C(30, 30, 24));               // moon
        rect(202, 20, 26, 18, C(30, 30, 24));
        for (int y = 70; y < 150; y += 8)                   // brick wall
            for (int x = -((y / 8) % 2) * 10; x < 256; x += 20)
                rect(x, y, 19, 7, C(12, 5, 4));
        rect(0, 150, 256, 42, C(7, 7, 8));                  // pavement
        for (int x = 8; x < 256; x += 44) rect(x, 178, 24, 3, C(24, 21, 6));
    }
    buf = frame;
}

static void show(int bg);
// returns 1 to start, 0 to go back
static int mapScreen(int bg) {
    consoleClear();
    makeStage();
    while (pmMainLoop()) {
        scanKeys();
        int down = keysDown();
        if (down & (KEY_LEFT | KEY_RIGHT)) {
            map = (map + (down & KEY_LEFT ? 2 : 1)) % 3;
            makeStage();
        }
        if (down & (KEY_A | KEY_B)) { consoleClear(); return !!(down & KEY_A); }
        memcpy(frame, stage, sizeof(frame));
        iprintf("\x1b[2;10HCHOOSE A MAP");
        iprintf("\x1b[9;8H< %s >", maps[map]);
        iprintf("\x1b[17;4HA: fight       B: back");
        show(bg);
    }
    return 0;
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
    if (sp && !shift && a->t > 10 && abs(a->x - d->x) > 30 && !(a->who == 1 && a->act == SP2) && !(a->who == 2 && a->act == SP1)) a->x += 4 * a->face;

    if (!shift && (sp || a->act == PUNCH || a->act == KICK) && !a->hit && a->t >= a->len / 2) {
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
            u16 px = s->p[y * s->w + (f->face > 0 ? x : s->w - 1 - x)];
            if (px && left + x >= 0 && left + x < 256) buf[(top + y) * 256 + left + x] = px;
        }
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
    consoleClear();
    iprintf("\x1b[10;4HConnecting to Wi-Fi...");
    swiWaitForVBlank();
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

// returns 1 once two consoles have found each other, 0 if cancelled
static int lobby(int mode) {
    if (!netOpen(mode == HOST ? PORT : PORT + 1)) {
        consoleClear();
        iprintf("\x1b[9;2HWi-Fi failed. Check the DS");
        iprintf("\x1b[10;2Hconnection settings, then");
        iprintf("\x1b[11;2Hrestart the game. B: back");
        while (pmMainLoop()) { scanKeys(); if (keysDown() & KEY_B) break; swiWaitForVBlank(); }
        netClose();
        return 0;
    }
    struct in_addr mask, ip = Wifi_GetIPInfo(NULL, &mask, NULL, NULL);
    memset(&peer, 0, sizeof(peer));
    peer.sin_family = AF_INET;
    peer.sin_port = htons(PORT);
    peer.sin_addr.s_addr = ip.s_addr | ~mask.s_addr;   // broadcast
    consoleClear();
    int t = 0;
    while (pmMainLoop()) {
        scanKeys();
        if (keysDown() & KEY_B) break;
        iprintf("\x1b[9;4H%s", mode == HOST ? "Waiting for player 2..." : "Looking for a host...");
        iprintf("\x1b[12;4HB: cancel");
        struct sockaddr_in from;
        if (mode == HOST) {
            Input in;
            if (netRecv(&in, sizeof(in), &from)) { peer = from; consoleClear(); return 1; }
        } else {
            if (t++ % 20 == 0) { Input hello = { MAGIC, 0, 0 }; netSend(&hello, sizeof(hello)); }
            State s;
            // the host answers with the game state
            if (netRecv(&s, sizeof(s), &from)) { peer = from; consoleClear(); return 1; }
        }
        swiWaitForVBlank();
    }
    netClose();
    return 0;
}

// ---------- screens ----------
static void show(int bg) {
    swiWaitForVBlank();
    DC_FlushRange(frame, sizeof(frame));
    dmaCopy(frame, bgGetGfxPtr(bg), sizeof(frame));
}

static void box(int x, int y, int w, int h, u16 col) {
    rect(x, y, w, 3, col);
    rect(x, y + h - 3, w, 3, col);
    rect(x, y, 3, h, col);
    rect(x + w - 3, y, 3, h, col);
}

// returns 1 to start the match, 0 to go back
static int selectScreen(int bg, int *who, int solo) {
    Fighter f = { .y = FLOOR, .face = 1 };
    consoleClear();
    while (pmMainLoop()) {
        scanKeys();
        int down = keysDown();
        if (down & KEY_LEFT) *who = (*who + 2) % 3;
        if (down & KEY_RIGHT) *who = (*who + 1) % 3;
        if (down & KEY_L) foe = (foe + 2) % 3;
        if (down & KEY_R) foe = (foe + 1) % 3;
        if (solo && (down & KEY_UP) && level < 2) level++;
        if (solo && (down & KEY_DOWN) && level > 0) level--;
        if (down & (KEY_A | KEY_B)) { consoleClear(); return !!(down & KEY_A); }
        f.t++;
        memcpy(frame, stage, sizeof(frame));
        box(8 + *who * 82, 44, 76, 136, C(31, 29, 0));
        for (int i = 0; i < 3; i++) {
            f.who = i;
            f.x = 46 + i * 82;
            draw(&f);
        }
        iprintf("\x1b[2;7HCHOOSE YOUR FIGHTER");
        iprintf("\x1b[6;4HYou:   < %s >", names[*who]);
        iprintf("\x1b[8;4HRival: L %s R", names[foe]);
        if (solo) {
            iprintf("\x1b[11;4HCPU level: %s", levels[level]);
            iprintf("\x1b[13;4HUp/Down: change level");
        }
        iprintf("\x1b[17;4HA: next        B: back");
        show(bg);
    }
    return 0;
}

static int mainMenu(int bg, int *who) {
    static const char *items[] = { "1 Player vs CPU", "Wi-Fi: Host a match", "Wi-Fi: Join a match" };
    Fighter a, b;
    reset(&a, &b, *who);
    int choice = 0;
    consoleClear();
    while (pmMainLoop()) {
        scanKeys();
        int down = keysDown();
        if (down & KEY_UP) choice = (choice + 2) % 3;
        if (down & KEY_DOWN) choice = (choice + 1) % 3;
        if (down & KEY_A) { consoleClear(); return choice; }
        a.t++;
        b.t++;
        memcpy(frame, stage, sizeof(frame));
        draw(&a);
        draw(&b);
        iprintf("\x1b[2;9HFNAF FIGHTERS");
        for (int i = 0; i < 3; i++)
            iprintf("\x1b[%d;5H%c %s", 7 + i * 2, i == choice ? '>' : ' ', items[i]);
        iprintf("\x1b[18;5HUp/Down pick   A start");
        show(bg);
    }
    return SOLO;
}

int main(void) {
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    consoleDemoInit();
    makeStage();

    Fighter p, c;
    int who = 0, mode = SOLO, inMenu = 1, paused = 0, choice = 0, silent = 0;
    int remoteHeld = 0, recent[3] = {0};

    while (pmMainLoop()) {
        if (inMenu) {
            netClose();
            mode = mainMenu(bg, &who);
            if (mode != JOIN) {
                // B on the map screen goes back to the fighters
                int picked;
                while ((picked = selectScreen(bg, &who, mode == SOLO)) && !mapScreen(bg)) {}
                if (!picked) continue;
            }
            if (mode != SOLO && !lobby(mode)) continue;
            reset(&p, &c, who);
            inMenu = paused = silent = remoteHeld = 0;
        }
        scanKeys();
        int held = keysHeld(), down = keysDown();
        struct sockaddr_in from;

        if (mode != SOLO && (down & KEY_SELECT)) { inMenu = 1; continue; }

        if (mode == SOLO) {
            if (down & KEY_START) { paused = !paused; choice = 0; consoleClear(); }
            else if (paused) {
                if (down & KEY_UP) choice = (choice + 3) % 4;
                if (down & KEY_DOWN) choice = (choice + 1) % 4;
                if (down & KEY_A) {
                    paused = 0;
                    down = 0;
                    consoleClear();
                    if (choice == 3) { inMenu = 1; continue; }
                    if (choice == 2) who = (who + 1) % 3;
                    if (choice) reset(&p, &c, who);
                }
            }
            if (paused) {
                static const char *items[] = { "Resume", "Restart", "Swap fighter", "Main menu" };
                iprintf("\x1b[5;12HPAUSED");
                for (int i = 0; i < 4; i++)
                    iprintf("\x1b[%d;8H%c %s", 8 + i * 2, i == choice ? '>' : ' ', items[i]);
                swiWaitForVBlank();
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

        iprintf("\x1b[1;9HFNAF FIGHTERS");
        iprintf("\x1b[4;3HP1 %s  HP %3d", names[p.who], p.hp);
        iprintf("\x1b[5;3H%s %s  HP %3d", mode == SOLO ? "CPU" : "P2 ", names[c.who], c.hp);
        iprintf("\x1b[8;3HA punch      Y kick");
        iprintf("\x1b[9;3HB block      Down crouch");
        iprintf("\x1b[10;3HUp jump      L+move run");
        iprintf("\x1b[11;3HX special 1  R special 2");
        iprintf("\x1b[13;3HSpecials need a yellow bar");
        iprintf("\x1b[15;3H%s", mode == SOLO ? "START pause menu" : mode == HOST ? "START restart SELECT leave" : "SELECT leave");
        if (mode == SOLO) iprintf("\x1b[17;3HCPU level: %s", levels[level]);
        iprintf("\x1b[19;11H%s", !c.hp ? "P1 WINS!" : !p.hp ? (mode == SOLO ? "CPU WINS" : "P2 WINS!") : "        ");
        show(bg);
    }
    netClose();
    return 0;
}
