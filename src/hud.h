// Draws the overlay and the settings page with ImGui. No game calls, so it can also be rendered offscreen.
#pragma once
#include "core.h"
#include "imgui/imgui.h"
#include <cstdio>
#include <functional>

namespace acl {

struct Cam { V3 pos; V3 f{1, 0, 0}, r{0, 1, 0}, u{0, 0, 1}; float cx = 960, cy = 540, fx = 800, fy = 800, w = 1920, h = 1080; };
struct Opts { bool coach = true, grid = true, sound = true, beat = true, flip = false, boost = false; int start = 0, rank = 0; int focus = 0, drill = 0, roll = 0, guide = 0; float scale = 1, volume = .6f; };
struct Snapshot { Trainer tr{1}; Input in; Cam cam; bool running = false; float trail[24][2] = {}; };

inline ImU32 rgba(unsigned rgb, float a = 1) { return IM_COL32(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, int(255 * std::clamp(a, 0.f, 1.f))); }
constexpr unsigned C_LEFT = 0x38D0FF, C_RIGHT = 0xFF9838, C_NONE = 0xC9D4E5, C_GOOD = 0x43E6A0, C_BAD = 0xFF5468, C_INK = 0x0A0E15, C_TEXT = 0xF3F6FB, C_DIM = 0x93A1B5;
inline unsigned sideColor(int req) { return req < 0 ? C_LEFT : req > 0 ? C_RIGHT : C_NONE; }
inline std::string fmt(const char* f, double a = 0, double b = 0) { char s[96]; snprintf(s, sizeof s, f, a, b); return s; }
inline const char* DRILL_UI[] = {"Aim", "Hover", "Gates", "Touch", "Catch", "Carry", "Reset", "Score", "Recover", "Burst", "Match"};
inline const int CAR_UI[] = {AIM, BURST, HOVER, GATES, MATCH}, BALL_UI[] = {TOUCH, CATCH, CARRY, RESET, SCORE, RECOVER}; // display order
inline const char* ROLL_UI[] = {"Left", "Right", "Switch", "No roll"};
// One line telling the player what to do.
inline std::string goalText(const Trainer& t) {
    const int r = t.required();
    const std::string side = r < 0 ? "left" : "right";
    const std::string roll = r == 0 ? "No air roll. " : t.rollMode == SWITCH ? "Air roll " + side + " now, then switch when told. " : "Hold air roll " + side + " the whole time. ";
    if (t.grounded() && t.drill == RESET) return t.pop ? "Jump off the wall and touch it softly forward, then reset while it falls slowly and side flip." : t.from == WALL ? "Jump off the wall, get under the ball and put four wheels on it near its peak." : "Follow the ball up the side wall, take it off the wall and flip reset near its peak.";
    if (t.grounded()) return t.from == WALL ? "Drive up the wall, jump off and meet the ball in the air." : "Drive, jump and meet the ball in the air.";
    switch (t.drill) {
    case BURST: return std::string("Stay inside the circle. ") + (t.rollMode == LEFT ? "Roll left" : t.rollMode == RIGHT ? "Roll right" : "Roll") + " only when told, then let go and settle.";
    case SCORE: return t.controlled ? t.doubleOn() ? "Off the backboard: hit it in." : "Now hit it into the goal. A double tap off the backboard counts too." : "Touch it softly toward the goal, stay close, then score.";
    case RECOVER: return "You are falling the wrong way. Turn, boost and touch the ball.";
    case MATCH: return "Turn your car the same way as the silhouette before it reaches you. Roll any way you like.";
    case AIM: return roll + "Steer with the stick to put the white dot in the ring.";
    case HOVER: return roll + "Steer and boost to stay inside the circle.";
    case GATES: return roll + "Steer and boost through each ring.";
    case TOUCH: return "Hit the ball on the white spot to send it through the green ring.";
    case CATCH: return "Touch it softly toward the goal and stay close to it.";
    case CARRY: return "Air dribble toward the goal: stay under the ball and keep tapping it.";
    default: return t.gotReset ? t.pop && !t.popped ? "Side flip right away to pop it up, then score." : "You have your flip back. Put it in the goal." : t.controlled ? "Put all four wheels on the ball while it is slow." : "Pop reset: a small touch forward, then four wheels on the ball while it falls slowly.";
    }
}

inline std::string title(const Trainer& t) { if (t.drill == RESET) return t.pop ? "Pop Reset" : t.from == WALL ? "Wall Reset" : "Mid Boost Reset"; return std::string(t.from == GROUND ? "Ground " : t.from == WALL ? "Wall " : "") + DRILL_UI[t.drill]; }
inline const char* RANK_UI[] = {"Not set", "Diamond", "Champion", "GC", "SSL"};
inline const int RANK_ORDER[] = {DIAMOND, CHAMP, GC, SSL};
inline const int TAKEOFF_UI[] = {CATCH, SCORE, RESET};

class Hud {
    ImDrawList* d;
    const Snapshot& s;
    const Trainer& t;
    ImFont *small_, *big_;
    float S, ox = 1, oy = 1; // UI scale, and canvas-to-display ratio

public:
    Hud(ImDrawList* dl, const Snapshot& sn, ImFont* fs, ImFont* fb, float scale, ImVec2 display)
        : d(dl), s(sn), t(sn.tr), small_(fs), big_(fb), S(scale * display.y / 1080.f), ox(display.x / sn.cam.w), oy(display.y / sn.cam.h), W(display.x), H(display.y) {}

    void draw(const Opts& o) {
        const float level = t.cur().level;
        const int req = t.required();
        world(level, req);
        effects();
        header(level, req);
        panel(level, req);
        if (o.grid) grid();
        combo();
        stick(o, level, req);
    }

private:
    float W, H;
    bool skipCar_ = false;

    ImVec2 textSize(ImFont* f, float px, const std::string& x) { return f->CalcTextSizeA(px, FLT_MAX, 0, x.c_str()); }
    // align 0 left, .5 centre, 1 right
    void text(float x, float y, float px, unsigned col, const std::string& str, float a = 1, float align = 0) {
        px *= S;
        ImFont* f = px > 30 ? big_ : small_;
        x -= textSize(f, px, str).x * align;
        d->AddText(f, px, {x + 1.5f * S, y + 1.5f * S}, rgba(0, a * .55f), str.c_str());
        d->AddText(f, px, {x, y}, rgba(col, a), str.c_str());
    }
    void card(float x, float y, float w, float h, unsigned edge) {
        d->AddRectFilled({x, y}, {x + w, y + h}, rgba(C_INK, .80f), 10 * S);
        d->AddRect({x, y}, {x + w, y + h}, rgba(0xFFFFFF, .08f), 10 * S);
        d->AddRectFilled({x, y + 14 * S}, {x + 4 * S, y + h - 14 * S}, rgba(edge), 2 * S);
    }
    void bar(float x, float y, float w, float h, float k, unsigned col) {
        d->AddRectFilled({x, y}, {x + w, y + h}, rgba(0xFFFFFF, .13f), h / 2);
        k = std::clamp(k, 0.f, 1.f);
        if (k * w >= h) d->AddRectFilled({x, y}, {x + w * k, y + h}, rgba(col), h / 2);
    }

