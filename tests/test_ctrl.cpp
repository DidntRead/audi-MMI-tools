// test_ctrl.cpp - host unit tests for ctrl.h / ctrl.cpp (pure protocol +
// loopback TCP server/client round-trip).
#include "check.h"
#include "ctrl.h"
#include "rgi.h"

#include <arpa/inet.h>
#include <cstring>
#include <mutex>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace {

void test_parse()
{
	ctrl::Cmd c;
	CHECK(ctrl::parse_line("K P 17 0 0 12345", c));
	CHECK(c.type == ctrl::CmdType::KeyPress);
	CHECK_EQ(c.code, 17);
	CHECK_EQ(c.stamp, 12345);

	CHECK(ctrl::parse_line("K R 15\r", c));
	CHECK(c.type == ctrl::CmdType::KeyRelease);
	CHECK_EQ(c.code, 15);

	CHECK(ctrl::parse_line("K T 0 1 3", c));
	CHECK(c.type == ctrl::CmdType::Rotary);
	CHECK_EQ(c.a, 1);
	CHECK_EQ(c.b, 3);

	CHECK(ctrl::parse_line("K M 0 2 0", c));
	CHECK(c.type == ctrl::CmdType::Joystick);
	CHECK_EQ(c.a, 2);

	CHECK(ctrl::parse_line("SHOWN 1", c));
	CHECK(c.type == ctrl::CmdType::Shown);
	CHECK_EQ(c.a, 1);

	CHECK(ctrl::parse_line("SHOWN 0", c));
	CHECK(c.type == ctrl::CmdType::Shown);
	CHECK_EQ(c.a, 0);

	CHECK(ctrl::parse_line("NIGHT 1", c));
	CHECK(c.type == ctrl::CmdType::Night);
	CHECK_EQ(c.a, 1);
	CHECK(ctrl::parse_line("NIGHT 0", c));
	CHECK(c.type == ctrl::CmdType::Night);
	CHECK_EQ(c.a, 0);
	CHECK(ctrl::parse_line("NIGHT 1\r", c));
	CHECK_EQ(c.a, 1);
	CHECK(!ctrl::parse_line("NIGHT 2", c));
	CHECK(!ctrl::parse_line("NIGHT ", c));
	CHECK(!ctrl::parse_line("NIGHT 10", c));

	CHECK(ctrl::parse_line("QUIT", c));
	CHECK(c.type == ctrl::CmdType::Quit);

	CHECK(ctrl::parse_line("SRC OK", c));
	CHECK(c.type == ctrl::CmdType::SrcAnswer);
	CHECK_STR(c.text.c_str(), "OK");

	CHECK(ctrl::parse_line("AM START 20", c));
	CHECK(c.type == ctrl::CmdType::AudioMgmt);
	CHECK_STR(c.text.c_str(), "START");
	CHECK_EQ(c.a, 20);
	CHECK_EQ(c.b, 0);
	CHECK(ctrl::parse_line("AM ERROR 117 5", c));
	CHECK_STR(c.text.c_str(), "ERROR");
	CHECK_EQ(c.a, 117);
	CHECK_EQ(c.b, 5);
	CHECK(!ctrl::parse_line("AM START", c));

	CHECK(!ctrl::parse_line("", c));
	CHECK(!ctrl::parse_line("K X 1", c));
	CHECK(!ctrl::parse_line("GARBAGE", c));
	CHECK(ctrl::parse_line("T D 120 240", c));
	CHECK(c.type == ctrl::CmdType::Touch && c.code == 'D' && c.a == 120 && c.b == 240);
	CHECK(ctrl::parse_line("T M 120 240 180 250", c));
	CHECK(c.type == ctrl::CmdType::Touch && c.code == 'M' && c.a == 180 && c.b == 250);
	CHECK(c.c == 120 && c.d == 240);
	CHECK(ctrl::parse_line("T U 300 250", c));
	CHECK(c.code == 'U' && c.a == 300 && c.b == 250);
	CHECK(ctrl::parse_line("T U", c));
	CHECK(c.code == 'U' && c.a == -1 && c.b == -1);
	CHECK(!ctrl::parse_line("T M 1 2", c));
	CHECK(!ctrl::parse_line("T X 1 2", c));
}

