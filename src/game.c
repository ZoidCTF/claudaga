#include "game.h"
#include "audio.h"
#include "font.h"

static void name_commit(Game *g);

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const SDL_Color WHITE  = { 255, 255, 255, 255 };
static const SDL_Color YELLOW = { 255, 216,   0, 255 };
static const SDL_Color CYAN   = {   0, 224, 255, 255 };
static const SDL_Color RED    = { 255,  72,  72, 255 };
static const SDL_Color DIM    = { 150, 150, 168, 255 };

/* Collision is a distance test rather than a box. The art inside a 16x16 cell
   is smaller than the cell, so these are all tighter than half a sprite - the
   arcade is famously forgiving about near misses and matching that matters
   more than being geometrically exact. */
#define R_SHOT_ENEMY    (tune.ENEMY_HIT_RADIUS + 2.0f)
#define R_ENEMY_SHIP    tune.ENEMY_SHIP_RADIUS

/* ------------------------------------------------------------------ stars */

#define STAR_COUNT 96

typedef struct {
    float     x, y, speed;
    int       phase;
    bool      lit;
    SDL_Color color;
} Star;

static Star s_stars[STAR_COUNT];

static void stars_init(void)
{
    static const SDL_Color palette[] = {
        { 255, 255, 255, 255 }, { 255,  96,  96, 255 },
        { 128, 192, 255, 255 }, { 255, 255, 128, 255 },
        { 128, 255, 192, 255 },
    };
    for (int i = 0; i < STAR_COUNT; ++i) {
        Star *s = &s_stars[i];
        s->x     = (float)(rand() % GAME_W);
        s->y     = (float)(rand() % GAME_H);
        s->speed = 0.25f + (float)(rand() % 100) / 100.0f * 0.75f;
        s->phase = 20 + rand() % 120;
        s->lit   = (rand() & 1) != 0;
        s->color = palette[rand() % ARRAY_COUNT(palette)];
    }
}

static void stars_update(void)
{
    for (int i = 0; i < STAR_COUNT; ++i) {
        Star *s = &s_stars[i];
        s->y += s->speed;
        if (s->y >= GAME_H) {
            s->y = 0.0f;
            s->x = (float)(rand() % GAME_W);
        }
        if (--s->phase <= 0) {
            s->lit   = !s->lit;
            s->phase = 20 + rand() % 120;
        }
    }
}

static void stars_draw(Gfx *g)
{
    for (int i = 0; i < STAR_COUNT; ++i) {
        const Star *s = &s_stars[i];
        if (!s->lit) continue;
        SDL_SetRenderDrawColor(g->renderer, s->color.r, s->color.g, s->color.b, 255);
        SDL_Rect px = { (int)s->x, (int)s->y, 1, 1 };
        SDL_RenderFillRect(g->renderer, &px);
    }
}

void game_background_update(void) { stars_update(); }
void game_background_draw(Gfx *gfx) { stars_draw(gfx); }

/* ------------------------------------------------------------------ setup */

static void clear_shots(Game *g);
static void start_stage(Game *g);

/* Reports what a freshly handed-out wave looks like: any boss already showing
   damage, or any shot still live, means something leaked across the stage
   boundary. */
static void trace_new_wave(const Game *g)
{
    int damaged = 0, live_shots = 0;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        const Enemy *e = &g->wave.enemies[i];
        if (e->hits > 0) ++damaged;
    }
    for (int i = 0; i < MAX_SHOTS; ++i) if (g->shots[i].alive) ++live_shots;
    int enemy_shots = 0;
    for (int i = 0; i < MAX_ENEMY_SHOTS; ++i) {
        if (g->wave.shot[i].alive) ++enemy_shots;
    }
    printf("tick %d: stage %d starts - damaged bosses %d, stray shots %d, "
           "stray missiles %d\n",
           g->tick, g->stage, damaged, live_shots, enemy_shots);
}

void game_init(Game *g)
{
    memset(g, 0, sizeof *g);
    g->first_stage  = 1;
    g->always_dual  = false;
    g->other_score  = -1;
    wave_init(&g->wave);
    stars_init();

    g->quiet = true;    /* this one is scenery for the menu, not a stage */
    game_restart(g);
    g->quiet = false;

    hiscore_load();
}

void game_restart(Game *g)
{
    g->score       = 0;
    g->stage       = g->first_stage > 0 ? g->first_stage : 1;
    g->tick        = 0;
    g->stage_clear = 0;
    g->game_over   = 0;
    g->last_death_tick = 0;

    g->player.x        = GAME_W / 2.0f;
    g->player.alive    = true;
    g->player.dual     = g->always_dual;
    g->player.lives    = tune.START_LIVES;
    g->player.respawn  = 0;
    g->player.captured = false;
    g->player.cap_boss = -1;
    g->rescue_active   = false;

    clear_shots(g);
    g->fire_cooldown = 0;

    g->bonus_hits  = 0;
    g->bonus_award = 0;
    g->finished    = false;
    g->turn_over   = false;

    g->over           = false;
    g->next_life      = tune.FIRST_EXTRA_LIFE;
    g->extra_msg      = 0;
    g->shots_fired    = 0;
    g->shots_hit      = 0;
    g->results        = 0;
    g->results_armed  = false;
    g->record         = false;
    g->entry_id       = 0;
    g->naming         = false;

    fx_reset(&g->fx);
    start_stage(g);
}

/* Every fourth stage from the third is a bonus round, as on the real board:
   3, 7, 11 and so on. */
static bool is_challenge_stage(int stage)
{
    return stage >= 3 && ((stage - 3) % 4) == 0;
}

/* The music belongs to the stage, not to the moment a stage begins. Started
   only from start_stage, every route that reached a stage without starting one
   arrived silent: --stage's deliberately quiet restart, the first frame of a
   run that opens in play, and a two-player hand-over. Asserting the state
   covers all three, and whatever route comes next. */
bool game_stage_music(const Game *g)
{
    /* Not once the round is over: the payout stops the music deliberately, and
       the stage number does not change until the next one starts. */
    if (is_challenge_stage(g->stage) && g->stage_clear == 0 && !g->finished) {
        audio_music(MUSIC_BONUS);
        return true;
    }
    audio_music_stop();
    return false;
}

/* How many challenging stages come before this one. Used to count the ordinary
   stages, which is what picks the entry the wave flies in on - a bonus round
   flies no entry, so counting it would waste a set. */