    bool project(V3 p, ImVec2& out) const {
        V3 v = p - s.cam.pos;
        float z = dot(v, s.cam.f);
        if (z < 15) return false;
        out = {(s.cam.cx + s.cam.fx * dot(v, s.cam.r) / z) * ox, (s.cam.cy - s.cam.fy * dot(v, s.cam.u) / z) * oy};
        return std::fabs(out.x) < W * 4 && std::fabs(out.y) < H * 4;
    }
    void line3(V3 a, V3 b, ImU32 c, float w) { ImVec2 p, q; if (project(a, p) && project(b, q)) d->AddLine(p, q, c, w * S); }
    // True when the car hides this point from the camera.
    bool behindCar(V3 p) const {
        const V3 o = s.cam.pos - (s.in.pos + s.in.b.f * 13 + s.in.b.u * 12), v = p - s.cam.pos;
        const V3 ax[] = {s.in.b.f, s.in.b.r, s.in.b.u};
        const float half[] = {66, 47, 26};
        float t0 = 0, t1 = 1;
        for (int i = 0; i < 3; i++) {
            const float a = dot(o, ax[i]), b = dot(v, ax[i]);
            if (std::fabs(b) < 1e-4f) { if (std::fabs(a) > half[i]) return false; continue; }
            const float n = (-half[i] - a) / b, f = (half[i] - a) / b;
            t0 = std::max(t0, std::min(n, f)); t1 = std::min(t1, std::max(n, f));
        }
        return t0 <= t1;
    }
    // Outline exactly as big as the ball looks, with a gap where the car is, so the nose stays visible on a settle.
    void ballOutline(unsigned col, float a, float w, float part = 1) {
        const V3 ball = s.in.ball, c = s.cam.pos - ball;
        const float dd = std::max(dot(c, c), BALL_R * BALL_R * 1.5f);
        skipCar_ = true;
        ring(ball, norm(c), BALL_R * std::sqrt(dd / (dd - BALL_R * BALL_R)) + 1, col, a, w, part, false);
        skipCar_ = false;
    }
    // Glowing ring, optionally only part of the way round.
    void ring(V3 pos, V3 n, float R, unsigned col, float a, float w, float part = 1, bool glow = true) {
        V3 x = norm(cross(n, std::fabs(n.z) > .9f ? V3{1, 0, 0} : V3{0, 0, 1})), y = cross(x, n) * -1.f;
        const int N = 64;
        for (int pass = glow ? 0 : 2; pass < 3; pass++) {
            float ww = pass == 0 ? w * 4 : pass == 1 ? w * 2.2f : w, aa = pass == 0 ? a * .10f : pass == 1 ? a * .22f : a;
            ImVec2 pts[N + 1]; int c = 0;
            auto flush = [&] { if (c > 1) d->AddPolyline(pts, c, rgba(col, aa), false, ww * S); c = 0; };
            for (int i = 0; i <= int(N * part); i++) {
                float k = i * 2 * PI / N;
                const V3 p = pos + x * (std::cos(k) * R) + y * (std::sin(k) * R);
                if (!(skipCar_ && behindCar(p)) && project(p, pts[c])) c++; else flush();
            }
            flush();
        }
    }

