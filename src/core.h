// Air Control Lab - drill logic. No BakkesMod dependency, so it can be tested against a simulated car.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <istream>
#include <ostream>
#include <random>
#include <string>

namespace acl {

constexpr float PI = 3.14159265f;
constexpr float DEG = PI / 180.f;
constexpr float GRAVITY = 650.f;
constexpr float AIM_DIST = 300.f; // how far ahead of the car the aim ring floats
constexpr float BOOST = 1058.f; // aerial acceleration with boost and throttle
constexpr float BALL_R = 92.f;

struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 norm(V3 a) { float l = len(a); return l > 1e-6f ? a * (1.f / l) : V3{1, 0, 0}; }
inline float angleBetween(V3 a, V3 b) { return std::acos(std::clamp(dot(norm(a), norm(b)), -1.f, 1.f)); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

struct Basis { V3 f, r, u; };
// Unreal rotator (radians) to nose / right / roof directions.
inline Basis basisFrom(float p, float y, float r) {
    float cp = std::cos(p), sp = std::sin(p), cy = std::cos(y), sy = std::sin(y), cr = std::cos(r), sr = std::sin(r);
    return {{cp * cy, cp * sy, sp},
            {cy * sp * sr - cr * sy, sy * sp * sr + cr * cy, -cp * sr},
            {-cr * cy * sp - sr * sy, -cr * sy * sp + sr * cy, cp * cr}};
}

// Car drills are trained once per roll mode. Ball drills use the real ball and leave rolling to the player (ANY).
// New drills go at the end: saved progress and acl_drill use these numbers.
enum Drill { AIM, HOVER, GATES, TOUCH, CATCH, CARRY, RESET, SCORE, RECOVER, BURST, MATCH, DRILLS };
enum Roll { LEFT, RIGHT, SWITCH, NOROLL, ANY, ROLLS };
inline bool isBall(int d) { return d >= TOUCH && d <= RECOVER; }
inline bool freeRoll(int d) { return isBall(d) || d == MATCH; } // no roll rule: one level, in the ANY slot
inline bool isHold(int d) { return d == HOVER || d == BURST; }
inline bool valid(int d, int r) { return freeRoll(d) == (r == ANY) && !(d == BURST && r == NOROLL); }
// Catch, Score and Reset can start in the air, driving on the ground, or driving up a side wall. Each has its own level.
// Ball drills use only the ANY slot of the level table, so the takeoff levels live in the LEFT and RIGHT slots.
enum Start { AIR, GROUND, WALL, MIXED };
inline bool hasStarts(int d) { return d == CATCH || d == SCORE || d == RESET; }
inline bool isTakeoff(int d, int slot) { return hasStarts(d) && (slot == LEFT || slot == RIGHT); }
inline const char* startName(int s) { static const char* n[] = {"FREE", "GROUND", "WALL", "MIXED"}; return n[s]; }
constexpr float WALL_X = 4096.f, RIDE = 17.f; // side wall, and how high the car sits on its wheels
// Close enough to the arena that wheel contact means the arena and not the ball. Includes the curve at the foot of the side walls and the corners.
inline bool nearShell(V3 p) {
    const float x = std::fabs(p.x), y = std::fabs(p.y);
    if (x > WALL_X - 60 || y > 5060.f || p.z > 1980 || p.z < 60 || x + y > 7980.f) return true;
    return (x > WALL_X - 256 && p.z < 256 && std::hypot(x - (WALL_X - 256), 256 - p.z) > 196) || (y > 4864.f && p.z < 256 && std::hypot(y - 4864.f, 256 - p.z) > 196);
}
// In a match the flip is gone about 1.5 s after the jump, so by the time you settle a ball you have none. Touch is quick enough to still have it.
inline bool startsWithFlip(int d, bool always) { return d != RESET && (always || !isBall(d) || d == TOUCH); }
inline const char* drillName(int d) { static const char* n[] = {"AIM", "HOVER", "GATES", "TOUCH", "CATCH", "CARRY", "RESET", "SCORE", "RECOVER", "BURST", "MATCH"}; return n[d]; }
inline const char* rollName(int r) { static const char* n[] = {"LEFT", "RIGHT", "SWITCH", "NO ROLL", "FREE"}; return n[r]; }

struct Input {
    V3 pos, vel;
    Basis b;
    float pitch = 0, yaw = 0, roll = 0; // stick: pitch + is nose up, yaw + is right, roll + is right
    bool grounded = false;
    float dt = 1.f / 120.f;
    V3 ball, ballVel;
    int wheels = 0; // wheels touching anything, the ball included
    bool flip = false;    // the game says a flip is available
    bool boosting = false;
    bool active = false; // throttle, boost or jump: also counts as playing
};

struct Output {
    bool teleport = false; // place the car at pos facing yaw/pitch, at rest
    bool pin = false;      // hold the car at pos; rotation stays free
    V3 pos, vel;           // vel goes with pin: zero, or the launch speed on the last pinned tick
    float pitch = 0, yaw = 0, roll = 0;
    bool setBall = false;  // place the ball; car drills park it so ball cam gives a stable view
    V3 ball, ballVel;
    bool noBoost = false;  // limited boost: the tank is empty
};

struct Trial {
    int drill = 0, roll = 0, from = AIR;
    float level = 1;
    bool success = false;
    float time = 0, stickAcc = -1, rollPct = 0, pathRatio = -1;
    float metric = -1; // ball drills: on target / kept close / time held / wheels lined up, 0..1
    float boost = 0;  // boost used, 100 is a full tank
    std::string note;
};

struct Skill { float level = 1; int trials = 0, wins = 0; };

// Difficulty curves: level 1..10
struct AimP { float tol, hold, limit, minAng, maxAng; };
struct HoverP { float radius, duration; };
struct GateP { float radius, limit, turn, dist; };
inline float lt(float level) { return (level - 1.f) / 9.f; }
inline AimP aimP(float l, float e = 0) { float t = lt(l); return {(lerp(17, 6, t) + 6 * e) * DEG, lerp(.30f, .60f, t) * (1 - .2f * e), lerp(7, 3, t) + 2 * e, lerp(35, 60, t) * DEG, lerp(70, 160, t) * DEG}; }
inline HoverP hoverP(float l, float e = 0) { float t = lt(l); return {lerp(550, 200, t) + 170 * e, lerp(5, 14, t) - 1.2f * e}; }
inline GateP gateP(float l, float e = 0) { float t = lt(l); return {lerp(420, 170, t) + 130 * e, lerp(10, 6.5f, t) + 3 * e, lerp(15, 60, t) * DEG, lerp(1900, 1700, t)}; }

struct TouchP { float radius, limit, spread, drift; };
struct CatchP { float keep, hold, turn, T; }; // turn: how far off the goal line the pass travels
struct CarryP { float keep, duration; int touches; };
struct ResetP { float limit, keep, hold, turn, T, height; }; // settle a pass, put the wheels on it, then shoot; limit runs from the settle
constexpr float TOUCH_DIST = 900.f; // from the ball to its target ring
inline TouchP touchP(float l, float e = 0) { float t = lt(l); return {lerp(560, 290, t) + 160 * e, lerp(6, 4.5f, t) + 2 * e, lerp(6, 30, t) * DEG, l < 5 ? 0 : lerp(0, 200, (l - 4) / 6)}; }
inline CatchP catchP(float l, float e = 0) { float t = lt(l); return {lerp(500, 360, t) + 100 * e, lerp(.7f, 1.4f, t) - .25f * e, lerp(18, 45, t) * DEG, lerp(2.f, 1.7f, t)}; }
inline CarryP carryP(float l, float e = 0, bool tank = false) { float t = lt(l); return {lerp(450, 320, t) + 100 * e, lerp(2.2f, tank ? 3.1f : 5.f, t) - .6f * e, int(lerp(2, tank ? 3.01f : 5.01f, t))}; } // a full tank does not last for a 5 second carry
inline ResetP resetP(float l, float e = 0) { float t = lt(l); return {lerp(6, 4, t) + e, lerp(560, 400, t) + 100 * e, lerp(.25f, .45f, t), lerp(10, 37, t) * DEG, lerp(1.7f, 1.5f, t), lerp(1600, 1400, t)}; } // higher means more time before it drops

// Limited boost: one tank per attempt, full on level 1 and smaller as the drill gets harder. Hovering alone costs about 20 a second.
constexpr float BOOST_USE = 33.3f;
inline float tankFor(int d, int from, float l) {
    const float t = lt(l);
    switch (d) {
    case TOUCH: return lerp(85, 65, t);
    case RECOVER: return 100;
    case CATCH: return lerp(100, from == AIR ? 70 : 80, t);
    case CARRY: return 100;
    default: return lerp(100, 85, t); // score and reset
    }
}

// Burst: hover, but roll only in short bursts with a rest between them. The rests shrink until it is Hover.
struct BurstP { float roll, rest; };
inline BurstP burstP(float l, float = 0) { float t = lt(l); return {lerp(.7f, 2.6f, t), lerp(1.5f, .5f, t)}; }
inline HoverP burstHold(float l, float e = 0) { float t = lt(l); return {lerp(650, 260, t) + 170 * e, lerp(6.6f, 13, t)}; }
// Score: control a pass, then finish it in the real goal.
constexpr float GOAL_Y = 5120.f, GOAL_X = 893.f, GOAL_Z = 643.f;
constexpr float GOAL_LINE = GOAL_Y - BALL_R - 38.f; // judged just before the wall and the goal line, so the game never counts the goal
struct ScoreP { float keep, hold, turn, T, dist, finish; };
inline ScoreP scoreP(float l, float e = 0) { float t = lt(l); return {lerp(520, 400, t) + 100 * e, lerp(.4f, .8f, t) - .1f * e, lerp(14, 37, t) * DEG, lerp(2.f, 1.7f, t), lerp(2050, 2350, t), lerp(6.5f, 4, t) + 2 * e}; }
// Catch, Carry and Score: keeping the ball close only counts while it travels towards the goal.
inline float goalTol(float l) { return lerp(60, 35, lt(l)) * DEG; }
inline V3 toGoal(V3 ball) { return norm(V3{-ball.x, GOAL_Y - ball.y, 0}); }
inline bool goalward(V3 ball, V3 vel, float l) { const V3 v{vel.x, vel.y, 0}; return len(v) > 150.f && angleBetween(v, toGoal(ball)) < goalTol(l); }
// Recover: start falling and pointing the wrong way, get back to the ball.
struct RecoverP { float limit, angle, fall, height; };
inline RecoverP recoverP(float l, float e = 0) { float t = lt(l); return {lerp(6, 4.2f, t) + 2 * e, lerp(45, 140, t) * DEG, lerp(0, 150, t), lerp(1400, 1250, t)}; }

// Match: a silhouette flies at the car; be turned exactly the same way when it arrives.
struct MatchP { float tol, T, minAng, maxAng; bool simple; }; // simple: a single turn (only roll, only pitch or only yaw)
inline MatchP matchP(float l, float e = 0) { float t = lt(l); return {(lerp(30, 12, t) + 8 * e) * DEG, lerp(4, 2.2f, t) + e, lerp(45, 100, t) * DEG, lerp(75, 175, t) * DEG, l < 3}; }
inline V3 turned(V3 v, V3 axis, float a) { return v * std::cos(a) + cross(axis, v) * std::sin(a) + axis * (dot(axis, v) * (1 - std::cos(a))); }
inline Basis turned(const Basis& b, V3 axis, float a) { return {turned(b.f, axis, a), turned(b.r, axis, a), turned(b.u, axis, a)}; }
// The turn that takes one orientation to another: direction is the axis, length the angle.
inline V3 turnBetween(const Basis& a, const Basis& b) {
    const V3 s = cross(a.f, b.f) + cross(a.r, b.r) + cross(a.u, b.u);
    const float ang = std::acos(std::clamp((dot(a.f, b.f) + dot(a.r, b.r) + dot(a.u, b.u) - 1) * .5f, -1.f, 1.f));
    return len(s) > 1e-5f ? norm(s) * ang : ang > 1.f ? a.f * ang : V3{};
}

// Rank: Diamond and Champion get easier first levels, SSL skips ahead. The help is gone by level 4, so levels mean the same for everyone from there.
enum Rank { NOT_SET, DIAMOND, CHAMP, GC, SSL, RANKS };
inline float rankEase(int rank) { return rank == DIAMOND ? .6f : rank == CHAMP ? .3f : 0.f; }

struct Gate { V3 pos, n; };

// Things that happened during a tick; the plugin turns them into sound.
enum Event : unsigned {
    EV_LEFT = 1, EV_RIGHT = 2, EV_NOROLL = 4, // the required roll direction changed
    EV_SWITCH_SOON = 8,                       // roll direction flips in 0.6 s, again at 0.3 s
    EV_COUNT = 16, EV_GO = 32,                // countdown
    EV_LOCK = 64, EV_HOLD = 128,              // nose entered the ring / hold progress step
    EV_BEAT = 256,                            // target passed over the roof while rolling
    EV_DANGER = 512,                          // outside the hover sphere
    EV_SUCCESS = 1024, EV_FAIL = 2048, EV_MILESTONE = 4096, EV_LEVELUP = 8192,
    EV_TOUCH = 16384                          // the car hit the ball
};

class Trainer {
public:
    enum Phase { READY, LIVE };
    static constexpr float ROLL_NEEDED = .70f; // share of the attempt that must follow the roll rule
    static constexpr int BLOCK = 6;            // coach changes task after this many attempts

    Skill skill[DRILLS][ROLLS];
    bool coach = true;
    int focus = 0; // what the coach picks: 0 both in turn, 1 car drills, 2 ball drills
    int rank = NOT_SET;
    int drill = AIM, rollMode = LEFT;
    int from = AIR, fromWant = AIR; // where this attempt starts, and the choice when the coach is off
    bool airborne = false;          // takeoffs: jumped
    V3 meetAt;                      // takeoffs: a good place to meet the ball

    // Read by the HUD
    Phase phase = READY;
    float phaseT = 0, liveT = 0, holdT = 0, outT = 0;
    V3 aimDir, center;
    Gate gate, next;
    float errDeg = 0;
    float guideYaw = 0, guidePitch = 0; // ideal stick right now
    bool rollOk = false;
    bool waiting = false; // player went idle: hold the car until the stick or roll is touched
    Trial last;
    float lastAge = 1e9f;
    int sessionTrials = 0, sessionWins = 0;
    int combo = 0, bestCombo = 0, lostCombo = 0;
    unsigned events = 0;
    V3 fxPos, fxN{0, 1, 0}; // where the last attempt ended, for the hit effect
    float fxR = 0;
    int touches = 0, controlTouches = 0;
    bool controlled = false, shot = false; // score and reset: the pass is under control / score: hit again after that
    enum Setup { CENTRE, WIDE, DEEP, HIGH, LOW };
    bool gotReset = false; // reset: the wheels were on the ball, now finish it
    bool popped = false;   // reset: the flip popped the ball up
    bool limited = false;  // ball drills run on one tank of boost
    float used = 0;        // boost used in this attempt
    float tank() const { return tankFor(drill, from, cur().level); }
    float boostLeft() const { return std::max(0.f, tank() - used); }
    bool onTank() const { return limited && isBall(drill); }
    int setup = -1;      // score: where the pass goes
    bool board = false;  // score: the ball came back off the backboard
    int boardTouches = 0;
    bool doubleOn() const { return board && touches == boardTouches; } // waiting for the second tap
    bool onLine = true; // catch, carry, score: the ball is heading for the goal
    Basis pose;          // match: how the silhouette is turned
    float guideRoll = 0; // match: which way to roll
    float align = 0; // reset drill: how squarely the wheels face the ball, 0..1

    explicit Trainer(unsigned seed = std::random_device{}()) : rng_(seed) {}

    // Changes only drills that were never tried; real progress stays.
    void setRank(int r) { rank = r; for (auto& d : skill) for (auto& s : d) if (!s.trials) s.level = r == SSL ? 3.f : 1.f; }
    void reseed(unsigned s) { rng_.seed(s); }
    void start() {
        sessionTrials = sessionWins = blockCount_ = 0;
        lastAge = 1e9f;
        combo = 0;
        prevReq_ = 99; // announce the roll direction again
        waiting = false;
        if (coach) pickTask();
        begin(true);
    }
    void select(int d, int r) { drill = d; rollMode = valid(d, r) ? r : freeRoll(d) ? ANY : LEFT; coach = false; prevReq_ = 99; waiting = false; begin(true); }
    void skipTask() { waiting = false; if (coach) pickTask(); begin(true); }

    // What the coach may pick. Anything can be chosen by hand.
    bool unlocked(int d, int r) const {
        if (rank == DIAMOND) { // basics before air roll; whatever this allows still has to pass the usual steps
            if (d == HOVER && r == NOROLL) return true;
            if (d == MATCH && r == ANY) return skill[AIM][NOROLL].level >= 2.f;
            if (!isBall(d) && (r == LEFT || r == RIGHT) && skill[AIM][NOROLL].level < 2.f) return false;
            if (!isBall(d) && r == SWITCH && (skill[AIM][LEFT].level < 3.f || skill[AIM][RIGHT].level < 3.f)) return false;
            if (d == RESET && skill[CARRY][ANY].level < 2.5f) return false; // flip resets come last
        }
        if (d == RESET && r != SWITCH && r != NOROLL) return skill[TOUCH][ANY].level >= 2.5f && skill[CATCH][ANY].level >= 2.5f && (r != LEFT || skill[RESET][RIGHT].level >= 2.f); // the mid boost start comes after the wall
        if (isTakeoff(d, r)) return r == RIGHT ? skill[d][LEFT].level >= 2.f : skill[CATCH][d == CATCH ? ANY : LEFT].level >= 2.5f;
        if (!valid(d, r)) return false;
        if (d == CARRY) return skill[CATCH][ANY].level >= 2.5f;
        if (d == SCORE) return skill[CATCH][ANY].level >= 2.5f;
        if (d == BURST) return r != SWITCH || (skill[BURST][LEFT].level >= 3.f && skill[BURST][RIGHT].level >= 3.f);
        // Hovering while rolling comes after Burst, unless it is already going well.
        if (d == HOVER && r != NOROLL && skill[HOVER][r].level < 2.f && skill[BURST][r].level < 3.f) return false;
        return d == AIM || freeRoll(d) || skill[d - 1][r].level >= 3.f;
    }
    bool grounded() const { return from != AIR && !airborne; } // still driving
    bool hasGuide() const { return !grounded() && (drill != TOUCH || !touches) && !controlled; } // the finish is the player's own choice
    bool countsUp() const { return isHold(drill) || drill == CARRY; }
    HoverP holdP() const { const float l = skill[drill][rollMode].level; return drill == BURST ? burstHold(l, ez()) : hoverP(l, ez()); }
    float passT() const { return passT_; } // when the ball reaches the meeting point
    V3 posePos() const { return spawn_ + poseFrom_ * std::clamp(1 - liveT / matchP(cur().level, ez()).T, 0.f, 1.f); } // where the silhouette is now
    float ez() const { return rankEase(rank) * std::clamp((4.f - cur().level) / 3.f, 0.f, 1.f); }
    int slot() const { return from == GROUND ? LEFT : from == WALL ? RIGHT : rollMode; }
    Skill& cur() { return skill[drill][slot()]; }
    const Skill& cur() const { return skill[drill][slot()]; }

    // -1 left, +1 right, 0 none
    int required() const {
        if (drill == BURST) { // rest first, then roll
            const BurstP p = burstP(skill[drill][rollMode].level, ez());
            const float c = liveT / (p.roll + p.rest);
            if ((c - std::floor(c)) * (p.roll + p.rest) < p.rest) return 0;
            return rollMode == SWITCH ? (int(c) % 2 ? 1 : -1) : rollMode == RIGHT ? 1 : -1;
        }
        if (rollMode == LEFT) return -1;
        if (rollMode == RIGHT) return 1;
        if (rollMode == NOROLL || rollMode == ANY) return 0;
        if (drill == HOVER) return (int(liveT / 3.f) % 2) ? 1 : -1;
        return flip_ ? 1 : -1;
    }
    float timeLimit() const {
        const float l = cur().level;
        switch (drill) {
        case AIM: return aimP(l, ez()).limit;
        case HOVER: case BURST: return holdP().duration;
        case GATES: return gateP(l, ez()).limit;
        case TOUCH: return touchP(l, ez()).limit;
        case CATCH: return passT_ + 1.5f;
        case CARRY: return carryP(l, ez(), limited).duration;
        case SCORE: return controlled ? scoreP(l, ez()).finish + extra_ + (board ? 2.f : 0.f) : passT_ + 1.5f;
        case RECOVER: return recoverP(l, ez()).limit;
        case MATCH: return matchP(l, ez()).T;
        default: return gotReset ? finishT_ + (board ? 2.f : 0.f) : from == WALL ? passT_ + 2.6f : from == GROUND ? 9.f : controlled ? resetP(l, ez()).limit : passT_ + 1.5f;
        }
    }

    float clock() const { return gotReset ? sinceReset_ : controlled ? sinceControl_ : liveT; } // runs against timeLimit()

    // Returns true when an attempt finished; details are in `last`.
    bool tick(const Input& in, Output& out) {
        const float dt = std::clamp(in.dt, 0.f, .05f);
        events = 0;
        carPos_ = in.pos;
        lastAge += dt;
        phaseT += dt;
        updateNoseVelocity(in, dt);

        const int req = required();
        if (req != prevReq_) { grace_ = drill == BURST ? .3f : .5f; prevReq_ = req; if (rollMode != ANY) events |= req < 0 ? EV_LEFT : req > 0 ? EV_RIGHT : EV_NOROLL; }
        grace_ = std::max(0.f, grace_ - dt);
        rollOk = rollMode == ANY ? true : req == 0 ? std::fabs(in.roll) < .3f : in.roll * req > .5f;

        out = Output{};
        if (needTeleport_) { out.teleport = true; out.pos = spawn_; out.yaw = spawnYaw_; out.pitch = spawnPitch_; out.roll = spawnRoll_; needTeleport_ = false; }

        if (drill == TOUCH && !touches) { gate.pos = ball_; next.pos = touchRing(); }
        updateGuide(in);
        out.setBall = true;
        out.ball = isBall(drill) ? ball_ : ballSpot();

        if (drill == AIM || drill == MATCH || phase == READY) { out.pin = true; out.pos = spawn_; }
        const bool touch = std::hypot(in.yaw, in.pitch) > .2f || std::fabs(in.roll) > .2f || in.active;
        if (phase == READY) {
            if (drill == RECOVER || from != AIR) { out.teleport = true; out.yaw = spawnYaw_; out.pitch = spawnPitch_; out.roll = spawnRoll_; } // no turning before the start
            if (waiting && !touch) { phaseT = 0; return false; }
            waiting = false;
            if (int(phaseT / .33f) != int((phaseT - dt) / .33f) && phaseT < .9f) events |= EV_COUNT;
            if (phaseT >= 1.0f) {
                events |= EV_GO; phase = LIVE; phaseT = 0; prevPos_ = spawn_; prevBall_ = ball_;
                if (isBall(drill)) { out.vel = launch_; out.ballVel = expectVel_ = ballLaunch_; }
            }
            return false;
        }

        liveT += dt;
        if (in.boosting && !(onTank() && used >= tank())) used += BOOST_USE * dt;
        out.noBoost = onTank() && used >= tank();
        touched_ |= touch;
        // The rests in Burst are not scored.
        // The roll clock starts with the first input, so reaction time does not break the roll rule.
        if (rollMode == ANY) { rollTotal_ += dt; if (std::fabs(in.roll) > .5f) rollGood_ += dt; }
        else if (grace_ <= 0 && touched_ && !(drill == BURST && req == 0)) { rollTotal_ += dt; if (rollOk) rollGood_ += dt; }
        if (hasGuide()) scoreStick(in, dt);
        timingCues(in, dt);
        if (isBall(drill)) {
            const bool done = tickBall(in, out, dt);
            prevPos_ = in.pos;
            return done;
        }
        bool done = drill == AIM ? tickAim(dt) : drill == MATCH ? tickMatch(in, dt) : isHold(drill) ? tickHover(in, dt) : tickGates(in);
        prevPos_ = in.pos;
        return done;
    }

    void save(std::ostream& o) const {
        o << "acl5 " << bestCombo << '\n';
        for (auto& d : skill) for (auto& s : d) o << s.level << ' ' << s.trials << ' ' << s.wins << '\n';
    }
    bool load(std::istream& i) {
        std::string tag; i >> tag;
        int best = 0;
        const bool old = tag == "acl2"; // before the ball drills: 3 drills, 4 roll modes
        const int drills = old ? 3 : tag == "acl3" ? 7 : tag == "acl4" ? 10 : int(DRILLS);
        if ((!old && tag != "acl3" && tag != "acl4" && tag != "acl5") || !(i >> best)) return false;
        Skill tmp[DRILLS][ROLLS];
        for (int d = 0; d < drills; d++) for (int r = 0; r < (old ? 4 : int(ROLLS)); r++) {
            Skill& s = tmp[d][r];
            if (!(i >> s.level >> s.trials >> s.wins) || !std::isfinite(s.level)) return false;
            s.level = std::clamp(s.level, 1.f, 10.f);
        }
        std::copy(&tmp[0][0], &tmp[0][0] + DRILLS * ROLLS, &skill[0][0]);
        bestCombo = std::max(0, best);
        return true;
    }

private:
    std::mt19937 rng_;
    V3 spawn_{0, 0, 1000}, prevPos_, prevF_{0, 1, 0}, noseVel_;
    float spawnYaw_ = PI / 2, spawnPitch_ = 0, spawnRoll_ = 0;
    bool needTeleport_ = false, flip_ = false, touched_ = false;
    int prevReq_ = 99, blockCount_ = 0;
    float grace_ = 0, rollGood_ = 0, rollTotal_ = 0, stickGood_ = 0, stickTotal_ = 0, path_ = 0, startAng_ = 0;
    V3 nose_{0, 1, 0}, carPos_;
    bool climbed_ = false, ballUp_ = false, lostFlip_ = false; // reset: car and ball have been up, the flip was gone
    float resetVz_ = 0, dist_ = 0;
    bool wheelsOff_ = false; // reset: the wheels left the ball after the settle
    Basis at_{{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}}; // match: how the car is turned
    V3 spin_, poseFrom_;
    float bestErr_ = PI; bool on_ = false; // match: closest in the last moment, and lined up now
    float beatGap_ = 0, prevSide_ = 0;
    V3 ball_, drift_, launch_, ballLaunch_, expectVel_, prevBall_; // ball drills
    float contactGap_ = 1, sinceTouch_ = 0, hitSpeed_ = 0, metric_ = -1, sinceControl_ = 0, extra_ = 0, passT_ = 2, sinceReset_ = 0, finishT_ = 4, airT_ = 0;

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }

    // Weighted towards the lowest-level unlocked skill, without repeating the same one.
    void pickTask() {
        blockCount_ = 0;
        const bool ball = focus == 2 || (focus == 0 && !isBall(drill));
        auto open = [&](int d, int r) { return unlocked(d, r) && isBall(d) == ball; }; // r is a level slot
        float lo = 10;
        for (int d = 0; d < DRILLS; d++) for (int r = 0; r < ROLLS; r++) if (open(d, r)) lo = std::min(lo, skill[d][r].level);
        float w[DRILLS * ROLLS] = {}, sum = 0;
        for (int d = 0; d < DRILLS; d++) for (int r = 0; r < ROLLS; r++) {
            if (!open(d, r) || (d == drill && r == slot())) continue;
            sum += w[d * ROLLS + r] = std::exp(-(skill[d][r].level - lo) * .7f);
        }
        float x = rnd(0, sum);
        for (int i = 0; i < DRILLS * ROLLS; i++) {
            if (w[i] <= 0) continue;
            drill = i / ROLLS; rollMode = i % ROLLS;
            if ((x -= w[i]) <= 0) break;
        }
        from = isTakeoff(drill, rollMode) ? (rollMode == LEFT ? GROUND : WALL) : AIR;
        if (from != AIR) rollMode = ANY;
    }

    void resetCounters() {
        liveT = holdT = outT = phaseT = 0;
        rollGood_ = rollTotal_ = stickGood_ = stickTotal_ = path_ = 0;
        touched_ = false;
        grace_ = .5f;
        touches = 0; align = 0; controlled = shot = gotReset = popped = climbed_ = ballUp_ = lostFlip_ = wheelsOff_ = false; used = 0; sinceReset_ = 0; onLine = true; board = airborne = false; airT_ = 0; boardTouches = 0; contactGap_ = 1; sinceTouch_ = hitSpeed_ = sinceControl_ = 0; metric_ = -1;
    }

    void begin(bool teleport) {
        resetCounters();
        if (!coach && teleport) from = !hasStarts(drill) ? AIR : fromWant == MIXED ? int(rnd(0, 2.999f)) : fromWant;
        if (drill == RESET) controlled = from != AIR; // off the wall, the wall play is the setup; only the pop reset needs a settle touch first
        if (teleport) {
            phase = READY;
            spawn_ = {0, 0, 1000};
            spawnYaw_ = PI / 2;
            spawnRoll_ = 0;
            spawnPitch_ = isHold(drill) ? 70 * DEG : drill == GATES ? 30 * DEG : 0;
            launch_ = ballLaunch_ = drift_ = {};
            if (isBall(drill)) setupBall();
            needTeleport_ = true;
            nose_ = prevF_ = basisFrom(spawnPitch_, spawnYaw_, spawnRoll_).f;
            at_ = basisFrom(spawnPitch_, spawnYaw_, spawnRoll_);
            noseVel_ = spin_ = {};
            center = spawn_;
        }
        if (drill == AIM) newAim();
        if (drill == MATCH) newMatch();
        if (drill == GATES && teleport) { gate = makeGate(spawn_, {0, 1, 0}); next = makeGate(gate.pos, gate.n); }
    }

    V3 touchRing() const { return ball_ + gate.n * TOUCH_DIST - V3{0, 0, 140}; } // lowered by what a solid hit drops on the way

    // A pass that would roll on towards the goal, turned off that line by `turn` to either side.
    V3 passTo(V3 meet, float speed, float turn, float T) {
        const V3 g = toGoal(meet);
        const float a = std::atan2(g.y, g.x) + (rnd(0, 1) < .5f ? -turn : turn);
        return {std::cos(a) * speed, std::sin(a) * speed, GRAVITY * T - 150};
    }

    // Put the car behind and below the meeting point, facing roughly the goal, and send the ball there.
    void setupPass(V3 meet, float below, float speed, float turn, float T, float back = 1000, float push = 450) {
        const V3 g = toGoal(meet);
        spawnYaw_ = std::atan2(g.y, g.x) + rnd(-1, 1) * lerp(12, 35, lt(cur().level)) * DEG;
        const V3 f{std::cos(spawnYaw_), std::sin(spawnYaw_), 0};
        spawn_ = meet - f * back - V3{0, 0, below}; spawnPitch_ = 30 * DEG; launch_ = f * push + V3{0, 0, 250};
        for (int i = 0; i < 8; i++) { // stay inside the side walls
            ballLaunch_ = passTo(meet, speed, turn, T);
            ball_ = meet - ballLaunch_ * T + V3{0, 0, .5f * GRAVITY * T * T};
            if (std::fabs(ball_.x) < 3800) break;
        }
        ball_.x = std::clamp(ball_.x, -3900.f, 3900.f);
        ball_.z = std::max(ball_.z, 100.f);
    }

    // The car drives and the ball is passed up from low down; the player picks the moment to jump.
    void setupTakeoff(float turn) {
        const float t = lt(cur().level), s = rnd(0, 1) < .5f ? -1.f : 1.f;
        const bool score = drill == SCORE, reset = drill == RESET;
        const float up = reset ? rnd(850, 1150) : (from == WALL ? lerp(620, 1000, t) : lerp(480, 1100, t)) + rnd(-50, 90); // how far the ball climbs before the meeting point
        const float T = passT_ = (150 + std::sqrt(22500 + 2 * GRAVITY * up)) / GRAVITY; // it arrives there just past its peak
        const float y = reset ? rnd(-1200, 200) + 980 * T : score ? GOAL_Y - rnd(2400, 3100) : rnd(-1200, 900);
        if (reset && from == GROUND) { // from the mid boost: drive at the side wall with the ball rolling up it just ahead
            const float a = rnd(48, 58) * DEG;
            const V3 dir{s * std::sin(a), std::cos(a), 0};
            spawn_ = {s * rnd(3000, 3200), rnd(-700, 300), RIDE}; spawnYaw_ = std::atan2(dir.y, dir.x); spawnPitch_ = 0;
            launch_ = dir * 1200;
            ball_ = spawn_ + dir * 480; ball_.z = BALL_R + 2;
            ballLaunch_ = dir * rnd(1450, lerp(1550, 1700, t));
            meetAt = ball_;
            return;
        }
        if (from == GROUND) {
            meetAt = {score ? s * rnd(0, lerp(900, 1800, t)) : rnd(-1800, 1800), y, 100 + up};
            const V3 g = toGoal(meetAt);
            spawnYaw_ = std::atan2(g.y, g.x) + rnd(-1, 1) * lerp(10, 35, t) * DEG; spawnPitch_ = 0;
            const V3 f{std::cos(spawnYaw_), std::sin(spawnYaw_), 0};
            spawn_ = meetAt - f * (950 * T + 150); spawn_.z = RIDE; launch_ = f * 900;
            for (int i = 0; i < 8; i++) { ballLaunch_ = passTo(meetAt, 700, turn, T); if (std::fabs(meetAt.x - ballLaunch_.x * T) < 3800) break; }
        } else {
            const float off = reset ? rnd(450, lerp(600, 900, t)) : rnd(300, lerp(380, 800, t)); // from the wall
            meetAt = {s * (WALL_X - off), y, 350 + up};
            const V3 dir = norm(V3{0, 800 * T, meetAt.z - 450}), roof{-s, 0, 0}, right = cross(roof, dir);
            spawn_ = {s * (WALL_X - RIDE), meetAt.y - 980 * T, 350};
            spawnYaw_ = std::atan2(dir.y, dir.x); spawnPitch_ = std::asin(dir.z); spawnRoll_ = std::atan2(-right.z, roof.z);
            launch_ = dir * 1000;
            ballLaunch_ = {-s * std::min(rnd(100, lerp(150, 300, t)), (off - BALL_R - 20) / T), 720, 0}; // starts beside the wall, not in it
        }
        ballLaunch_.z = GRAVITY * T - 150;
        ball_ = meetAt - ballLaunch_ * T + V3{0, 0, .5f * GRAVITY * T * T};
    }

    // Start positions for the ball drills.
    void setupBall() {
        const float l = cur().level, t = lt(l);
        if (drill == TOUCH) {
            const TouchP p = touchP(l, ez());
            spawn_ = {0, -1400, 800}; spawnPitch_ = 25 * DEG; launch_ = {0, 500, 250};
            ball_ = {rnd(-1, 1) * lerp(80, 500, t), rnd(-150, 150), rnd(900, lerp(1000, 1200, t))};
            drift_ = V3{rnd(0, 1) < .5f ? -1.f : 1.f, 0, 0} * p.drift;
            const float yaw = std::atan2(ball_.y - spawn_.y, ball_.x - spawn_.x) + rnd(-1, 1) * p.spread;
            gate = {ball_, basisFrom(rnd(5, 15) * DEG, yaw, 0).f};
            next = {touchRing(), gate.n};
        } else if (drill == CATCH) { // a pass floated up from the side; it peaks just before the meeting point
            const CatchP p = catchP(l, ez());
            passT_ = p.T;
            if (from != AIR) return setupTakeoff(p.turn);
            setupPass({rnd(-1600, 1600), rnd(-1400, 600), rnd(900, 1150)}, 250, rnd(680, 820), p.turn, p.T);
        } else if (drill == SCORE) { // the same kind of pass, somewhere in front of goal
            const ScoreP p = scoreP(l, ez());
            passT_ = p.T;
            if (from != AIR) {
                setupTakeoff(p.turn);
                extra_ = std::max(0.f, (GOAL_Y - meetAt.y - p.dist) / 800.f) + .5f;
                return;
            }
            const int was = setup;
            while ((setup = int(rnd(0, 4.999f))) == was) {} // never the same setup twice in a row
            const float s = rnd(0, 1) < .5f ? -1.f : 1.f;
            V3 meet{s * rnd(0, 500), GOAL_Y - p.dist - rnd(-150, 200), rnd(1250, 1400)}; // CENTRE
            float speed = 800;
            if (setup == WIDE) meet.x = s * rnd(1100, 1900);
            if (setup == DEEP) { meet.x = s * rnd(0, 1100); meet.y -= rnd(700, 1200); speed = 950; }
            if (setup == HIGH) { meet.x = s * rnd(0, 900); meet.z = rnd(1500, 1650); }
            if (setup == LOW) { meet.x = s * rnd(200, 1000); meet.z = rnd(1000, 1120); }
            extra_ = std::max(0.f, (len(V3{meet.x, GOAL_Y - meet.y, 0}) - p.dist) / 800.f); // further out: more time
            setupPass(meet, 250, speed, p.turn, p.T);
        } else if (drill == RECOVER) {
            const RecoverP p = recoverP(l, ez());
            spawn_ = {0, -1300, p.height}; ball_ = {rnd(-1, 1) * lerp(200, 700, t), rnd(0, 300), rnd(900, 1200)};
            launch_ = {rnd(-1, 1) * lerp(100, 400, t), rnd(-1, 1) * lerp(50, 300, t), -p.fall};
            for (int i = 0; i < 300; i++) {
                spawnYaw_ = rnd(-PI, PI); spawnPitch_ = std::asin(rnd(-.9f, .5f)); spawnRoll_ = rnd(-PI, PI);
                if (std::fabs(angleBetween(basisFrom(spawnPitch_, spawnYaw_, 0).f, ball_ - spawn_) - p.angle) < 20 * DEG) break;
            }
        } else if (drill == CARRY) {
            spawn_ = {0, -3600, 600}; spawnPitch_ = 40 * DEG;
            launch_ = ballLaunch_ = {0, 600, 550};
            ball_ = spawn_ + V3{rnd(-1, 1) * lerp(0, 60, t), 165, 130};
        } else {
            const ResetP p = resetP(l, ez());
            passT_ = p.T;
            if (from != AIR) return setupTakeoff(p.turn);
            setupPass({rnd(-1300, 1300), GOAL_Y - rnd(4000, 5200), p.height + rnd(-50, 50)}, 250, rnd(360, 440), p.turn * .4f, p.T, 1250, 650); // a pop reset needs room: a slow ball ahead of the car, around midfield, going almost straight at the goal
        }
    }

    void newAim() {
        AimP p = aimP(cur().level, ez());
        for (int i = 0; i < 500; i++) {
            float yaw = rnd(-PI, PI), pitch = std::asin(rnd(-.70f, .77f));
            aimDir = basisFrom(pitch, yaw, 0).f;
            if (aimDir.y < .15f) continue; // ball cam looks along +y: keep the ring on screen
            float a = angleBetween(aimDir, nose_);
            if (a >= p.minAng && a <= p.maxAng) break;
        }
        startAng_ = angleBetween(aimDir, nose_);
    }

    // Turned away from how the car is now, so every one needs a real move. It comes in from the ball side, left or right of the car, where nothing on the screen covers it.
    void newMatch() {
        const MatchP p = matchP(cur().level, ez());
        V3 axis;
        do axis = {rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)}; while (len(axis) > 1 || len(axis) < .1f);
        if (p.simple) { const int k = int(rnd(0, 2.999f)); axis = (k == 0 ? at_.f : k == 1 ? at_.r : at_.u) * (rnd(0, 1) < .5f ? -1.f : 1.f); }
        pose = turned(at_, norm(axis), rnd(p.minAng, p.maxAng));
        poseFrom_ = {(rnd(0, 1) < .5f ? -1.f : 1.f) * rnd(250, 330), rnd(330, 430), rnd(50, 130)};
        bestErr_ = PI; on_ = false;
    }

