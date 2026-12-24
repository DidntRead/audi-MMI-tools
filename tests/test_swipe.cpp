// test_swipe.cpp - touch pad strokes -> D-pad swipes (src/android_auto/swipe.h).
#include "check.h"
#include "types.h"

#include "swipe.h"

using swipe::Detector;
using swipe::Dir;

static Dir stroke(Detector &d, i32 x0, i32 y0, i32 x1, i32 y1, u32 ms)
{
	d.down(x0, y0, 1000);
	d.move((x0 + x1) / 2, (y0 + y1) / 2);
	d.move(x1, y1);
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
	CHECK(stroke(d, 0, 0, 119, 0, 300) == Dir::None);
	CHECK(stroke(d, 0, 100, 0, 30, 300) == Dir::Up);
	CHECK(stroke(d, 0, 100, 0, 31, 300) == Dir::None);
	CHECK(stroke(d, 200, 240, 400, 240, 1000) == Dir::Right);
	CHECK(stroke(d, 200, 240, 400, 240, 1001) == Dir::None);

	// the up's own point counts when given; an up with no down is nothing
	d.down(100, 100, 0);
	swipe::Stroke s = d.up(300, 110, 200);
	CHECK(s.ended && s.dir == Dir::Right && s.dx == 200 && s.dy == 10 && s.moves == 0);
	CHECK(!d.open());
	s = d.up(500, 100, 300);
	CHECK(!s.ended && s.dir == Dir::None);
	d.move(10, 10);                      // a move with no stroke open is ignored
	CHECK(!d.open());

	// a down restarts the stroke
	d.down(0, 0, 0);
	d.move(300, 0);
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
