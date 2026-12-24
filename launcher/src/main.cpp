// Budokai 3 (Recomp) launcher: the installer and the start screen in one program.
// See launcher/README.md and the Beta 1 design spec.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/steam.h"
#include "core/util.h"
#include "raylib.h"
#include "ui/app.h"
#include "ui/ui.h"

int main(int argc, char** argv) {
    std::vector<std::string> args(argv, argv + argc);
    if (argc > 1 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0)) {
        std::printf("Budokai 3 (Recomp) launcher %s\n"
                    "Starts setup on the first run, then the game. Hold Select (or B) while it starts for the start screen.\n"
                    "Program folder: %s\nData folder:    %s\n",
                    b3::program_version().c_str(), b3::program_dir().c_str(), b3::data_dir().c_str());
        return 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--version") == 0) {
        std::printf("%s\n", b3::program_version().c_str());
        return 0;
    }
    b3ui::Ui ui;
    ui.init();
    b3ui::App app(ui, args);
    // Developer screenshots: B3L_SCREEN=<name> B3L_SHOT=<file.png> renders one screen and quits.
    const char* shot = std::getenv("B3L_SHOT");
    const char* screen = std::getenv("B3L_SCREEN");
    const int shot_frames = std::getenv("B3L_SHOT_FRAMES") ? std::atoi(std::getenv("B3L_SHOT_FRAMES")) : 20;
    if (screen) app.debug_screen(screen);
    else app.begin();
    int frames = 0;
    for (;;) {
        if (WindowShouldClose() && app.on_close_request()) break;
        ui.begin_frame();
        app.frame();
        ui.end_frame();
        frames++;
        if (shot && frames == shot_frames) {
            Image img = LoadImageFromScreen();
            ExportImage(img, shot);
            UnloadImage(img);
            break;
        }
        if (app.wants_quit() || app.wants_game()) break;
    }
    const bool game = app.wants_game() && !shot;
    const bool debug = app.debug_mode();
    ui.shutdown();
    if (game) {
        std::string err;
        b3::exec_game(debug, &err);  // only returns on failure
        std::fprintf(stderr, "budokai3-launcher: %s\n", err.c_str());
        return 1;
    }
    return 0;
}