    Gate makeGate(V3 at, V3 dir) {
        GateP p = gateP(cur().level, ez());
        float base = std::atan2(dir.y, dir.x), spread = p.turn;
        V3 pos;
        for (int i = 0; i < 400; i++) {
            float yaw = base + rnd(-spread, spread);
            float d = p.dist * rnd(.9f, 1.15f);
            pos = {at.x + d * std::cos(yaw), at.y + d * std::sin(yaw), std::clamp(at.z + rnd(-1, 1) * lerp(150, 550, lt(cur().level)), 750.f, 1500.f)};
            if (std::fabs(pos.x) < 2400 && std::fabs(pos.y) < 3300) break;
            spread = std::min(PI, spread + .02f); // near a wall: allow sharper turns until one fits
        }
        return {pos, norm(pos - at)};
    }

    V3 ballSpot() const {
        if (drill != GATES) return spawn_ + V3{0, 1800, 0};
        V3 b = gate.pos + gate.n * 700;
        b.z = std::clamp(b.z, 300.f, 1800.f);
        return b;
    }

    // Measured from the nose itself so it does not depend on the engine's angular velocity convention.
    void updateNoseVelocity(const Input& in, float dt) {
        nose_ = in.b.f;
        if (dt <= 0) return;
        float a = 1.f - std::exp(-dt / .03f);
        noseVel_ = noseVel_ + ((nose_ - prevF_) * (1.f / dt) - noseVel_) * a;
        spin_ = spin_ + (turnBetween(at_, in.b) * (1.f / dt) - spin_) * a;
        at_ = in.b;
        if (phase == LIVE) path_ += angleBetween(nose_, prevF_);
        prevF_ = nose_;
    }

public:
    // Acceleration the car needs right now (flight drills); the nose should point along it.
    V3 wantedAccel(const Input& in) const {
        V3 v;
        float gain = 2.f;
        if (isHold(drill)) v = (center - in.pos) * 1.2f;
        else if (drill == RECOVER) {
            const V3 to = in.ball - V3{0, 0, 30} - in.pos;
            v = norm(to) * std::min(833.f, 459 + len(to) * .34f);
            v.z = std::max(v.z, in.pos.z < 892.f ? 497.f : -300.f); // height first
            gain = 1.8f;
        } else if (drill == SCORE && controlled) { // the ball is falling, so steer relative to it: line up behind and below, then drive through
            const V3 aim = V3{0, GOAL_Y, 250} - in.ball;
            const float T = len(aim) / 760.f; // flight time of the shot; the hit has to supply the missing speed
            const V3 n = norm(aim * (1 / T) + V3{0, 0, .5f * GRAVITY * T} - in.ballVel), to = in.ball - V3{0, 0, 4} - in.pos;
            const float side = dot(to, n);
            const V3 lateral = to - n * side;
            v = in.ballVel + lateral * 2.6f + n * (side < 152.f ? -500.f : 331.f);
            V3 a = (v - in.vel) * 1.64f;
            a.z += GRAVITY;
            return a;
        } else if (drill == CATCH || drill == CARRY || drill == SCORE || drill == RESET) { // match the ball from just behind and below it
            const V3 flat{in.ballVel.x, in.ballVel.y, 0};
            struct Fit { float lead, back, below, pull, cap, lift, gain; }; // tuned in the simulator
            const Fit k = drill != CARRY ? Fit{.037f, 75, 153, 3.9f, 580, 118, 4.1f} : Fit{.004f, 15, 175, 4.8f, 582, 95, 2.9f};
            const V3 g = toGoal(in.ball), push = norm(g + (g * len(flat) - flat) * (drill == SCORE ? .004f : .002f)); // sit on the far side of where it should go
            V3 close = (in.ball + in.ballVel * k.lead - push * k.back - V3{0, 0, k.below} - in.pos) * k.pull;
            if (len(close) > k.cap) close = norm(close) * k.cap;
            v = in.ballVel + close + V3{0, 0, k.lift};
            gain = k.gain;
        } else if (drill == TOUCH) { // get in line behind the ball first, then drive through it
            const V3 to = ball_ - V3{0, 0, 45} - in.pos; // in the game, hits level with the centre push the ball down
            const float side = dot(to, gate.n);
            const V3 lateral = to - gate.n * side;
            V3 l = lateral * 1.37f;
            if (len(l) > 900.f) l = norm(l) * 900.f;
            v = drift_ + l + gate.n * (side < 160.f ? -300.f : lerp(1040, 300, std::clamp((len(lateral) - 15) / side * .5f, 0.f, 1.f)));
            gain = 3.1f;
        }
        else {
            V3 to = gate.pos - in.pos;
            float side = dot(to, gate.n);
            V3 lateral = to - gate.n * side;
            // Line up with the gate's axis before crossing, or go back around if it was missed.
            if (side > 0) {
                V3 l = lateral * 1.6f;
                if (len(l) > 900.f) l = norm(l) * 900.f;
                v = gate.n * std::clamp(side * 1.1f, 450.f, 1150.f) + l;
            } else v = norm(to) * 700.f;
            v.z = std::clamp(v.z, -450.f, 600.f); // boost can only arrest a gentle dive
            if (in.pos.z < 550.f) v.z = std::max(v.z, 300.f); // recover height first
        }
        // Stay within what boost can deliver: altitude first, the rest goes sideways.
        V3 a = (v - in.vel) * gain;
        a.z = std::clamp(a.z + GRAVITY, 150.f, 950.f);
        float side = std::hypot(a.x, a.y), room = std::sqrt(BOOST * BOOST - a.z * a.z);
        if (side > room) { a.x *= room / side; a.y *= room / side; }
        return a;
    }

private:
    void updateGuide(const Input& in) {
        if (drill == MATCH) { // shortest turn onto the silhouette, braking before it gets there
            const V3 e = turnBetween(in.b, pose);
            errDeg = len(e) / DEG; aimDir = pose.f;
            auto push = [&](V3 axis, float accel) {
                const float x = dot(e, axis), want = std::min(5.f * std::fabs(x), std::sqrt(accel * std::fabs(x)));
                return std::clamp((x < 0 ? -want : want) - dot(spin_, axis), -1.f, 1.f);
            };
            guidePitch = push(in.b.r * -1.f, 12); guideYaw = push(in.b.u, 9); guideRoll = push(in.b.f * -1.f, 30);
            const float g = std::hypot(guideYaw, guidePitch);
            if (g > 1) { guideYaw /= g; guidePitch /= g; }
            return;
        }
        V3 want = drill == AIM ? aimDir : norm(wantedAccel(in));
        if (drill != AIM) aimDir = want;
        float ang = angleBetween(want, in.b.f);
        errDeg = ang / DEG;
        float r = dot(want, in.b.r), u = dot(want, in.b.u), m = std::sqrt(r * r + u * u);
        if (m < 1e-4f) { r = 1; u = 0; m = 1; }
        const float kp = 3.2f, kd = .55f; // push towards the target, brake before arriving
        float gy = kp * ang * r / m - kd * dot(noseVel_, in.b.r);
        float gp = kp * ang * u / m - kd * dot(noseVel_, in.b.u);
        float g = std::sqrt(gy * gy + gp * gp);
        if (g > 1) { gy /= g; gp /= g; }
        guideYaw = gy; guidePitch = gp;
    }

