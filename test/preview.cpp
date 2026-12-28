// Renders the real HUD offscreen with the simulated car. Writes build/preview_*.bmp and a wav of every sound.
#include <d3d11.h>
#pragma comment(lib, "d3d11.lib")
#include "../src/hud.h"
#include "../src/audio.h"
#include "imgui/imgui_impl_dx11.h"
#include <fstream>
#define main sim_main
#include "sim.cpp"
#undef main
constexpr int PW = 1920, PH = 1080;
ID3D11Device* dev; ID3D11DeviceContext* ctx; ID3D11Texture2D *tex, *stage; ID3D11RenderTargetView* rtv; ImFont *fs, *fb;

void shot(const char* name, const std::function<void()>& ui) {
    ImGui::GetIO().DisplaySize = {float(PW), float(PH)}; ImGui::GetIO().DeltaTime = 1 / 60.f;
    ImGui_ImplDX11_NewFrame(); ImGui::NewFrame(); ui(); ImGui::Render();
    float bg[] = {.20f, .27f, .34f, 1}; ctx->OMSetRenderTargets(1, &rtv, nullptr); ctx->ClearRenderTargetView(rtv, bg);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData()); ctx->CopyResource(stage, tex);
    D3D11_MAPPED_SUBRESOURCE m; ctx->Map(stage, 0, D3D11_MAP_READ, 0, &m);
    BITMAPFILEHEADER fh{0x4D42, DWORD(54 + PW * PH * 4), 0, 0, 54}; BITMAPINFOHEADER ih{40, PW, -PH, 1, 32};
    std::ofstream f(std::string("build/preview_") + name + ".bmp", std::ios::binary); f.write((char*)&fh, 14); f.write((char*)&ih, 40);
    for (int y = 0; y < PH; y++) f.write((char*)m.pData + y * m.RowPitch, PW * 4);
    ctx->Unmap(stage, 0);
}
void arena(const Snapshot& s) { // stand-in for the game picture
    auto* d = ImGui::GetBackgroundDrawList();
    auto pr = [&](V3 p, ImVec2& o) { V3 v = p - s.cam.pos; float z = dot(v, s.cam.f); if (z < 20) return false; o = {s.cam.cx + s.cam.fx * dot(v, s.cam.r) / z, s.cam.cy - s.cam.fy * dot(v, s.cam.u) / z}; return true; };
    auto ln = [&](V3 a, V3 b, ImU32 c, float w) { ImVec2 p, q; if (pr(a, p) && pr(b, q)) d->AddLine(p, q, c, w); };
    for (int i = -8; i <= 8; i++) for (int j = -10; j < 10; j++) { ln({i * 512.f, j * 512.f, 0}, {i * 512.f, (j + 1) * 512.f, 0}, rgba(0x6E8596, .5f), 1.5f); ln({j * 409.6f, i * 640.f, 0}, {(j + 1) * 409.6f, i * 640.f, 0}, rgba(0x6E8596, .5f), 1.5f); }
    ImVec2 q; if (isBall(s.tr.drill) && pr(s.in.ball, q)) d->AddCircleFilled(q, s.cam.fx * 92 / dot(s.in.ball - s.cam.pos, s.cam.f), rgba(0x8FA3B5), 48);
    V3 e[8]; for (int i = 0; i < 8; i++) e[i] = s.in.pos + s.in.b.f * (i & 1 ? 60.f : -60.f) + s.in.b.r * (i & 2 ? 42.f : -42.f) + s.in.b.u * (i & 4 ? 18.f : -18.f);
    for (int i = 0; i < 8; i++) for (int b : {1, 2, 4}) if (!(i & b)) ln(e[i], e[i | b], rgba(0xD8E6F5), 3);
}
int main() {
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
    D3D11_TEXTURE2D_DESC td{PW, PH, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    dev->CreateTexture2D(&td, nullptr, &tex); dev->CreateRenderTargetView(tex, nullptr, &rtv);
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; dev->CreateTexture2D(&td, nullptr, &stage);
    ImGui::CreateContext(); ImGui_ImplDX11_Init(dev, ctx); ImGui::GetIO().IniFilename = nullptr;
    ImFont* body = ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/bahnschrift.ttf", 17);
    fs = ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/bahnschrift.ttf", 24); fb = ImGui::GetIO().Fonts->AddFontFromFileTTF("C:/Windows/Fonts/bahnschrift.ttf", 72); (void)body;

    struct Scene { const char* name; int d, r; float level; unsigned stopEvent; float after; };
    for (Scene sc : {Scene{"aim", AIM, LEFT, 1.5f, EV_HOLD, 0}, Scene{"hit", AIM, RIGHT, 3.5f, EV_MILESTONE, .12f}, Scene{"hover", HOVER, SWITCH, 3, EV_SWITCH_SOON, .1f}, Scene{"gates", GATES, RIGHT, 2, EV_SUCCESS, .9f}, Scene{"touch", TOUCH, ANY, 2, EV_GO, .9f}, Scene{"catch", CATCH, ANY, 2, EV_HOLD, .1f}, Scene{"carry", CARRY, ANY, 1.5f, EV_TOUCH, .5f}, Scene{"rsettle", RESET, ANY, 1, EV_TOUCH, .12f}, Scene{"reset", RESET, ANY, 1, EV_LOCK, .3f}, Scene{"rwall", RESET, ANY, 1, EV_GO, .5f}, Scene{"rboost", RESET, ANY, 1, EV_GO, .3f}, Scene{"rstart", RESET, ANY, 1, EV_GO, .3f}, Scene{"rscore", RESET, ANY, 1, EV_LOCK, .15f}, Scene{"match1", MATCH, ANY, 1, EV_GO, .5f}, Scene{"match2", MATCH, ANY, 4, EV_GO, 1.3f}, Scene{"match3", MATCH, ANY, 7, EV_GO, 2.55f}, Scene{"match4", MATCH, ANY, 10, EV_SUCCESS, .1f}, Scene{"burst", BURST, LEFT, 1, EV_LEFT, .4f}, Scene{"score", SCORE, ANY, 2, EV_LOCK, .1f}, Scene{"pass", SCORE, ANY, 1, EV_GO, .7f}, Scene{"settle", SCORE, ANY, 1, EV_TOUCH, .25f}, Scene{"ground", CATCH, ANY, 1, EV_GO, .35f}, Scene{"wall", SCORE, ANY, 1, EV_GO, .35f}, Scene{"recover", RECOVER, ANY, 2, EV_GO, .5f}, Scene{"miss", AIM, LEFT, 2, EV_FAIL, .1f}}) {
        Snapshot s; s.tr = Trainer(21); s.tr.skill[AIM][RIGHT].level = 5.75f; s.tr.skill[HOVER][RIGHT].level = 3.5f; s.tr.skill[AIM][LEFT].level = 2; s.tr.skill[AIM][NOROLL].level = 7.5f;
        s.tr.skill[sc.d][sc.r].level = sc.level; s.tr.limited = !strcmp(sc.name, "rwall") || !strcmp(sc.name, "settle"); s.tr.used = 0; s.tr.fromWant = !strcmp(sc.name, "ground") || !strcmp(sc.name, "rboost") ? GROUND : !strcmp(sc.name, "wall") || !strcmp(sc.name, "rwall") ? WALL : AIR; s.tr.select(sc.d, sc.r); Car c; Ball ball; float p = 0, y = 0, ro = 0, left = -1; int hits = 0; Input in;
        bool miss = !strcmp(sc.name, "miss");
        for (int i = 0; i < 120 * 90; i++) {
            in = Input{c.pos, c.vel, c.b, p, y, ro, c.pos.z < 20, 1 / 120.f, ball.pos, ball.vel}; if (!strcmp(sc.name, "rscore") && s.tr.controlled && s.tr.clock() > .1f) in.wheels = 4; Output o; s.tr.tick(in, o);
            hits += !!(s.tr.events & EV_SUCCESS);
            memmove(s.trail, s.trail + 1, sizeof s.trail - sizeof s.trail[0]); s.trail[23][0] = y; s.trail[23][1] = p;
            if (left < 0 && (s.tr.events & sc.stopEvent) && ((strcmp(sc.name, "pass") && strcmp(sc.name, "settle")) || s.tr.setup == Trainer::LOW) && (strcmp(sc.name, "rscore") || s.tr.gotReset) && (miss || hits >= 2 || isHold(sc.d) || freeRoll(sc.d))) left = sc.after;
            else if (left >= 0 && (left -= 1 / 120.f) < 0) break;
            if (left == 0) break;
            apply(o, c, ball);
            float k = miss && hits >= 4 ? -1.f : 1.f, ang = .35f * std::sin(i * .02f);
            p = k * (s.tr.guidePitch * std::cos(ang) + s.tr.guideYaw * std::sin(ang)); y = k * (s.tr.guideYaw * std::cos(ang) - s.tr.guidePitch * std::sin(ang)); ro = sc.d == MATCH ? s.tr.guideRoll : (float)s.tr.required();
            c.step(p, y, ro, s.tr.phase == Trainer::LIVE && dot(s.tr.wantedAccel(in), c.b.f) > 529, 1 / 120.f); if (isBall(sc.d)) ball.step(c, 1 / 120.f);
        }
        s.in = in; V3 look = sc.d == GATES ? norm(s.tr.gate.pos - in.pos) : isBall(sc.d) ? norm(in.ball - in.pos + V3{0, 0, -60}) : V3{0, 1, 0};
        float dist = isHold(sc.d) ? 900.f : 290.f; s.cam.f = norm(look * dist + V3{0, 0, -110}); s.cam.pos = in.pos - look * dist + V3{0, 0, 110};
        s.cam.r = norm(cross({0, 0, 1}, s.cam.f)); s.cam.u = cross(s.cam.f, s.cam.r); s.running = true;
        shot(sc.name, [&] { arena(s); Opts o; Hud(ImGui::GetBackgroundDrawList(), s, fs, fb, 1, {float(PW), float(PH)}).draw(o); });
        if (!strcmp(sc.name, "miss")) for (int i = 0; i < 2; i++) shot("menu", [&] { Opts o; o.coach = false; o.drill = SCORE; o.start = GROUND; o.rank = DIAMOND; ImGui::SetNextWindowPos({60, 40}); ImGui::SetNextWindowSize({640, 1000});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.08f, .10f, .13f, 1)); ImGui::Begin("BakkesMod settings"); settingsPage(s, o, fb, [](auto, auto) {}, [](auto) {}); ImGui::End(); ImGui::PopStyleColor(); });
    }
    auto snd = makeSounds(); std::vector<short> pcm; auto put = [&](int i, float pitch, float gap) { size_t n = size_t(gap * SR); for (size_t k = 0; k < n; k++) for (int ch : {0, 1}) { size_t j = size_t(k * pitch) * 2 + ch; pcm.push_back(short((j < snd[i].size() ? snd[i][j] : 0) * 26000)); } };
    put(S_COUNT, 1, .33f); put(S_COUNT, 1, .33f); put(S_GO, 1, .6f); put(S_LEFT, 1, .7f); put(S_RIGHT, 1, .7f); put(S_SOON, 1, .3f); put(S_SOON, 1, .5f); put(S_BEAT, 1, .4f); put(S_BEAT, 1, .6f);
    put(S_LOCK, 1, .1f); put(S_HOLD, 1.12f, .1f); put(S_HOLD, 1.25f, .1f); put(S_HOLD, 1.37f, .1f); for (int i = 1; i <= 4; i++) put(S_HIT, comboPitch(i), .5f); put(S_MILESTONE, 1, .8f); put(S_FAIL, 1, .7f); put(S_LEVELUP, 1, 1.2f);
    std::ofstream w("build/sounds.wav", std::ios::binary); auto u32 = [&](unsigned v) { w.write((char*)&v, 4); }; auto u16 = [&](unsigned short v) { w.write((char*)&v, 2); }; unsigned n = unsigned(pcm.size() * 2);
    w.write("RIFF", 4); u32(36 + n); w.write("WAVEfmt ", 8); u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16); w.write("data", 4); u32(n); w.write((char*)pcm.data(), n);
    float peak = 0; for (auto& c : snd) for (float v : c) peak = std::max(peak, std::fabs(v)); printf("peak sample %.2f\n", peak);
}