    void world(float level, int req) {
        const V3 car = s.in.pos;
        if (t.drill == AIM) {
            const float D = AIM_DIST, R = D * std::tan(aimP(level, t.ez()).tol);
            const bool on = t.errDeg * DEG < aimP(level, t.ez()).tol && t.rollOk;
            V3 c = car + t.aimDir * D, nose = car + s.in.b.f * D;
            ring(c, t.aimDir, R, on ? C_GOOD : sideColor(req), 1, 4);
            if (t.holdT > 0) ring(c, t.aimDir, R * 1.16f, C_GOOD, 1, 6, t.holdT / aimP(level, t.ez()).hold, false);
            line3(car + s.in.b.f * 90, nose, rgba(0xFFFFFF, .75f), 2.5f);
            ImVec2 p, q;
            if (project(nose, p)) {
                d->AddCircleFilled(p, 6 * S, rgba(0xFFFFFF), 20);
                d->AddCircle(p, 11 * S, rgba(on ? C_GOOD : 0xFFFFFF, .7f), 24, 2 * S);
                if (!on && project(c, q)) for (int i = 1; i < 8; i++) { // dotted lead from nose to target
                    float k = i / 8.f;
                    d->AddCircleFilled({p.x + (q.x - p.x) * k, p.y + (q.y - p.y) * k}, 2 * S, rgba(0xFFFFFF, .45f), 8);
                }
            }
        } else if (t.drill == MATCH) {
            const MatchP p = matchP(level, t.ez());
            const float err = t.errDeg * DEG, k = std::clamp(t.liveT / p.T, 0.f, 1.f);
            const V3 at = t.posePos();
            line3(at, car, rgba(0xFFFFFF, .3f * (1 - k)), 2);
            silhouette(at, t.pose, err < p.tol ? C_GOOD : err < p.tol * 2.2f ? C_RIGHT : C_TEXT, lerp(.8f, .1f, k * k)); // clears as it arrives, so your car stays visible
        } else if (isHold(t.drill)) {
            const float R = t.holdP().radius;
            unsigned col = t.outT > 0 ? C_BAD : sideColor(req);
            ring(t.center, norm(t.center - s.cam.pos), R, col, .9f, 3);
            ring(t.center, {0, 0, 1}, R, col, .45f, 2, 1, false);
            ring(t.center, {0, 1, 0}, R, col, .25f, 1.5f, 1, false);
            ring(t.center, norm(t.center - s.cam.pos), 26, 0xFFFFFF, .8f, 2, 1, false);
            line3(car, t.center, rgba(0xFFFFFF, .25f), 1.5f);
        } else if (isBall(t.drill)) {
            const V3 ball = s.in.ball, toCam = norm(s.cam.pos - ball);
            if (t.drill == TOUCH) {
                const float R = touchP(level, t.ez()).radius;
                ring(t.next.pos, t.next.n, R, C_GOOD, 1, 5);
                ring(t.next.pos, t.next.n, R * .5f, C_GOOD, .25f, 1.5f, 1, false);
                if (!t.touches) {
                    const V3 spot = ball - t.gate.n * (BALL_R + 4);
                    line3(ball, t.next.pos, rgba(C_GOOD, .35f), 2);
                    ring(spot, t.gate.n, 34, 0xFFFFFF, 1, 4);
                    ring(spot, t.gate.n, 12, 0xFFFFFF, 1, 4, 1, false);
                }
            } else if (t.drill == RESET && t.controlled && !t.gotReset) {
                goal(C_NONE, .45f, 2.5f);
                const V3 car = s.in.pos, side = norm(car - ball), belly = s.in.b.u * -1.f;
                const unsigned col = t.align > .92f ? C_GOOD : t.align > .6f ? C_RIGHT : 0xFFFFFF;
                ring(ball + side * (BALL_R + 4), side, 48, col, 1, 4);
                if (t.from == WALL && !t.touches && level < 4) { ring(t.meetAt, norm(s.cam.pos - t.meetAt), 150, C_GOOD, .8f, 3); ring(t.meetAt, norm(s.cam.pos - t.meetAt), 30, 0xFFFFFF, .8f, 2, 1, false); }
                if (!t.grounded()) line3(car + belly * 25, car + belly * std::clamp(len(car - ball) - BALL_R, 60.f, 400.f), rgba(col, .85f), 3.5f);
                if (t.align > .05f) ring(ball, toCam, 118, col, .9f, 5, t.align, false);
            } else if (t.drill == RECOVER) {
                ring(ball, toCam, 125, C_GOOD, 1, 5);
                line3(s.in.pos, ball, rgba(C_GOOD, .35f), 2);
            } else if ((t.drill == SCORE && t.controlled) || t.gotReset) {
                goal(C_GOOD, 1, 5);
                if (!t.shot || t.doubleOn()) { ballOutline(C_GOOD, .9f, 3); line3(ball, {0, GOAL_Y, 250}, rgba(C_GOOD, .35f), 2); }
            } else {
                goal(C_NONE, .45f, 2.5f);
                const float keep = t.drill == RESET ? 1e9f : t.drill == SCORE ? scoreP(level, t.ez()).keep : t.drill == CATCH ? catchP(level, t.ez()).keep : carryP(level, t.ez(), t.limited).keep, dist = len(ball - s.in.pos);
                const bool live = t.phase == Trainer::LIVE && (t.drill == CARRY || t.touches);
                const unsigned col = !live ? C_TEXT : dist < keep * .8f && t.onLine ? C_GOOD : dist < keep ? C_RIGHT : C_BAD;
                const bool tight = t.drill == SCORE || t.drill == RESET;
                if (tight) ballOutline(col, live ? .45f : .8f, 2.5f); else ring(ball, toCam, 112, col, .8f, 3.5f);
                if (t.from != AIR && !t.touches && level < 4) { ring(t.meetAt, norm(s.cam.pos - t.meetAt), 150, C_GOOD, .8f, 3); ring(t.meetAt, norm(s.cam.pos - t.meetAt), 30, 0xFFFFFF, .8f, 2, 1, false); }
                const float held = t.drill != CARRY ? std::min(1.f, t.holdT / (t.drill == RESET ? 1.f : t.drill == SCORE ? scoreP(level, t.ez()).hold : catchP(level, t.ez()).hold)) : std::min(1.f, t.liveT / carryP(level, t.ez(), t.limited).duration);
                if (live && tight) ballOutline(C_GOOD, 1, 5, held); else if (live) ring(ball, toCam, 130, C_GOOD, 1, 6, held, false);
                line3(s.in.pos, ball, rgba(col, .3f), 2);
                if (t.drill != RESET) line3(ball, ball + toGoal(ball) * 420, rgba(t.onLine ? C_GOOD : C_RIGHT, .6f), 3); // which way the goal is
            }
        } else {
            const float R = gateP(level, t.ez()).radius;
            ring(t.next.pos, t.next.n, R, C_NONE, .35f, 2, 1, false);
            line3(t.gate.pos, t.next.pos, rgba(0xFFFFFF, .12f), 2);
            ring(t.gate.pos, t.gate.n, R, sideColor(req), 1, 5);
            ring(t.gate.pos, t.gate.n, R * .82f, sideColor(req), .3f, 1.5f, 1, false);
        }
    }