    void timingCues(const Input& in, float dt) {
        beatGap_ += dt;
        float side = dot(aimDir, in.b.r);
        if (required() != 0 && rollOk && errDeg > 12 && dot(aimDir, in.b.u) > 0 && side * prevSide_ < 0 && beatGap_ > .25f) { events |= EV_BEAT; beatGap_ = 0; }
        prevSide_ = side;
        if (drill == BURST && required() == 0) { // one tick before each burst
            const BurstP p = burstP(cur().level, ez());
            const float t = p.rest - std::fmod(liveT, p.roll + p.rest);
            if (t <= .3f && t + dt > .3f && liveT + .3f < holdP().duration) events |= EV_SWITCH_SOON;
        }
        if (rollMode == SWITCH && drill == HOVER) {
            float t = 3.f - std::fmod(liveT, 3.f), end = hoverP(cur().level, ez()).duration - liveT;
            for (float w : {.6f, .3f}) if (t <= w && t + dt > w && end > t) events |= EV_SWITCH_SOON;
        }
    }

    // Share of stick time spent within 60 degrees of the ideal direction.
    void scoreStick(const Input& in, float dt) {
        float s = std::hypot(in.yaw, in.pitch), g = std::hypot(guideYaw, guidePitch);
        if (s < .3f || g < .35f) return;
        stickTotal_ += dt;
        if ((in.yaw * guideYaw + in.pitch * guidePitch) / (s * g) > .5f) stickGood_ += dt;
    }

