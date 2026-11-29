// buttons.h - the unit's knobs and buttons as events, decoded from
// /dev/ipc/ch8 (the protocol: src/common/buttons/README.md).
//
// A ch8 message is the state of every control at once: knob bytes carry the
// detents turned since the last message, buttons are bits that stay set while
// held. Decoder keeps the previous button state and turns each message into
// events: Press / Release per button bit, Turn per knob byte and per click
// of a steering wheel roller, Wheel for the wheel's other keys, Touch for the
// touch pad's messages (decoded: Pad), Power when byte 15 (the motorised
// screen) changes.
//
// Pure (no car APIs), tested on the host (tests/test_buttons.cpp). hub.h
// hands the events to any number of observers.
#ifndef BUTTONS_BUTTONS_H
#define BUTTONS_BUTTONS_H

#include "ch8.h"
#include "types.h"

#include <string>
#include <vector>

namespace buttons {

// A physical control. A knob turns and can be pressed.
enum class Key : u8 {
	None,           // Power events
	MainKnob,       // turn: + clockwise (right), - anticlockwise; press
	VolumeKnob,     // turn: + up, - down; press (mute and unmute alike)
	Radio,
	Media,
	Tel,
	Nav,
	Car,
	Next,           // >>|
	Prev,           // |<<
	SoftTopLeft,
	SoftBottomLeft,
	SoftTopRight,
	SoftBottomRight,
	Back,
	Menu,
	TouchPad,
	WheelVolume,    // the steering wheel's volume roller (MFL code 0x12): turn, + up
	WheelRoller,    // the wheel's other roller (MFL code 0x06, not seen on this car): turn
	WheelKey,       // any other wheel key (Wheel event: code, raw event nibble)
	Unknown,        // a control bit no table entry names (byte, mask)
};

enum class Action : u8 {
	Press,
	Release,
	Turn,           // detents (signed)
	Touch,          // a touch pad message: `pad` says what (README.md, "Touch pad")
	Power,          // byte 15 changed: the motorised screen, 02 = out, 03 / 00 = folding away (ignition off)
	Wheel,          // a steering wheel key: `code`, `event` (the raw nibble; press/hold/release open)
};

// What a touch pad message (byte 27, the subfunction) reports.
enum class Pad : u8 {
	Other,          // a subfunction not decoded: `code` = byte 27
	Down,           // CA: finger down at x, y (0-255)
	Up,             // CB: finger up
	KeyPress,       // 30: virtual key `code` pressed (pad_key_name)
	KeyRelease,     // 31
	KeyEnter,       // 3D: finger moved onto virtual key `code`
	KeyLeave,       // 3E
	Tap,            // D3 00
	DoubleTap,      // D3 01
	Scroll,         // 38: direction `code` 1-8 (N .. NW, dir_name)
	Slider,         // 48: axis `code` 1-4, signed step in `x`
	Border,         // 39: border status `code` 0-8 (CENTER, N .. NW)
	Abs,            // C5: position x, y while the finger moves
	Rel,            // C6: relative motion x, y (signed)
	Char,           // C7: a recognised character (layout open: raw bytes in touch[])
	Mode,           // C4: the recognizer mode now is `code` (the answer to set_mode)
	Language,       // C2: the recognizer language (5 chars in touch[1..])
	Setting,        // C1 / C8: a generic setting
};

// The pad's recognizer modes (README.md, "What each mode reports"). The HMI
// sets one per screen; an app sets its own with pad_mode_cmd (Hub::set_pad_mode).
enum PadMode : u8 {
	kPadModeOff = 0,
	kPadModeDirections = 6,     // the 9 direction keys, relative motion, tap
	kPadModePresets = 9,        // the six preset keys KEY1-KEY6 (the HMI's radio screen)
	kPadModeWriting = 11,       // 11, 12, 13: positions while moving, a character after, tap
	kPadModeWriting2 = 12,
	kPadModeWriting3 = 13,
	kPadModeSlider = 17,        // the direction keys, the 2D slider (axes 3, 4), tap
	kPadModeMap = 18,           // like 17; the HMI's map screen
};

// True for the modes the pad takes (MMI3GApplication passes on 6, 9, 10-13,
// 16-18; 10 and 16 got no answer on the car).
bool pad_mode_known(int mode);
// The HMI's "set recognizer mode" command (10 bytes, written to ch8):
// 22 00 00 00 00 00 02 00 C4 <mode>. Returns the length, 0 if size < 10.
int pad_mode_cmd(int mode, u8 *out, int size);

constexpr int kTouchMax = 6;

struct Event {
	Key key = Key::None;
	Action action = Action::Press;
	i32 detents = 0;        // Turn
	u8 byte = 0, mask = 0;  // Press / Release: where the bit is
	u8 power = 0;           // Power: the new byte 15
	u8 touch_len = 0;       // Touch: bytes after byte 26 (byte 27 = the subfunction)
	u8 touch[kTouchMax] = {};
	Pad pad = Pad::Other;   // Touch: what it is
	u8 code = 0;            // Touch: key / direction / axis / mode; Wheel: the MFL key code
	u8 event = 0;           // Wheel: the event nibble
	i32 x = 0, y = 0;       // Touch: position (Down, Abs), motion (Rel), step (Slider: x)
	u32 ms = 0;             // when it arrived (the caller's clock)
};

// The message layout.
constexpr int kSourceByte = 16;                  // 1 / 2 panel only, 3 steering wheel, 0 both
constexpr int kWheelCodeByte = 23;               // 23, 24: wheel key codes (00 none, 22 NO_KEY)
constexpr int kWheelEventByte = 25;              // low nibble for byte 23, high for byte 24
constexpr int kPadSubByte = 27;                  // touch pad: the subfunction
constexpr int kMsgBytes = CH8_MSG_BYTES;         // a plain message; touch pad ones are 29-33
constexpr int kControlBytes = CH8_CONTROL_BYTES; // 0-13: buttons and knobs
constexpr int kKindByte = CH8_KIND_BYTE;         // 01 = controls, 02 = touch pad / extra bytes
constexpr int kPowerByte = CH8_POWER_BYTE;       // 02 while running

class Decoder {
public:
	// Appends the events of buf[0..n) to out. Short messages (< 16 bytes)
	// give nothing.
	void decode(const u8 *buf, int n, u32 ms, std::vector<Event> &out);
	// Forget the held buttons and the power state.
	void reset();