    // A simple solid car as big as the real one. White headlights, red tail and dark wheels show which way round it is.
    void silhouette(V3 at, const Basis& b, unsigned col, float fill) {
        auto w = [&](V3 p) { return at + b.f * p.x + b.r * p.y + b.u * p.z; };
        auto face = [&](std::initializer_list<V3> pts, V3 inside, unsigned c, float a, float edge) {
            ImVec2 q[16]; int n = 0; V3 mid;
            for (V3 p : pts) { p = w(p); mid = mid + p * (1.f / pts.size()); if (!project(p, q[n++])) return false; }
            const V3 v[3] = {w(pts.begin()[0]), w(pts.begin()[1]), w(pts.begin()[2])};
            V3 nrm = norm(cross(v[1] - v[0], v[2] - v[1]));
            if (dot(nrm, mid - w(inside)) < 0) nrm = nrm * -1.f;
            if (dot(nrm, s.cam.pos - mid) <= 0) return false;
            float area = 0;
            for (int i = 0; i < n; i++) { const ImVec2 &e = q[i], &f = q[(i + 1) % n]; area += e.x * f.y - f.x * e.y; }
            if (area < 0) std::reverse(q, q + n); // ImGui fills clockwise shapes
            const float light = .62f + .38f * std::max(0.f, dot(nrm, norm(V3{-.3f, -.5f, .8f})));
            const unsigned lit = unsigned((c >> 16 & 255) * light) << 16 | unsigned((c >> 8 & 255) * light) << 8 | unsigned((c & 255) * light);
            d->AddConvexPolyFilled(q, n, rgba(lit, a));
            if (edge > 0) d->AddPolyline(q, n, rgba(col, edge), true, 2.5f * S);
            return true;
        };
        const V3 bi{0, 0, 12}, ci{-12, 0, 28};
        const V3 A{72, -38, 2}, B{72, 38, 2}, C{72, 38, 16}, D{72, -38, 16}, E{-45, -42, 2}, F{-45, 42, 2}, G{-45, 42, 27}, I{-45, -42, 27}, J{24, -42, 24}, K{24, 42, 24}; // body
        const V3 c0{24, -34, 24}, c1{24, 34, 24}, c2{-42, 34, 26}, c3{-42, -34, 26}, r0{0, -26, 41}, r1{0, 26, 41}, r2{-34, 26, 41}, r3{-34, -26, 41}; // cabin
        auto body = [&] {
            face({E, F, B, A}, bi, 0x3A4454, fill, .9f);
            face({A, B, C, D}, bi, col, fill, .9f);
            face({E, F, G, I}, bi, col, fill, .9f);
            face({A, E, I, J, D}, bi, col, fill, .9f); face({B, F, G, K, C}, bi, col, fill, .9f);
            face({D, C, K, J}, bi, col, fill, .9f); face({J, K, G, I}, bi, col, fill, .9f);
            const float mark = std::max(fill, .55f);
            for (float m : {-1.f, 1.f}) {
                face({{72.5f, m * 16, 6}, {72.5f, m * 35, 6}, {72.5f, m * 35, 14}, {72.5f, m * 16, 14}}, bi, 0xFFFFFF, 1, 0);
                face({{-45.5f, m * 12, 14}, {-45.5f, m * 39, 14}, {-45.5f, m * 39, 23}, {-45.5f, m * 12, 23}}, bi, 0xFF2B44, 1, 0);
            }
            for (float x : {48.f, -28.f}) for (float m : {-43.f, 43.f}) { // wheels
                V3 o[12]; for (int i = 0; i < 12; i++) o[i] = {x + std::cos(i * PI / 6) * 15, m, 1 + std::sin(i * PI / 6) * 15};
                face({o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8], o[9], o[10], o[11]}, bi, 0x141A24, mark, .7f);
            }
        };
        auto cabin = [&] {
            face({c0, c1, r1, r0}, ci, 0x16202E, fill, .9f); // windscreen
            face({c2, c3, r3, r2}, ci, 0x16202E, fill, .9f);
            face({c0, c3, r3, r0}, ci, 0x16202E, fill, .9f); face({c1, c2, r2, r1}, ci, 0x16202E, fill, .9f);
            face({r0, r1, r2, r3}, ci, col, fill, .9f);
        };
        if (dot(s.cam.pos - w({0, 0, 25}), b.u) > 0) { body(); cabin(); } else { cabin(); body(); }
        // Which way it points.
        const V3 tip = w({150, 0, 12});
        line3(w({76, 0, 12}), tip, rgba(col, .95f), 4);
        for (float m : {-1.f, 1.f}) { line3(tip, w({126, m * 16, 12}), rgba(col, .95f), 4); line3(tip, w({126, 0, 12 + m * 16}), rgba(col, .95f), 4); }
    }

    void goal(unsigned col, float a, float w) {
        const V3 p[4] = {{-GOAL_X, GOAL_Y, 0}, {-GOAL_X, GOAL_Y, GOAL_Z}, {GOAL_X, GOAL_Y, GOAL_Z}, {GOAL_X, GOAL_Y, 0}};
        for (int i = 0; i < 4; i++) { line3(p[i], p[(i + 1) % 4], rgba(col, a * .2f), w * 3); line3(p[i], p[(i + 1) % 4], rgba(col, a), w); }
    }

    void effects() {
        const float A = t.lastAge, dur = .55f;
        if (A > dur) return;
        const float k = A / dur, ease = 1 - (1 - k) * (1 - k) * (1 - k), a = 1 - k;
        if (t.last.success) {
            ring(t.fxPos, t.fxN, t.fxR * (1 + ease * .9f), C_GOOD, a, 7);
            ring(t.fxPos, t.fxN, t.fxR * (1 + ease * .4f), 0xFFFFFF, a * .7f, 3, 1, false);
            ImVec2 p;
            if (project(t.fxPos, p)) for (int i = 0; i < 14; i++) { // sparks
                float g = i * 2 * PI / 14 + .3f, r0 = (40 + 150 * ease) * S, r1 = r0 + 26 * S * a;
                d->AddLine({p.x + std::cos(g) * r0, p.y + std::sin(g) * r0}, {p.x + std::cos(g) * r1, p.y + std::sin(g) * r1}, rgba(C_GOOD, a), 3 * S);
            }
        } else {
            ring(t.fxPos, t.fxN, t.fxR * (1 - ease * .35f), C_BAD, a, 5);
            const ImU32 c = rgba(C_BAD, .30f * a), z = rgba(C_BAD, 0);
            const float e = 150 * S;
            d->AddRectFilledMultiColor({0, 0}, {e, H}, c, z, z, c);
            d->AddRectFilledMultiColor({W - e, 0}, {W, H}, z, c, c, z);
        }
    }

