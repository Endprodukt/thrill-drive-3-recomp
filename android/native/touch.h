// The touch screen as a gamepad, and the app's coming and going (touch.cpp).
#pragma once

class PS2Runtime;

// every frame before the devices are read; menuOpen: the options menu is on the screen, a finger is its mouse then
void td3TouchFrame(PS2Runtime &runtime, bool menuOpen, bool loading);
