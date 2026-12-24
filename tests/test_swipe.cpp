// test_swipe.cpp - touch pad strokes -> D-pad swipes (src/android_auto/swipe.h).
#include "check.h"
#include "types.h"

#include "swipe.h"

using swipe::Detector;
using swipe::Dir;

// down, two segment moves, up
static Dir stroke(Detector &d, i32 x0, i32 y0, i32 x1, i32 y1, u32 ms)
{
	i32 xm = (x0 + x1) / 2, ym = (y0 + y1) / 2;
	d.down(x0, y0, 1000);
	d.move(x0, y0, xm, ym, 1000 + ms / 2);
	d.move(xm, ym, x1, y1, 1000 + ms);
	return d.up(-1, -1, 1000 + ms).dir;
}

int main()
{
	Detector d;

	// the four directions (y grows downwards)
	CHECK(stroke(d, 200, 240, 400, 240, 300) == Dir::Right);
	CHECK(stroke(d, 600, 240, 400, 250, 300) == Dir::Left);
	CHECK(stroke(d, 400, 300, 400, 200, 300) == Dir::Up);
	CHECK(stroke(d, 400, 100, 410, 200, 300) == Dir::Down);

	// a tap, a short wobble, a diagonal: nothing
	CHECK(stroke(d, 400, 240, 400, 240, 100) == Dir::None);
	CHECK(stroke(d, 400, 240, 440, 250, 200) == Dir::None);
	CHECK(stroke(d, 200, 100, 400, 260, 300) == Dir::None);

	// thresholds are inclusive; too slow is a drag, not a swipe
	CHECK(stroke(d, 0, 0, 120, 0, 300) == Dir::Right);
	CHECK(stroke(d, 0, 0, 118, 0, 300) == Dir::None);
	CHECK(stroke(d, 0, 100, 0, 30, 300) == Dir::Up);
	CHECK(stroke(d, 0, 100, 0, 32, 300) == Dir::None);
	CHECK(stroke(d, 200, 240, 400, 240, 1000) == Dir::Right);
	CHECK(stroke(d, 200, 240, 400, 240, 1002) == Dir::None);

	// absolute points (start == end): travel = last point - first
	d.down(100, 100, 0);
	d.move(200, 100, 200, 100, 100);
	d.move(300, 110, 300, 110, 200);
	swipe::Stroke s = d.up(-1, -1, 200);
	CHECK(s.ended && !s.by_segments && s.dir == Dir::Right && s.dx == 200 && s.dy == 10);
	CHECK(s.moves == 2 && s.had_down && !s.by_idle);

	// relative deltas (each move from 0,0): travel = their sum
	d.move(0, 0, 60, 2, 0);
	d.move(0, 0, 70, -3, 50);
	d.move(0, 0, 50, 1, 100);
	s = d.up(-1, -1, 120);
	CHECK(s.by_segments && !s.had_down && s.dir == Dir::Right && s.dx == 180 && s.dy == 0);

	// no up: the idle timeout ends the stroke, timed to its last event
	d.move(400, 300, 400, 250, 1000);
	d.move(400, 250, 400, 200, 1100);
	CHECK(!d.idle(1399).ended);
	s = d.idle(1400);
	CHECK(s.ended && s.by_idle && s.dir == Dir::Up && s.ms == 100 && !d.open());
	CHECK(!d.idle(5000).ended);

	// the release's own point is ignored when off the screen (the pad sends
	// ~32600 on release): a down and an up alone give no travel
	d.down(109, 191, 0);
	s = d.up(32743, 32908, 104);
	CHECK(s.ended && s.dx == 0 && s.dy == 0 && s.dir == Dir::None);

	// an up with no stroke open is nothing; a down restarts the stroke
	CHECK(!d.up(500, 100, 300).ended);
	d.down(0, 0, 0);
	d.move(0, 0, 300, 0, 50);
	d.down(500, 200, 100);
	CHECK(d.up(500, 100, 200).dir == Dir::Up);

	// mirrored axes
	swipe::Config c;
	c.flip_x = true;
	c.flip_y = true;
	Detector f(c);
	CHECK(stroke(f, 200, 240, 400, 240, 300) == Dir::Left);
	CHECK(stroke(f, 400, 300, 400, 200, 300) == Dir::Down);

	CHECK_EQ(swipe::dir_name(Dir::Up)[0], 'u');
	CHECK_DONE();
}