    float rollShare() const { return rollTotal_ > .05f ? rollGood_ / rollTotal_ : (rollOk ? 1.f : 0.f); }

    bool finish(bool ok, const std::string& note, bool teleportNext) {
        if (!ok && !touched_) { waiting = true; begin(true); return false; } // nobody was playing: do not score it
        Skill& s = cur();
        const V3 ballAt = prevBall_;
        last = Trial{drill, rollMode, from, s.level, ok, liveT, stickTotal_ > .1f ? stickGood_ / stickTotal_ : -1.f, rollShare(),
                     drill == AIM && startAng_ > 0 ? path_ / startAng_ : -1.f, metric_, used, note};
        lastAge = 0;
        if (drill == AIM) { fxPos = carPos_ + aimDir * AIM_DIST; fxN = aimDir; fxR = AIM_DIST * std::tan(aimP(s.level, ez()).tol); }
        if (drill == MATCH) { fxPos = spawn_; fxN = {0, 1, 0}; fxR = 130; }
        if (isHold(drill)) { fxPos = center; fxN = {0, 0, 1}; fxR = holdP().radius; }
        if (drill == GATES) { fxPos = gate.pos; fxN = gate.n; fxR = gateP(s.level, ez()).radius; }
        if (isBall(drill)) { fxPos = ballAt; fxN = {0, 1, 0}; fxR = 110; }
        if (drill == TOUCH) { fxPos = next.pos; fxN = next.n; fxR = touchP(s.level, ez()).radius; }
        events |= ok ? EV_SUCCESS : EV_FAIL;
        lostCombo = ok ? 0 : combo;
        combo = ok ? combo + 1 : 0;
        bestCombo = std::max(bestCombo, combo);
        if (ok && combo % 5 == 0) events |= EV_MILESTONE;
        const int before = int(s.level);
        // Up 0.25 / down 0.5 settles where about two attempts in three succeed. Larger steps while calibrating.
        float step = s.trials < 12 ? 2.f : 1.f;
        s.level = std::clamp(s.level + (ok ? .25f : -.5f) * step, 1.f, 10.f);
        if (int(s.level) > before) events |= EV_LEVELUP;
        s.trials++; sessionTrials++;
        if (ok) { s.wins++; sessionWins++; }
        flip_ = !flip_;
        bool change = false;
        if (coach && ++blockCount_ >= BLOCK) { pickTask(); change = true; }
        begin(teleportNext || change);
        return true;
    }

