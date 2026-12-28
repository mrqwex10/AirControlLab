// Air Control Lab - BakkesMod side: feeds the car into the trainer, applies its output, passes snapshots to the HUD.
// Hooks, notifiers and the canvas callback run on the game thread; Render and RenderSettings run on the render thread.
#include "imgui/imgui.h"
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/plugin/PluginSettingsWindow.h"
#include "bakkesmod/plugin/pluginwindow.h"
#include "bakkesmod/wrappers/includes.h"
#include "bakkesmod/wrappers/GuiManagerWrapper.h"
#include "audio.h"
#include "hud.h"
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <mutex>

#pragma comment(lib, "pluginsdk.lib")

namespace {
Vector bm(acl::V3 v) { return Vector(v.x, v.y, v.z); }
acl::V3 my(Vector v) { return {v.X, v.Y, v.Z}; }
acl::Basis basis(Rotator r) {
    const float k = static_cast<float>(CONST_UnrRotToRad);
    return acl::basisFrom(r.Pitch * k, r.Yaw * k, r.Roll * k);
}
const char* MENU = "aircontrollab";
}

class AirControlLab : public BakkesMod::Plugin::BakkesModPlugin, public BakkesMod::Plugin::PluginSettingsWindow, public BakkesMod::Plugin::PluginWindow {
    acl::Snapshot live;   // game thread only
    acl::Snapshot shared; // guarded by lock
    std::mutex lock;
    acl::Opts opts;
    std::unique_ptr<acl::Audio> audio;
    bool audioOk = false, open = false;
    int flipLogged = -1;
    std::chrono::steady_clock::time_point prev;
    std::filesystem::path dir;

public:
    void onLoad() override {
        const auto data = gameWrapper->GetDataFolder();
        dir = data / "aircontrollab";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (std::ifstream f(dir / "progress.txt"); f && !live.tr.load(f)) {
            f.close();
            std::filesystem::rename(dir / "progress.txt", dir / "progress_damaged.txt", ec);
            cvarManager->log("Air Control Lab: progress file was damaged and has been set aside, starting fresh");
        }
        live.tr.reseed(std::random_device{}());

        // Use the Windows UI font from this PC, or BakkesMod's own if it is missing.
        std::string font = "bahnschrift.ttf";
        if (!std::filesystem::exists(data / "fonts" / font, ec)) std::filesystem::copy_file("C:/Windows/Fonts/bahnschrift.ttf", data / "fonts" / font, ec);
        if (!std::filesystem::exists(data / "fonts" / font, ec)) font = "Roboto-Medium.ttf";
        auto gui = gameWrapper->GetGUIManager();
        gui.LoadFont("acl_small", font, 24);
        gui.LoadFont("acl_big", font, 72);

        audio = std::make_unique<acl::Audio>();
        audioOk = audio->init();
        if (!audioOk) cvarManager->log("Air Control Lab: no sound device, continuing without sound");

        cvar("acl_coach", opts.coach, "Coach picks the weakest skills", true);
        cvar("acl_focus", opts.focus, "What the coach trains: 0 both, 1 car drills, 2 ball drills", 0, 2, true);
        cvar("acl_drill", opts.drill, "Drill when coach is off: 0 aim, 1 hover, 2 gates, 3 touch, 4 catch, 5 carry, 6 reset, 7 score, 8 recover, 9 burst, 10 match", 0, 10, true);
        cvar("acl_roll", opts.roll, "Roll mode when coach is off: 0 left, 1 right, 2 switch, 3 no roll", 0, 3, true);
        cvar("acl_rank", opts.rank, "Your rank: 0 not set, 1 Diamond, 2 Champion, 3 GC, 4 SSL", 0, 4, true);
        cvar("acl_start", opts.start, "Where Catch, Score and Reset start when coach is off: 0 air (pop reset), 1 ground (mid boost), 2 wall, 3 mixed", 0, 3, true);
        cvar("acl_guide", opts.guide, "Stick guide: 0 fades by level 5, 1 always, 2 off", 0, 2, false);
        cvar("acl_flip", opts.flip, "Start Catch, Carry, Score and Recover with a flip", false);
        cvar("acl_boost", opts.boost, "Ball drills: one tank of boost per attempt", false);
        cvar("acl_grid", opts.grid, "Show the level grid", false);
        cvar("acl_sound", opts.sound, "Sound cues", false);
        cvar("acl_beat", opts.beat, "Tick when the target passes over the roof", false);
        cvar("acl_scale", opts.scale, "HUD size", .6f, 1.6f);
        cvar("acl_volume", opts.volume, "Sound volume", 0, 1);

        command("acl_toggle", "Start or stop Air Control Lab", [this](auto&) { live.running ? stop() : start(); });
        command("acl_skip", "Skip to another task", [this](auto&) { if (live.running) live.tr.skipTask(); });
        command("acl_test", "Play a cue: left, right or combo", [this](auto& a) {
            if (!audioOk || a.size() < 2) return;
            audio->volume(opts.volume);
            if (a[1] == "left") audio->play(acl::S_LEFT);
            if (a[1] == "right") audio->play(acl::S_RIGHT);
            if (a[1] == "combo") for (int i = 1; i <= 5; i++) gameWrapper->SetTimeout([this, i](GameWrapper*) { audio->play(i < 5 ? acl::S_HIT : acl::S_MILESTONE, i < 5 ? acl::comboPitch(i) : 1.f); }, i * .3f);
        });

        gameWrapper->HookEventWithCaller<CarWrapper>("Function TAGame.Car_TA.SetVehicleInput",
            [this](CarWrapper car, void* params, std::string) { if (live.running && params) onInput(car, *static_cast<ControllerInput*>(params)); });
        gameWrapper->HookEvent("Function TAGame.GameEvent_Soccar_TA.Destroyed", [this](std::string) { if (live.running) stop(); });
        gameWrapper->RegisterDrawable([this](CanvasWrapper c) { if (live.running) onFrame(c); });
        publish();
    }
    void onUnload() override {
        if (live.tr.sessionTrials) save();
        if (open) cvarManager->executeCommand(std::string("togglemenu ") + MENU, false);
        audio.reset();
    }

