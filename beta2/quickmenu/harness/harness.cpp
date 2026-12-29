// Draws a stand-in game picture and the quick menu over it, saves a screenshot. Not part of the game.
#include "ps2_runtime.h"
#include "host/quickmenu_ui.h" // build with -I<ps2xRuntime>/src/lib
#include "raylib.h"
#include <cstdlib>
#include <cstdint>
#include <string>
void spu2AudioSetVolume(int) {}
uint16_t ps2HostButtonsDown() { return 0; }
int main()
{
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1280, 800, "quick menu harness");
    SetTargetFPS(60);
    PS2Runtime rt;
    if (!std::getenv("NO_HOOK")) quickmenu::setGraphicsHook([](const char *, const char *) {});
    Image img = GenImageGradientLinear(1280, 800, 45, Color{30, 90, 170, 255}, Color{230, 150, 60, 255});
    Texture2D tex = LoadTextureFromImage(img);
    while (!WindowShouldClose() && GetTime() < 3.0)
    {
        BeginDrawing();
        DrawTexture(tex, 0, 0, WHITE);
        DrawText("(stand-in for the game picture)", 40, 760, 20, WHITE);
        quickmenu::frame(rt);
        EndDrawing();
    }
    CloseWindow();
}