void test_keymap_and_format()
{
	ctrl::KeyMap km;
	CHECK_EQ(km.lookup(1), aa::kKeyRadio);
	CHECK_EQ(km.lookup(2), aa::kKeyMedia);
	CHECK_EQ(km.lookup(4), aa::kKeyTel);
	CHECK_EQ(km.lookup(5), aa::kKeyNav);
	CHECK_EQ(km.lookup(8), aa::kKeyHome);
	CHECK_EQ(km.lookup(9), aa::kKeyHome);
	CHECK_EQ(km.lookup(13), aa::kKeyPrev);
	CHECK_EQ(km.lookup(14), aa::kKeyNext);
	CHECK_EQ(km.lookup(15), aa::kKeyBack);
	CHECK_EQ(km.lookup(17), aa::kKeyEnter);
	CHECK_EQ(km.lookup(18), aa::kKeyMic);
	CHECK_EQ(km.lookup(16), 0u);                  // the volume knob's press: stock (mute)
	CHECK_EQ(km.lookup(20), 0u);                  // the wheel's roller presses: stock (mute)
	CHECK_EQ(km.lookup(21), 0u);
	CHECK_EQ(km.lookup(34), aa::kKeyHome);
	std::string p1 = ctrl::fmt_progress(3, 7, false, "TLS handshake");
	std::string p2 = ctrl::fmt_progress(1, 7, true, "a\nb");
	CHECK_STR(p1.c_str(), "PROGRESS 3 7 0 TLS handshake\n");
	CHECK_STR(p2.c_str(), "PROGRESS 1 7 1 a b\n");
	CHECK_EQ(km.lookup(59), 0u);
	CHECK_EQ(km.lookup(64), 0u);
	CHECK_EQ(km.lookup(99), 0u);
	CHECK_EQ(km.joy_key(1), aa::kKeyUp);
	CHECK_EQ(km.joy_key(3), aa::kKeyRight);
	CHECK_EQ(km.joy_key(5), aa::kKeyDown);
	CHECK_EQ(km.joy_key(8), aa::kKeyLeft);
	CHECK_EQ(km.joy_key(9), 0u);

	u8 b[2] = {rgi::kTurn, 0xc0};
	std::string s;
	s = ctrl::fmt_nav_status(1);
	CHECK_STR(s.c_str(), "NAVSTATUS 1\n");
	s = ctrl::fmt_nav_turn(b, 2, "Main\tSt\n");
	CHECK_STR(s.c_str(), "NAVTURN 13,192 Main St \n");
	s = ctrl::fmt_nav_dist(250);
	CHECK_STR(s.c_str(), "NAVDIST 250\n");
	s = ctrl::fmt_nav_dest(1200, 90);
	CHECK_STR(s.c_str(), "NAVDEST 1200 90\n");
	s = ctrl::fmt_nav_road("A1");
	CHECK_STR(s.c_str(), "NAVROAD A1\n");

	aa::MediaStatus ms;
	ms.state = 1;
	ms.pos_s = 42;
	ms.source = "Spotify";
	s = ctrl::fmt_media_state(ms);
	CHECK_STR(s.c_str(), "AAM STATE 1 42 0 0 0\tSpotify\n");

	aa::MediaMeta mm;
	mm.duration_s = 180;
	mm.song = "Song";
	mm.artist = "Artist";
	mm.album = "Album";
	s = ctrl::fmt_media_meta(mm);
	CHECK_STR(s.c_str(), "AAM META 180\tSong\tArtist\tAlbum\t\n");
}

void test_nav_cache()
{
	ctrl::NavCache nc;
	std::string s;
	CHECK(nc.update(0, "NAVSTATUS 1\n"));
	CHECK(!nc.update(0, "NAVSTATUS 1\n")); // duplicate suppressed
	CHECK(nc.update(2, "NAVDIST 100\n"));
	s = nc.get(2);
	CHECK_STR(s.c_str(), "NAVDIST 100\n");
	// status change clears all other slots
	CHECK(nc.update(0, "NAVSTATUS 2\n"));
	s = nc.get(2);
	CHECK_STR(s.c_str(), "");
}

std::string read_until(int fd, const std::string &needle)
{
	std::string acc;
	char buf[256];
	for (int tries = 0; tries < 50 && acc.find(needle) == std::string::npos; tries++) {
		fd_set rfds;
		FD_ZERO(&rfds);
		FD_SET(fd, &rfds);
		struct timeval tv = {0, 50 * 1000};
		if (::select(fd + 1, &rfds, nullptr, nullptr, &tv) <= 0)
			continue;
		isize n = ::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0)
			break;
		acc.append(buf, (usize)n);
	}
	return acc;
}

void test_loopback_server()
{
	std::mutex mu;
	std::vector<ctrl::Cmd> got;
	ctrl::Server srv;
	srv.set_session(true);
	srv.set_video(true);

	std::string err = srv.start(0, [&](const ctrl::Cmd &c) {
		std::lock_guard<std::mutex> lock(mu);
		got.push_back(c);
	});
	CHECK_STR(err.c_str(), "");
	CHECK(srv.bound_port() != 0);

	int fd = ::socket(AF_INET, SOCK_STREAM, 0);
	CHECK(fd >= 0);
	struct sockaddr_in a;
	std::memset(&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons(srv.bound_port());
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	CHECK_EQ(::connect(fd, (struct sockaddr *)&a, sizeof(a)), 0);

	std::string replay = read_until(fd, "VIDEO 1\n");
	CHECK(replay.find("SESSION 1\n") != std::string::npos);
	CHECK(replay.find("VIDEO 1\n") != std::string::npos);
	CHECK(srv.has_client());

	aa::NavEvent nev;
	nev.has = aa::kNavTurn;
	nev.maneuver = aa::kManRight;
	nev.road = "Oak Ave";
	srv.push_nav(nev);
	std::string nav_out = read_until(fd, "NAVTURN ");
	CHECK(nav_out.find("NAVTURN 13,192 Oak Ave\n") != std::string::npos);

	const char *cmds = "K P 17 0 0\nK T 0 1 2\nSHOWN 1\nQUIT\n";
	CHECK_EQ(::send(fd, cmds, std::strlen(cmds), 0), (isize)std::strlen(cmds));
	// Expect 2 ack spaces for the two K commands
	std::string acks = read_until(fd, "  ");
	CHECK(acks.find("  ") != std::string::npos);

	for (int i = 0; i < 40; i++) {
		std::lock_guard<std::mutex> lock(mu);
		if (got.size() >= 4)
			break;
		usleep(10 * 1000);
	}
	{
		std::lock_guard<std::mutex> lock(mu);
		CHECK_EQ(got.size(), 4u);
		if (got.size() == 4) {
			CHECK(got[0].type == ctrl::CmdType::KeyPress && got[0].code == 17);
			CHECK(got[1].type == ctrl::CmdType::Rotary && got[1].b == 2);
			CHECK(got[2].type == ctrl::CmdType::Shown && got[2].a == 1);
			CHECK(got[3].type == ctrl::CmdType::Quit);
		}
	}

	::close(fd);
	srv.stop();
}

} // namespace

int main()
{
	test_parse();
	test_keymap_and_format();
	test_nav_cache();
	test_loopback_server();
	CHECK_DONE();
}
