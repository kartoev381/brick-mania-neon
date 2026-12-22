#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define W 1100
#define H 720
#define MAX_BRICKS 240
#define MAX_BALLS 12
#define MAX_PARTICLES 1200
#define MAX_POWERUPS 40
#define MAX_LASERS 30
#define SAVE_FILE "brick_mania_save.txt"
#define PI 3.14159265358979323846f

typedef enum { MENU, PLAYING, PAUSED, SHOP, GAME_OVER, VICTORY } GameState;
typedef enum { P_MULTI, P_FIRE, P_WIDE, P_SLOW, P_LIFE, P_LASER } PowerType;
typedef struct { Vector2 p, v; float r; bool fire, active; } Ball;
typedef struct { Rectangle r; int hp, maxHp; bool active, explosive; Color color; } Brick;
typedef struct { Vector2 p, v; float life, size; Color color; } Particle;
typedef struct { Rectangle r; PowerType type; float speed; bool active; } Powerup;
typedef struct { Vector2 p; bool active; } Laser;

static Ball balls[MAX_BALLS];
static Brick bricks[MAX_BRICKS];
static Particle particles[MAX_PARTICLES];
static Powerup powers[MAX_POWERUPS];
static Laser lasers[MAX_LASERS];
static int brickCount, particleCount, powerCount, laserCount;
static Rectangle paddle;
static GameState state = MENU;
static int level = 1, score = 0, lives = 3, highScore = 0, coins = 0;
static int paddleUpgrade = 0, lifeUpgrade = 0, fireUpgrade = 0;
static float powerTimer = 0, laserCooldown = 0, levelBanner = 0;
static bool laserMode = false, gameStarted = false;
static float shake = 0;
static const Color BG = { 7, 9, 24, 255 };

