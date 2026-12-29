// Screenshot harness stand-in for the runtime: only what quickmenu_ui.cpp calls.
#pragma once
class PS2Runtime
{
public:
    void setGamePaused(bool p) { paused = p; }
    void requestStop() { stop = true; }
    bool paused = false, stop = false;
};