static int challenges_before(int stage)
{
    return stage <= 3 ? 0 : (stage - 4) / 4 + 1;
}

/* Hands out whichever kind of wave the stage number calls for. */
/* Hands out whichever kind of wave the stage number calls for.

   Silent while the game is merely being set up. game_init builds a whole game
   behind the title screen so the menu has something to draw a starfield over,
   and that used to announce itself: the round-start jingle played over the
   menu appearing, every launch, for a stage nobody was about to play. */
static void start_stage(Game *g)
{
    if (is_challenge_stage(g->stage)) {
        wave_restart_challenge(&g->wave, g->stage, (g->stage - 3) / 4);
        if (!g->quiet) audio_music(MUSIC_BONUS);
    } else {
        wave_restart(&g->wave, g->stage,
                     g->stage - 1 - challenges_before(g->stage));
        if (!g->quiet) audio_music_stop();
    }
    if (!g->quiet) audio_play(SFX_STAGE);
}

/* ------------------------------------------------------------- collision */

static float dist2(Vec2 a, Vec2 b)
{
    float dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

static Vec2 player_pos(const Game *g)
{
    Vec2 p = { g->player.x, (float)PLAYER_Y };
    return p;
}

/* Where each hull sits. A single fighter is one at the centre; a dual is two
   either side of it. Everything that needs to hit or be hit works through
   this, so the pair is genuinely two targets rather than one wide one. */
static int player_hulls(const Game *g, Vec2 *out)
{
    if (!g->player.dual) {
        out[0] = player_pos(g);
        return 1;
    }
    out[0].x = g->player.x - tune.DUAL_OFFSET; out[0].y = (float)PLAYER_Y;
    out[1].x = g->player.x + tune.DUAL_OFFSET; out[1].y = (float)PLAYER_Y;
    return 2;
}

/* A dual fighter that takes a hit loses the rescued hull and flies on as a
   single. That is the point of rescuing one: it buys a hit, not a life. */
static bool lose_wingman(Game *g, Vec2 at)
{
    if (!g->player.dual) return false;
    g->player.dual = false;
    fx_blast_player(&g->fx, at);
    return true;
}

static void start_capture(Game *g, int boss)
{
    if (g->player.captured) return;

    g->player.captured = true;
    g->player.alive    = false;
    g->gone_tick       = g->tick;

    /* Deliberately not a turn over. A capture costs a fighter, but the arcade
       sends the same player straight back out - the whole point is that the
       fighter is still up there to be won back, and handing the controls to
       somebody else at that moment takes the rescue away from the person who
       has a reason to attempt it. */
    g->player.cap_pos  = player_pos(g);
    g->player.cap_spin = 0.0f;
    g->player.cap_boss = boss;

    wave_recall_except(&g->wave, boss);

    if (g->trace) printf("tick %d: fighter captured by enemy %d\n", g->tick, boss);

    /* The board is emptied exactly as a death empties it, except for the boss
       doing the capturing - it is carrying the fighter and has its own way
       home. Without this a diver already on its way down kept coming while the
       fighter was being drawn up the beam, and was sitting over the spawn point
       shooting when the replacement arrived: a death from something that was
       launched while the player did not exist.

       A capture costs a fighter exactly as a death does, but there is no wreck.

       --observe still lets the capture happen and only skips the cost. Blocking
       it outright meant the whole capture-and-rescue chain could not be watched
       headlessly at all, and it is the most involved thing the game does. */
    if (!g->invulnerable && --g->player.lives <= 0) g->game_over = tune.GAME_OVER_TICKS;
}

static void kill_player(Game *g)
{
    if (!g->player.alive || g->invulnerable) return;
    g->player.alive   = false;
    g->player.respawn = tune.RESPAWN_TICKS;
    g->gone_tick      = g->tick;
    g->turn_over      = true;
    fx_blast_player(&g->fx, player_pos(g));
    audio_play(SFX_PLAYER_DIE);

    if (g->last_death_tick > 0) {
        int gap = g->tick - g->last_death_tick;
        if (g->min_death_gap == 0 || gap < g->min_death_gap) g->min_death_gap = gap;
        if (g->trace) {
            printf("tick %d: player died, %d ticks after the last one\n",
                   g->tick, gap);
        }
    }
    g->last_death_tick = g->tick;

    /* Empty the screen. Everything mid-dive is sent home and the missiles in
       the air are dropped, so the replacement ship arrives to a clear board
       rather than into the middle of the attack that just killed it. */
    wave_recall(&g->wave);

    if (--g->player.lives <= 0) g->game_over = tune.GAME_OVER_TICKS;
}

/* Player shots against the wave. A shot is spent on the first thing it
   touches, including a boss that survives the hit. */
/* Everything that adds to the score goes through here, so the extra-fighter
   check and the running high score cannot be forgotten at a new call site.
   The award loops rather than testing once: a perfect bonus round pays 10,000
   in a single go and could otherwise step straight over a threshold. */
static void add_score(Game *g, int n)
{
    g->score += n;

    while (g->score >= g->next_life) {
        ++g->player.lives;
        g->next_life = (g->next_life == tune.FIRST_EXTRA_LIFE)
                     ? tune.EXTRA_LIFE_EVERY
                     : g->next_life + tune.EXTRA_LIFE_EVERY;
        g->extra_msg = tune.EXTRA_MSG_TICKS;
        audio_play(SFX_EXTRA);
        if (g->trace) {
            printf("tick %d: extra fighter at %d, now %d in reserve, next at %d\n",
                   g->tick, g->score, g->player.lives - 1, g->next_life);
        }
    }
}

static void collide_shots(Game *g)
{
    for (int i = 0; i < MAX_SHOTS; ++i) {
        Shot *sh = &g->shots[i];
        if (!sh->alive) continue;

        /* The captured fighter is a target in its own right. Destroying it
           costs the fighter for good and pays nothing, because it is your own
           ship.

           It rides above its captor and the two never overlap - fifteen pixels
           apart against a seven pixel hit radius - so a shot can only ever be
           in range of one of them, and testing this first costs nothing and
           decides nothing. The boss is the one nearer the player, so a shot
           straight up the column reaches the boss and frees the fighter; the
           captive is what you hit when the pair is not lined up with you. */
        if (wave_captive_hit(&g->wave, sh->pos)) {
            sh->alive = false;
            ++g->shots_hit;
            fx_blast_enemy(&g->fx, sh->pos);
            audio_play(SFX_ENEMY_DIE);
            if (g->trace) {
                printf("tick %d: captured fighter shot down - it is gone\n",
                       g->tick);
            }
            continue;
        }

        for (int e = 0; e < MAX_ENEMIES; ++e) {
            const Enemy *en = &g->wave.enemies[e];
            if (en->state == ENEMY_DEAD || en->state == ENEMY_WAITING) continue;
            if (dist2(sh->pos, en->pos) > R_SHOT_ENEMY * R_SHOT_ENEMY) continue;

            Vec2 at = en->pos;
            int  score = 0, popup = 0;
            int  held_before = wave_captive_holder(&g->wave);
            bool killed = wave_hit(&g->wave, e, &score, &popup);

            sh->alive = false;
            ++g->shots_hit;   /* a boss that survives the hit still counts */
            audio_play(killed ? SFX_ENEMY_DIE : SFX_BOSS_HIT);
            if (killed) {
                add_score(g, score);
                fx_blast_enemy(&g->fx, at);
                if (popup > 0) fx_score(&g->fx, at, popup);

                /* That was the boss carrying the captured fighter, so it comes
                   back. It flies down from where its captor died. */
                if (held_before == e && wave_captive_holder(&g->wave) < 0
                    && !g->player.dual) {
                    g->rescue_active = true;
                    g->rescue_pos    = at;

                    /* The arcade plays the reunion out rather than letting it
                       happen in traffic: the board is sent home, no new attack
                       launches, and the fighter is walked to the middle to meet
                       the one coming down. Steering during it would let the
                       player pull away from the very thing flying to meet
                       them. Control comes back when they dock. */
                    wave_recall(&g->wave);

                    if (g->trace) printf("tick %d: captor destroyed, fighter freed\n",
                                         g->tick);
                }
            }
            break;
        }
    }
}

/* The wave against the fighter: missiles, and the divers themselves. */
static void collide_player(Game *g)
{
    if (!g->player.alive) return;

    Vec2 hull[2];
    int  hulls = player_hulls(g, hull);

    /* A beam takes the fighter rather than destroying it, and it is checked
       first: being caught while an enemy happens to be overhead should read as
       a capture, which is recoverable, not as a death. */
    int boss = -1;
    for (int h = 0; h < hulls; ++h) {
        if (wave_beam_catch(&g->wave, hull[h], &boss)) {
            if (!lose_wingman(g, hull[h])) start_capture(g, boss);
            return;
        }
    }

    for (int i = 0; i < MAX_ENEMY_SHOTS; ++i) {
        EnemyShot *s = &g->wave.shot[i];
        if (!s->alive) continue;
        for (int h = 0; h < hulls; ++h) {
            if (dist2(s->pos, hull[h]) <= tune.R_MISSILE_SHIP * tune.R_MISSILE_SHIP) {
                s->alive = false;
                if (!lose_wingman(g, hull[h])) kill_player(g);
                return;
            }
        }
    }

    /* Nothing in a bonus round can hurt the fighter - the flyers are there to
       be shot at, not to fight back. */
    if (wave_is_challenge(&g->wave)) return;

    /* Only a diver can reach the fighter, but testing every live enemy costs
       nothing and means a stray one cannot pass through it unnoticed. */
    for (int e = 0; e < MAX_ENEMIES; ++e) {
        const Enemy *en = &g->wave.enemies[e];
        if (en->state == ENEMY_DEAD || en->state == ENEMY_WAITING) continue;
        for (int h = 0; h < hulls; ++h) {
            if (dist2(en->pos, hull[h]) <= R_ENEMY_SHIP * R_ENEMY_SHIP) {
                if (!lose_wingman(g, hull[h])) kill_player(g);
                return;
            }
        }
    }
}

/* ----------------------------------------------------------------- update */

static void advance_shots(Game *g)
{
    for (int i = 0; i < MAX_SHOTS; ++i) {
        Shot *sh = &g->shots[i];
        if (!sh->alive) continue;
        sh->pos.y -= tune.SHOT_SPEED;
        if (sh->pos.y < -CELL) sh->alive = false;
    }
}

static void clear_shots(Game *g)
{
    for (int i = 0; i < MAX_SHOTS; ++i) g->shots[i].alive = false;
}

/* Movement, on its own, because the fighter keeps flying during the pause
   between stages. The arcade never takes the controls away there, and having
   it lock up mid-screen while the message is on reads as the game hanging. */
static void steer_player(Game *g, const Input *in)
{
    if (in->left)  g->player.x -= tune.PLAYER_SPEED;
    if (in->right) g->player.x += tune.PLAYER_SPEED;

    /* A dual fighter is twice as wide, so it stops sooner at the edges. */
    float half = CELL / 2.0f + (g->player.dual ? tune.DUAL_OFFSET : 0.0f);
    if (g->player.x < half)          g->player.x = half;
    if (g->player.x > GAME_W - half) g->player.x = GAME_W - half;
}

static int shots_in_air(const Game *g)
{
    int n = 0;
    for (int i = 0; i < MAX_SHOTS; ++i) if (g->shots[i].alive) ++n;
    return n;
}

static void spawn_shot(Game *g, float x)
{
    for (int i = 0; i < MAX_SHOTS; ++i) {
        if (g->shots[i].alive) continue;
        g->shots[i].alive = true;
        g->shots[i].pos.x = x;
        g->shots[i].pos.y = (float)(PLAYER_Y - 8);
        ++g->shots_fired;
        return;
    }
}

static void fire(Game *g)
{
    Vec2 hull[2];
    int  hulls = player_hulls(g, hull);
    int  cap   = g->player.dual ? tune.SHOTS_DUAL : tune.SHOTS_SINGLE;

    if (shots_in_air(g) + hulls > cap) return;

    for (int h = 0; h < hulls; ++h) spawn_shot(g, hull[h].x);
    g->fire_cooldown = tune.FIRE_COOLDOWN;
    audio_play(SFX_SHOT);
}

/* A captured fighter being drawn up the beam. It follows the boss rather than
   a fixed point, so a captor that starts for home takes the fighter with it.

   This runs through the game-over message as well as through play. Losing the
   last fighter to a beam does not stop the beam: the arcade hoists it up to
   the boss while GAME OVER sits on screen, and leaving it hanging in mid-air
   instead reads as the game having crashed rather than ended. */
static void update_capture_lift(Game *g)
{
    Vec2 boss = wave_enemy_pos(&g->wave, g->player.cap_boss);
    float dx = boss.x - g->player.cap_pos.x;
    float dy = boss.y - g->player.cap_pos.y;
    float d  = sqrtf(dx * dx + dy * dy);

    g->player.cap_spin += tune.CAPTURE_SPIN;
    if (d <= tune.CAPTURE_LIFT) {
        wave_attach_captive(&g->wave, g->player.cap_boss);
        g->player.captured = false;
        g->player.respawn  = tune.RESPAWN_TICKS;
    } else {
        g->player.cap_pos.x += dx / d * tune.CAPTURE_LIFT;
        g->player.cap_pos.y += dy / d * tune.CAPTURE_LIFT;
    }
}

/* Slid to the middle rather than snapped: the rescued fighter is flying down to
   a fixed point, and a ship that jumped there would make the two arrive by
   different rules. */
static void walk_to_centre(Game *g)
{
    float dx = GAME_W / 2.0f - g->player.x;
    if (dx > tune.RESCUE_CENTRE_SPEED)       g->player.x += tune.RESCUE_CENTRE_SPEED;
    else if (dx < -tune.RESCUE_CENTRE_SPEED) g->player.x -= tune.RESCUE_CENTRE_SPEED;
    else                                g->player.x  = GAME_W / 2.0f;
}

/* A freed fighter flying down to dock. The target is the middle of the
   fighter's row rather than wherever the player happens to be, since the
   player is being walked to that same spot. If there is no ship there yet,
   because the capture cost the last one, it keeps station until one comes
   back.

   Like the lift above, this has to keep running when the rest of the game has
   stopped - the stage-clear pause is exactly when a reunion is most likely to
   be under way, because the captor was often the last enemy on the board. */
static void update_rescue(Game *g)
{
    if (!g->rescue_active) return;

    float tx = GAME_W / 2.0f, ty = (float)PLAYER_Y;
    float dx = tx - g->rescue_pos.x, dy = ty - g->rescue_pos.y;
    float d  = sqrtf(dx * dx + dy * dy);

    if (d <= tune.RESCUE_SPEED) {
        g->rescue_pos.x = tx;
        g->rescue_pos.y = ty;

        /* Both halves have to be in place. The rescued fighter arrives first
           as often as not, and docking with a ship still sliding across would
           snap it the rest of the way. */
        if (g->player.alive && g->player.x == tx) {
            g->player.dual   = true;
            g->rescue_active = false;
            audio_play(SFX_EXTRA);
            if (g->trace) printf("tick %d: dual fighter docked\n", g->tick);
        }
    } else {
        g->rescue_pos.x += dx / d * tune.RESCUE_SPEED;
        g->rescue_pos.y += dy / d * tune.RESCUE_SPEED;
    }
}

void game_update(Game *g, const Input *in)
{
    ++g->tick;
    stars_update();
    fx_update(&g->fx);
    if (g->extra_msg > 0) --g->extra_msg;

    /* Shots fly regardless of what else the game is doing. This has to sit
       above the early returns below: when it lived after them, a shot in the
       air as the last enemy died simply stopped, hung on screen for the whole
       between-stage pause, and then carried into the next wave still live -
       where it promptly hit whatever flew past it, which is what made fresh
       Boss Galagas turn up already damaged. */
    advance_shots(g);

    /* Once the crew is gone the wave keeps flying behind the message. When it
       has been up long enough the game reports that it is finished rather than
       quietly starting itself over - being dropped back into a fresh stage 1
       with no acknowledgement reads as a glitch. */
    if (g->game_over > 0) {
        wave_update(&g->wave, g->player.x);

        /* A fighter taken by the last beam is still carried off. The wave is
           still flying behind the message, so the boss it is being drawn
           towards is still moving, and the two finish the journey together. */
        if (g->player.captured) update_capture_lift(g);

        if (--g->game_over == 0) {
            g->over = true;
            /* Recorded now, unsigned, and signed on the results screen:
               a game abandoned before the name is entered keeps its score.
               A demo plays for real but does not count. */
            if (!g->demo) {
                g->entry_id = hiscore_add(g->score);
                g->record   = g->entry_id != 0;
            }
        }
        return;
    }

    /* The crew is gone and the message has been and gone, but the results are
       not this function's to start. The board still has to be settled and
       flown away first, and only the session knows when that is done - so the
       wave carries on turning over here and nothing else happens until
       game_show_results is called. */
    if (g->over && g->results == 0) {
        wave_update(&g->wave, g->player.x);
        if (g->player.captured) update_capture_lift(g);
        return;
    }

    /* The results screen. The board is frozen behind it rather than still
       flying: the game is over, and a wave carrying on underneath the numbers
       reads as though it were not.

       Fire cuts it short, but only once it has been let go of first. Without
       that, holding the trigger as the last fighter dies - which is exactly
       what a player is doing at that moment - would skip the screen before it
       had drawn a single frame. */
    if (g->results > 0) {
        if (g->naming) {
            if (g->name_lock > 0) --g->name_lock;
            if (++g->name_idle >= tune.NAME_IDLE_TICKS) name_commit(g);
            return;
        }

        bool firing = in && in->fire;
        if (!firing) g->results_armed = true;
        else if (g->results_armed) g->results = 1;

        if (--g->results == 0) {
            g->finished = true;
            if (g->trace) {
                printf("tick %d: game over, score %d, stage %d, %d of %d shots hit\n",
                       g->tick, g->score, g->stage, g->shots_hit, g->shots_fired);
            }
        }
        return;
    }

    if (g->finished) return;   /* held until someone restarts or leaves */

    /* Between stages: hold briefly on an empty screen, then send in the next
       wave. Nothing else about a stage changes yet - see the README. */
    if (g->stage_clear > 0) {
        /* Still your ship: it flies and it shoots. Anything fired here is
           cleared when the next wave is handed out, so nothing leaks across
           the boundary. */
        if (g->player.alive) {
            if (g->rescue_active) {
                walk_to_centre(g);
            } else {
                steer_player(g, in);
                if (g->fire_cooldown > 0) --g->fire_cooldown;
                if (in->fire && g->fire_cooldown == 0) fire(g);
            }
        }
        collide_shots(g);
        update_rescue(g);

        /* The pause holds while a rescued fighter is still on its way down.
           A captor is very often the last enemy on the board, so the stage
           clears at the very moment the reunion starts - and the next wave
           used to arrive on top of a fighter still flying to its dock. */
        if (g->rescue_active) return;

        if (--g->stage_clear == 0) {
            ++g->stage;
            clear_shots(g);        /* nothing from the old wave survives */
            start_stage(g);
            if (g->trace) trace_new_wave(g);
        }
        return;
    }

    /* No new attacks while there is nobody to attack, and none through the
       reunion either - the player cannot steer during it, so anything launched
       would be shooting at a target that has been taken away from them. */
    wave_pause_attacks(&g->wave, !g->player.alive || g->rescue_active);

    wave_update(&g->wave, g->player.x);

    if (g->player.captured) {
        update_capture_lift(g);
    } else if (g->player.alive) {
        if (g->rescue_active) {
            walk_to_centre(g);
        } else {
            steer_player(g, in);

            if (g->fire_cooldown > 0) --g->fire_cooldown;
            if (in->fire && g->fire_cooldown == 0) fire(g);
        }
    } else {
        /* Respawn once the countdown has run out, the explosion has finished
           playing, and the spot is actually clear. The first keeps a fresh ship
           from appearing inside the wreck of the old one; the last keeps it
           from appearing inside whatever is still on its way off the screen. */
        if (g->player.respawn > 0) --g->player.respawn;

        Vec2 spot = { GAME_W / 2.0f, (float)PLAYER_Y };
        if (g->player.respawn == 0 && !g->turn_over
            && !fx_player_blast_active(&g->fx)
            && wave_area_clear(&g->wave, spot, tune.SPAWN_CLEAR_RADIUS)) {
            g->player.alive = true;
            g->player.dual  = g->always_dual;
            if (g->trace && g->player.dual)
                printf("tick %d: fighter launched paired\n", g->tick);
            g->player.x     = spot.x;

            /* Attacks wait for the formation to be whole again, the same way
               they do after a hand-over. The board was recalled when the
               fighter was lost, so this is the difference between arriving to
               an empty sky and arriving under whatever was still on its way
               home. */
            wave_rearm_attacks(&g->wave);
            if (g->trace) {
                printf("tick %d: fighter back on the line, %d ticks after it went\n",
                       g->tick, g->tick - g->gone_tick);
            }
        }
    }

    update_rescue(g);

    collide_shots(g);
    collide_player(g);

    if (wave_cleared(&g->wave) && g->stage_clear == 0) {
        g->stage_clear = tune.STAGE_PAUSE;

        /* A bonus round pays out when it ends: a flat rate per flyer caught on
           the way through, and a much larger bonus for catching every one. */
        if (wave_is_challenge(&g->wave)) {
            g->bonus_hits  = wave_challenge_hits(&g->wave);
            g->bonus_award = (g->bonus_hits >= MAX_ENEMIES) ? tune.CHALLENGE_PERFECT : 0;
            add_score(g, g->bonus_award);

            /* The round is over, so its music goes rather than running on
               under the payout. */
            audio_music_stop();
            if (g->bonus_award > 0) audio_play(SFX_PERFECT);
            if (g->trace) {
                printf("tick %d: bonus round over - %d of %d caught, bonus %d\n",
                       g->tick, g->bonus_hits, MAX_ENEMIES, g->bonus_award);
            }
        } else {
            g->bonus_hits = g->bonus_award = 0;
        }

        /* The stage is over, so the screen empties. Enemy missiles especially
           have to go now rather than at the end of the pause: the wave stops
           being updated while the message is up, so anything still in the air
           would hang motionless on screen for the whole two seconds. Dropping
           them also avoids a bullet from an already-dead enemy taking a life
           during the congratulations. */
        if (g->trace) {
            int m = 0;
            for (int i = 0; i < MAX_ENEMY_SHOTS; ++i) {
                if (g->wave.shot[i].alive) ++m;
            }
            int p = 0;
            for (int i = 0; i < MAX_SHOTS; ++i) if (g->shots[i].alive) ++p;
            printf("tick %d: stage %d cleared - dropping %d missile(s) and "
                   "%d shot(s) still in the air\n", g->tick, g->stage, m, p);
        }

        clear_shots(g);
        wave_clear_shots(&g->wave);
    }
}

/* ------------------------------------------------------------------- draw */

/* Galaga's end-of-game screen: how much was fired, how much of it landed, and
   the ratio between them. Drawn on an empty sky rather than over the board,
   because the game is over and the numbers are the whole point of the screen.
   The ratio is what the arcade actually put up, and it is a more honest
   summary of a run than the score - a player who reached stage 8 by spraying
   and one who reached it by aiming score much the same. */
static void draw_results(Gfx *gfx, const Game *g)
{
    char buf[40];
    int  y = 84;

    const char *title = "-RESULTS-";
    font_draw_scaled(gfx, (GAME_W - font_width_scaled(title, 2.0f)) / 2,
                     (float)(y - 30), YELLOW, title, 2.0f);

    /* Label left, value right, on a pair of columns rather than centred: the
       three numbers line up under one another and can be compared at a
       glance, which centring each line separately would lose. */
    const int LX = 30, RX = GAME_W - 30;

    snprintf(buf, sizeof buf, "%d", g->shots_fired);
    font_draw(gfx, LX, y, WHITE, "SHOTS FIRED");
    font_draw(gfx, RX - font_width(buf), y, CYAN, buf);
    y += 16;

    snprintf(buf, sizeof buf, "%d", g->shots_hit);
    font_draw(gfx, LX, y, WHITE, "NUMBER OF HITS");
    font_draw(gfx, RX - font_width(buf), y, CYAN, buf);
    y += 16;

    /* Fired can be zero - a fighter can be lost without ever shooting - and a
       ratio of nothing out of nothing is 0, not a divide by zero. */
    int pct10 = g->shots_fired > 0
              ? (g->shots_hit * 1000 + g->shots_fired / 2) / g->shots_fired
              : 0;
    snprintf(buf, sizeof buf, "%d.%d %%", pct10 / 10, pct10 % 10);
    font_draw(gfx, LX, y, WHITE, "HIT-MISS RATIO");
    font_draw(gfx, RX - font_width(buf), y, YELLOW, buf);

    snprintf(buf, sizeof buf, "SCORE %d", g->score);
    font_draw(gfx, (GAME_W - font_width(buf)) / 2, y + 40, WHITE, buf);

    if (!g->record) return;

    static const char *ORDINAL[HISCORE_COUNT] = {
        "", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "8TH", "9TH", "10TH",
    };
    int place = hiscore_place_of(g->entry_id);
    if (place > 0) snprintf(buf, sizeof buf, "%s BEST SCORE", ORDINAL[place]);
    else           snprintf(buf, sizeof buf, "NEW HIGH SCORE");
    font_draw(gfx, (GAME_W - font_width(buf)) / 2, y + 54, YELLOW, buf);

    /* The name, twice the size of everything else on the screen. While it is
       being entered each slot sits on a rule and the cursor's rule blinks;
       once it is in, the rules go and the name stands by itself. */
    const float S  = 2.0f;
    const float x0 = (GAME_W - (HISCORE_NAME_LEN * FONT_ADVANCE - 1) * S) * 0.5f;
    const float ny = (float)(y + 88);

    if (g->naming) {
        const char *ask = "ENTER YOUR NAME";
        font_draw(gfx, (GAME_W - font_width(ask)) / 2, y + 72, CYAN, ask);
    }
    for (int i = 0; i < HISCORE_NAME_LEN; ++i) {
        float x = x0 + (float)i * FONT_ADVANCE * S;
        char one[2] = { g->name[i], 0 };
        font_draw_scaled(gfx, x, ny, WHITE, one, S);
        if (!g->naming) continue;
        bool here = (i == g->name_cur);
        if (here && (g->tick / 15) % 2) continue;
        font_draw_scaled(gfx, x, ny + 4.0f, here ? YELLOW : DIM, "_", S);
    }
    if (g->naming) {
        const char *k1 = "TYPE IT, OR PICK WITH UP AND DOWN";
        const char *k2 = "A NEXT   ENTER OR START TO SAVE";
        font_draw(gfx, (GAME_W - font_width(k1)) / 2, y + 118, DIM, k1);
        font_draw(gfx, (GAME_W - font_width(k2)) / 2, y + 130, DIM, k2);
    }
}

void game_show_results(Game *g)
{
    if (g->results > 0 || g->finished) return;
    g->results       = tune.RESULTS_TICKS;
    g->results_armed = false;

    if (g->record) {
        g->naming    = true;
        g->name_cur  = 0;
        g->name_idle = 0;
        g->name_lock = tune.NAME_LOCKOUT;
        memset(g->name, ' ', HISCORE_NAME_LEN);
        g->name[HISCORE_NAME_LEN] = 0;
    }
}

bool game_naming(const Game *g)
{
    return g->naming;
}

/* True when an edit may land, and counts as the player still being there. */
static bool name_touch(Game *g)
{
    if (!g->naming || g->name_lock > 0) return false;
    g->name_idle = 0;
    return true;
}

void game_name_type(Game *g, char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c == 0 || !strchr(HISCORE_CHARS, c)) return;
    if (!name_touch(g) || g->name_cur >= HISCORE_NAME_LEN) return;
    g->name[g->name_cur++] = c;
}

