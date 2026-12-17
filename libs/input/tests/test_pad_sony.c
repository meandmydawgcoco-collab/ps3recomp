/* pad_sony_win.h's report reading and device-path matching, w/o a controller: Windows only (xinput.h's types) */
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <string.h>
#define SONY_PARSE_ONLY
#include "../pad_sony_win.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    unsigned char r[78];
    XINPUT_STATE s;

    /* DualShock 4 over USB: sticks centred, Cross + Options + d-pad right, L2 half */
    memset(r, 0, sizeof r);
    r[0] = 0x01; r[1] = 128; r[2] = 128; r[3] = 128; r[4] = 128;
    r[5] = 0x20 | 2; r[6] = 0x20; r[7] = 0; r[8] = 128; r[9] = 0;
    CHECK(sony_parse(r, 64, 0, &s));
    CHECK(s.Gamepad.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_DPAD_RIGHT));
    CHECK(s.Gamepad.bLeftTrigger == 128 && s.Gamepad.bRightTrigger == 0);
    CHECK(s.Gamepad.sThumbLX == 0 && s.Gamepad.sThumbLY >= -256 && s.Gamepad.sThumbLY <= 256);   /* centred: inside any dead zone */

    /* left stick full up-left, right stick full down-right; d-pad none (8) */
    r[1] = 0; r[2] = 0; r[3] = 255; r[4] = 255; r[5] = 8; r[6] = 0;
    CHECK(sony_parse(r, 64, 0, &s));
    CHECK(s.Gamepad.wButtons == 0);
    CHECK(s.Gamepad.sThumbLX == -32768 && s.Gamepad.sThumbLY == 32767);   /* up is positive in XInput */
    CHECK(s.Gamepad.sThumbRX == 32767 && s.Gamepad.sThumbRY == -32768);

    /* DualShock 4 over Bluetooth, full report 0x11: Triangle + L1 + touchpad */
    memset(r, 0, sizeof r);
    r[0] = 0x11; r[3] = 128; r[4] = 128; r[5] = 128; r[6] = 128; r[7] = 0x80 | 8; r[8] = 0x01; r[9] = 0x02; r[10] = 255;
    CHECK(sony_parse(r, 78, 0, &s));
    CHECK(s.Gamepad.wButtons == (XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_BACK));
    CHECK(s.Gamepad.bLeftTrigger == 255);

    /* DualSense over USB: L2 R2 come before the buttons; Circle + R3 + d-pad up-left */
    memset(r, 0, sizeof r);
    r[0] = 0x01; r[1] = 128; r[2] = 128; r[3] = 128; r[4] = 128; r[5] = 10; r[6] = 200;
    r[8] = 0x40 | 7; r[9] = 0x80; r[10] = 0;
    CHECK(sony_parse(r, 64, 1, &s));
    CHECK(s.Gamepad.wButtons == (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_RIGHT_THUMB | XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT));
    CHECK(s.Gamepad.bLeftTrigger == 10 && s.Gamepad.bRightTrigger == 200);

    /* DualSense over Bluetooth, full report 0x31: one byte later; Square + Create */
    memset(r, 0, sizeof r);
    r[0] = 0x31; r[2] = 128; r[3] = 128; r[4] = 128; r[5] = 128; r[6] = 0; r[7] = 77;
    r[9] = 0x10 | 8; r[10] = 0x10;
    CHECK(sony_parse(r, 78, 1, &s));
    CHECK(s.Gamepad.wButtons == (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_BACK));
    CHECK(s.Gamepad.bRightTrigger == 77);

    /* DualSense over Bluetooth, short report 0x01 (10 bytes): DS4's layout */
    memset(r, 0, sizeof r);
    r[0] = 0x01; r[1] = 128; r[2] = 128; r[3] = 128; r[4] = 128; r[5] = 0x20 | 4; r[8] = 5; r[9] = 6;
    CHECK(sony_parse(r, 10, 1, &s));
    CHECK(s.Gamepad.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_DOWN));
    CHECK(s.Gamepad.bLeftTrigger == 5 && s.Gamepad.bRightTrigger == 6);

    /* other reports and short ones are skipped */
    r[0] = 0x05; CHECK(!sony_parse(r, 64, 0, &s));
    r[0] = 0x01; CHECK(!sony_parse(r, 5, 0, &s));

    /* device paths */
    CHECK(sony_kind(L"\\\\?\\HID#VID_054C&PID_09CC&MI_03#7&1a2b3c&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}") == 1);
    CHECK(sony_kind(L"\\\\?\\hid#vid_054c&pid_0ce6&mi_03#8&xx&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}") == 2);
    CHECK(sony_kind(L"\\\\?\\HID#{00001124-0000-1000-8000-00805f9b34fb}_VID&0002054c_PID&05c4#9&yy&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}") == 1);
    CHECK(sony_kind(L"\\\\?\\HID#{00001124-0000-1000-8000-00805f9b34fb}_VID&0002054c_PID&0df2#9&yy&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}") == 2);
    CHECK(sony_kind(L"\\\\?\\HID#VID_054C&PID_0268#x") == 0);      /* a DualShock 3: not this */
    CHECK(sony_kind(L"\\\\?\\HID#VID_045E&PID_028E#x") == 0);      /* an Xbox 360 pad */
    CHECK(sony_kind(L"\\\\?\\HID#VID_0B05&PID_1B4C&MI_05#x") == 0); /* the ROG Ally's */

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
