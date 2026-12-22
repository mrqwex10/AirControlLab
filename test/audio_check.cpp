#include "../src/audio.h"
#include <cstdio>
int main(int n, char**) { if (n > 1) CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // the game may already use this mode
    acl::Audio a; bool ok = a.init(); a.volume(0); a.play(acl::S_HIT, 1.2f); Sleep(200); printf("audio init %s, module %s\n", ok ? "ok" : "FAILED", GetModuleHandleA("xaudio2_9.dll") ? "xaudio2_9.dll" : "other"); return !ok; }
