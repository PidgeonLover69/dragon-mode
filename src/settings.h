// DragonMode.ini beside the plugin's other files. Written with comments when it is missing, read again when it is saved,
// changed line by line when the menu changes something.
#pragma once
#include <cstdint>
#include <string>

namespace settings {
struct Values {
    int menuKey = 0x2E, dragonKey = 0x23;             // Delete, End
    int menuPad = 0x0108, dragonPad = 0x0102;         // LB + D-pad right, LB + D-pad down
    float size = 15, speed = 100, turning = 100;
    bool keepsHeight = true, avoidsHouses = true, landsByItself = true, forwardClimbs = false;
    float fireReach = 100, fireHeat = 100, fireThickness = 100, fireLight = 100, groundBurns = 14;
    bool carsBlowUp = true;
    int flameStyle = 2, flameTurn = 0;
    float gust = 100;
    int gustShape = 0;
    float sound = 70, shake = 100, cameraDistance = 100;
    int police = 1;
    bool peopleRun = true, canBeHurt = false;
    bool numbers = true, buttonLine = true;
    bool measure = false;
};
extern Values now;
extern bool firstStart;      // there was no file yet
std::wstring folder();       // ...\DragonMode\ with the backslash
void look(double t);         // reads the file when it is new
void touch();                // something in now was changed by the menu: it is saved a second later
void save();
std::string trouble();       // what the file says that cannot be used, once; empty when all is well
}  // namespace settings
