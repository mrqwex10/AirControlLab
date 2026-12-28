// Flies every drill with a simulated Rocket League car to check directions, scoring and that each level is beatable.
#include "../src/core.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include <map>
#include <sstream>
using namespace acl;

// Aerial torque/drag constants as measured by the RLBot community. Angular velocity is in world space.
struct Car {
    V3 pos{0, 0, 1000}, vel, w; Basis b = basisFrom(0, PI / 2, 0);
    void step(float p, float y, float r, bool boost, float dt) {
        V3 l{dot(w, b.f), dot(w, b.r), dot(w, b.u)};
        V3 t{-36.08f * r - 4.47f * l.x, -12.146f * p - 2.798f * l.y * (1 - std::fabs(p)), 8.92f * y - 1.886f * l.z * (1 - std::fabs(y))};
        w = w + (b.f * t.x + b.r * t.y + b.u * t.z) * dt;
        if (len(w) > 5.5f) w = norm(w) * 5.5f;
        auto rot = [&](V3 v) { float a = len(w) * dt; if (a < 1e-7f) return v; V3 k = norm(w);
            return v * std::cos(a) + cross(k, v) * std::sin(a) + k * (dot(k, v) * (1 - std::cos(a))); };
        b.f = norm(rot(b.f)); b.r = rot(b.r); b.r = norm(b.r - b.f * dot(b.r, b.f)); b.u = cross(b.f, b.r);
        vel = vel + V3{0, 0, -GRAVITY * dt};
        if (boost && pos.z > 20) vel = vel + b.f * (1058.f * dt);
        if (len(vel) > 2300) vel = norm(vel) * 2300;
        pos = pos + vel * dt;
        if (pos.z < 17) { pos.z = 17; vel = vel * .98f; vel.z = 0; } // no driving here: a landed car just stops
    }
};
inline void walls(V3& p, V3& v) { // end wall above and beside the goal, side walls, ceiling
    if (p.y > GOAL_Y - BALL_R && v.y > 0 && !(std::fabs(p.x) < GOAL_X - BALL_R && p.z < GOAL_Z - BALL_R)) { p.y = GOAL_Y - BALL_R; v.y *= -.6f; }
    if (std::fabs(p.x) > 4096 - BALL_R && p.x * v.x > 0) v.x *= -.6f;
    if (p.z > 2044 - BALL_R && v.z > 0) v.z *= -.6f;
    const float cx = 4096 - 256, dx = std::fabs(p.x) - cx, dz = 256 - p.z; // the curve at the foot of a side wall: the ball rolls up it
    if (dx > 0 && dz > 0 && std::hypot(dx, dz) > 256 - BALL_R) { const float s = p.x > 0 ? 1.f : -1.f; const V3 n = norm(V3{dx * s, 0, -dz}); p.x = s * cx + n.x * (256 - BALL_R); p.z = 256 + n.z * (256 - BALL_R); const float out = dot(v, n); if (out > 0) v = v - n * out; }
}
// Driving and jumping, for takeoffs: on a flat floor or side wall. A rough model: speeds, jump and double jump match the game's published numbers.
struct Driver {
    bool on = false, jumped = false, doubled = false; float jt = 0;
    void place(Car& c) { on = c.pos.z < 20 || std::fabs(c.pos.x) > WALL_X - 25; jumped = doubled = false; jt = 0; }
    void step(Car& c, float steer, bool boost, bool jump, float p, float y, float r, float dt) {
        if (on) {
            const V3 n = c.b.u; const float v = dot(c.vel, c.b.f), k = v < 500 ? .0055f : v < 1500 ? .0024f : .0012f, a = steer * k * v * dt;
            c.b.f = norm(c.b.f + c.b.r * a); c.b.r = cross(n, c.b.f);
            float acc = (v < 1400 ? 1600 * (1 - v / 1450) : 0) + (boost ? 991.f : 0.f) - GRAVITY * c.b.f.z;
            c.vel = c.b.f * std::min(2300.f, v + acc * dt); c.w = {}; c.pos = c.pos + c.vel * dt;
            if (jump) { on = false; jumped = true; jt = 0; c.vel = c.vel + n * 292; }
            return;
        }
        jt += dt;
        if (jumped && jump && jt < .2f) c.vel = c.vel + c.b.u * (1458 * dt);
        if (jumped && !doubled && jump && jt > .27f && jt < 1.25f) { doubled = true; c.vel = c.vel + c.b.u * 292; }
        c.step(p, y, r, boost, dt);
    }
};
// Ball with the community-measured hit model: a plain collision plus Psyonix's extra push away from the car.
struct Ball {
    V3 pos, vel; int cool = 0;
    void step(Car& c, float dt) {
        vel = vel * (1 - .0305f * dt) + V3{0, 0, -GRAVITY * dt}; pos = pos + vel * dt;
        if (pos.z < BALL_R) { pos.z = BALL_R; if (vel.z < 0) vel.z *= -.6f; }
        walls(pos, vel);
        V3 o = c.pos + c.b.f * 13.9f + c.b.u * 20.8f, d = pos - o;
        V3 q = o + c.b.f * std::clamp(dot(d, c.b.f), -59.f, 59.f) + c.b.r * std::clamp(dot(d, c.b.r), -42.f, 42.f) + c.b.u * std::clamp(dot(d, c.b.u), -18.f, 18.f);
        V3 n = pos - q; float gap = len(n); if (cool) cool--;
        if (gap >= BALL_R) return;
        n = norm(n); pos = q + n * BALL_R; V3 rel = vel - c.vel; float vn = dot(rel, n);
        if (vn < 0) { float j = -vn * (30.f * 180 / 210); vel = vel + n * (j / 30); c.vel = c.vel - n * (j / 180); }
        if (!cool) { V3 h = pos - c.pos; h.z *= .35f; h = norm(h); h = norm(h - c.b.f * (.35f * dot(h, c.b.f))); float r = std::min(4600.f, len(rel)); vel = vel + h * (r * (r < 500 ? .65f : .55f)); }
        cool = 3;
    }
};
void apply(const Output& o, Car& c, Ball& b) {
    if (o.teleport) { c = Car{}; c.pos = o.pos; c.b = basisFrom(o.pitch, o.yaw, o.roll); }
    if (o.pin) { c.pos = o.pos; c.vel = o.vel; }
    if (o.setBall) { b.pos = o.ball; b.vel = o.ballVel; }
}
enum Pilot { GOOD, WRONGWAY, IGNORES_ROLL, IDLE };
struct Res { std::map<std::string,int> notes; int n = 0, win = 0; float t = 0, acc = 0; int accN = 0; };