void game_name_erase(Game *g)
{
    if (!name_touch(g) || g->name_cur == 0) return;
    g->name[--g->name_cur] = ' ';
}

/* Only as far as the last slot: past it is where typing ends up, and from
   there a controller would have nothing under the cursor to change. */
void game_name_move(Game *g, int delta)
{
    if (!name_touch(g)) return;
    int at = g->name_cur + (delta > 0 ? 1 : -1);
    if (at < 0) at = 0;
    if (at > HISCORE_NAME_LEN - 1) at = HISCORE_NAME_LEN - 1;
    g->name_cur = at;
}

void game_name_cycle(Game *g, int delta)
{
    if (!name_touch(g)) return;
    if (g->name_cur >= HISCORE_NAME_LEN) g->name_cur = HISCORE_NAME_LEN - 1;

    int         n  = (int)strlen(HISCORE_CHARS);
    const char *at = strchr(HISCORE_CHARS, g->name[g->name_cur]);
    int         i  = at ? (int)(at - HISCORE_CHARS) : 0;
    g->name[g->name_cur] = HISCORE_CHARS[(i + n + (delta > 0 ? 1 : -1)) % n];
}

/* The screen holds a little longer afterwards, so the name is seen standing
   before it goes. */
static void name_commit(Game *g)
{
    if (!g->naming) return;
    g->naming = false;
    if (hiscore_sign(g->entry_id, g->name)) {
        snprintf(g->name, sizeof g->name, "%-*s", HISCORE_NAME_LEN,
                 hiscore_entry(hiscore_place_of(g->entry_id))->name);
    }
    g->results       = tune.NAME_SHOWN_TICKS;
    g->results_armed = false;
}