    bool tickAim(float dt) {
        AimP p = aimP(cur().level, ez());
        bool on = errDeg * DEG < p.tol && rollOk;
        if (on && holdT <= 0) events |= EV_LOCK;
        float h0 = holdT;
        holdT = on ? holdT + dt : std::max(0.f, holdT - dt * 2);
        if (on && h0 < p.hold && int(holdT / p.hold * 4) > int(h0 / p.hold * 4)) events |= EV_HOLD;
        if (holdT >= p.hold) {
            if (rollShare() >= ROLL_NEEDED) return finish(true, "LOCKED", false);
            holdT = p.hold; // on target but not rolled enough yet: stay there and keep rolling
        }
        if (liveT >= p.limit) return finish(false, rollShare() < ROLL_NEEDED ? "ROLL RULE BROKEN" : "TOO SLOW", false);
        return false;
    }

    bool tickMatch(const Input& in, float dt) {
        const MatchP p = matchP(cur().level, ez());
        const float left = p.T - liveT, err = errDeg * DEG;
        for (float w : {.9f, .6f, .3f}) if (left <= w && left + dt > w) events |= EV_COUNT; // three ticks, then it is here
        const bool on = err < p.tol;
        if (on && !on_) events |= EV_LOCK;
        on_ = on;
        if (left < .1f) bestErr_ = std::min(bestErr_, err); // the last moment counts, not one exact tick
        if (left > 0) return false;
        metric_ = 1 - bestErr_ / PI;
        // On a miss, name the part that was further off: where the nose points, or the roll around it.
        const float nose = angleBetween(in.b.f, pose.f);
        char s[40];
        if (bestErr_ < p.tol) { std::snprintf(s, sizeof s, bestErr_ < 6 * DEG ? "PERFECT MATCH" : "MATCHED"); return finish(true, s, false); }
        std::snprintf(s, sizeof s, nose > .7f * err ? "NOSE OFF BY %.0f" : "ROLL OFF BY %.0f", (nose > .7f * err ? nose : err) / DEG);
        return finish(false, s, false);
    }