static float ClampF(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
static Color Neon(int i) {
    Color c[] = {{0,245,255,255},{255,50,190,255},{140,80,255,255},{70,255,150,255},{255,190,50,255}};
    return c[i % 5];
}
static void SaveGame(void) {
    FILE *f = fopen(SAVE_FILE, "w");
    if (f) { fprintf(f, "%d\n", highScore); fclose(f); }
}
static void LoadGame(void) {
    FILE *f = fopen(SAVE_FILE, "r");
    if (f) { fscanf(f, "%d", &highScore); fclose(f); }
}
static void AddParticle(Vector2 p, Color c, int amount) {
    for (int n=0; n<amount && particleCount<MAX_PARTICLES; n++) {
        float a = (float)GetRandomValue(0,359)*PI/180.0f;
        float s = (float)GetRandomValue(45,260);
        particles[particleCount++] = (Particle){p,{cosf(a)*s,sinf(a)*s},(float)GetRandomValue(35,90)/100.0f,(float)GetRandomValue(2,6),c};
    }
}
static void ResetBall(void) {
    for (int i=0;i<MAX_BALLS;i++) balls[i].active=false;
    balls[0]=(Ball){{W/2.0f,H-105},{220,-340},8,fireUpgrade>0,true};
    if(fireUpgrade>0) powerTimer=7.0f;
    paddle=(Rectangle){W/2.0f-65,H-70,130+ paddleUpgrade*12,16};
    powerTimer=0; laserMode=false;
}
static void BuildLevel(void) {
    brickCount=0; powerCount=0; laserCount=0;
    int rows=5+(level-1)/12; if(rows>9) rows=9;
    int cols=10; float bw=88, bh=25, gap=8;
    float startX=(W-(cols*bw+(cols-1)*gap))/2.0f;
    for(int y=0;y<rows;y++) for(int x=0;x<cols;x++) {
        if(brickCount>=MAX_BRICKS) break;
        if(level>3 && ((x*3+y*5+level)%11==0)) continue;
        int hp=1;
        if(level>4 && (x+y+level)%4==0) hp=2;
        if(level>12 && (x*2+y+level)%9==0) hp=3;
        Brick *b=&bricks[brickCount++];
        b->r=(Rectangle){startX+x*(bw+gap),105+y*(bh+gap),bw,bh};
        b->hp=b->maxHp=hp; b->active=true; b->explosive=(level>7 && (x+y)%8==0); b->color=Neon((x+y+level)%5);
    }
    levelBanner=2.0f;
    ResetBall();
}
static void NewGame(void) {
    score=0; coins=0; lives=3; level=1; paddleUpgrade=0; lifeUpgrade=0; fireUpgrade=0;
    particleCount=0; powerCount=0; BuildLevel(); state=PLAYING; gameStarted=true;
}
static void SpawnPower(Vector2 p) {
    if(powerCount>=MAX_POWERUPS || GetRandomValue(0,99)>24) return;
    PowerType t=(PowerType)GetRandomValue(0,5);
    powers[powerCount++]=(Powerup){{p.x-13,p.y-10,26,20},t,125,true};
}
static void BreakBrick(int idx) {
    Brick *b=&bricks[idx]; if(!b->active) return;
    b->hp--;
    AddParticle((Vector2){b->r.x+b->r.width/2,b->r.y+b->r.height/2},b->color, b->hp<=0?22:7);
    if(b->hp<=0) {
        b->active=false; score+=10*b->maxHp; coins+=1;
        if(b->explosive) {
            shake=0.18f;
            for(int j=0;j<brickCount;j++) if(bricks[j].active && j!=idx) {
                float dx=(bricks[j].r.x+b->r.x)/2-(b->r.x+b->r.width/2);
                float dy=(bricks[j].r.y+b->r.y)/2-(b->r.y+b->r.height/2);
                if(dx*dx+dy*dy<12500) { bricks[j].hp--; if(bricks[j].hp<=0) { bricks[j].active=false; score+=10; coins++; AddParticle((Vector2){bricks[j].r.x+bricks[j].r.width/2,bricks[j].r.y+bricks[j].r.height/2},bricks[j].color,12); } }
            }
        }
        SpawnPower((Vector2){b->r.x+b->r.width/2,b->r.y+b->r.height/2});
    } else { score+=3; }
    if(score>highScore) { highScore=score; SaveGame(); }
}
static int RemainingBricks(void) { int n=0; for(int i=0;i<brickCount;i++) if(bricks[i].active)n++; return n; }
static void ActivatePower(PowerType t) {
    switch(t) {
        case P_MULTI: {
            int base=-1; for(int i=0;i<MAX_BALLS;i++) if(balls[i].active){base=i;break;}
            if(base>=0) for(int i=0;i<MAX_BALLS;i++) if(!balls[i].active) {
                balls[i]=balls[base]; balls[i].v= (Vector2){balls[base].v.x*cosf(0.55f)-balls[base].v.y*sinf(0.55f),balls[base].v.x*sinf(0.55f)+balls[base].v.y*cosf(0.55f)}; break;
            } break;
        }
        case P_FIRE: for(int i=0;i<MAX_BALLS;i++) if(balls[i].active) balls[i].fire=true; powerTimer=9; break;
        case P_WIDE: paddle.width=190+paddleUpgrade*12; powerTimer=10; break;
        case P_SLOW: for(int i=0;i<MAX_BALLS;i++) if(balls[i].active) {balls[i].v.x*=0.75f;balls[i].v.y*=0.75f;} break;
        case P_LIFE: if(lives<9) lives++; break;
        case P_LASER: laserMode=true; powerTimer=10; break;
    }
}
static const char *PowerName(PowerType t) {
    const char *n[]={"MULTI BALL","FIRE BALL","WIDE PADDLE","SLOW MOTION","EXTRA LIFE","LASER MODE"}; return n[t];
}
static void UpdateGame(float dt) {
    float mx=GetMousePosition().x;
    if(IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) mx=GetMousePosition().x;
    if(IsKeyDown(KEY_LEFT)||IsKeyDown(KEY_A)) mx=paddle.x-500*dt+paddle.width/2;
    if(IsKeyDown(KEY_RIGHT)||IsKeyDown(KEY_D)) mx=paddle.x+500*dt+paddle.width/2;
    paddle.x=ClampF(mx-paddle.width/2,15,W-paddle.width-15);
    if(IsKeyPressed(KEY_SPACE) && !balls[0].active) ResetBall();
    if(powerTimer>0) {powerTimer-=dt; if(powerTimer<=0){paddle.width=130+paddleUpgrade*12; laserMode=false; for(int i=0;i<MAX_BALLS;i++)balls[i].fire=false;}}
    laserCooldown-=dt;
    if(laserMode && IsKeyDown(KEY_SPACE) && laserCooldown<=0 && laserCount<MAX_LASERS) { lasers[laserCount++]=(Laser){{paddle.x+paddle.width/2,paddle.y},true}; laserCooldown=.25f; }
    for(int i=0;i<laserCount;i++) if(lasers[i].active) {
        lasers[i].p.y-=650*dt;
        if(lasers[i].p.y<75) lasers[i].active=false;
        for(int j=0;j<brickCount;j++) if(bricks[j].active && CheckCollisionPointRec(lasers[i].p,bricks[j].r)) {BreakBrick(j);lasers[i].active=false;break;}
    }
    for(int i=0;i<MAX_BALLS;i++) if(balls[i].active) {
        Ball *b=&balls[i]; b->p.x+=b->v.x*dt; b->p.y+=b->v.y*dt;
        if(b->p.x<b->r+10){b->p.x=b->r+10;b->v.x=fabsf(b->v.x);}
        if(b->p.x>W-b->r-10){b->p.x=W-b->r-10;b->v.x=-fabsf(b->v.x);}
        if(b->p.y<75){b->p.y=75;b->v.y=fabsf(b->v.y);}
        if(b->v.y>0 && CheckCollisionCircleRec(b->p,b->r,paddle)) {
            float hit=(b->p.x-(paddle.x+paddle.width/2))/(paddle.width/2);
            b->v.x=hit*390; b->v.y=-sqrtf(fmaxf(180000-b->v.x*b->v.x,90000)); b->p.y=paddle.y-b->r-1;
        }
        for(int j=0;j<brickCount;j++) if(bricks[j].active && CheckCollisionCircleRec(b->p,b->r,bricks[j].r)) {
            Rectangle r=bricks[j].r;
            float prevY=b->p.y-b->v.y*dt;
            if(prevY+b->r<=r.y || prevY-b->r>=r.y+r.height) b->v.y=-b->v.y; else b->v.x=-b->v.x;
            if(b->fire) { BreakBrick(j); if(bricks[j].active) BreakBrick(j); } else BreakBrick(j);
            b->p.y+=b->v.y*dt*1.5f; break;
        }
        if(b->p.y>H+20) b->active=false;
    }
    bool any=false; for(int i=0;i<MAX_BALLS;i++) if(balls[i].active)any=true;
    if(!any) { lives--; if(lives<=0)state=GAME_OVER; else ResetBall(); }
    for(int i=0;i<powerCount;i++) if(powers[i].active) {
        powers[i].r.y+=powers[i].speed*dt;
        if(CheckCollisionRecs(powers[i].r,paddle)){ActivatePower(powers[i].type);powers[i].active=false;}
        if(powers[i].r.y>H)powers[i].active=false;
    }
    for(int i=0;i<particleCount;i++) {Particle *p=&particles[i];p->p.x+=p->v.x*dt;p->p.y+=p->v.y*dt;p->v.y+=260*dt;p->life-=dt;}
    int out=0;for(int i=0;i<particleCount;i++)if(particles[i].life>0)particles[out++]=particles[i];particleCount=out;
    if(levelBanner>0)levelBanner-=dt;
    if(RemainingBricks()==0 && state==PLAYING) { if(level>=100)state=VICTORY; else {level++; BuildLevel(); state=SHOP;} }
    if(shake>0)shake-=dt;
}
static void DrawTextCentered(const char *s,int y,int size,Color c) { DrawText(s,W/2-MeasureText(s,size)/2,y,size,c); }
static void DrawBackground(void) {
    ClearBackground(BG);
    for(int x=0;x<W;x+=48) DrawLine(x,65,x,H,(Color){20,35,65,90});
    for(int y=65;y<H;y+=48) DrawLine(0,y,W,y,(Color){20,35,65,90});
    for(int i=0;i<45;i++){float x=(i*173)%W;float y=(i*97)%H;DrawCircle((int)x,(int)y,1,(Color){80,130,200,90});}
    DrawLineEx((Vector2){0,65},(Vector2){W,65},2,(Color){0,220,255,100});
}
static void DrawGame(void) {
    DrawBackground();
    for(int i=0;i<brickCount;i++) if(bricks[i].active) {
        Brick *b=&bricks[i];
        DrawRectangleRounded((Rectangle){b->r.x-2,b->r.y-2,b->r.width+4,b->r.height+4},.2f,5,(Color){b->color.r,b->color.g,b->color.b,45});
        DrawRectangleRounded(b->r,.18f,5,b->color);
        DrawRectangle(b->r.x+4,b->r.y+3,b->r.width-8,4,(Color){255,255,255,90});
        if(b->maxHp>1) DrawText(TextFormat("%d",b->hp),(int)(b->r.x+b->r.width/2-5),(int)b->r.y+5,15,WHITE);
        if(b->explosive) DrawCircle((int)(b->r.x+b->r.width-9),(int)(b->r.y+8),3,WHITE);
    }
    DrawRectangleRounded((Rectangle){paddle.x-4,paddle.y-4,paddle.width+8,paddle.height+8},.5f,8,(Color){0,245,255,55});
    DrawRectangleRounded(paddle,.5f,8,(Color){0,230,255,255});
    for(int i=0;i<MAX_BALLS;i++)if(balls[i].active){Color c=balls[i].fire?ORANGE:WHITE;DrawCircleV(balls[i].p,balls[i].r+5,(Color){c.r,c.g,c.b,45});DrawCircleV(balls[i].p,balls[i].r,c);}
    for(int i=0;i<powerCount;i++)if(powers[i].active){Color c=Neon(powers[i].type);DrawRectangleRounded(powers[i].r,.3f,5,c);DrawText("+",(int)powers[i].r.x+7,(int)powers[i].r.y+1,17,WHITE);}
    for(int i=0;i<laserCount;i++)if(lasers[i].active){DrawLineEx(lasers[i].p,(Vector2){lasers[i].p.x,lasers[i].p.y-18},4,(Color){255,60,220,255});}
    for(int i=0;i<particleCount;i++){Particle *p=&particles[i];Color c=p->color;c.a=(unsigned char)(255*ClampF(p->life,0,1));DrawCircleV(p->p,p->size*p->life,c);}
    DrawRectangle(0,0,W,55,(Color){5,8,20,245});
    DrawText(TextFormat("SCORE %07d",score),25,17,21,WHITE);DrawText(TextFormat("LEVEL %03d/100",level),430,17,21,(Color){0,240,255,255});DrawText(TextFormat("LIVES %d",lives),850,17,21,(Color){255,80,150,255});
    if(levelBanner>0){DrawTextCentered(TextFormat("LEVEL %d",level),75,28,(Color){0,240,255,220});}
    if(laserMode)DrawText("LASER READY: HOLD SPACE",25,H-28,16,(Color){255,70,220,255});
}
static void DrawButton(Rectangle r,const char *label,bool selected) { DrawRectangleRounded(r,.25f,8,selected?(Color){0,190,220,230}:(Color){18,30,58,240});DrawRectangleRoundedLines(r,.25f,8,2,(Color){0,235,255,255});DrawText(label,(int)(r.x+r.width/2-MeasureText(label,22)/2),(int)r.y+13,22,WHITE); }
int main(void) {
    SetConfigFlags(FLAG_MSAA_4X_HINT|FLAG_VSYNC_HINT);
    InitWindow(W,H,"BRICK MANIA: NEON EDITION");SetTargetFPS(120);SetExitKey(KEY_NULL);
    SetRandomSeed((unsigned int)time(NULL));LoadGame();
    while(!WindowShouldClose()) {
        float dt=GetFrameTime(); if(dt>0.033f)dt=0.033f;
        if(state==PLAYING) {
            if(IsKeyPressed(KEY_ESCAPE))state=PAUSED;
            else UpdateGame(dt);
        } else if(state==MENU) {if(IsKeyPressed(KEY_ENTER))NewGame();}
        else if(state==PAUSED) {if(IsKeyPressed(KEY_ESCAPE)||IsKeyPressed(KEY_ENTER))state=PLAYING;}
        else if(state==SHOP) {
            if(IsKeyPressed(KEY_ONE)&&coins>=5){coins-=5;paddleUpgrade++;}
            if(IsKeyPressed(KEY_TWO)&&coins>=8){coins-=8;lifeUpgrade++;lives++;}
            if(IsKeyPressed(KEY_THREE)&&coins>=7){coins-=7;fireUpgrade++;}
            if(IsKeyPressed(KEY_ENTER)){BuildLevel();state=PLAYING;}
        } else if(state==GAME_OVER||state==VICTORY) {if(IsKeyPressed(KEY_ENTER))state=MENU;}
        BeginDrawing();
        if(state==PLAYING||state==PAUSED||state==SHOP)DrawGame();else DrawBackground();
        if(state==MENU) {
            DrawTextCentered("BRICK MANIA",165,68,(Color){0,245,255,255});DrawTextCentered("NEON EDITION",235,28,(Color){255,60,190,255});
            DrawTextCentered("BREAK THE BRICKS. MASTER THE CHAOS.",315,20,LIGHTGRAY);
            DrawButton((Rectangle){W/2-140,385,280,54},"PRESS ENTER TO PLAY",true);
            DrawTextCentered(TextFormat("BEST SCORE: %d",highScore),480,22,WHITE);
            DrawTextCentered("MOVE: MOUSE / A-D     PAUSE: ESC     LASER: SPACE",560,17,(Color){130,160,190,255});
        } else if(state==PAUSED) {
            DrawRectangle(0,0,W,H,(Color){0,0,0,175});DrawTextCentered("PAUSED",270,54,(Color){0,240,255,255});DrawTextCentered("PRESS ENTER OR ESC TO RESUME",365,22,WHITE);
        } else if(state==SHOP) {
            DrawRectangle(0,0,W,H,(Color){3,5,20,230});DrawTextCentered("UPGRADE SHOP",135,48,(Color){0,245,255,255});
            DrawTextCentered(TextFormat("COINS: %d",coins),220,25,YELLOW);
            DrawTextCentered("1  WIDER PADDLE       COST 5",300,23,WHITE);DrawTextCentered("2  EXTRA LIFE         COST 8",355,23,WHITE);DrawTextCentered("3  FIRE POWER         COST 7",410,23,WHITE);
            DrawTextCentered("PRESS 1 / 2 / 3 TO BUY, THEN ENTER",510,19,(Color){255,80,190,255});
        } else if(state==GAME_OVER) {
            DrawTextCentered("GAME OVER",220,62,(Color){255,55,110,255});DrawTextCentered(TextFormat("SCORE: %d",score),320,30,WHITE);DrawTextCentered("PRESS ENTER FOR MENU",420,22,LIGHTGRAY);
        } else if(state==VICTORY) {
            DrawTextCentered("YOU ARE THE BRICK MASTER!",210,48,(Color){0,255,180,255});DrawTextCentered(TextFormat("FINAL SCORE: %d",score),310,30,WHITE);DrawTextCentered("100 LEVELS CLEARED",370,23,YELLOW);DrawTextCentered("PRESS ENTER FOR MENU",450,22,LIGHTGRAY);
        }
        EndDrawing();
    }
    SaveGame();CloseWindow();return 0;
}
