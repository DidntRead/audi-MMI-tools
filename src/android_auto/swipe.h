// swipe.h - the MMI touch pad's strokes as D-pad swipes (pure, tests/test_swipe.cpp).
//
// aa_hmi forwards the touch pad on the AA screen (MAP_PANNING recognizer
// mode) as finger down / move / up with screen-scaled coordinates (ctrl
// "T D|M|U", README.md). How the pad reports moves is not known for sure:
// segments (start -> end), absolute points (start == end) or relative
// deltas, and it may send no down or up at all. So a move with no stroke
// open starts one at the move's start, the travel is the sum of the moves'
// own deltas (or, when those are all zero, the last point minus the
// first), and a stroke with no up ends after idle_ms without events.
//
// A stroke is a swipe when its dominant axis covers at least min_px, is
// clearly the dominant one (ratio), and the stroke lasted at most max_ms;
// anything else, a tap included, gives nothing. One swipe = one D-pad step.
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
	u32  idle_ms = 300;    // a stroke with no up ends this long after its last event
	bool flip_x = false;   // the unit reports x mirrored
	bool flip_y = false;
};

// One stroke's outcome, for the log line.
struct Stroke {
	Dir  dir = Dir::None;
	i32  dx = 0, dy = 0;     // travel, after flips (y grows downwards)
	u32  ms = 0;
	u32  moves = 0;
	bool ended = false;      // a stroke was closed (false: none was open)
	bool by_segments = false; // dx/dy from the moves' own deltas, not end - start
	bool by_idle = false;    // closed by the idle timeout, not an up
	bool had_down = false;   // it began with a down, not a move
};

class Detector {
public:
	static constexpr i32 kMaxCoord = 4096;   // screen-scaled points are well below this

	explicit Detector(const Config &c = Config()) : cfg_(c) {}

	void down(i32 x, i32 y, u32 now_ms)
	{
		start(x, y, now_ms);
		had_down_ = true;
	}

	// A move from (x1, y1) to (x2, y2).
	void move(i32 x1, i32 y1, i32 x2, i32 y2, u32 now_ms)
	{
		if (!open_) {
			start(x1, y1, now_ms);
			had_down_ = false;
		}
		ax1_ = x2;
		ay1_ = y2;
		sdx_ += x2 - x1;
		sdy_ += y2 - y1;
		last_ = now_ms;
		moves_++;
	}

	// Ends the stroke at (x, y); a point off the screen (x/y < 0, or the
	// ~32600 the touch pad's release reports) keeps the last point.
	Stroke up(i32 x, i32 y, u32 now_ms)
	{
		if (!open_)
			return Stroke();
		if (x >= 0 && y >= 0 && x < kMaxCoord && y < kMaxCoord) {
			ax1_ = x;
			ay1_ = y;
		}
		last_ = now_ms;
		return finish(false);
	}

	// Ends a stroke idle_ms after its last event (no up came).
	Stroke idle(u32 now_ms)
	{
		if (!open_ || now_ms - last_ < cfg_.idle_ms)
			return Stroke();
		return finish(true);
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
	void start(i32 x, i32 y, u32 now_ms)
	{
		open_ = true;
		ax0_ = ax1_ = x;
		ay0_ = ay1_ = y;
		sdx_ = sdy_ = 0;
		t0_ = last_ = now_ms;
		moves_ = 0;
	}

	Stroke finish(bool by_idle)
	{
		Stroke s;
		open_ = false;
		s.ended = true;
		s.by_idle = by_idle;
		s.had_down = had_down_;
		s.by_segments = sdx_ != 0 || sdy_ != 0;
		i32 dx = s.by_segments ? sdx_ : ax1_ - ax0_;
		i32 dy = s.by_segments ? sdy_ : ay1_ - ay0_;
		s.dx = dx * (cfg_.flip_x ? -1 : 1);
		s.dy = dy * (cfg_.flip_y ? -1 : 1);
		s.ms = last_ - t0_;
		s.moves = moves_;
		s.dir = classify(s.dx, s.dy, s.ms);
		return s;
	}

	Config cfg_;
	bool open_ = false;
	bool had_down_ = false;
	i32 ax0_ = 0, ay0_ = 0, ax1_ = 0, ay1_ = 0;   // first and last absolute point
	i32 sdx_ = 0, sdy_ = 0;                       // sum of the moves' own deltas
	u32 t0_ = 0, last_ = 0;
	u32 moves_ = 0;
};

} // namespace swipe

#endif