    bool tickBall(const Input& in, Output& out, float dt) {
        const float l = cur().level;
        const V3 before = prevBall_;
        const float dist = dist_ = len(in.ball - in.pos);
        prevBall_ = in.ball;
        // A speed change gravity cannot explain, with the car next to the ball, is a touch.
        const V3 dv = in.ballVel - expectVel_ + V3{0, 0, GRAVITY * dt};
        const bool wall = in.ball.y > GOAL_LINE - 40 && expectVel_.y > 0 && dv.y < -60.f && -dv.y > 1.5f * std::hypot(dv.x, dv.z); // off the backboard, not the car
        const bool contact = !wall && dist < 260.f && len(dv) > 35.f;
        expectVel_ = in.ballVel;
        out.setBall = false;
        if (contact) {
            if (contactGap_ > .1f) { events |= EV_TOUCH; if (!touches++) hitSpeed_ = len(in.ballVel); }
            contactGap_ = 0;
        } else contactGap_ += dt;
        if (touches) sinceTouch_ += dt;
        if (touches && sinceTouch_ < .1f) hitSpeed_ = std::max(hitSpeed_, len(in.ballVel)); // the hit builds up over a few ticks
        // Let go just before the car arrives: placing the ball every tick would swallow the first part of the hit.
        auto hang = [&] { if (dist < 190.f) return; ball_ = ball_ + drift_ * dt; out.setBall = true; out.ball = ball_; out.ballVel = expectVel_ = drift_; };

        if (from != AIR) {
            const bool surface = in.grounded || (in.wheels >= 3 && nearShell(in.pos));
            if (drill != RESET && contact && touches == 1 && airT_ < .05f && sinceTouch_ < .05f) return finish(false, "JUMP FOR IT", true);
            airT_ = surface ? 0.f : airT_ + dt;
            airborne = drill == RESET ? airT_ > .1f : airborne ? touches || !surface : airT_ > .1f; // jumped too early: landing before the first touch is fine
        }
        climbed_ |= from == AIR || (airborne && in.pos.z > 300);
        if (in.grounded && !gotReset && (drill == RESET ? climbed_ : !controlled && (from == AIR || touches))) return finish(false, "HIT THE FLOOR", true);
        if (drill == TOUCH) {
            const TouchP p = touchP(l, ez());
            if (!touches) {
                if (liveT >= p.limit) return finish(false, "NO TOUCH", true);
                hang();
                return false;
            }
            const float a = dot(before - next.pos, next.n), b = dot(in.ball - next.pos, next.n);
            if (a < 0 && b >= 0) {
                const float miss = len(before + (in.ball - before) * (a / (a - b)) - next.pos);
                metric_ = std::clamp(1 - .5f * miss / p.radius, 0.f, 1.f);
                if (miss >= p.radius) return finish(false, "WIDE", true);
                char s[32]; std::snprintf(s, sizeof s, "THROUGH  %.0f KPH", hitSpeed_ * .036f);
                return finish(true, s, true);
            }
            metric_ = 0;
            if (sinceTouch_ > .25f && dot(in.ballVel, next.n) < 50.f) return finish(false, "WRONG WAY", true);
            if (sinceTouch_ > 2.2f) return finish(false, "TOO SOFT", true);
            return false;
        }
        if (drill == RESET) {
            const ResetP p = resetP(l, ez());
            ballUp_ |= from != GROUND || in.ball.z > 300.f;
            const bool low = in.ball.z < 105.f && ballUp_;
            if (gotReset) return tickResetFinish(in, low, dt, wall);
            if (goalBound(in)) return finish(false, touches ? "NO RESET" : "NO TOUCH", true); // in without the reset
            if (!controlled) { // first the settle touch: a reset straight off the pass does not count
                metric_ = 0;
                if (!touches) return (low && liveT > .5f) || liveT >= passT_ + 1.5f ? finish(false, "NO TOUCH", true) : false;
                if (low) return finish(false, "BALL DROPPED", true);
                const bool close = dist < p.keep;
                const float h0 = holdT;
                if (close) holdT += dt;
                outT = close ? 0.f : outT + dt;
                if (int(holdT / p.hold * 4) > int(h0 / p.hold * 4)) events |= EV_HOLD;
                if (holdT >= p.hold) { controlled = true; controlTouches = touches; wheelsOff_ = lostFlip_ = false; outT = 0; events |= EV_LOCK; }
                return outT > .6f ? finish(false, "BOUNCED AWAY", true) : false;
            }
            sinceControl_ += dt;
            lostFlip_ |= !in.flip && in.wheels < 3;
            wheelsOff_ |= in.wheels < 3; // still riding on the settle touch is not a new reset
            const float a = dist < 450 ? std::max(0.f, dot(in.b.u * -1.f, norm(in.ball - in.pos))) : 0.f;
            align = a; metric_ = std::max(metric_, a);
            const bool surface = nearShell(in.pos); // wheels on the arena, not the ball
            if (surface && in.wheels >= 3) wheelsOff_ = lostFlip_ = false; // that flip came from the wall
            // Four wheels can touch for less than a tick, so getting the flip back near the ball counts as well.
            if ((in.wheels >= 3 || (lostFlip_ && in.flip)) && dist < 230.f && wheelsOff_ && !surface && !in.grounded) {
                gotReset = true; resetVz_ = in.ballVel.z; controlTouches = touches; contactGap_ = 0; events |= EV_LOCK;
                finishT_ = std::clamp(len(V3{in.ball.x, GOAL_Y - in.ball.y, 0}) / 900.f + 2.f, 3.f, 7.f);
                return false;
            }
            if (!ballUp_ && sinceControl_ > 4.f) return finish(false, "TAKE IT UP THE WALL", true);
            outT = dist > (from == AIR ? 750.f : 1800.f) ? outT + dt : 0.f;
            if (outT > .6f) return finish(false, "BOUNCED AWAY", true);
            return low || sinceControl_ >= timeLimit() ? finish(false, "NO RESET", true) : false;
        }
        if (drill == RECOVER) {
            const float limit = recoverP(l, ez()).limit;
            metric_ = std::max(0.f, 1 - liveT / limit);
            if (touches) return finish(true, "RECOVERED", true);
            if (liveT >= limit) return finish(false, "TOO SLOW", true);
            hang();
            return false;
        }
        if (drill == SCORE) return tickScore(in, before, dist, dt, wall);
        onLine = !touches || goalward(in.ball, in.ballVel, l);
        const bool falling = in.ball.z < 105.f && (drill == CARRY || touches || liveT > .5f);
        if (drill == CATCH) {
            const CatchP p = catchP(l, ez());
            metric_ = holdT / p.hold;
            if (!touches) {
                if (falling || liveT >= p.T + 1.5f) return finish(false, "NO TOUCH", true);
                return false;
            }
            if (falling) return finish(false, "BALL DROPPED", true);
            const bool close = dist < p.keep;
            const float h0 = holdT;
            if (close && onLine) holdT += dt;
            outT = close ? 0.f : outT + dt;
            if (int(holdT / p.hold * 4) > int(h0 / p.hold * 4)) events |= EV_HOLD;
            if (holdT >= p.hold) { metric_ = 1; return finish(true, "CAUGHT", true); }
            if (sinceTouch_ > p.hold + 2.f) return finish(false, "NOT TOWARD GOAL", true);
            return outT > .6f ? finish(false, "BOUNCED AWAY", true) : false;
        }
        const CarryP p = carryP(l, ez(), limited);
        metric_ = std::min(1.f, liveT / p.duration);
        outT = dist > p.keep ? outT + dt : 0.f;
        if (outT > 0 && int(outT / .2f) != int((outT - dt) / .2f)) events |= EV_DANGER;
        if (falling) return finish(false, "BALL DROPPED", true);
        if (outT > .4f) return finish(false, "LOST THE BALL", true);
        if (liveT >= p.duration && touches >= p.touches && onLine) return finish(true, "CARRIED", true);
        if (liveT >= p.duration + 1.5f) return finish(false, touches < p.touches ? "MORE TOUCHES NEEDED" : "NOT TOWARD GOAL", true);
        return false;
    }