    // ---- render thread ----
    void SetImGuiContext(uintptr_t ctx) override { ImGui::SetCurrentContext(reinterpret_cast<ImGuiContext*>(ctx)); }
    std::string GetPluginName() override { return "Air Control Lab"; }
    std::string GetMenuName() override { return MENU; }
    std::string GetMenuTitle() override { return "Air Control Lab"; }
    bool ShouldBlockInput() override { return false; }
    bool IsActiveOverlay() override { return true; }
    void OnOpen() override { open = true; }
    void OnClose() override { open = false; }

    void Render() override {
        acl::Snapshot s = copy();
        if (!s.running) return;
        ImFont* a = font("acl_small");
        ImFont* b = font("acl_big");
        acl::Hud(ImGui::GetBackgroundDrawList(), s, a ? a : ImGui::GetFont(), b ? b : ImGui::GetFont(), opts.scale, ImGui::GetIO().DisplaySize).draw(opts);
    }
    void RenderSettings() override {
        acl::settingsPage(copy(), opts, font("acl_big"),
            [this](const char* name, float v) { gameWrapper->Execute([=](GameWrapper*) { if (auto c = cvarManager->getCvar(name)) c.setValue(v); }); },
            [this](const char* cmd) { gameWrapper->Execute([=](GameWrapper*) { cvarManager->executeCommand(cmd, false); }); });
    }

private:
    ImFont* font(const char* name) {
        ImFont* f = gameWrapper->GetGUIManager().GetFont(name);
        return f && f->IsLoaded() ? f : nullptr;
    }
    acl::Snapshot copy() { std::lock_guard<std::mutex> g(lock); return shared; }
    void publish() { std::lock_guard<std::mutex> g(lock); shared = live; }

    void onSetting(bool restart) { if (restart && live.running) gameWrapper->Execute([this](GameWrapper*) { if (live.running) begin(); }); }
    void cvar(const char* n, bool& v, const char* desc, bool restart) {
        cvarManager->registerCvar(n, v ? "1" : "0", desc, true, true, 0, true, 1).addOnValueChanged([this, &v, restart](std::string, CVarWrapper c) { v = c.getBoolValue(); onSetting(restart); });
    }
    void cvar(const char* n, int& v, const char* desc, int lo, int hi, bool restart) {
        cvarManager->registerCvar(n, std::to_string(v), desc, true, true, float(lo), true, float(hi)).addOnValueChanged([=, &v](std::string, CVarWrapper c) { v = std::clamp(c.getIntValue(), lo, hi); onSetting(restart); });
    }
    void cvar(const char* n, float& v, const char* desc, float lo, float hi) {
        cvarManager->registerCvar(n, std::to_string(v), desc, true, true, lo, true, hi).addOnValueChanged([=, &v](std::string, CVarWrapper c) { v = std::clamp(c.getFloatValue(), lo, hi); });
    }
    template <class F> void command(const char* n, const char* desc, F f) {
        cvarManager->registerNotifier(n, [this, f](std::vector<std::string> a) { gameWrapper->Execute([f, a](GameWrapper*) { f(a); }); }, desc, PERMISSION_ALL);
    }

