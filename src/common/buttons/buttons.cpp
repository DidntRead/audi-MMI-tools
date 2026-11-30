// buttons.cpp - see buttons.h.
#include "buttons.h"

#include <cstdio>

namespace buttons {

namespace {

// Every button bit named on the car (README.md, "The table").
struct Bit {
	int bit;        // ch8.h CH8_KEY(byte, mask)
	Key key;
};
constexpr Bit kBits[] = {
	{CH8_RADIO, Key::Radio},
	{CH8_MEDIA, Key::Media},
	{CH8_TEL, Key::Tel},
	{CH8_NAV, Key::Nav},
	{CH8_CAR, Key::Car},
	{CH8_NEXT, Key::Next},
	{CH8_SOFT_TOP_LEFT, Key::SoftTopLeft},
	{CH8_SOFT_BOTTOM_LEFT, Key::SoftBottomLeft},
	{CH8_PREV, Key::Prev},
	{CH8_SOFT_TOP_RIGHT, Key::SoftTopRight},
	{CH8_SOFT_BOTTOM_RIGHT, Key::SoftBottomRight},
	{CH8_BACK, Key::Back},
	{CH8_MAIN_KNOB_PRESS, Key::MainKnob},
	{CH8_VOLUME_KNOB_PRESS, Key::VolumeKnob},
	{CH8_MENU, Key::Menu},
};

// The knob bytes: detents since the last message, never button bits.
struct Knob {
	u8 byte;
	Key key;
	i32 sign;
};
constexpr Knob kKnobs[] = {
	{6, Key::MainKnob, +1},
	{7, Key::MainKnob, -1},
	{4, Key::VolumeKnob, +1},
	{5, Key::VolumeKnob, -1},
};

bool is_knob_byte(int i)
{
	return i >= 4 && i <= 7;
}

Event button(Key k, Action a, int byte, int mask, u32 ms)
{
	Event e;
	e.key = k;
	e.action = a;
	e.byte = (u8)byte;
	e.mask = (u8)mask;
	e.ms = ms;
	return e;
}

// MFL codes 0x06 and 0x12 are rollers (0x822B0FC): signed ticks in the
// event nibble. 0x12 is the volume roller (hello7's guided run).
constexpr u8 kRollerVolume = 0x12;
constexpr u8 kRollerOther = 0x06;
constexpr u8 kWheelNoKey = 0x22;

i32 nibble_ticks(u8 ev)
{
	return ev > 8 ? (i32)ev - 16 : (i32)ev;
}

int at(const u8 *buf, int n, int i)
{
	return i < n ? buf[i] : 0;
}

// The touch pad's subfunction (byte 27) and its data, as the KeyPanel reads
// them (0x8227B5C).
void decode_pad(const u8 *buf, int n, Event &e)
{
	int sub = at(buf, n, kPadSubByte), a = at(buf, n, 28), b = at(buf, n, 29);

	e.code = (u8)a;
	switch (sub) {
	case 0xca: e.pad = Pad::Down; e.x = a; e.y = b; break;
	case 0xcb: e.pad = Pad::Up; e.code = 0; break;
	case 0x30: e.pad = Pad::KeyPress; break;
	case 0x31: e.pad = Pad::KeyRelease; break;
	case 0x3d: e.pad = Pad::KeyEnter; break;
	case 0x3e: e.pad = Pad::KeyLeave; break;
	case 0xd3:
		e.pad = a == 0 ? Pad::Tap : a == 1 ? Pad::DoubleTap : Pad::Other;
		if (e.pad == Pad::Other)
			e.code = (u8)sub;
		break;
	case 0x38: e.pad = Pad::Scroll; break;
	case 0x48: e.pad = Pad::Slider; e.x = (i8)b; break;
	case 0x39: e.pad = Pad::Border; break;
	case 0xc5: e.pad = Pad::Abs; e.x = a; e.y = b; break;
	case 0xc6: e.pad = Pad::Rel; e.x = (i8)a; e.y = (i8)b; break;
	case 0xc7: e.pad = Pad::Char; break;
	case 0xc4: e.pad = Pad::Mode; break;
	case 0xc2: e.pad = Pad::Language; e.code = 0; break;
	case 0xc1: case 0xc8: e.pad = Pad::Setting; break;
	default: e.pad = Pad::Other; e.code = (u8)sub; break;
	}
}

const char *const kDirs[] = {"CENTER", "N", "NE", "E", "SE", "S", "SW", "W", "NW"};

} // namespace

const char *dir_name(int v)
{
	return v >= 0 && v < 9 ? kDirs[v] : "?";
}

const char *pad_key_name(int code)
{
	switch (code) {
	case 0x37: return "KEY1";
	case 0x3d: return "KEY2";
	case 0x39: return "KEY3";
	case 0x3a: return "KEY4";
	case 0x3b: return "KEY5";
	case 0x3c: return "KEY6";
	default:
		return code >= 0x50 && code <= 0x58 ? kDirs[code - 0x50] : nullptr;
	}
}

bool pad_mode_known(int mode)
{
	switch (mode) {
	case 0: case 6: case 9: case 11: case 12: case 13: case 17: case 18:
		return true;
	default:
		return false;
	}
}

int pad_mode_cmd(int mode, u8 *out, int size)
{
	if (size < 10)
		return 0;
	for (int i = 0; i < 10; i++)
		out[i] = 0;
	out[0] = 0x22;          // 0x822695C: every write to the panel starts so
	out[6] = 0x02;          // the touch pad
	out[8] = 0xc4;          // set recognizer mode
	out[9] = (u8)mode;
	return 10;
}

Key key_of(int byte, int mask)
{
	for (const Bit &b : kBits)
		if (b.bit == CH8_KEY(byte, mask))
			return b.key;
	return Key::Unknown;
}

void Decoder::reset()
{
	for (u8 &h : held_)
		h = 0;
	power_ = 0;
}

void Decoder::decode(const u8 *buf, int n, u32 ms, std::vector<Event> &out)
{
	if (n <= kPowerByte)
		return;
	bool touch = buf[kKindByte] == 0x02;
	u8 src = buf[kSourceByte];

	// Buttons: the change against the held state, releases first. A touch
	// pad message carries no button state (its control bytes are zero even
	// while a button is held), so it doesn't release anything. Byte 16 is
	// no filter here: the car can send 03 in every message, panel presses
	// included (README.md, "Steering wheel").
	if (!touch) {
		for (int i = 0; i < kControlBytes; i++) {
			if (is_knob_byte(i))
				continue;
			u8 now = buf[i], was = held_[i];
			for (int bit = 0; bit < 8; bit++) {
				int m = 1 << bit;
				if ((was & m) && !(now & m))
					out.push_back(button(key_of(i, m), Action::Release, i, m, ms));
			}
			for (int bit = 0; bit < 8; bit++) {
				int m = 1 << bit;
				if (!(was & m) && (now & m))
					out.push_back(button(key_of(i, m), Action::Press, i, m, ms));
			}
			held_[i] = now;
		}
	}

	for (const Knob &k : kKnobs) {
		if (buf[k.byte] == 0)
			continue;
		Event e;
		e.key = k.key;
		e.action = Action::Turn;
		e.detents = k.sign * (i32)buf[k.byte];
		e.byte = k.byte;
		e.ms = ms;
		out.push_back(e);
	}

	if (touch && n > kMsgBytes) {
		Event e;
		e.key = Key::TouchPad;
		e.action = Action::Touch;
		e.ms = ms;
		for (int i = kMsgBytes; i < n && e.touch_len < kTouchMax; i++)
			e.touch[e.touch_len++] = buf[i];
		decode_pad(buf, n, e);
		out.push_back(e);
	}

	// Steering wheel (0x822B1B4): sources 1 and 2 are the panel only. Each
	// event comes in its own message, followed by a code-00 release message.
	if (!touch && n >= kMsgBytes && src != 1 && src != 2) {
		for (int i = 0; i < 2; i++) {
			u8 code = buf[kWheelCodeByte + i];
			u8 ev = i == 0 ? buf[kWheelEventByte] & 0x0f : buf[kWheelEventByte] >> 4;
			if (code == 0 || code == kWheelNoKey)
				continue;
			Event e;
			e.ms = ms;
			e.code = code;
			e.event = ev;
			if (code == kRollerVolume || code == kRollerOther) {
				if (ev == 0)
					continue;
				e.key = code == kRollerVolume ? Key::WheelVolume : Key::WheelRoller;
				e.action = Action::Turn;
				e.detents = nibble_ticks(ev);
			} else {
				e.key = Key::WheelKey;
				e.action = Action::Wheel;
			}
			out.push_back(e);
		}
	}

	u8 p = buf[kPowerByte];
	if (p != power_) {
		// The first message only sets the baseline, unless the unit is
		// already on the way down.
		if (power_ != 0 || p != 0x02) {
			Event e;
			e.action = Action::Power;
			e.power = p;
			e.ms = ms;
			out.push_back(e);
		}
		power_ = p;
	}
}

const char *key_name(Key k)
{
	switch (k) {
	case Key::None:            return "none";
	case Key::MainKnob:        return "main knob";
	case Key::VolumeKnob:      return "volume knob";
	case Key::Radio:           return "RADIO";
	case Key::Media:           return "MEDIA";
	case Key::Tel:             return "TEL";
	case Key::Nav:             return "NAV";
	case Key::Car:             return "CAR";
	case Key::Next:            return "next track";
	case Key::Prev:            return "previous track";
	case Key::SoftTopLeft:     return "soft key top left";
	case Key::SoftBottomLeft:  return "soft key bottom left";
	case Key::SoftTopRight:    return "soft key top right";
	case Key::SoftBottomRight: return "soft key bottom right";
	case Key::Back:            return "BACK";
	case Key::Menu:            return "MENU";
	case Key::TouchPad:        return "touch pad";
	case Key::WheelVolume:     return "wheel volume";
	case Key::WheelRoller:     return "wheel roller";
	case Key::WheelKey:        return "wheel key";
	case Key::Unknown:         return "unknown";
	}
	return "?";
}

const char *action_name(Action a)
{
	switch (a) {
	case Action::Press:   return "press";
	case Action::Release: return "release";
	case Action::Turn:    return "turn";
	case Action::Touch:   return "touch";
	case Action::Power:   return "power";
	case Action::Wheel:   return "wheel";
	}
	return "?";
}

namespace {

std::string describe_pad(const Event &e)
{
	char buf[64];
	const char *k = pad_key_name(e.code);
	const char *verb = nullptr;

	switch (e.pad) {
	case Pad::Down:       std::snprintf(buf, sizeof(buf), "pad down x=%d y=%d", (int)e.x, (int)e.y); break;
	case Pad::Up:         std::snprintf(buf, sizeof(buf), "pad up"); break;
	case Pad::KeyPress:   verb = "press"; break;
	case Pad::KeyRelease: verb = "release"; break;
	case Pad::KeyEnter:   verb = "enter"; break;
	case Pad::KeyLeave:   verb = "leave"; break;
	case Pad::Tap:        std::snprintf(buf, sizeof(buf), "pad tap"); break;
	case Pad::DoubleTap:  std::snprintf(buf, sizeof(buf), "pad double tap"); break;
	case Pad::Scroll:     std::snprintf(buf, sizeof(buf), "pad scroll %s", dir_name(e.code)); break;
	case Pad::Slider:     std::snprintf(buf, sizeof(buf), "pad slider %d %+d", e.code, (int)e.x); break;
	case Pad::Border:     std::snprintf(buf, sizeof(buf), "pad border %s", dir_name(e.code)); break;
	case Pad::Abs:        std::snprintf(buf, sizeof(buf), "pad abs x=%d y=%d", (int)e.x, (int)e.y); break;
	case Pad::Rel:        std::snprintf(buf, sizeof(buf), "pad rel %+d %+d", (int)e.x, (int)e.y); break;
	case Pad::Char:       std::snprintf(buf, sizeof(buf), "pad char"); break;
	case Pad::Mode:       std::snprintf(buf, sizeof(buf), "pad mode %d", e.code); break;
	case Pad::Language:   std::snprintf(buf, sizeof(buf), "pad language"); break;
	case Pad::Setting:    std::snprintf(buf, sizeof(buf), "pad setting %d", e.code); break;
	case Pad::Other: {
		int len = std::snprintf(buf, sizeof(buf), "touch pad");
		for (int i = 0; i < e.touch_len && len < (int)sizeof(buf) - 4; i++)
			len += std::snprintf(buf + len, sizeof(buf) - len, " %02x", e.touch[i]);
		break;
	}
	}
	if (verb) {
		if (k)
			std::snprintf(buf, sizeof(buf), "pad key %s %s", verb, k);
		else
			std::snprintf(buf, sizeof(buf), "pad key %s 0x%02x", verb, e.code);
	}
	return buf;
}

} // namespace

std::string describe(const Event &e)
{
	char buf[64];

	switch (e.action) {
	case Action::Wheel:
		std::snprintf(buf, sizeof(buf), "wheel key 0x%02x event %d", e.code, e.event);
		break;
	case Action::Turn:
		std::snprintf(buf, sizeof(buf), "%s turn %+d", key_name(e.key), (int)e.detents);
		break;
	case Action::Power:
		std::snprintf(buf, sizeof(buf), "power %02x", e.power);
		break;
	case Action::Touch:
		return describe_pad(e);
	default:
		if (e.key == Key::Unknown)
			std::snprintf(buf, sizeof(buf), "unknown b%d 0x%02x %s", e.byte, e.mask,
			              action_name(e.action));
		else
			std::snprintf(buf, sizeof(buf), "%s %s", key_name(e.key), action_name(e.action));
		break;
	}
	return buf;
}

} // namespace buttons