Res run(int d, int r, float level, Pilot who, int trials, unsigned seed, int rank = NOT_SET, float lag = 0, bool limited = false, float* spent = nullptr) { // lag: reaction time of a slower player
    std::vector<std::array<float, 2>> past;
    Trainer tr(seed); tr.rank = rank; tr.limited = limited; bool firing = false; tr.skill[d][r].level = level; tr.select(d, r);
    Car c; Ball ball; Res res; float p = 0, y = 0, ro = 0, on = 0, tot = 0; // on/tot: pilot's own roll share, so it can feather on big turns
    for (int i = 0; i < 120 * 60 * 90 && res.n < trials; i++) {
        Input in{c.pos, c.vel, c.b, p, y, ro, c.pos.z < 20, 1 / 120.f, ball.pos, ball.vel}; in.boosting = firing; Output o;
        if (tr.tick(in, o)) { res.n++; res.win += tr.last.success; if (!tr.last.success) res.notes[tr.last.note]++; res.t += tr.last.time; if (spent && tr.last.success) *spent += tr.last.boost;
            if (tr.last.stickAcc >= 0) { res.acc += tr.last.stickAcc; res.accN++; }
            tr.skill[d][r].level = level; }
        apply(o, c, ball);
        float s = who == WRONGWAY ? -1.f : who == IDLE ? 0.f : 1.f;
        p = tr.guidePitch * s; y = tr.guideYaw * s;
        if (lag > 0) { past.push_back({p, y}); const size_t k = size_t(lag * 120); p = past.size() > k ? past[past.size() - 1 - k][0] : 0; y = past.size() > k ? past[past.size() - 1 - k][1] : 0; }
        V3 want = tr.wantedAccel(in);
        ro = who == IDLE ? 0.f : d == MATCH ? tr.guideRoll * s : (who == IGNORES_ROLL ? 1.f : (float)tr.required());
        if (tr.liveT < .02f) on = tot = 0;
        if (who == GOOD && d == GATES && tr.errDeg > 30 && tot > .3f && on / tot > .78f) ro = 0;
        tot += 1 / 120.f; if (ro != 0) on += 1 / 120.f;
        bool boost = tr.phase == Trainer::LIVE && dot(want, c.b.f) > 529.f; firing = boost; boost &= !o.noBoost;
        c.step(p, y, ro, boost, 1 / 120.f); if (isBall(d)) ball.step(c, 1 / 120.f);
    }
    return res;
}
// Takeoff pilot: drive under the ball, jump when the climb would take `lead` seconds more than the ball needs, then follow the guide.
struct Settle { std::vector<float> air, gap, goal; }; // reset: the moment the pass is under control
Res takeoff(int d, int from, float level, float lead, int trials, unsigned seed, int* control = nullptr, Settle* st = nullptr) {
    Trainer tr(seed); tr.coach = false; tr.skill[d][from == GROUND ? LEFT : RIGHT].level = level; tr.fromWant = from; tr.select(d, ANY); if (st) tr.skill[d][ANY].level = level;
    auto again = [&] { while (st && (from == AIR ? !tr.pop : tr.from != from)) tr.skipTask(); }; again();
    Car c; Ball ball; Driver dr; Res res; float p = 0, y = 0; bool ctl = false;
    for (int i = 0; i < 120 * 60 * 60 && res.n < trials; i++) {
        const bool surf = dr.on; Input in{c.pos, c.vel, c.b, p, y, 0, surf && c.pos.z < 20, 1 / 120.f, ball.pos, ball.vel}; in.wheels = surf ? 4 : 0; in.active = true; Output o;
        if (tr.tick(in, o)) { res.n++; res.win += tr.last.success; if (!tr.last.success) res.notes[tr.last.note]++; res.t += tr.last.time; tr.cur().level = level; again(); if (control) *control += ctl || (d == CATCH && tr.last.success); }
        ctl = tr.controlled;
        if (st) ctl = tr.touches > 0;
        if (st && ctl) { st->air.push_back((ball.vel.z + std::sqrt(ball.vel.z * ball.vel.z + 2 * GRAVITY * std::max(0.f, ball.pos.z - 105))) / GRAVITY); st->gap.push_back(len(ball.pos - c.pos)); st->goal.push_back(GOAL_Y - ball.pos.y); res.n++; do tr.skipTask(); while (from == AIR ? !tr.pop : tr.from != from); ctl = false; continue; }
        apply(o, c, ball); if (o.teleport) dr.place(c);
        if (tr.phase != Trainer::LIVE) continue;
        const V3 to = tr.meetAt - V3{0, 0, from != GROUND ? -96.f : 150.f} - c.pos; const float left = std::max(.05f, tr.passT() - tr.liveT);
        const V3 flat = to - c.b.u * dot(to, c.b.u);
        const float steer = std::clamp(4 * dot(norm(flat), c.b.r), -1.f, 1.f), climb = std::max(0.f, dot(to, c.b.u));
        const bool wall = from != GROUND; // off the wall: one short tap, late
        const bool jump = wall ? (dr.on ? left < lead + climb / 980 : dr.jt < .19f) : dr.on ? left < lead + std::sqrt(2 * climb / 900) : dr.jt < .2f || (dr.jt > .27f && dr.jt < .3f);
        const bool push = dr.on ? len(flat) / left > dot(c.vel, c.b.f) : dot(tr.wantedAccel(in), c.b.f) > 529.f;
        p = st || tr.hasGuide() ? tr.guidePitch : 0; y = st || tr.hasGuide() ? tr.guideYaw : 0;
        dr.step(c, steer, push, jump, p, y, 0, 1 / 120.f); ball.step(c, 1 / 120.f);
    }
    return res;
}
int fails = 0;
void check(bool ok, const char* what) { printf("%s %s\n", ok ? "  ok  " : " FAIL ", what); fails += !ok; }