    // At the goal line and on its way in. Uses where the ball will be when it reaches the wall.
    static bool goalBound(const Input& in) {
        if (in.ball.y < GOAL_LINE) return false;
        const float wallY = GOAL_Y - BALL_R, T = std::clamp((wallY - in.ball.y) / std::max(100.f, in.ballVel.y), 0.f, .4f);
        return std::fabs(in.ball.x + in.ballVel.x * T) < GOAL_X - BALL_R && in.ball.z + in.ballVel.z * T - .5f * GRAVITY * T * T < GOAL_Z - BALL_R && (in.ballVel.y > 0 || in.ball.y > wallY - 5);
    }

    // The reset already passes the attempt; this is the chance to score with it.
    bool tickResetFinish(const Input& in, bool low, float dt, bool wall) {
        sinceReset_ += dt;
        if (sinceReset_ < .06f) resetVz_ = in.ballVel.z + GRAVITY * sinceReset_; // after the wheels have pushed it
        else if (!popped && sinceReset_ < 1.f && dist_ < 320.f && in.ballVel.z + GRAVITY * sinceReset_ - resetVz_ > 300.f) { popped = true; events |= EV_LOCK; }
        shot = touches > controlTouches;
        if (goalBound(in)) {
            char s[32]; std::snprintf(s, sizeof s, "RESET GOAL  %.0f KPH", len(in.ballVel) * .036f);
            finish(true, s, true);
            events |= EV_MILESTONE;
            return true;
        }
        if (wall) { board = true; boardTouches = touches; } // a double tap still counts
        const bool dead = low && in.ballVel.y < 300.f; // on the floor and not rolling in
        return dead || sinceReset_ >= timeLimit() ? finish(true, popped ? "POP RESET" : "FLIP RESET", true) : false;
    }

