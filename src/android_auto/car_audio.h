// car_audio.h - Android Auto's speech out of the car's speakers and the
// car's microphone into Android Auto (src/android_auto/README.md, "Car
// audio").
//
//   guidance + system (16 kHz mono)  --resample, mix-->  io-audio "navi"
//                                        (22050 mono, connection 117)
//   io-audio "MicINRefBTNad" (8 ch, 11025 Hz) --one channel, resample-->
//                                        16 kHz mono to the phone (113)
//
// io-audio plays a device only while Audi's audio management has a
// connection up for it; the connections are requested through aa_hmi
// (lines "AM R <conn>" / "AM X <conn>", answers "AM START|FADED|STOP|
// PAUSE|ERROR <conn>"): asking from native code over HBDSI broke
// MMI3GApplication (src/hello5/README.md). The navi connection lets the
// music play on, lowered by the amplifier, like Audi's own prompts.
//
// Each device is open only while it is used: Audi's speech process
// (SSSProcess) uses the same ones and gets them back between prompts.
// Media stays on Bluetooth: the phone plays it there.
#ifndef ANDROID_AUTO_CAR_AUDIO_H
#define ANDROID_AUTO_CAR_AUDIO_H

#include "types.h"

#include <functional>
#include <string>

namespace caraudio {

struct Config {
	bool     speech = true;          // guidance and system sounds to the car
	int      out_card = 0, out_dev = 1;   // navi
	u32      out_rate = 22050;
	int      out_conn = 117;         // NAVI_LOW_PRIO, as Audi's navigation: silent during calls
	unsigned prebuf_ms = 300, idle_ms = 1000, gain = 100;

	bool     mic = true;             // the car's microphone for the phone
	int      mic_card = -1, mic_dev = 0;  // -1: card 1, then card 0
	u32      mic_rate = 11025;
	unsigned mic_voices = 8, mic_chan = 5;   // 0-based: channel 6 = microphone 1
	int      mic_conn = 113;         // SDS: the microphone session
	unsigned mic_gain = 100;
};

// A line for aa_hmi (with '\n'). false: no aa_hmi to send it to (then no
// answer is waited for).
using LineOut = std::function<bool(const std::string &)>;
// 16 kHz mono samples from the microphone (the mic thread).
using MicOut = std::function<void(const i16 *, usize)>;

// Streams the speech sounds come on: Android Auto's guidance and system
// channels, mixed.
enum Stream { kGuidance = 0, kSystem = 1, kStreams = 2 };

void start(const Config &cfg, LineOut am, MicOut mic);
void stop();

// 16 kHz mono from the phone (session thread).
void speech(Stream s, const i16 *p, usize n);
// The phone's STOP on that channel: play what is queued now.
void speech_end(Stream s);
// The phone opens or closes its microphone.
void mic_open(bool on);
// An "AM <ev> <conn> [<arg>]" line from aa_hmi; and aa_hmi gone (its
// connections with it).
void am_event(const std::string &ev, int conn, int arg);
void hmi_gone();

} // namespace caraudio

#endif