int main() {
    Basis b0 = basisFrom(0, 0, 0), br = basisFrom(0, 0, .5f), bp = basisFrom(.5f, 0, 0);
    check(b0.r.y > .99f && b0.u.z > .99f, "basis: level car");
    check(br.r.z < 0, "basis: positive roll drops the right side");
    check(bp.f.z > 0, "basis: positive pitch lifts the nose");
    Car c1; for (int i = 0; i < 30; i++) c1.step(1, 0, 0, false, 1 / 120.f); check(c1.b.f.z > 0, "sim: pitch + lifts nose");
    Car c2; for (int i = 0; i < 30; i++) c2.step(0, 1, 0, false, 1 / 120.f); check(c2.b.f.x < 0, "sim: yaw + turns right");
    Car c3; for (int i = 0; i < 10; i++) c3.step(0, 0, 1, false, 1 / 120.f); check(c3.b.r.z < 0, "sim: roll + rolls right");

    puts("\ngood pilot: win% (avg seconds)   level 1 / 4 / 7 / 10");
    // Every combination is independent, so run them side by side. Leaves two cores free.
    const float levels[] = {1, 4, 7, 10};
    Res res[DRILLS][ROLLS][4]; std::atomic<int> job{0}; std::vector<std::thread> pool;
    for (unsigned k = 0, n = std::max(3u, std::thread::hardware_concurrency()) - 2; k < n; k++) pool.emplace_back([&] {
        for (int j; (j = job++) < DRILLS * ROLLS * 4;) { int d = j / (ROLLS * 4), r = j / 4 % ROLLS; if (valid(d, r) && d != RESET) res[d][r][j % 4] = run(d, r, levels[j % 4], GOOD, 300, 7); } });
    for (auto& t : pool) t.join();
    for (int d = 0; d < DRILLS; d++) for (int r = 0; r < ROLLS; r++) {
        if (!valid(d, r) || d == RESET) continue;
        printf("%-6s %-8s", drillName(d), rollName(r));
        for (int i = 0; i < 4; i++) { const Res& x = res[d][r][i];
            printf("  %3d%% (%.1f)", x.n ? 100 * x.win / x.n : -1, x.t / std::max(1, x.n));
            if (x.n < 100 || (!isBall(d) && x.win < x.n * (i < 3 ? .85f : .75f))) { fails++; printf("!"); } }
        for (auto& n : res[d][r][2].notes) printf("  [%s x%d]", n.first.c_str(), n.second);
        puts("");
    }
    puts("");
    Res g = run(AIM, LEFT, 3, GOOD, 40, 3), w = run(AIM, LEFT, 3, WRONGWAY, 40, 3);
    printf("stick accuracy: good %.0f%%, reversed %.0f%%\n", 100 * g.acc / std::max(1, g.accN), 100 * w.acc / std::max(1, w.accN));
    check(g.acc / g.accN > .95f, "good stick scores high"); check(w.acc / std::max(1, w.accN) < .1f && w.win < 4, "reversed stick scores low and loses");
    for (int d : {AIM, HOVER, GATES, BURST}) check(run(d, LEFT, 2, IGNORES_ROLL, 20, 5).win == 0, "rolling right never passes a LEFT drill");
    for (int d = 0; d < DRILLS; d++) check(run(d, freeRoll(d) ? ANY : d == BURST ? LEFT : NOROLL, 4, IDLE, 20, 5).win <= 6, "doing nothing does not pass");
    for (int d = 0; d < DRILLS; d++) { // idle time is not scored, and play resumes on the first touch
        const int r = freeRoll(d) ? ANY : LEFT; Trainer tr(5); tr.skill[d][r].level = 4; tr.select(d, r); Car c; Ball ball; int scored = 0;
        for (int i = 0; i < 120 * 60; i++) {
            Input in{c.pos, c.vel, c.b, 0, 0, 0, c.pos.z < 20, 1 / 120.f, ball.pos, ball.vel}; Output o; scored += tr.tick(in, o);
            apply(o, c, ball); c.step(0, 0, 0, false, 1 / 120.f); if (isBall(d)) ball.step(c, 1 / 120.f);
        }
        bool held = tr.waiting && !scored && tr.skill[d][r].level == 4 && tr.skill[d][r].trials == 0;
        for (int i = 0; i < 180; i++) { Input in{c.pos, c.vel, c.b, 0, 0, -1, false, 1 / 120.f, ball.pos, ball.vel}; Output o; tr.tick(in, o); apply(o, c, ball); }
        check(held && !tr.waiting && tr.phase == Trainer::LIVE, "idle attempts are not scored; a touch resumes");
    }

    { // Combos, cues
        Trainer tr(5); tr.select(AIM, LEFT); Car c; int ok = 0, holds = 0, locks = 0, beats = 0; bool match = true;
        for (int i = 0; i < 120 * 40; i++) {
            Input in{c.pos, c.vel, c.b, tr.guidePitch, tr.guideYaw, -1, false, 1 / 120.f}; Output o;
            tr.tick(in, o); ok += !!(tr.events & EV_SUCCESS); holds += !!(tr.events & EV_HOLD); locks += !!(tr.events & EV_LOCK); beats += !!(tr.events & EV_BEAT);
            if (tr.events & EV_FAIL) match &= tr.combo == 0;
            c.pos = o.pos; c.vel = {}; c.step(tr.guidePitch, tr.guideYaw, -1, false, 1 / 120.f);
        }
        printf("40 s of aim: %d hits, best combo %d, %d lock cues, %d hold ticks, %d beats\n", ok, tr.bestCombo, locks, holds, beats);
        check(ok > 10 && tr.bestCombo > 5 && match, "combo counts hits and resets on a miss");
        check(locks >= ok && holds >= ok * 3 && beats > 5, "timing cues fire");
        Trainer h(5); h.select(HOVER, SWITCH); h.skill[HOVER][SWITCH].level = 4; h.start(); h.select(HOVER, SWITCH); int soon = 0, dir = 0;
        for (int i = 0; i < 120 * 8; i++) { Input in; in.pos = {0, 0, 1000}; in.b = basisFrom(1, 0, 0); Output o; if (h.tick(in, o)) break; soon += !!(h.events & EV_SWITCH_SOON); dir += !!(h.events & (EV_LEFT | EV_RIGHT)); }
        printf("hover switch: %d warnings, %d direction cues\n", soon, dir); check(soon == 4 && dir == 3, "two warnings before each switch");
    }

    { // Match
        const Basis a = basisFrom(.4f, 1.1f, -2.f), b = basisFrom(-.7f, -2.f, .8f); const V3 t = turnBetween(a, b); const Basis c = turned(a, norm(t), len(t));
        check(len(c.f - b.f) + len(c.r - b.r) + len(c.u - b.u) < .01f, "match: the measured turn takes one orientation onto the other");
        check(run(MATCH, ANY, 2, WRONGWAY, 60, 5).win < 6, "match: turning the wrong way fails");
        bool angles = true, simple = true, seen = true, real = true; float reach = 0;
        for (int l = 1; l <= 10; l++) { Trainer v(4); v.skill[MATCH][ANY].level = float(l); v.select(MATCH, ANY); const MatchP p = matchP(float(l)); const Basis s0 = basisFrom(0, PI / 2, 0);
            for (int i = 0; i < 500; i++) { v.skipTask(); const V3 e = turnBetween(s0, v.pose); const float k = std::max({std::fabs(dot(e, s0.f)), std::fabs(dot(e, s0.r)), std::fabs(dot(e, s0.u))}) / len(e);
                angles &= len(e) > p.minAng - .01f && len(e) < p.maxAng + .01f && p.minAng > p.tol * 1.4f; if (l < 3) simple &= k > .999f; real &= std::fabs(dot(cross(v.pose.f, v.pose.r), v.pose.u) - 1) < .01f;
                const V3 d = v.posePos() - V3{0, 0, 1000}; seen &= d.y > 300 && std::fabs(d.x) > 220 && d.z > 0; reach = std::max(reach, len(d)); } }
        check(angles, "match: every silhouette needs a real turn"); check(simple, "match: levels 1 and 2 need one single turn"); check(real, "match: the silhouette is never mirrored"); check(seen && reach < 900, "match: it starts on the ball side, clear of the car");
        Trainer v(4); v.skill[MATCH][ANY].level = 3; v.select(MATCH, ANY); Input in; int ticks = 0, locks = 0; std::string roll, nose; Output o; bool pinned = true; float end = 1e9f;
        for (int k = 0; k < 3; k++) for (int i = 0; i < 120 * 8; i++) { in.yaw = 1; in.b = k == 0 ? v.pose : k == 1 ? turned(v.pose, v.pose.f, 1.2f) : turned(v.pose, v.pose.u, 1.2f); // the exact pose, rolled wrong, pointed wrong
            const float away = len(v.posePos() - V3{0, 0, 1000}); const bool done = v.tick(in, o); if (k == 0) { ticks += !!(v.events & EV_COUNT) && v.phase == Trainer::LIVE; locks += !!(v.events & EV_LOCK); } pinned &= o.pin;
            if (done) { if (k == 0) { end = away; check(v.last.success && v.last.note == "PERFECT MATCH", "match: being lined up on arrival passes"); } (k == 1 ? roll : nose) = v.last.note; break; } }
        check(ticks == 3 && locks == 1 && pinned && end < 10, "match: three ticks before it arrives, one lined-up cue, car held in place"); check(roll.rfind("ROLL OFF BY 69", 0) == 0 && nose.rfind("NOSE OFF BY 69", 0) == 0, "match: a miss says whether the nose or the roll was off");
        Trainer w(4); w.skill[MATCH][ANY].level = 3; w.select(MATCH, ANY); in.b = basisFrom(0, PI / 2, 0); bool early = true; // lined up only halfway through does not count
        for (int i = 0; i < 120 * 8; i++) { in.b = w.liveT > 1 && w.liveT < 2 ? w.pose : turned(w.pose, w.pose.f, 1.f); if (w.tick(in, o)) { early = !w.last.success; break; } } check(early, "match: only the moment it arrives counts");
    }

    { // Ball drills with scripted cars, so every ending is reached on purpose.
        auto play = [](int d, float level, auto move) { // move(trainer, input, time) edits what the trainer sees next
            Trainer tr(9); tr.skill[d][ANY].level = level; tr.select(d, ANY); Input in; in.b = basisFrom(0, PI / 2, 0); in.yaw = 1; unsigned ev = 0;
            for (int i = 0; i < 120 * 14; i++) {
                Output o; if (tr.tick(in, o)) return std::make_pair(tr.last, ev | tr.events); ev |= tr.events;
                if (o.teleport || o.pin) { in.pos = o.pos; in.vel = o.vel; } if (o.setBall) { in.ball = o.ball; in.ballVel = o.ballVel; }
                in.ballVel.z -= GRAVITY / 120; in.ball = in.ball + in.ballVel * (1 / 120.f); walls(in.ball, in.ballVel); in.wheels = 0;
                if (tr.phase == Trainer::LIVE) move(tr, in, tr.liveT);
            }
            return std::make_pair(Trial{}, 0u); };
        auto is = [](const std::pair<Trial, unsigned>& r, bool ok, const char* note) { bool m = r.first.success == ok && r.first.note.rfind(note, 0) == 0; if (!m) printf("   got: %d '%s'\n", r.first.success, r.first.note.c_str()); return m; };
        auto hit = [](Input& in, V3 v) { in.pos = in.ball - norm(v) * 140; in.ballVel = v; };
        bool once; auto shoot = [&](float speed, float side, float sign) { once = false; return play(TOUCH, 3, [&](Trainer& t, Input& in, float x) { if (x > 1 && !once) { once = true; V3 r = norm(cross(t.next.n, {0, 0, 1})); hit(in, (norm(t.next.n + V3{0, 0, .12f}) * sign + r * side) * speed); } }); };
        auto r = shoot(1500, 0, 1); check(is(r, true, "THROUGH") && (r.second & EV_TOUCH) && r.first.metric > .7f, "touch: a clean hit goes through the ring");
        check(is(shoot(1500, 1, 1), false, "WIDE"), "touch: off target is wide"); check(is(shoot(1200, 0, -1), false, "WRONG WAY"), "touch: backwards is wrong way"); check(is(shoot(250, 0, 1), false, "TOO SOFT") || is(shoot(250, 0, 1), false, "WRONG WAY"), "touch: a weak hit fails");
        check(is(play(TOUCH, 3, [](Trainer&, Input&, float) {}), false, "NO TOUCH"), "touch: missing the ball fails");
        auto carry = [&](int taps, float leave) { int n = 0; return play(CARRY, 1, [&, n](Trainer&, Input& in, float x) mutable { in.pos = in.ball - V3{0, 130, 90}; if (n < taps && x > .4f * (n + 1)) { n++; in.ballVel = in.ballVel + V3{0, 60, 330}; } else if (n >= taps) in.ballVel.z = std::max(in.ballVel.z, 0.f); if (x > leave) in.pos = in.ball - V3{0, 900, 0}; }); };
        check(is(carry(3, 99), true, "CARRIED"), "carry: staying close with enough taps passes"); check(is(carry(3, 1.2f), false, "LOST THE BALL"), "carry: leaving the ball fails");
        check(!carry(0, 99).first.success, "carry: no taps never passes");
        auto grab = [&](bool keep) { bool done = false; return play(CATCH, 2, [&, done](Trainer& t, Input& in, float x) mutable { if (x > 1.6f && !done) { done = true; hit(in, {0, 500, 450}); } else if (done && keep) in.pos = in.ball - V3{0, 130, 90}; else if (done) in.pos = in.ball - V3{0, 2000 * (x - 1.6f) + 140, 0}; (void)t; }); };
        check(is(grab(true), true, "CAUGHT"), "catch: soft and close passes"); check(is(grab(false), false, "BOUNCED AWAY"), "catch: a ball that gets away fails");
        auto across = [&](int d) { bool done = false; return play(d, 3, [&, done](Trainer&, Input& in, float x) mutable { if (x > 1.6f && !done) { done = true; hit(in, {900, 0, 300}); } else if (done) { in.pos = in.ball - V3{0, 130, 90}; in.ballVel.z = 0; } }); };
        check(is(across(CATCH), false, "NOT TOWARD GOAL") && is(across(SCORE), false, "NOT TOWARD GOAL"), "catch, score: staying close while going sideways does not pass");
        check(is(play(CARRY, 1, [](Trainer&, Input& in, float x) { in.pos = in.ball - V3{0, 130, 90}; in.ballVel = {900, 0, std::fmod(x, .4f) < .01f ? 60.f : in.ballVel.z < 0 ? 0 : in.ballVel.z}; }), false, "NOT TOWARD GOAL"), "carry: dribbling sideways does not pass");
        auto goal = [&](float aim, bool control, bool finish) { int n = 0; return play(SCORE, 3, [&, n](Trainer& t, Input& in, float x) mutable {
            if (!n && x > 1.6f) { n = 1; hit(in, control ? V3{0, 400, 450} : V3{0, 2500, 100}); }
            else if (n == 1 && !control) in.pos = in.ball - V3{0, 1500, 0};
            else if (n == 1 && !t.controlled) in.pos = in.ball - V3{0, 130, 90};
            else if (n == 1 && finish) { n = 2; V3 to = V3{aim, GOAL_Y, 300} - in.ball; float T = len(to) / 2000; hit(in, to * (1 / T) + V3{0, 0, .5f * GRAVITY * T}); }
            else if (n == 1) in.pos = in.ball - V3{0, 600, 0}; }); };
        r = goal(0, true, true); check(is(r, true, "GOAL") && (r.second & EV_LOCK), "score: control, then a shot on target is a goal");
        check(is(goal(2200, true, true), false, "MISSED THE GOAL"), "score: a shot past the post misses"); check(is(goal(0, false, true), false, "BOUNCED AWAY") || is(goal(0, false, true), false, "CONTROL IT FIRST"), "score: booming the first touch fails");
        auto tap = [&](bool second, float gap) { int n = 0; return play(SCORE, 3, [&, n, second, gap](Trainer& t, Input& in, float x) mutable {
            if (!n && x > 1.6f) { n = 1; hit(in, V3{0, 400, 450}); }
            else if (n == 1 && !t.controlled) in.pos = in.ball - V3{0, 130, 90};
            else if (n == 1) { n = 2; V3 to = V3{0, GOAL_Y, 1300} - in.ball; float T = len(to) / 1500; hit(in, to * (1 / T) + V3{0, 0, .5f * GRAVITY * T}); }
            else if (n == 2 && !t.doubleOn()) in.pos = in.ball - V3{0, gap, 0};
            else if (n == 2 && second && in.ball.y < GOAL_Y - 400) { n = 3; V3 to = V3{0, GOAL_Y, 250} - in.ball; float T = len(to) / 1800; hit(in, to * (1 / T) + V3{0, 0, .5f * GRAVITY * T}); }
            else if (n == 2) in.pos = in.ball - V3{0, 700, 0}; }); };
        check(is(tap(true, 700), true, "DOUBLE TAP"), "score: off the backboard and in counts"); check(is(tap(false, 700), false, "MISSED THE GOAL"), "score: off the backboard without a second tap fails");
        check(is(tap(false, 220), false, "MISSED THE GOAL"), "score: the backboard is not mistaken for a touch");
        { Trainer v(4); v.select(SCORE, ANY); bool rep = false, in = true; int seen = 0, was = -1; for (int i = 0; i < 2000; i++) { v.skipTask(); Input q; Output o; v.tick(q, o); rep |= v.setup == was; was = v.setup; seen |= 1 << v.setup; in &= std::fabs(o.pos.x) < 3900 && std::fabs(o.pos.y) < 4900 && o.pos.z > 300 && std::fabs(o.ball.x) < 3950 && o.ball.y < 4900 && o.ball.y > -5000; }
          check(!rep && seen == 31 && in, "score: five setups, never the same twice in a row, all inside the arena"); }
        check(!goal(0, true, false).first.success, "score: control without a finish fails");
        check(is(play(RECOVER, 3, [&](Trainer&, Input& in, float x) { if (x > 1) hit(in, {0, 900, 100}); }), true, "RECOVERED"), "recover: touching the ball passes"); check(is(play(RECOVER, 3, [](Trainer&, Input& in, float x) { in.grounded = x > 1; }), false, "HIT THE FLOOR"), "recover: landing fails");
        // settle: take a soft first touch; first: wheels during that touch; second: wheels on the ball afterwards
        auto reset = [&](bool settle, int first, int second, int after = 0) { int n = 0; float t0 = 0; return play(RESET, 5, [&, n, t0, settle, first, second, after](Trainer& t, Input& in, float x) mutable {
            if (!n && x > 1.6f) { n = 1; t0 = x; hit(in, settle ? V3{0, 400, 450} : V3{0, 2500, 100}); in.wheels = first; }
            else if (n && !settle) in.pos = in.ball - V3{0, 1500, 0};
            else if (n && !t.controlled) { in.pos = in.ball - V3{0, 0, 130}; in.wheels = first; t0 = x; }
            else if (n == 1 && t.gotReset && after) { n = 2; V3 to = V3{after == 1 ? 0.f : 2500.f, GOAL_Y, 300} - in.ball; float T = len(to) / 2000; hit(in, to * (1 / T) + V3{0, 0, .5f * GRAVITY * T}); }
            else if (n == 2 || t.gotReset) in.pos = in.ball - V3{0, 600, 0};
            else if (n) { in.b = basisFrom(0, PI / 2, PI); in.pos = in.ball + V3{0, 0, -115}; in.wheels = x - t0 > .3f ? second : first; } }); };
        r = reset(true, 0, 4); check(is(r, true, "FLIP RESET") && r.first.metric > .95f && (r.second & EV_LOCK), "reset: settle, then four wheels on the ball passes, even without a goal");
        r = reset(true, 0, 4, 1); check(is(r, true, "RESET GOAL") && (r.second & EV_MILESTONE), "reset: a shot after the reset is a goal"); check(is(reset(true, 0, 4, 2), true, "FLIP RESET"), "reset: missing the goal keeps the reset");
        check(is(reset(true, 0, 0), false, "NO RESET"), "reset: settling without the wheels fails"); check(is(reset(true, 4, 4), false, "NO RESET"), "reset: a reset on the first touch does not count");
        check(is(reset(true, 4, 0), false, "NO RESET"), "reset: leaving the ball after a first-touch reset does not count"); check(!reset(false, 0, 0).first.success, "reset: booming the first touch fails"); check(is(play(RESET, 5, [](Trainer&, Input&, float) {}), false, "NO TOUCH"), "reset: missing the pass fails");
        Settle sts[8]; Res xs[8]; std::vector<std::thread> crew8; // the pilot goes for the ball; how long is it up for the reset after that?
        const int F[] = {WALL, AIR}; const float L[] = {1, 4, 7, 10};
        for (int j = 0; j < 8; j++) crew8.emplace_back([&, j] { const int f = F[j / 4]; const float l = L[j % 4];
            Settle& st = sts[j]; Res& x = xs[j];
            x = takeoff(RESET, f, l, .53f, 200, 7, nullptr, &st);
        });
        for (auto& th : crew8) th.join();
        for (int j = 0; j < 8; j++) { const int f = F[j / 4]; const float l = L[j % 4]; Settle& st = sts[j]; Res& x = xs[j];
            for (auto* v : {&st.air, &st.gap, &st.goal}) std::sort(v->begin(), v->end()); const size_t m = st.air.size(); auto at = [&](std::vector<float>& v, float q) { return m ? v[size_t(q * (m - 1))] : 0.f; };
            printf("reset %-4s level %2.0f: reached %3d%%, then the ball stays up %.1f s (worst tenth %.1f s), car %.0f away, goal %.0f away (nearest %.0f)", startName(f), l, int(100 * m / x.n), at(st.air, .5f), at(st.air, .1f), at(st.gap, .5f), at(st.goal, .5f), at(st.goal, 0));
            for (auto& n : x.notes) printf(" [%s x%d]", n.first.c_str(), n.second); puts("");
            check(m > size_t(x.n) * (l < 5 ? 70 : 25) / 100 && at(st.air, .1f) > 1.2f && at(st.goal, 0) > 2000, "reset: the ball can be reached, with time and room left for the reset and a shot"); }
        for (int f : {AIR, GROUND, WALL}) { Trainer v(4); v.fromWant = f; v.select(RESET, ANY); bool in = true, ahead = true; std::vector<float> peak, goal, when, wall;
            for (int i = 0; i < 2000; i++) { v.cur().level = float(1 + i % 10); v.skipTask(); Input q; Output o; v.tick(q, o); const V3 d = o.ball - o.pos, look = basisFrom(o.pitch, o.yaw, o.roll).f; V3 bp, bv;
                ahead &= dot(d, look) > 0; in &= v.pop == (f == AIR) && v.from == (f == AIR ? int(WALL) : f) && v.slot() == (f == AIR ? int(ANY) : f == WALL ? int(RIGHT) : int(LEFT)) && std::fabs(o.pos.x) < 4080 && std::fabs(o.pos.y) < 4900 && std::fabs(o.ball.x) < 4096 - BALL_R && std::fabs(o.ball.y) < 4900 && o.ball.z > 90 && len(d) > 230;
                q.active = true; for (int k = 0; k < 200 && v.phase == Trainer::READY; k++) v.tick(q, o); bp = o.ball; bv = o.ballVel; float top = 0, at = 0, ty = 0, tx = 0; // the untouched ball
                for (int k = 0; k < 360; k++) { bv.z -= GRAVITY / 120; bp = bp + bv * (1 / 120.f); if (bp.z < BALL_R) { bp.z = BALL_R; bv.z = 0; } walls(bp, bv); if (bp.z > top) { top = bp.z; at = k / 120.f; ty = bp.y; tx = std::fabs(bp.x); } else if (k > 60 && bp.z < 200) break; }
                peak.push_back(top); when.push_back(at); goal.push_back(GOAL_Y - ty); wall.push_back(4096 - tx); }
            for (auto* x : {&peak, &goal, &when, &wall}) std::sort(x->begin(), x->end());
            printf("reset start %-6s: ball peaks at %.0f-%.0f after %.1f-%.1f s, %.0f-%.0f from goal, %.0f-%.0f from the wall\n", startName(f), peak[20], peak[1979], when[20], when[1979], goal[20], goal[1979], wall[20], wall[1979]);
            check(in && ahead, "reset: every start is inside the arena with the ball ahead of the car"); check(peak[20] > 800 && peak[1979] < 1950 && goal[20] > 2300, "reset: the ball gets high enough, with room before the goal"); }
        // Scripted wall reset. kind 0: wheels, 1: only the flip coming back, 2: back on the wall for a new flip, 3: lands after the reset, 4: pops it, 5: many touches first, 6: lands and goes again
        auto off = [&](int from, int kind) { Trainer tr(9); tr.fromWant = from; tr.select(RESET, ANY); Input in; in.active = true; unsigned ev = 0; bool popped = false; Trial none; none.note = "nothing";
            for (int i = 0; i < 120 * 20; i++) { Output o; if (tr.tick(in, o)) return std::make_pair(tr.last, ev | tr.events); ev |= tr.events; popped |= tr.popped;
                if (o.teleport || o.pin) { in.pos = o.pos; in.vel = o.vel; in.b = basisFrom(o.pitch, o.yaw, o.roll); } if (o.setBall) { in.ball = o.ball; in.ballVel = o.ballVel; }
                in.ballVel.z -= GRAVITY / 120; in.ball = in.ball + in.ballVel * (1 / 120.f); if (in.ball.z < BALL_R) { in.ball.z = BALL_R; in.ballVel.z = 0; } walls(in.ball, in.ballVel);
                if (tr.phase != Trainer::LIVE) continue; const float x = tr.liveT; in.grounded = false;
                if (x < 1) { in.wheels = 4; in.flip = true; in.pos = {(in.ball.x > 0 ? 1 : -1) * 4079.f, in.ball.y - 200, std::max(300.f, in.ball.z)}; } // driving on the wall
                else if (x < 1.5f) { in.wheels = 0; in.flip = kind != 2; in.pos = {(in.ball.x > 0 ? 1 : -1) * 3700.f, in.ball.y - 300, in.ball.z}; }
                else if (x < 1.8f) { in.flip = false; in.wheels = 0; in.pos = in.ball - V3{0, 160, 100}; }
                else if (kind == 2) { in.wheels = x < 2 ? 4 : 0; in.flip = true; in.pos = x < 2 ? V3{(in.ball.x > 0 ? 1 : -1) * 4079.f, in.ball.y, in.ball.z} : in.ball - V3{0, 160, 100}; }
                else if (kind == 5 && x < 9) { in.wheels = 0; in.pos = in.ball - V3{0, 130, 90}; if (in.ballVel.z < -250) in.ballVel = in.ballVel + V3{0, 40, 600}; if (in.ball.y > 3500) in.ballVel.y = 0; }
                else if (kind == 6 && x < 2.6f) { in.pos = {in.ball.x, in.ball.y, 17}; in.wheels = 4; in.grounded = true; in.flip = true; in.ballVel.z = std::max(in.ballVel.z, 0.f); }
                else if (kind == 6 && x < 3.2f) { in.pos = in.ball - V3{0, 300, 200}; in.wheels = 0; in.flip = false; in.ballVel.z = std::max(in.ballVel.z, 0.f); }
                else if (!tr.gotReset) { in.pos = in.ball - V3{0, 0, 115}; in.wheels = kind == 1 ? 1 : 4; in.flip = true; }
                else if (kind == 3) { in.pos = {0, 0, 17}; in.wheels = 4; in.grounded = true; }
                else if (kind == 4 && !popped) { in.pos = in.ball - V3{0, 100, 80}; if (tr.clock() > .2f && tr.clock() < .21f) in.ballVel.z += 500; }
                else { in.wheels = 0; in.pos = in.ball - V3{0, 400, 0}; } }
            return std::make_pair(none, ev); };
        for (int f : {WALL, GROUND, AIR}) { if (f == AIR) { check(is(off(f, 5), true, "FLIP RESET"), "pop reset: extra touches before the reset are fine"); continue; }
            check(is(off(f, 0), true, "FLIP RESET"), "reset: off the wall it counts without a settle touch"); check(is(off(f, 1), true, "FLIP RESET"), "reset: getting the flip back counts even when the wheels were not seen"); check(!off(f, 2).first.success, "reset: a new flip from the wall is not a reset");
            check(is(off(f, 3), true, "FLIP RESET"), "reset: landing after the reset does not fail it"); check(is(off(f, 4), true, "POP RESET"), "reset: popping the ball is noticed");
            auto many = off(f, 5); check(is(many, true, "FLIP RESET") && many.first.time > 9, "reset: any number of touches before the reset is fine, with no clock"); check(is(off(f, 6), true, "FLIP RESET"), "reset: landing and going up again is fine while the ball is alive"); }
    }

    { // Limited boost
        puts("boost: pilot with endless boost, then on one tank   level 1 / 4 / 7 / 10");
        struct T { int d; float l; Res a, b; float used = 0; }; std::vector<T> js; for (int d : {TOUCH, CATCH, CARRY, SCORE, RECOVER}) for (float l : {1.f, 4.f, 7.f, 10.f}) js.push_back({d, l, {}, {}, 0});
        std::vector<std::thread> crew; std::atomic<int> k{0};
        for (unsigned i = 0, n = std::max(3u, std::thread::hardware_concurrency()) - 2; i < n; i++) crew.emplace_back([&] { for (int j; (j = k++) < int(js.size());) { js[j].a = run(js[j].d, ANY, js[j].l, GOOD, 150, 7, NOT_SET, 0, false, &js[j].used); js[j].b = run(js[j].d, ANY, js[j].l, GOOD, 150, 7, NOT_SET, 0, true); } });
        for (auto& t : crew) t.join(); bool fair = true;
        for (size_t j = 0; j < js.size(); j++) { auto& t = js[j]; const int a = 100 * t.a.win / std::max(1, t.a.n), b = 100 * t.b.win / std::max(1, t.b.n); if (j % 4 == 0) printf("%-8s", drillName(t.d)); printf("  %3d%% > %3d%% (uses %.0f of %.0f)", a, b, t.used / std::max(1, t.a.win), tankFor(t.d, AIR, t.l)); if (j % 4 == 3) puts(""); fair &= b >= a - 15; }
        check(fair, "boost: the tank is enough at every level");
        Trainer v(4); v.limited = true; v.select(TOUCH, ANY); Input in; in.boosting = true; Output o; float t = 0; while (v.phase == Trainer::READY) v.tick(in, o); check(v.used == 0, "boost: the countdown costs nothing"); while (!o.noBoost && t < 6) { v.tick(in, o); t += 1 / 120.f; } check(std::fabs(t - v.tank() / BOOST_USE) < .05f && v.boostLeft() == 0, "boost: the tank empties at the game's rate, then boost is off"); v.skipTask(); check(v.boostLeft() == v.tank(), "boost: every attempt starts with a new tank");
        Trainer w(4); w.limited = true; w.select(HOVER, NOROLL); check(!w.onTank(), "boost: car drills stay unlimited");
    }

    { // Takeoffs
        struct T { int d, from; float l; float lead; Res r; int c = 0; }; std::vector<T> js;
        for (int d : {CATCH, SCORE}) for (int f : {GROUND, WALL}) for (float l : {1.f, 4.f, 7.f, 10.f}) js.push_back({d, f, l, f == WALL ? .53f : .4f, {}, 0});
        for (int f : {GROUND, WALL}) js.push_back({CATCH, f, 3, -.35f, {}, 0}); // jumps far too late
        std::vector<std::thread> crew; std::atomic<int> k{0};
        for (unsigned i = 0, n = std::max(3u, std::thread::hardware_concurrency()) - 2; i < n; i++) crew.emplace_back([&] { for (int j; (j = k++) < int(js.size());) js[j].r = takeoff(js[j].d, js[j].from, js[j].l, js[j].lead, 200, 7, &js[j].c); });
        for (auto& th : crew) th.join();
        bool fair = true, timed = true;
        for (auto& j : js) { const int c = 100 * j.c / std::max(1, j.r.n); printf("%-6s %-6s level %2.0f%s: control %3d%%, passed %3d%% ", drillName(j.d), startName(j.from), j.l, j.lead < 0 ? " late jump" : "", c, 100 * j.r.win / std::max(1, j.r.n)); for (auto& n : j.r.notes) printf(" [%s x%d]", n.first.c_str(), n.second); puts("");
            if (j.lead < 0) timed &= c < 30; else if (j.l < 5) fair &= c >= 80; else fair &= c >= 10; }
        check(fair, "takeoffs: good timing reaches and controls the ball from the ground and the wall"); check(timed, "takeoffs: jumping too late does not");
        for (int f : {GROUND, WALL}) {
            Trainer v(4); v.coach = false; v.fromWant = f; v.select(SCORE, ANY); bool in = true, up = true; int n = 0;
            for (int i = 0; i < 3000; i++) { v.cur().level = float(1 + i % 10); v.skipTask(); Input q; Output o; v.tick(q, o); const Basis b = basisFrom(o.pitch, o.yaw, o.roll);
                in &= std::fabs(o.pos.x) < 4080 && std::fabs(o.pos.y) < 4900 && std::fabs(o.ball.x) < 4096 - BALL_R && std::fabs(o.ball.y) < 5000 && o.ball.z > 95; n += v.from == f;
                up &= f == GROUND ? b.u.z > .999f && o.pos.z == RIDE : b.u.x * o.pos.x < -4050 && b.f.z > .1f && b.f.y > .3f; if (len(o.pos - o.ball) < 230) in = false; }
            check(in && n == 3000, "takeoffs: every start is inside the arena and clear of the ball"); check(up, "takeoffs: the car starts on its wheels, facing play");
            Trainer hit1(4); hit1.coach = false; hit1.fromWant = f; hit1.select(CATCH, ANY); Input q; Output o; bool done = false; // drive into the ball without jumping
            for (int i = 0; i < 600 && !done; i++) { q.active = true; q.wheels = 4; if (o.pin) { q.pos = o.pos; q.ball = o.ball; } if (o.setBall) q.ballVel = o.ballVel; if (hit1.phase == Trainer::LIVE && hit1.liveT > .3f) { q.ball = q.pos + V3{0, 120, 0}; q.ballVel = {0, 1500, 0}; } done = hit1.tick(q, o); }
            check(done && hit1.last.note == "JUMP FOR IT" && hit1.last.from == f && hit1.skill[CATCH][ANY].trials == 0 && hit1.skill[CATCH][f == GROUND ? LEFT : RIGHT].trials == 1, "takeoffs: hitting it off the wheels fails, and only the takeoff level moves");
        }
        Trainer m(8); m.coach = false; m.fromWant = MIXED; int seen = 0; for (int i = 0; i < 60; i++) { m.select(CATCH, ANY); seen |= 1 << m.from; } m.select(TOUCH, ANY); check(seen == 7 && m.from == AIR, "takeoffs: mixed uses all three starts, other drills stay in the air");
        Trainer q(8); q.focus = 2; bool ok = true; for (int i = 0; i < 500; i++) { q.start(); ok &= q.from == AIR; } q.skill[CATCH][ANY].level = 3; q.skill[CATCH][LEFT].level = 3; q.skill[CATCH][RIGHT].level = q.skill[SCORE][LEFT].level = 3; seen = 0;
        for (int i = 0; i < 2000; i++) { q.start(); ok &= q.unlocked(q.drill, q.slot()) && q.rollMode == ANY; if (hasStarts(q.drill)) seen |= 1 << (q.drill == SCORE ? 3 + q.from : q.from); } check(ok && seen == 63, "takeoffs: the coach opens them step by step");
    }

    { // Ranks
        struct T { int d, r, rank; Res x; }; std::vector<T> js; const int D[][2] = {{AIM, NOROLL}, {AIM, RIGHT}, {HOVER, NOROLL}, {GATES, NOROLL}, {TOUCH, ANY}, {CATCH, ANY}, {CARRY, ANY}, {RECOVER, ANY}};
        for (auto& d : D) for (int k : {GC, CHAMP, DIAMOND}) js.push_back({d[0], d[1], k, {}});
        std::vector<std::thread> crew; std::atomic<int> k{0};
        for (unsigned i = 0, n = std::max(3u, std::thread::hardware_concurrency()) - 2; i < n; i++) crew.emplace_back([&] { for (int j; (j = k++) < int(js.size());) js[j].x = run(js[j].d, js[j].r, 1, GOOD, 150, 7, js[j].rank, .1f); });
        for (auto& th : crew) th.join();
        int sum[2] = {}; bool worse = false; puts("slow-reacting pilot at level 1, win%   GC / Champion / Diamond");
        for (size_t j = 0; j < js.size(); j += 3) { int wr[3]; for (int i = 0; i < 3; i++) wr[i] = 100 * js[j + i].x.win / std::max(1, js[j + i].x.n); printf("%-8s %-8s %3d %3d %3d\n", drillName(js[j].d), rollName(js[j].r), wr[0], wr[1], wr[2]); sum[0] += wr[0]; sum[1] += wr[2]; worse |= wr[2] < wr[0] - 8; }
        check(sum[1] > sum[0] && !worse, "ranks: lower ranks start easier, never harder");
        bool same = true, open = true, flows = true, basics = true;
        for (int rk = 0; rk < RANKS; rk++) {
            Trainer v(3); v.rank = rk; v.select(AIM, LEFT); v.coach = true; v.cur().level = 4; same &= v.ez() == 0; v.cur().level = 1;
            for (int f : {1, 2, 0}) for (int i = 0; i < 300; i++) { v.focus = f; v.start(); open &= v.unlocked(v.drill, v.slot()) && (v.rollMode == ANY) == freeRoll(v.drill); if (rk == DIAMOND) basics &= isBall(v.drill) ? v.drill != RESET : v.rollMode == NOROLL; }
            Trainer u(5); u.rank = rk; for (int i = 0; i < 4000; i++) { u.start(); u.cur().level = std::min(10.f, u.cur().level + .25f); } // a player who keeps winning reaches everything
            for (int d = 0; d < DRILLS; d++) for (int r = 0; r < ROLLS; r++) if (valid(d, r) || isTakeoff(d, r)) flows &= u.unlocked(d, r) && u.skill[d][r].level > 1;
        }
        check(same, "ranks: the help is gone by level 4"); check(open, "ranks: the coach always has something open to pick"); check(basics, "ranks: Diamond starts without air roll or flip resets"); check(flows, "ranks: every rank can reach every drill");
        Trainer a(6), gc(6); gc.setRank(GC); bool eq = true; for (int d = 0; d < DRILLS; d++) for (int r = 0; r < ROLLS; r++) eq &= a.unlocked(d, r) == gc.unlocked(d, r); check(eq, "ranks: GC is the same as before");
        gc.skill[SCORE][ANY] = {1.5f, 40, 20}; gc.setRank(SSL); bool kept = gc.skill[SCORE][ANY].level == 1.5f && gc.skill[AIM][LEFT].level == 3; gc.setRank(DIAMOND); check(kept && gc.skill[AIM][LEFT].level == 1 && gc.skill[SCORE][ANY].trials == 40, "ranks: SSL skips ahead only in drills never tried, progress is kept");
    }

    // Coach: a player who is strong on RIGHT and weak elsewhere should be sent to the weak side.
    int cnt[ROLLS] = {}; Trainer tr(11); tr.skill[AIM][RIGHT].level = 7;
    for (int i = 0; i < 4000; i++) { tr.start(); if (tr.drill == AIM) cnt[tr.rollMode]++; }
    printf("coach picks: left %d right %d switch %d none %d\n", cnt[0], cnt[1], cnt[2], cnt[3]);
    int ball = 0, mixed = 0, bad3 = 0; for (int f : {1, 2, 0}) for (int i = 0; i < 1000; i++) { tr.focus = f; tr.start(); bad3 += !tr.unlocked(tr.drill, tr.rollMode) || (f == 1 && isBall(tr.drill)) || (f == 2 && !isBall(tr.drill)); if (!f) { mixed++; ball += isBall(tr.drill); } }
    check(!bad3 && ball == mixed / 2, "coach focus: car only, ball only, or both in turn"); tr.focus = 0;
    check(cnt[LEFT] > cnt[RIGHT] * 5, "coach favours the weak side");
    tr.skill[BURST][RIGHT].level = 3; check(!tr.unlocked(HOVER, LEFT) && tr.unlocked(HOVER, RIGHT), "hover unlocks per side");

    { Trainer u(3); u.skill[AIM][LEFT].level = 3; check(!u.unlocked(HOVER, LEFT) && u.unlocked(BURST, LEFT) && !u.unlocked(BURST, SWITCH) && !valid(BURST, NOROLL), "burst comes before rolling hover");
      u.skill[BURST][LEFT].level = 3; check(u.unlocked(HOVER, LEFT), "burst level 3 opens hover"); u.skill[BURST][LEFT].level = 1; u.skill[HOVER][LEFT].level = 2; check(u.unlocked(HOVER, LEFT), "a hover that already works stays open"); }
    check(!startsWithFlip(SCORE, false) && !startsWithFlip(CATCH, false) && !startsWithFlip(CARRY, false) && !startsWithFlip(RECOVER, false) && startsWithFlip(TOUCH, false) && startsWithFlip(SCORE, true) && !startsWithFlip(RESET, true), "flip: gone after settling the ball, unless switched on; never free in Reset");
    std::stringstream ss; tr.skill[2][1] = {4.5f, 9, 6}; tr.save(ss); Trainer t2(1); check(t2.load(ss) && t2.skill[2][1].level == 4.5f && t2.skill[2][1].wins == 6, "progress saves and loads");
    std::stringstream oldf("acl2 7\n3.5 12 6\n1.25 24 7\n1 36 14\n4.5 18 12\n1 18 4\n1 0 0\n1 0 0\n4.25 18 11\n1 0 0\n1 0 0\n1 0 0\n3 6 5\n"); Trainer t3(1);
    check(t3.load(oldf) && t3.bestCombo == 7 && t3.skill[AIM][NOROLL].level == 4.5f && t3.skill[HOVER][LEFT].trials == 18 && t3.skill[GATES][NOROLL].wins == 5 && t3.skill[CARRY][ANY].level == 1, "progress from before the ball drills carries over");
    std::string v3 = "acl3 11\n"; for (int i = 0; i < 35; i++) v3 += i == 34 ? "4.5 78 52\n" : "1.25 42 22\n"; std::stringstream v3s(v3); Trainer t4(1);
    check(t4.load(v3s) && t4.bestCombo == 11 && t4.skill[RESET][ANY].wins == 52 && t4.skill[AIM][LEFT].trials == 42 && t4.skill[SCORE][ANY].trials == 0, "progress from 1.1 carries over");
    std::string v4 = "acl4 15\n"; for (int i = 0; i < 50; i++) v4 += i == 49 ? "6.5 9 8\n" : "2.25 42 22\n"; std::stringstream v4s(v4); Trainer t5(1);
    check(t5.load(v4s) && t5.bestCombo == 15 && t5.skill[BURST][ANY].wins == 8 && t5.skill[RESET][ANY].level == 2.25f && t5.skill[MATCH][ANY].trials == 0 && t5.skill[MATCH][ANY].level == 1, "progress from 1.7 carries over");
    std::stringstream bad("acl4 3\n1 2"); check(!t2.load(bad) && t2.skill[2][1].level == 4.5f, "damaged file is rejected, progress kept");
    printf("\n%s\n", fails ? "FAILED" : "ALL PASSED"); return fails;
}