void game_name_commit(Game *g)
{
    if (name_touch(g)) name_commit(g);
}

void game_name_next(Game *g)
{
    if (!name_touch(g)) return;
    if (g->name_cur >= HISCORE_NAME_LEN - 1) name_commit(g);
    else                                     ++g->name_cur;
}

void game_name_preview(Game *g)
{
    g->score       = 31460;
    g->shots_fired = 412;
    g->shots_hit   = 287;
    g->record      = true;
    game_show_results(g);
    g->name_lock = 0;
    for (const char *p = "ZOID"; *p; ++p) game_name_type(g, *p);
}

bool game_turn_settled(const Game *g)
{
    /* The GAME OVER message counts as part of settling.
   
       Losing the last fighter raises turn_over at once, but `over` - the crew
       is gone and the message has been shown - only arrives 240 ticks later.
       Settling usually finished inside that window, so the board flew away and
       the controls passed to the other player while this game was still
       counting, and its results waited until it was handed back: the formation
       would fly in under a GAME OVER message and only then show the numbers.

       Waiting for the message here means an ending game is always `over` by
       the time its board has left, which is what puts the results in the right
       place. */
    if (g->game_over > 0) return false;

    return !fx_player_blast_active(&g->fx) && wave_settled(&g->wave);
}

void game_draw(Gfx *gfx, const Game *g)
{
    stars_draw(gfx);

    if (g->results > 0) { draw_results(gfx, g); return; }

    wave_draw(gfx, &g->wave);

    for (int i = 0; i < MAX_SHOTS; ++i) {
        const Shot *sh = &g->shots[i];
        if (!sh->alive) continue;
        shape_draw(gfx, SHP_PLAYER_SHOT, sh->pos, HEADING_N, 1.0f);
    }

    if (g->player.alive) {
        Vec2 hull[2];
        int  hulls = player_hulls(g, hull);
        for (int h = 0; h < hulls; ++h) {
            shape_draw(gfx, SHP_FIGHTER, hull[h], HEADING_N, 1.0f);
        }
    }

    /* Being drawn up a beam: still the player's ship, tumbling. */
    if (g->player.captured) {
        shape_draw(gfx, SHP_FIGHTER, g->player.cap_pos, g->player.cap_spin, 1.0f);
    }

    /* A freed fighter on its way down to dock. */
    if (g->rescue_active) {
        shape_draw(gfx, SHP_FIGHTER, g->rescue_pos, HEADING_N, 1.0f);
    }

    fx_draw(gfx, &g->fx);

    /* HUD: this seat's score on the left, the machine's best in the middle,
       and on the right either the stage or - with two playing - the other
       seat's score. There is no room for both, and the stage is already
       spelled out in flags along the bottom, so the score is the one that
       earns the space.

       1UP is always on the left and 2UP always on the right, whoever is
       holding the controls. Drawing the *current* seat on the left meant the
       two scores changed places every time the turn did, so a player watching
       their own number had to find it again after every handover. The blink is
       what says whose turn it is; the position says whose score it is, and
       those are two different questions. */
    char buf[32];
    bool two = (g->other_score >= 0);
    bool lit = ((g->tick / 20) % 2) == 0;

    int p1 = (g->seat == 0) ? g->score : g->other_score;
    int p2 = (g->seat == 0) ? g->other_score : g->score;

    font_draw(gfx, 4, 2, (two && g->seat == 0 && !lit) ? DIM : WHITE, "1UP");
    snprintf(buf, sizeof buf, "%d", p1);
    font_draw(gfx, 4, 10, YELLOW, buf);

    {
        const char *hs = "HIGH SCORE";
        font_draw(gfx, (GAME_W - font_width(hs)) / 2, 2, RED, hs);
        /* The record, or whatever is being scored past it right now. */
        int best = hiscore_best();
        if (!g->demo) {
            if (g->score > best)       best = g->score;
            if (g->other_score > best) best = g->other_score;
        }
        snprintf(buf, sizeof buf, "%d", best);
        font_draw(gfx, (GAME_W - font_width(buf)) / 2, 10, YELLOW, buf);
    }

    if (two) {
        SDL_Color lab = (g->seat == 1 && !lit) ? DIM : WHITE;
        font_draw(gfx, GAME_W - font_width("2UP") - 4, 2, lab, "2UP");
        snprintf(buf, sizeof buf, "%d", p2);
        font_draw(gfx, GAME_W - font_width(buf) - 4, 10, YELLOW, buf);
    } else {
        if (wave_is_challenge(&g->wave)) {
            snprintf(buf, sizeof buf, "BONUS %d", g->stage);
        } else {
            snprintf(buf, sizeof buf, "STAGE %d", g->stage);
        }
        font_draw(gfx, GAME_W - font_width(buf) - 4, 2, CYAN, buf);
    }

    /* A bonus round announces itself, and shows the running tally, since the
       whole round is about how many are caught. */
    if (wave_is_challenge(&g->wave) && g->stage_clear == 0) {
        const char *m = "CHALLENGING STAGE";
        font_draw(gfx, (GAME_W - font_width(m)) / 2, 20, YELLOW, m);
        snprintf(buf, sizeof buf, "%d", wave_challenge_hits(&g->wave));
        font_draw(gfx, (GAME_W - font_width(buf)) / 2, 30, DIM, buf);
    }

    /* Spare lives along the bottom left, drawn as small copies of the ship
       itself rather than a separate icon - one more thing the vector artwork
       gets for nothing. */
    for (int i = 0; i < g->player.lives - 1 && i < 5; ++i) {
        Vec2 p = { 9.0f + i * 13.0f, (float)(GAME_H - 9) };
        shape_draw(gfx, SHP_FIGHTER, p, HEADING_N, 0.72f);
    }

    /* Stage flags along the bottom right, spelling the stage number out with
       the largest denominations first - 23 is a twenty and three ones. They
       are laid out from the right edge inwards, so the count grows leftwards
       the way the arcade's does, and are capped at what the row will hold. */
    {
        float fx_x = GAME_W - 8.0f;
        int   left = g->stage;
        int   drawn = 0;
        for (int k = 0; k < FLAG_KINDS && drawn < 12; ++k) {
            while (left >= SHAPE_FLAG_VALUE[k] && drawn < 12) {
                Vec2 p = { fx_x, (float)(GAME_H - 9) };
                shape_draw_pal(gfx, SHP_FLAG, p, HEADING_N, 0.62f,
                               &SHAPE_PAL_FLAG[k], 1.0f);
                left -= SHAPE_FLAG_VALUE[k];
                fx_x -= 8.0f;
                ++drawn;
            }
        }
    }

    /* The extra fighter announces itself low on the screen, beside the spare
       ships it just added to, rather than in the middle of the play area. On
       the arcade this is a jingle; there is no sound yet, so without something
       on screen the reward would happen silently. */
    if (g->extra_msg > 0) {
        const char *msg = "EXTRA FIGHTER";
        font_draw(gfx, (GAME_W - font_width(msg)) / 2, GAME_H - 24, YELLOW, msg);
    }

    if (g->game_over > 0) {
        const char *msg = "GAME OVER";
        font_draw(gfx, (GAME_W - font_width(msg)) / 2, GAME_H / 2 - 4, RED, msg);
    } else if (g->stage_clear > 0) {
        if (g->bonus_hits > 0 || wave_is_challenge(&g->wave)) {
            snprintf(buf, sizeof buf, "%d OF %d", g->bonus_hits, MAX_ENEMIES);
            font_draw(gfx, (GAME_W - font_width(buf)) / 2, GAME_H / 2 - 12, CYAN, buf);
            if (g->bonus_award > 0) {
                snprintf(buf, sizeof buf, "PERFECT %d", g->bonus_award);
                font_draw(gfx, (GAME_W - font_width(buf)) / 2, GAME_H / 2 + 2,
                          YELLOW, buf);
            }
        } else {
            const char *msg = "STAGE CLEAR";
            font_draw(gfx, (GAME_W - font_width(msg)) / 2, GAME_H / 2 - 4, CYAN, msg);
        }
    }
}