    // Top centre: which way to roll, readable from the corner of your eye.
    void header(float level, int req) {
        const unsigned col = sideColor(req);
        const Skill& sk = t.cur();
        const bool ball = freeRoll(t.drill);
        const float cx = W / 2, y = 78 * S, w = 400 * S, h = 74 * S;
        d->AddRectFilled({cx - w / 2, y}, {cx + w / 2, y + h}, rgba(C_INK, .82f), 12 * S);
        d->AddRect({cx - w / 2, y}, {cx + w / 2, y + h}, rgba(col, t.rollOk ? .95f : .35f), 12 * S, 15, (t.rollOk ? 3 : 1.5f) * S);
        text(cx, y + 8 * S, 38, ball ? C_TEXT : col, ball ? title(t) : req < 0 ? "ROLL LEFT" : req > 0 ? "ROLL RIGHT" : t.drill == BURST ? "LET GO" : "NO ROLL", 1, .5f);
        if (req) for (int side : {-1, 1}) for (int i = 0; i < 3; i++) { // chevrons run in the roll direction
            float run = std::fmod(t.phaseT * 3.f + (req > 0 ? 3 - i : i), 3.f), a = .25f + .75f * (run / 3);
            float x = cx + side * 152 * S + (i - 1) * 14 * S, m = y + 29 * S, z = 8 * S;
            ImVec2 p[3] = {{x - req * z / 2, m - z}, {x + req * z / 2, m}, {x - req * z / 2, m + z}};
            d->AddPolyline(p, 3, rgba(col, a), false, 3.5f * S);
        }
        if (level < 3 || sk.trials < 12) {
            const std::string goal = goalText(t);
            const float gw = textSize(small_, 22 * S, goal).x + 36 * S, gy = y + h + 8 * S;
            d->AddRectFilled({cx - gw / 2, gy}, {cx + gw / 2, gy + 36 * S}, rgba(C_INK, .72f), 9 * S);
            text(cx, gy + 7 * S, 22, C_TEXT, goal, 1, .5f);
        }
        const float left = std::max(0.f, 1 - t.clock() / t.timeLimit());
        const bool hover = t.countsUp();
        if (t.drill == CARRY && t.phase == Trainer::LIVE) text(cx + w / 2 - 22 * S, y + 16 * S, 24, t.touches >= carryP(level, t.ez(), t.limited).touches ? C_GOOD : C_TEXT, fmt("%.0f/%.0f", t.touches, carryP(level, t.ez(), t.limited).touches), 1, 1);
        if (t.drill == AIM && t.holdT >= aimP(level, t.ez()).hold) text(cx, H * .30f, 44, sideColor(req), "KEEP ROLLING", 1, .5f);
        bar(cx - w / 2 + 22 * S, y + h - 16 * S, w - 44 * S, 6 * S, hover ? 1 - left : left, hover ? C_GOOD : left < .3f ? C_BAD : C_TEXT);

        if (t.gotReset && t.pop && !t.popped && t.clock() < .8f) text(cx, y + h + 50 * S, 34, C_GOOD, "SIDE FLIP", 1, .5f);
        else if (t.gotReset && t.popped && t.clock() < 1.4f) text(cx, y + h + 50 * S, 34, C_GOOD, "POPPED IT", 1, .5f);
        else if ((t.drill == SCORE || t.gotReset) && t.phase == Trainer::LIVE && t.controlled && (!t.shot || t.doubleOn())) text(cx, y + h + 50 * S, 34, C_GOOD, t.doubleOn() ? "DOUBLE TAP" : "NOW SCORE", 1, .5f);
        if (t.drill == RESET && t.phase == Trainer::LIVE && t.controlled && !t.gotReset && !t.grounded()) text(cx, y + h + 50 * S, 34, C_GOOD, "NOW RESET", 1, .5f);
        if (t.phase == Trainer::LIVE && t.touches && !t.onLine && !t.controlled) text(cx, y + h + 50 * S, 34, C_RIGHT, "TOWARD GOAL", 1, .5f);
        if (t.waiting) text(cx, H * .30f, 40, C_TEXT, "MOVE THE STICK TO START", 1, .5f);
        else if (t.phase == Trainer::READY) {
            float r = std::max(0.f, 1 - t.phaseT);
            text(cx, H * .30f, 54, C_TEXT, "GET READY", std::min(1.f, r * 4), .5f);
        }
        if (t.lastAge < 1.0f) {
            float k = t.lastAge, pop = 1 + .35f * std::max(0.f, 1 - k * 7), a = std::min(1.f, (1 - k) * 3);
            text(cx, H * .23f - 20 * k * S, 46 * pop, t.last.success ? C_GOOD : C_BAD, t.last.note, a, .5f);
        }
        if (t.drill == HOVER && t.rollMode == SWITCH && t.phase == Trainer::LIVE) {
            float n = 3 - std::fmod(t.liveT, 3.f);
            if (n < .9f) text(cx, y + h + 52 * S, 26, sideColor(-req), "SWITCH", 1 - n * .8f, .5f);
        }
    }

    void panel(float level, int req) {
        const float x = 32 * S, y = 230 * S, w = 330 * S, h = 214 * S, in = x + 22 * S, iw = w - 44 * S;
        card(x, y, w, h, sideColor(req));
        text(in, y + 14 * S, t.from == AIR ? 34.f : 28.f, C_TEXT, title(t));
        text(x + w - 22 * S, y + 14 * S, 34, C_TEXT, fmt("%.0f", std::floor(level)), 1, 1);
        text(x + w - 22 * S - textSize(big_, 34 * S, fmt("%.0f", std::floor(level))).x - 8 * S, y + 27 * S, 18, C_DIM, "Level", 1, 1);
        bar(in, y + 58 * S, iw, 6 * S, level >= 10 ? 1 : level - std::floor(level), sideColor(req));
        const Trial& l = t.last;
        const bool any = t.sessionTrials > 0;
        const char* own[] = {"On target", "Control", "Carried", "Wheels lined up", "Control", "Time left"};
        if (t.drill == MATCH) metric(in, y + 78 * S, iw, "How close", any && l.drill == MATCH ? l.metric : -1);
        else if (isBall(t.drill)) metric(in, y + 78 * S, iw, own[t.drill - TOUCH], any && l.drill == t.drill ? l.metric : -1);
        else metric(in, y + 78 * S, iw, "Stick accuracy", any ? l.stickAcc : -1);
        metric(in, y + 118 * S, iw, freeRoll(t.drill) ? "Air roll used" : "Roll held", any && freeRoll(l.drill) == freeRoll(t.drill) ? l.rollPct : -1);
        text(in, y + 166 * S, 19, C_DIM, t.onTank() ? "Boost used" : "Last");
        text(in + (t.onTank() ? 98 : 44) * S, y + 166 * S, 19, C_TEXT, !any || (t.onTank() && !isBall(l.drill)) ? "-" : t.onTank() ? fmt("%.0f", l.boost) : fmt("%.1f s", l.time));
        text(x + w - 22 * S, y + 166 * S, 19, C_TEXT, any ? fmt("%.0f of %.0f", t.sessionWins, t.sessionTrials) : "-", 1, 1);
    }
    void metric(float x, float y, float w, const char* name, float v) {
        text(x, y, 19, C_DIM, name);
        text(x + w, y, 19, C_TEXT, v < 0 ? "-" : fmt("%.0f%%", v * 100), 1, 1);
        bar(x, y + 25 * S, w, 5 * S, v, v > .8f ? C_GOOD : v > .55f ? C_RIGHT : C_BAD);
    }