    // ---- game thread ----
    void start() {
        if (!gameWrapper->IsInFreeplay()) {
            gameWrapper->Toast("Air Control Lab", "Open freeplay first, then start.", "default", 4.f, ToastType_Warning);
            return;
        }
        begin();
        if (!opts.rank) gameWrapper->Toast("Air Control Lab", "Pick your rank in F2 > Plugins > Air Control Lab for the right difficulty.", "default", 6.f, ToastType_Info);
        if (!open) cvarManager->executeCommand(std::string("togglemenu ") + MENU, false);
    }
    void begin() {
        prev = std::chrono::steady_clock::now();
        std::memset(live.trail, 0, sizeof live.trail);
        live.tr.coach = opts.coach;
        live.tr.focus = opts.focus;
        live.tr.fromWant = opts.start;
        live.tr.setRank(opts.rank);
        if (opts.coach) live.tr.start(); else live.tr.select(opts.drill, opts.roll);
        live.running = true;
        publish();
    }
    void stop() {
        live.running = false;
        if (CarWrapper car = gameWrapper->GetLocalCar(); !car.IsNull()) if (BoostWrapper b = car.GetBoostComponent(); !b.IsNull()) b.SetCurrentBoostAmount(1.f); // hand back a full tank
        save();
        publish();
        if (open) cvarManager->executeCommand(std::string("togglemenu ") + MENU, false);
        if (live.tr.sessionTrials)
            gameWrapper->Toast("Session saved", acl::fmt("%.0f of %.0f attempts, ", live.tr.sessionWins, live.tr.sessionTrials) + acl::fmt("best combo %.0f", live.tr.bestCombo), "default", 5.f, ToastType_OK);
    }
    // Write to a temporary file first so a crash cannot leave half a progress file.
    void save() {
        { std::ofstream f(dir / "progress.tmp"); live.tr.save(f); if (!f) return; }
        std::error_code ec;
        std::filesystem::rename(dir / "progress.tmp", dir / "progress.txt", ec);
    }
    void logTrial() {
        const acl::Trial& t = live.tr.last;
        const auto path = dir / "attempts.csv";
        std::error_code ec;
        const bool fresh = !std::filesystem::exists(path, ec);
        std::ofstream f(path, std::ios::app);
        if (fresh) f << "unix_time,drill,roll,level,success,seconds,stick_accuracy,roll_share,path_ratio,combo,result,boost_used\n";
        f << std::time(nullptr) << ',' << acl::drillName(t.drill) << ',' << (t.from != acl::AIR ? acl::startName(t.from) : acl::rollName(t.roll)) << ',' << t.level << ',' << t.success << ','
          << t.time << ',' << t.stickAcc << ',' << t.rollPct << ',' << (acl::freeRoll(t.drill) ? t.metric : t.pathRatio) << ',' << live.tr.combo << ',' << t.note << ',' << t.boost << '\n';
    }