	// Bits held now, per control byte (knob bytes always 0).
	u8 held(int byte) const { return byte >= 0 && byte < kControlBytes ? held_[byte] : 0; }

private:
	u8 held_[kControlBytes] = {};
	u8 power_ = 0;          // 0 = not seen yet
};

// "main knob", "BACK", ...
const char *key_name(Key k);
const char *action_name(Action a);
// "KEY1".."KEY6", "CENTER", "N" .. "NW"; nullptr for another code.
const char *pad_key_name(int code);
// 0-8: "CENTER", "N" .. "NW"; "?" otherwise.
const char *dir_name(int v);
// "main knob turn +2", "BACK press", "unknown b9 0x10 press", "wheel volume turn +1",
// "wheel key 0x05 event 1", "pad down x=132 y=198", "pad key enter KEY6",
// "pad slider 3 -1", "pad mode 18", "power 03".
std::string describe(const Event &e);

// Pad position updates (Abs, Rel): many per stroke, keep them out of logs.
inline bool is_pad_motion(const Event &e)
{
	return e.action == Action::Touch && (e.pad == Pad::Abs || e.pad == Pad::Rel);
}

// A main knob click: the press that starts things in a menu.
inline bool is_knob_press(const Event &e)
{
	return e.key == Key::MainKnob && e.action == Action::Press;
}

// Which key a button bit is: Key::Unknown if no table entry names it.
Key key_of(int byte, int mask);

} // namespace buttons

#endif
