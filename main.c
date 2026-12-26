// FNAF Fighters: 1P vs CPU for Nintendo DS (libnds)
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include "sprites.h"

enum { IDLE, WALK, PUNCH, KICK, BLOCK, HURT, DOWN };

#define FLOOR 160

typedef struct { int x, y, vy, hp, attack, cool, block, face, who, hurt, moving, kick; } Fighter;
static int tick;

static u16 *buf;

static void rect(int x, int y, int w, int h, u16 c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < 256 && j >= 0 && j < 192) buf[j * 256 + i] = c;
}

static void draw(const Fighter *f) {
    int a = IDLE, i;
    if (!f->hp) a = DOWN;
    else if (f->hurt) a = HURT;
    else if (f->block) a = BLOCK;
    else if (f->attack) a = f->kick ? KICK : PUNCH;
    else if (f->moving) a = WALK;
    int n = counts[f->who][a];
    if (a == DOWN) i = n - 1;
    else if (a == HURT) i = (16 - f->hurt) * n / 16;
    else if (a == PUNCH || a == KICK) i = (14 - f->attack) * n / 14;
    else i = (tick / 8) % n;
    const Frame *s = &sprites[f->who][a][i];
    int left = f->x + 10 - (f->face > 0 ? s->ax : s->w - s->ax), top = f->y - s->h;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            u16 px = s->p[y * s->w + (f->face > 0 ? x : s->w - 1 - x)];
            if (px) rect(left + x, top + y, 1, 1, px);
        }
}

static void punch(Fighter *a, int kick) {
    if (!a->cool && !a->block && !a->hurt) { a->attack = 14; a->cool = kick ? 36 : 28; a->kick = kick; }
}

static void update(Fighter *a, Fighter *d) {
    a->face = d->x > a->x ? 1 : -1;
    a->y += a->vy;
    if (a->y < FLOOR) a->vy++;
    else { a->y = FLOOR; a->vy = 0; }
    if (a->x < 16) a->x = 16;
    if (a->x > 220) a->x = 220;
    if (a->cool) a->cool--;
    if (a->hurt) a->hurt--;
    if (a->attack) {
        // the hit lands once, partway through the swing
        if (a->attack == 10 && abs(a->x - d->x) < (a->kick ? 52 : 44) && abs(a->y - d->y) < 30) {
            d->hp -= d->block ? 2 : a->kick ? 14 : 10;
            if (!d->block) { d->hurt = 16; d->attack = 0; }
            d->x += a->face * 8;
            if (d->hp < 0) d->hp = 0;
        }
        a->attack--;
    }
}

static void reset(Fighter *p, Fighter *c, int who) {
    *p = (Fighter){50, FLOOR, 0, 100, 0, 0, 0, 1, who};
    *c = (Fighter){186, FLOOR, 0, 100, 0, 0, 0, -1, !who};
}

int main(void) {
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bg = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    consoleDemoInit();   // text on the bottom screen

    static u16 frame[256 * 192];
    buf = frame;
    Fighter p, c;
    int who = 0, paused = 0, choice = 0;
    reset(&p, &c, who);

    while (pmMainLoop()) {
        scanKeys();
        int held = keysHeld(), down = keysDown();
        if (down & KEY_START) { paused = !paused; choice = 0; consoleClear(); }
        else if (paused) {
            if (down & KEY_UP) choice = (choice + 2) % 3;
            if (down & KEY_DOWN) choice = (choice + 1) % 3;
            if (down & KEY_A) {
                if (choice == 2) who = !who;
                if (choice) reset(&p, &c, who);
                paused = 0;
                consoleClear();
                down = 0;   // don't punch on the same press
            }
        }
        if (paused) {
            iprintf("\x1b[6;12HPAUSED");
            iprintf("\x1b[9;8H%c Resume", choice == 0 ? '>' : ' ');
            iprintf("\x1b[11;8H%c Restart", choice == 1 ? '>' : ' ');
            iprintf("\x1b[13;8H%c Swap fighter", choice == 2 ? '>' : ' ');
            swiWaitForVBlank();
            continue;       // game is frozen, top screen keeps the last frame
        }
        tick++;
        p.moving = c.moving = 0;

        if (p.hp && c.hp) {
            p.block = (held & KEY_B) && p.y == FLOOR && !p.hurt;
            if (!p.block && !p.hurt) {
                p.moving = held & (KEY_LEFT | KEY_RIGHT);
                if (held & KEY_LEFT) p.x -= 2;
                if (held & KEY_RIGHT) p.x += 2;
                if ((down & KEY_UP) && p.y == FLOOR) p.vy = -11;
                if (down & KEY_A) punch(&p, 0);
                if (down & KEY_Y) punch(&p, 1);
            }

            // CPU: walk closer, then randomly punch or guard
            int gap = abs(c.x - p.x);
            if (c.block) c.block--;
            else if (c.hurt) {}
            else if (gap > 40) { c.x += p.x > c.x ? 1 : -1; c.moving = 1; }
            else if (p.attack && rand() % 20 == 0) c.block = 25;
            else if (rand() % 25 == 0) punch(&c, rand() & 1);

            update(&p, &c);
            update(&c, &p);
        }

        rect(0, 0, 256, 192, RGB15(4, 2, 7) | BIT(15));
        rect(0, FLOOR, 256, 32, RGB15(12, 7, 3) | BIT(15));
        rect(8, 8, p.hp, 8, RGB15(0, 31, 0) | BIT(15));
        rect(248 - c.hp, 8, c.hp, 8, RGB15(31, 10, 0) | BIT(15));
        draw(&c);
        draw(&p);

        iprintf("\x1b[2;4HFNAF FIGHTERS");
        iprintf("\x1b[5;2H%s (you)  HP %3d", who ? "Foxy  " : "Bonnie", p.hp);
        iprintf("\x1b[6;2H%s (CPU)  HP %3d", who ? "Bonnie" : "Foxy  ", c.hp);
        iprintf("\x1b[9;2HD-pad: move / jump");
        iprintf("\x1b[10;2HA: punch Y: kick B: block");
        iprintf("\x1b[11;2HSTART: pause menu");
        iprintf("\x1b[14;4H%s", !c.hp ? "YOU WIN!        " : !p.hp ? "CPU WINS!       " : "                ");

        swiWaitForVBlank();
        DC_FlushRange(frame, sizeof(frame));
        dmaCopy(frame, bgGetGfxPtr(bg), sizeof(frame));
    }
    return 0;
}