    bool tickScore(const Input& in, V3 before, float dist, float dt, bool wall) {
        const ScoreP p = scoreP(cur().level, ez());
        const bool low = in.ball.z < 105.f;
        shot = controlled && touches > controlTouches; // a new touch, not the end of the one that brought it under control
        if (in.ball.y >= GOAL_LINE) {
            if (!controlled && before.y < GOAL_LINE) return finish(false, touches ? "CONTROL IT FIRST" : "NO TOUCH", true);
            if (controlled && goalBound(in)) {
                if (!shot && touches < 2) return finish(false, "NO FINISHING TOUCH", true);
                char s[32]; std::snprintf(s, sizeof s, board && !doubleOn() ? "DOUBLE TAP  %.0f KPH" : "GOAL  %.0f KPH", len(in.ballVel) * .036f);
                return finish(true, s, true);
            }
        }
        if (controlled && wall) { board = true; boardTouches = touches; } // missed or set up on purpose: either way it can still be put in
        if (doubleOn() && low) return finish(false, "MISSED THE GOAL", true);
        if (!controlled) {
            metric_ = holdT / p.hold;
            onLine = !touches || goalward(in.ball, in.ballVel, cur().level);
            if (!touches) return (low && liveT > .5f) || liveT >= p.T + 1.5f ? finish(false, "NO TOUCH", true) : false;
            if (low) return finish(false, "BALL DROPPED", true);
            const bool close = dist < p.keep;
            const float h0 = holdT;
            if (close && onLine) holdT += dt;
            outT = close ? 0.f : outT + dt;
            if (int(holdT / p.hold * 4) > int(h0 / p.hold * 4)) events |= EV_HOLD;
            if (sinceTouch_ > p.hold + 2.f && holdT < p.hold) return finish(false, "NOT TOWARD GOAL", true);
            if (holdT >= p.hold) { controlled = true; controlTouches = touches; metric_ = 1; events |= EV_LOCK; }
            return outT > .6f ? finish(false, "BOUNCED AWAY", true) : false;
        }
        sinceControl_ += dt;
        return sinceControl_ >= timeLimit() ? finish(false, board ? "MISSED THE GOAL" : shot ? "TOO SOFT" : "NO FINISHING TOUCH", true) : false;
    }

    bool tickHover(const Input& in, float dt) {
        HoverP p = holdP();
        outT = len(in.pos - center) > p.radius ? outT + dt : std::max(0.f, outT - dt);
        if (outT > 0 && int(outT / .2f) != int((outT - dt) / .2f)) events |= EV_DANGER;
        if (outT > 1.f || in.grounded) return finish(false, "DRIFTED OUT", true);
        if (liveT >= p.duration) {
            bool ok = rollShare() >= ROLL_NEEDED;
            return finish(ok, ok ? "HELD" : "ROLL RULE BROKEN", true);
        }
        return false;
    }

    bool tickGates(const Input& in) {
        GateP p = gateP(cur().level, ez());
        float a = dot(prevPos_ - gate.pos, gate.n), b = dot(in.pos - gate.pos, gate.n);
        if ((a < 0) != (b < 0) && std::fabs(a - b) > 1e-4f) {
            V3 hit = prevPos_ + (in.pos - prevPos_) * (a / (a - b));
            if (len(hit - gate.pos) < p.radius) {
                bool ok = rollShare() >= ROLL_NEEDED;
                finish(ok, ok ? "THROUGH" : "ROLL RULE BROKEN", false);
                if (phase == LIVE && drill == GATES) { gate = next; next = makeGate(gate.pos, gate.n); } // otherwise the coach already set up a new task
                return true;
            }
        }
        if (in.grounded || in.pos.z < 40) return finish(false, "HIT THE FLOOR", true);
        if (liveT >= p.limit) return finish(false, "TOO SLOW", true);
        return false;
    }
};

} // namespace acl