    void onInput(CarWrapper car, ControllerInput& ci) {
        if (!gameWrapper->IsInFreeplay()) return;
        CarWrapper mine = gameWrapper->GetLocalCar();
        if (mine.IsNull() || mine.memory_address != car.memory_address) return;
        ServerWrapper server = gameWrapper->GetGameEventAsServer();
        if (server.IsNull()) return;

        const auto now = std::chrono::steady_clock::now();
        acl::Input in;
        in.dt = std::chrono::duration<float>(now - prev).count();
        prev = now;
        in.pos = my(car.GetLocation());
        in.vel = my(car.GetVelocity());
        in.b = basis(car.GetRotation());
        in.pitch = ci.Pitch; in.yaw = ci.Yaw; in.roll = ci.Roll;
        in.grounded = car.IsOnGround() && in.pos.z < 120;
        in.active = std::fabs(ci.Throttle) > .2f || ci.HoldingBoost || ci.Jump;
        in.boosting = ci.HoldingBoost || ci.ActivateBoost;
        in.flip = car.HasFlip();
        in.wheels = car.GetNumWheelContacts();
        BallWrapper ball = server.GetBall();
        if (ball.IsNull()) return;
        in.ball = my(ball.GetLocation()); in.ballVel = my(ball.GetVelocity());
        live.in = in;

        live.tr.limited = opts.boost;
        acl::Output out;
        if (live.tr.tick(in, out)) { logTrial(); save(); }
        if (audioOk && opts.sound && live.tr.events) { audio->volume(opts.volume); audio->onEvents(live.tr, opts.beat); }

        if (live.tr.from != acl::AIR && live.tr.phase == acl::Trainer::READY) ci.Jump = 0; // no jumping before the start
        if (out.teleport) {
            car.SetRotation(Rotator(int(out.pitch * CONST_RadToUnrRot), int(out.yaw * CONST_RadToUnrRot), int(out.roll * CONST_RadToUnrRot)));
            car.SetAngularVelocity(Vector(0, 0, 0), false);
            ball.SetAngularVelocity(Vector(0, 0, 0), false);
        }
        // Set during the whole countdown: a car that was just on its wheels gets its flip back a moment later.
        if (out.teleport || (acl::isBall(live.tr.drill) && live.tr.phase == acl::Trainer::READY)) {
            const bool used = live.tr.from == acl::AIR && !acl::startsWithFlip(live.tr.drill, opts.flip); // takeoffs: the game runs its own jump and flip timer
            car.SetbJumped(used); car.SetbDoubleJumped(used);
        }
        if ((live.tr.events & acl::EV_GO) && live.tr.drill != flipLogged) { // once per drill, to check it in the console
            flipLogged = live.tr.drill;
            cvarManager->log(std::string("Air Control Lab: ") + acl::drillName(flipLogged) + (car.HasFlip() ? " starts with a flip" : " starts without a flip"));
        }
        if (out.teleport || out.pin) { car.SetLocation(bm(out.pos)); car.SetVelocity(bm(out.vel)); }
        BoostWrapper boost = car.GetBoostComponent();
        if (!boost.IsNull()) {
            if (live.tr.onTank()) boost.SetCurrentBoostAmount(live.tr.boostLeft() / 100.f);
            else if (boost.GetCurrentBoostAmount() < .5f) boost.SetCurrentBoostAmount(1.f);
        }
        if (out.noBoost) { ci.HoldingBoost = 0; ci.ActivateBoost = 0; }
        if (out.setBall) { ball.SetLocation(bm(out.ball)); ball.SetVelocity(bm(out.ballVel)); }
    }

    // Once per frame: read the camera, and measure its projection from the game itself so any FOV or aspect ratio lines up.
    void onFrame(CanvasWrapper& c) {
        CameraWrapper cam = gameWrapper->GetCamera();
        CarWrapper car = gameWrapper->GetLocalCar();
        if (!gameWrapper->IsInFreeplay() || cam.IsNull()) return;
        acl::Basis b = basis(cam.GetRotation());
        acl::Cam& k = live.cam;
        k.pos = my(cam.GetLocation()); k.f = b.f; k.r = b.r; k.u = b.u;
        const acl::V3 far_ = k.pos + k.f * 1000;
        const Vector2F m = c.ProjectF(bm(far_)), r = c.ProjectF(bm(far_ + k.r * 500)), u = c.ProjectF(bm(far_ + k.u * 500));
        const Vector2 size = c.GetSize();
        k.cx = m.X; k.cy = m.Y; k.fx = (r.X - m.X) * 2; k.fy = (m.Y - u.Y) * 2; k.w = float(size.X); k.h = float(size.Y);
        if (!car.IsNull()) { live.in.pos = my(car.GetLocation()); live.in.b = basis(car.GetRotation()); }
        if (ServerWrapper sv = gameWrapper->GetGameEventAsServer(); !sv.IsNull()) if (BallWrapper ball = sv.GetBall(); !ball.IsNull()) live.in.ball = my(ball.GetLocation());
        std::memmove(live.trail, live.trail + 1, sizeof live.trail - sizeof live.trail[0]);
        live.trail[23][0] = live.in.yaw; live.trail[23][1] = live.in.pitch;
        publish();
    }
};

BAKKESMOD_PLUGIN(AirControlLab, "Air Control Lab", "1.9.1", PLUGINTYPE_FREEPLAY)