    void grid() {
        const float x = 32 * S, y = 456 * S, w = 330 * S, h = 430 * S, cw = 60 * S, ch = 26 * S, rh = 31 * S, x0 = x + 78 * S, y0 = y + 38 * S;
        d->AddRectFilled({x, y}, {x + w, y + h}, rgba(C_INK, .72f), 10 * S);
        for (int r = 0; r < 4; r++) text(x0 + r * cw + cw / 2 - 2 * S, y + 11 * S, 16, C_DIM, r == NOROLL ? "None" : ROLL_UI[r], 1, .5f);
        cell(d, x0, y0 + 4 * rh, 4 * cw - 5 * S, ch, MATCH, ANY);
        for (int k = 0; k < 5; k++) {
            text(x + 20 * S, y0 + k * rh + 5 * S, 17, C_DIM, DRILL_UI[CAR_UI[k]]);
            for (int r = 0; r < 4; r++) if (valid(CAR_UI[k], r)) cell(d, x0 + r * cw, y0 + k * rh, cw - 5 * S, ch, CAR_UI[k], r);
        }
        const float y1 = y0 + 5 * rh + 2 * S, bw = 80 * S;
        text(x + 20 * S, y1 + 25 * S, 17, C_DIM, "Ball");
        for (int i = 0; i < 6; i++) {
            const float bx = x0 + i % 3 * bw, by = y1 + i / 3 * 52 * S;
            text(bx + bw / 2 - 2 * S, by + 1 * S, 16, C_DIM, DRILL_UI[BALL_UI[i]], 1, .5f);
            cell(d, bx, by + 21 * S, bw - 5 * S, ch, BALL_UI[i], ANY);
        }
        const float y2 = y1 + 106 * S;
        for (int c = 0; c < 2; c++) {
            text(x0 + c * bw + bw / 2 - 2 * S, y2, 16, C_DIM, c ? "Wall" : "Ground", 1, .5f);
            for (int i = 0; i < 3; i++) {
                if (!c) text(x + 20 * S, y2 + (25 + i * 31) * S, 17, C_DIM, DRILL_UI[TAKEOFF_UI[i]]);
                cell(d, x0 + c * bw, y2 + (20 + i * 31) * S, bw - 5 * S, ch, TAKEOFF_UI[i], c ? RIGHT : LEFT);
            }
        }
    }
    void cell(ImDrawList*, float x, float y, float w, float h, int k, int r) {
        const float lv = t.skill[k][r].level;
        const bool open = t.unlocked(k, r), cur = k == t.drill && r == t.slot();
        d->AddRectFilled({x, y}, {x + w, y + h}, open ? rgba(C_GOOD, .10f + .55f * lt(lv)) : rgba(0xFFFFFF, .04f), 5 * S);
        if (cur) d->AddRect({x, y}, {x + w, y + h}, rgba(C_TEXT), 5 * S, 15, 2 * S);
        text(x + w / 2, y + h / 2 - 9 * S, 17, open ? C_TEXT : C_DIM, open || t.skill[k][r].trials ? fmt("%.1f", lv) : "-", open ? 1 : .5f, .5f);
    }

    void combo() {
        const float x = W - 60 * S, y = 230 * S;
        if (t.combo >= 2) {
            float pop = 1 + .5f * std::max(0.f, 1 - t.lastAge * 6);
            unsigned col = t.combo >= 10 ? C_RIGHT : t.combo >= 5 ? C_GOOD : C_TEXT;
            text(x, y - 88 * (pop - 1) * S, 88 * pop, col, fmt("%.0f", t.combo), 1, 1);
            text(x, y + 88 * S, 24, C_DIM, t.combo >= t.bestCombo ? "COMBO, NEW BEST" : "COMBO", 1, 1);
            const float w = 150 * S;
            bar(x - w, y + 122 * S, w, 6 * S, (t.combo % 5) / 5.f, col);
        } else if (t.lostCombo >= 3 && t.lastAge < 1.4f) {
            text(x, y + 10 * S, 34, C_BAD, fmt("%.0f combo lost", t.lostCombo), 1.4f - t.lastAge, 1);
        } else if (t.bestCombo >= 2) text(x, y + 88 * S, 22, C_DIM, fmt("Best combo %.0f", t.bestCombo), .8f, 1);
    }

    // Drawn around the car, so you never look away from it. The arrow is the way to push the stick.
    void stick(const Opts& o, float level, int req) {
        const float R = 150 * S;
        ImVec2 c;
        if (!project(s.in.pos, c)) return;
        c.x = std::clamp(c.x, R * 1.2f, W - R * 1.2f); c.y = std::clamp(c.y, R * 1.2f, H - R * 1.2f);
        const float g = !t.hasGuide() || o.guide == 2 ? 0.f : o.guide == 1 ? 1.f : std::clamp((5.f - level) / 4.f, 0.f, 1.f);
        const float gm = std::hypot(t.guideYaw, t.guidePitch), sm = std::hypot(s.in.yaw, s.in.pitch);
        if (g > .01f) {
            d->AddCircle(c, R, rgba(0xFFFFFF, .14f * g), 72, 2 * S);
            const bool good = sm > .3f && gm > .35f && (s.in.yaw * t.guideYaw + s.in.pitch * t.guidePitch) > .5f * sm * gm;
            if (gm > .15f) { // screen down = stick back = nose up
                const float a = std::atan2(t.guidePitch, t.guideYaw), al = g * std::min(1.f, gm * 1.4f), cs = std::cos(a), sn = std::sin(a);
                d->PathArcTo(c, R, a - .45f, a + .45f, 20); d->PathStroke(rgba(C_GOOD, al * (good ? 1.f : .7f)), false, (good ? 9 : 6) * S);
                auto at = [&](float r, float side) { return ImVec2(c.x + cs * r - sn * side, c.y + sn * r + cs * side); };
                d->AddTriangleFilled(at(R + 36 * S, 0), at(R + 8 * S, -19 * S), at(R + 8 * S, 19 * S), rgba(C_GOOD, al));
                if (level < 2.5f) { ImVec2 q = at(R + 62 * S, 0); text(q.x, q.y - 9 * S, 18, C_GOOD, "STICK", al, .5f); }
            }
            if (sm > .12f) {
                const float k = std::min(1.f, sm) / sm;
                const ImVec2 q{c.x + s.in.yaw * k * R, c.y + s.in.pitch * k * R};
                d->AddCircleFilled(q, 11 * S, rgba(C_INK, .8f), 24); d->AddCircleFilled(q, 8 * S, rgba(good ? C_GOOD : C_TEXT), 24);
            }
        }
        if (t.onTank()) { // boost left, under the car
            const float left = t.boostLeft(), rr = R * .86f, a0 = PI * .5f + PI * .24f, a1 = PI * .5f - PI * .24f, e = lerp(a0, a1, std::min(1.f, left / 100));
            const unsigned bc = left > 40 ? C_TEXT : left > 15 ? C_RIGHT : C_BAD;
            d->PathArcTo(c, rr, a1, a0, 32); d->PathStroke(rgba(C_INK, .55f), false, 9 * S);
            if (left > .5f) { d->PathArcTo(c, rr, e, a0, 32); d->PathStroke(rgba(bc, .95f), false, 6 * S); }
            text(c.x, c.y + rr + 8 * S, left > 0 ? 24.f : 26.f, bc, left > 0 ? fmt("%.0f", left) : "NO BOOST", 1, .5f);
        }
        if (t.drill == MATCH && g > .01f && std::fabs(t.guideRoll) > .3f) { // which way to air roll
            const float rr = R * .86f, top = -PI / 2, dir = t.guideRoll > 0 ? 1.f : -1.f, e = top + dir * PI * .22f, al = g * std::min(1.f, std::fabs(t.guideRoll));
            d->PathArcTo(c, rr, std::min(top, e), std::max(top, e), 24); d->PathStroke(rgba(C_LEFT, al), false, 6 * S);
            auto at = [&](float r, float along) { return ImVec2(c.x + std::cos(e) * r - std::sin(e) * along * dir, c.y + std::sin(e) * r + std::cos(e) * along * dir); };
            const ImVec2 tri[3] = {at(rr, 24 * S), at(rr - 15 * S, 0), at(rr + 15 * S, 0)};
            d->AddTriangleFilled(tri[0], dir > 0 ? tri[1] : tri[2], dir > 0 ? tri[2] : tri[1], rgba(C_LEFT, al));
            if (level < 2.5f) text(c.x - dir * 34 * S, c.y - rr - 10 * S, 18, C_LEFT, "ROLL", al, .5f);
        }
        if (req && !t.waiting) { // roll input: fills towards the side being held, red when it breaks the rule
            const float rr = R * .86f, top = -PI / 2, e = top + s.in.roll * PI * .3f;
            d->PathArcTo(c, rr, top - PI * .3f, top + PI * .3f, 32); d->PathStroke(rgba(0xFFFFFF, .12f), false, 5 * S);
            if (std::fabs(s.in.roll) > .05f) { d->PathArcTo(c, rr, std::min(top, e), std::max(top, e), 24); d->PathStroke(rgba(t.rollOk ? sideColor(req) : C_BAD), false, 5 * S); }
        }
    }
};