/* ------------------------------------------------------------ self test */

static int s_score_bad;

static void score_check(const char *what, bool ok)
{
    printf("%-58s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++s_score_bad;
}

static void score_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
    hiscore_use_file(path);
}

/* Whether the table's entry at `place` is this score under this name. */
static bool score_is(int place, int score, const char *name)
{
    const HiScore *e = hiscore_entry(place);
    return e && e->score == score && !strcmp(e->name, name);
}

/* Takes a game straight to the end of its GAME OVER message with `score`. */
static void score_finish(Game *g, int score)
{
    game_restart(g);
    g->score     = score;
    g->game_over = 1;
    game_update(g, NULL);
}

int game_score_selftest(void)
{
    const char *path = "scoretest.tmp";
    s_score_bad = 0;

    score_file(path, "19130\n");
    score_check("a file from before names loads as one entry",
                hiscore_count() == 1 && score_is(0, 19130, ""));

    score_file(path, "23760\nZOID\n");
    score_check("and so does one from before the table",
                hiscore_count() == 1 && score_is(0, 23760, "ZOID"));

    score_file(path, "not a score\n");
    score_check("a file that is not a score loads as none", hiscore_count() == 0);

    score_file(path, "500\n  zoid k!\tTOO LONG\n");
    score_check("a name is upper-cased, cleaned and cut to eight",
                score_is(0, 500, "ZOID KTO"));

    /* Twelve entries in no order, each named for its score, one unsigned. */
    char text[512];
    int  used = 0;
    for (int i = 0; i < 12; ++i) {
        int k = (i * 7) % 12 + 1;
        used += snprintf(text + used, sizeof text - (size_t)used,
                         k == 5 ? "%d\n\n" : "%d\nN%d\n", k * 100, k);
    }
    score_file(path, text);
    bool sorted = hiscore_count() == HISCORE_COUNT, paired = sorted;
    for (int i = 0; sorted && i < HISCORE_COUNT; ++i) {
        const HiScore *e = hiscore_entry(i);
        char want[HISCORE_NAME_LEN + 1] = "";
        if (e->score != 500) snprintf(want, sizeof want, "N%d", e->score / 100);
        if (e->score != (12 - i) * 100) sorted = false;
        if (strcmp(e->name, want))      paired = false;
    }
    score_check("twelve out of order load as the best ten, sorted", sorted);
    score_check("and each score keeps its own name", paired);

    score_check("a score level with the tenth does not place",
                hiscore_place(300) == -1 && hiscore_add(300) == 0 &&
                hiscore_add(0) == 0);
    score_check("a tie goes below the score already there",
                hiscore_place(1200) == 1);
    int id = hiscore_add(750);
    score_check("a new score takes its place and the last falls off",
                hiscore_place_of(id) == 5 && hiscore_count() == HISCORE_COUNT &&
                score_is(4, 800, "N8") && score_is(6, 700, "N7") &&
                score_is(9, 400, "N4"));
    hiscore_sign(id, "a b  ");
    hiscore_use_file(path);
    score_check("a name with a space in it survives the file",
                score_is(5, 750, "A B") && score_is(9, 400, "N4"));

    /* Two seats finishing in turn, the second above the first. */
    static Game a, b;
    game_init(&a);
    game_init(&b);
    score_file(path, "1000\nOLD\n");
    score_finish(&a, 2600);
    score_finish(&b, 3600);
    hiscore_use_file(path);
    score_check("both seats' scores go in, neither over the other",
                hiscore_count() == 3 && a.record && b.record &&
                score_is(0, 3600, "") && score_is(1, 2600, "") &&
                score_is(2, 1000, "OLD"));

    /* Read back, the entries have lost their ids; put the seats in again. */
    score_file(path, "1000\nOLD\n");
    score_finish(&a, 2600);
    score_finish(&b, 3600);
    game_show_results(&a);
    game_show_results(&b);
    score_check("each is asked for a name", game_naming(&a) && game_naming(&b));

    game_name_type(&a, 'X');
    game_name_commit(&a);
    score_check("nothing is accepted during the lockout",
                game_naming(&a) && a.name[0] == ' ');

    for (int i = 0; i <= tune.NAME_LOCKOUT; ++i) game_update(&a, NULL);
    for (const char *p = "zoyd"; *p; ++p) game_name_type(&a, *p);
    game_name_erase(&a);
    game_name_erase(&a);
    game_name_cycle(&a, +1);            /* blank -> A */
    game_name_cycle(&a, -1);            /* and back   */
    game_name_cycle(&a, -1);            /* blank -> . */
    game_name_move(&a, +1);
    game_name_move(&a, -1);
    game_name_type(&a, 'i');            /* over the dot */
    game_name_type(&a, 'd');
    for (int i = 0; i < 12; ++i) game_name_type(&a, '9');
    score_check("typing stops at eight", !strcmp(a.name, "ZOID9999"));
    for (int i = 0; i < 4; ++i) game_name_erase(&a);
    game_name_commit(&a);
    hiscore_use_file(path);
    score_check("the name lands on its own score, wherever that now is",
                !game_naming(&a) && score_is(1, 2600, "ZOID") &&
                score_is(0, 3600, "") && score_is(2, 1000, "OLD"));

    int waited = 0;
    while (!a.finished && waited < 100000) { game_update(&a, NULL); ++waited; }
    score_check("the results screen then finishes by itself", a.finished);

    /* Nobody at the controls: the wait has to end, and keep the score. */
    waited = 0;
    while (!b.finished && waited < 100000) { game_update(&b, NULL); ++waited; }
    hiscore_use_file(path);
    score_check("an unattended entry times out and keeps the score",
                b.finished && waited <= tune.NAME_IDLE_TICKS +
                                        tune.NAME_SHOWN_TICKS + 1 &&
                score_is(0, 3600, ""));

    score_finish(&a, 0);
    game_show_results(&a);
    score_check("a game that scores nothing is not asked",
                !a.record && !game_naming(&a));

    game_restart(&b);
    score_check("a restart clears the record flag and the entry",
                !b.record && b.entry_id == 0 && !game_naming(&b));

    /* The preview starts on the fifth slot, so three presses reach the last. */
    game_name_preview(&b);
    for (int i = 0; i < 3; ++i) game_name_next(&b);
    bool still = game_naming(&b) && b.name_cur == HISCORE_NAME_LEN - 1;
    game_name_next(&b);
    score_check("the button steps along the name and ends it from the last slot",
                still && !game_naming(&b));

    remove(path);
    printf("%d failure(s)\n", s_score_bad);
    return s_score_bad;
}
