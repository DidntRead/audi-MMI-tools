// swipe.h - the MMI touch pad's strokes as D-pad swipes (pure, tests/test_swipe.cpp).
//
// aa_hmi forwards the touch pad on the AA screen as finger down / move / up
// with screen-scaled coordinates (ctrl "T D|M|U", README.md). A stroke is a
// swipe when its dominant axis covers at least min_px, is clearly the
// dominant one (ratio), and the stroke lasted at most max_ms; anything else,
// a tap included, gives nothing. One swipe = one D-pad step.
#ifndef ANDROID_AUTO_SWIPE_H
#define ANDROID_AUTO_SWIPE_H

#include "types.h"

namespace swipe {

enum class Dir : u8 { None, Up, Down, Left, Right };

inline const char *dir_name(Dir d)
{
	switch (d) {
	case Dir::Up:    return "up";
	case Dir::Down:  return "down";
	case Dir::Left:  return "left";
	case Dir::Right: return "right";
	default:         return "none";
	}
}

struct Config {
	i32  min_px_x = 120;   // horizontal swipe: at least this far (screen px, 800 wide)
	i32  min_px_y = 70;    // vertical swipe (480 high)
	i32  ratio_x10 = 15;   // dominant axis >= 1.5x the other
	u32  max_ms = 1000;    // longer strokes are drags, ignored
	bool flip_x = false;   // the unit reports x mirrored
	bool flip_y = false;
};

// One stroke's outcome, for the log line.
struct Stroke {
	Dir dir = Dir::None;
	i32 dx = 0, dy = 0;   // end - start, after flips (y grows downwards)
	u32 ms = 0;
	u32 moves = 0;
	bool ended = false;   // an up closed it (false: no stroke was open)
};

class Detector {
public:
	explicit Detector(const Config &c = Config()) : cfg_(c) {}

	void down(i32 x, i32 y, u32 now_ms)
	{
		open_ = true;
		x0_ = x1_ = x;
		y0_ = y1_ = y;
		t0_ = now_ms;
		moves_ = 0;
	}

	void move(i32 x, i32 y)
	{
		if (!open_)
			return;
		x1_ = x;
		y1_ = y;
		moves_++;
	}

	// Ends the stroke at (x, y); x/y < 0: keep the last move's point.
	Stroke up(i32 x, i32 y, u32 now_ms)
	{
		Stroke s;
		if (!open_)
			return s;
		open_ = false;
		if (x >= 0 && y >= 0) {
			x1_ = x;
			y1_ = y;
		}
		s.ended = true;
		s.dx = (x1_ - x0_) * (cfg_.flip_x ? -1 : 1);
		s.dy = (y1_ - y0_) * (cfg_.flip_y ? -1 : 1);
		s.ms = now_ms - t0_;
		s.moves = moves_;
		s.dir = classify(s.dx, s.dy, s.ms);
		return s;
	}

	bool open() const { return open_; }

	Dir classify(i32 dx, i32 dy, u32 ms) const
	{
		if (ms > cfg_.max_ms)
			return Dir::None;
		i32 ax = dx < 0 ? -dx : dx;
		i32 ay = dy < 0 ? -dy : dy;
		if (ax * 10 >= ay * cfg_.ratio_x10 && ax >= cfg_.min_px_x)
			return dx > 0 ? Dir::Right : Dir::Left;
		if (ay * 10 >= ax * cfg_.ratio_x10 && ay >= cfg_.min_px_y)
			return dy > 0 ? Dir::Down : Dir::Up;
		return Dir::None;
	}

private:
	Config cfg_;
	bool open_ = false;
	i32 x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0;
	u32 t0_ = 0;
	u32 moves_ = 0;
};

} // namespace swipe

#endif