// Settings page. `set` changes a setting by name, `run` runs a command.
inline void settingsPage(const Snapshot& s, Opts& o, ImFont* big, const std::function<void(const char*, float)>& set, const std::function<void(const char*)>& run) {
    using namespace ImGui;
    auto col = [](unsigned c, float a = 1) { return ColorConvertU32ToFloat4(rgba(c, a)); };
    PushStyleVar(ImGuiStyleVar_FrameRounding, 6); PushStyleVar(ImGuiStyleVar_FramePadding, {12, 7}); PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 9}); PushStyleVar(ImGuiStyleVar_GrabRounding, 6); PushStyleVar(ImGuiStyleVar_GrabMinSize, 14);
    PushStyleColor(ImGuiCol_Text, col(C_TEXT)); PushStyleColor(ImGuiCol_FrameBg, col(0xFFFFFF, .09f)); PushStyleColor(ImGuiCol_FrameBgHovered, col(0xFFFFFF, .15f)); PushStyleColor(ImGuiCol_FrameBgActive, col(0xFFFFFF, .2f));
    PushStyleColor(ImGuiCol_CheckMark, col(C_GOOD)); PushStyleColor(ImGuiCol_SliderGrab, col(C_GOOD)); PushStyleColor(ImGuiCol_SliderGrabActive, col(C_GOOD));
    PushStyleColor(ImGuiCol_Button, col(0xFFFFFF, .09f)); PushStyleColor(ImGuiCol_ButtonHovered, col(0xFFFFFF, .17f)); PushStyleColor(ImGuiCol_ButtonActive, col(0xFFFFFF, .24f));

    auto section = [&](const char* name) { Dummy({0, 6}); TextColored(col(C_DIM), "%s", name); Separator(); };
    auto choice = [&](const char* id, const char* const* names, int n, int& v, const char* cvar, const unsigned* cols, const int* ids = nullptr) {
        PushID(id);
        for (int i = 0; i < n; i++) {
            if (i % 4) SameLine();
            const int id_ = ids ? ids[i] : i;
            const bool on = v == id_;
            const unsigned c = cols ? cols[i] : C_GOOD;
            if (on) { PushStyleColor(ImGuiCol_Button, col(c)); PushStyleColor(ImGuiCol_ButtonHovered, col(c)); PushStyleColor(ImGuiCol_ButtonActive, col(c)); PushStyleColor(ImGuiCol_Text, col(C_INK)); }
            if (Button(names[id_], {104, 0}) && !on) { v = id_; set(cvar, float(id_)); }
            if (on) PopStyleColor(4);
        }
        PopID();
    };
    auto toggle = [&](const char* name, bool& v, const char* cvar) { if (Checkbox(name, &v)) set(cvar, v ? 1.f : 0.f); };

    if (big) { SetWindowFontScale(.62f); PushFont(big); }
    TextUnformatted("Air Control Lab");
    if (big) { PopFont(); SetWindowFontScale(1); }
    TextColored(col(C_DIM), "Open freeplay, turn ball cam on, then start.");

    const unsigned c = s.running ? C_BAD : C_GOOD;
    PushStyleColor(ImGuiCol_Button, col(c)); PushStyleColor(ImGuiCol_ButtonHovered, col(c, .85f)); PushStyleColor(ImGuiCol_ButtonActive, col(c, .7f)); PushStyleColor(ImGuiCol_Text, col(C_INK));
    if (Button(s.running ? "Stop training" : "Start training", {216, 38})) run("acl_toggle");
    PopStyleColor(4);
    if (s.running) { SameLine(); if (Button("Skip task", {104, 38})) run("acl_skip"); }

    section("Your rank");
    choice("rank", RANK_UI, 4, o.rank, "acl_rank", nullptr, RANK_ORDER);
    static const char* about[] = {"Pick your rank so the training starts in the right place.", "Easier first levels. Flying straight comes before air roll.", "Slightly easier first levels.", "Standard difficulty.", "Drills you have not tried start at level 3."};
    TextColored(col(o.rank ? C_DIM : C_RIGHT), "%s", about[std::clamp(o.rank, 0, 4)]);

    section("Training");
    toggle("Coach picks my weakest skills", o.coach, "acl_coach");
    if (o.coach) {
        static const char* focus[] = {"Both", "Car", "Ball"};
        AlignTextToFramePadding(); TextUnformatted("Train"); SameLine(130); choice("focus", focus, 3, o.focus, "acl_focus", nullptr);
    } else {
        static const unsigned rc[] = {C_LEFT, C_RIGHT, C_GOOD, C_NONE};
        TextColored(col(C_DIM), "Car");
        choice("car", DRILL_UI, 5, o.drill, "acl_drill", nullptr, CAR_UI);
        TextColored(col(C_DIM), "Ball");
        choice("ball", DRILL_UI, 6, o.drill, "acl_drill", nullptr, BALL_UI);
        if (!freeRoll(o.drill)) TextColored(col(C_DIM), "Air roll");
        if (!freeRoll(o.drill)) choice("roll", ROLL_UI, o.drill == BURST ? 3 : 4, o.roll, "acl_roll", rc);
        else TextColored(col(C_DIM), "Roll any way you like in this drill.");
        if (hasStarts(o.drill)) {
            static const char* plain[] = {"Air", "Ground", "Wall", "Mixed"}; static const char* reset[] = {"Pop", "Mid boost", "Wall", "Mixed"};
            const char* const* from = o.drill == RESET ? reset : plain;
            TextColored(col(C_DIM), "Start from");
            choice("start", from, 4, o.start, "acl_start", nullptr);
        }
    }

    toggle("Start ball drills with a flip", o.flip, "acl_flip");
    if (IsItemHovered()) SetTooltip("Off is like a real match: after settling the ball your flip is gone.\nLanding or a flip reset still gives it back. Reset never starts with one.");

    toggle("Limited boost in ball drills", o.boost, "acl_boost");
    if (IsItemHovered()) SetTooltip("One tank per attempt, like a match. It starts full and gets smaller as your level goes up.\nThe number under your car is what you have left. Tap boost instead of holding it.");

    section("Sound");
    toggle("Sound cues", o.sound, "acl_sound");
    if (o.sound) {
        SameLine(260); toggle("Roll beat", o.beat, "acl_beat");
        if (IsItemHovered()) SetTooltip("A low tick each time the target passes over your roof while you roll.\nThat is the moment to pull straight back.");
        float v = o.volume * 100;
        PushItemWidth(328);
        if (SliderFloat("Volume", &v, 0, 100, "%.0f%%")) { o.volume = v / 100; set("acl_volume", o.volume); }
        PopItemWidth();
        if (Button("Hear left", {116, 0})) run("acl_test left");
        SameLine(); if (Button("Hear right", {116, 0})) run("acl_test right");
        SameLine(); if (Button("Hear combo", {116, 0})) run("acl_test combo");
    }

    section("Display");
    static const char* guide[] = {"Fades out", "Always on", "Off"};
    AlignTextToFramePadding(); TextUnformatted("Stick guide"); SameLine(130); choice("guide", guide, 3, o.guide, "acl_guide", nullptr);
    toggle("Show level grid", o.grid, "acl_grid");
    float z = o.scale * 100;
    PushItemWidth(328);
    if (SliderFloat("HUD size", &z, 60, 160, "%.0f%%")) { o.scale = z / 100; set("acl_scale", o.scale); }
    PopItemWidth();

    section("Your levels");
    ImDrawList* dl = GetWindowDrawList();
    const ImVec2 p = GetCursorScreenPos();
    const float cw = 84, ch = 32;
    for (int r = 0; r < 4; r++) dl->AddText({p.x + 70 + r * cw + 8, p.y}, rgba(C_DIM), ROLL_UI[r]);
    for (int i = 0; i < 4; i++) {
        const int k = CAR_UI[i];
        float y = p.y + 24 + i * (ch + 5);
        dl->AddText({p.x, y + 8}, rgba(C_DIM), DRILL_UI[k]);
        for (int r = 0; r < 4; r++) {
            if (!valid(k, r)) continue;
            const Skill& sk = s.tr.skill[k][r];
            const bool open = s.tr.unlocked(k, r);
            float x = p.x + 70 + r * cw;
            dl->AddRectFilled({x, y}, {x + cw - 6, y + ch}, open ? rgba(C_GOOD, .10f + .55f * lt(sk.level)) : rgba(0xFFFFFF, .04f), 5);
            dl->AddText({x + 8, y + 8}, rgba(open ? C_TEXT : C_DIM), open || sk.trials ? fmt("%.1f", sk.level).c_str() : "Locked");
        }
    }
    {
        const float y = p.y + 24 + 4 * (ch + 5), lv = s.tr.skill[MATCH][ANY].level;
        const bool open = s.tr.unlocked(MATCH, ANY) || s.tr.skill[MATCH][ANY].trials;
        dl->AddText({p.x, y + 8}, rgba(C_DIM), DRILL_UI[MATCH]);
        dl->AddRectFilled({p.x + 70, y}, {p.x + 70 + 4 * cw - 6, y + ch}, open ? rgba(C_GOOD, .10f + .55f * lt(lv)) : rgba(0xFFFFFF, .04f), 5);
        dl->AddText({p.x + 78, y + 8}, rgba(open ? C_TEXT : C_DIM), open ? fmt("%.1f", lv).c_str() : "Locked");
    }
    const float by = p.y + 24 + 5 * (ch + 5) + 8;
    dl->AddText({p.x, by + 32}, rgba(C_DIM), "Ball");
    for (int i = 0; i < 6; i++) {
        const float lv = s.tr.skill[BALL_UI[i]][ANY].level, x = p.x + 70 + i % 4 * cw, y = by + i / 4 * 62;
        dl->AddText({x + 8, y}, rgba(C_DIM), DRILL_UI[BALL_UI[i]]);
        dl->AddRectFilled({x, y + 24}, {x + cw - 6, y + 24 + ch}, rgba(C_GOOD, .10f + .55f * lt(lv)), 5);
        dl->AddText({x + 8, y + 32}, rgba(C_TEXT), fmt("%.1f", lv).c_str());
    }
    const float ty = by + 62 + 24 + ch + 10;
    for (int c = 0; c < 2; c++) {
        const float x = p.x + 70 + c * cw;
        dl->AddText({x + 8, ty}, rgba(C_DIM), c ? "Wall" : "Ground");
        for (int i = 0; i < 3; i++) {
            const int k = TAKEOFF_UI[i];
            const Skill& sk = s.tr.skill[k][c ? RIGHT : LEFT];
            const bool open = s.tr.unlocked(k, c ? RIGHT : LEFT) || sk.trials;
            const float y = ty + 24 + i * (ch + 5);
            if (!c) dl->AddText({p.x, y + 8}, rgba(C_DIM), DRILL_UI[k]);
            dl->AddRectFilled({x, y}, {x + cw - 6, y + ch}, open ? rgba(C_GOOD, .10f + .55f * lt(sk.level)) : rgba(0xFFFFFF, .04f), 5);
            dl->AddText({x + 8, y + 8}, rgba(open ? C_TEXT : C_DIM), open ? fmt("%.1f", sk.level).c_str() : "Locked");
        }
    }
    Dummy({420, ty - p.y + 24 + 3 * (ch + 5) + 6});
    TextColored(col(C_DIM), "Best combo %d", s.tr.bestCombo);
    PopStyleColor(10); PopStyleVar(5);
}

} // namespace acl
