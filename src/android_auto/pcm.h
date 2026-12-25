// pcm.h - the pure parts of android_auto's car audio (car_audio.cpp): rate
// conversion, the speech buffer in front of the car's output, and picking
// the microphone out of the capture device's channels.
//
// Android Auto's guidance and system sounds come as 16 kHz mono S16; the
// car's io-audio devices take 44100 Hz and its halves only (navi: 22050
// mono). The car's microphone device gives 8 channels at 11025 Hz; Android
// Auto wants 16 kHz mono. Fixed point, no floats: the SH-4 has enough to do.
//
// Pure C++, no I/O: tests/test_android_auto.cpp.
#ifndef ANDROID_AUTO_PCM_H
#define ANDROID_AUTO_PCM_H

#include "types.h"

#include <vector>

namespace pcm {

// Streaming linear-interpolation rate converter for mono S16. Keeps its
// phase and the last input sample across calls, so a stream cut into any
// pieces gives the same output as one call. The phase is exact (integers
// in 1/to of an input sample, no drift); the weight comes from a multiply
// by 2^32/to, computed once: the SH-4 divides in software, and multiplies
// 32x32->64 in hardware (dmulu.l).
class Resampler {
public:
	Resampler(u32 from, u32 to) : from_(from ? from : 1), to_(to ? to : 1)
	{
		inv_ = (u32)((((u64)1 << 32) + to_ - 1) / to_ - (to_ == 1 ? 1 : 0));   // ceil(2^32/to), fits
	}

	// Appends the converted samples of in[0..n) to out.
	void run(const i16 *in, usize n, std::vector<i16> &out)
	{
		for (usize i = 0; i < n; i++) {
			i32 cur = in[i];
			i32 d = cur - last_;            // -65535..65535
			// output samples between last_ (pos 0) and cur (pos to_)
			while (pos_ < to_) {
				u32 w = (u32)(((u64)pos_ * inv_) >> 17);   // pos/to in Q15
				if (w > 32767u)
					w = 32767u;
				out.push_back((i16)(last_ + ((d * (i32)w) >> 15)));   // |d * w| < 2^31
				pos_ += from_;
			}
			pos_ -= to_;
			last_ = cur;
		}
	}
	void reset()
	{
		pos_ = 0;
		last_ = 0;
	}

private:
	u32 from_, to_, inv_;
	u32 pos_ = 0;        // the next output sample, in 1/to of an input sample past last_
	i32 last_ = 0;
};

// Channel `ch` of `voices`-channel interleaved S16 frames, n frames.
inline void pick_channel(const i16 *in, usize frames, unsigned voices, unsigned ch,
                         std::vector<i16> &out)
{
	if (voices == 0 || ch >= voices)
		return;
	for (usize f = 0; f < frames; f++)
		out.push_back(in[f * voices + ch]);
}

// Software gain in percent, clipped.
inline void gain(std::vector<i16> &s, unsigned percent)
{
	if (percent == 100)
		return;
	for (i16 &v : s) {
		i32 x = (i32)v * (i32)percent / 100;
		v = (i16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
	}
}

// Running loudness per channel, for the log: the mean absolute value of
// each channel over the frames seen since reset().
class Levels {
public:
	static constexpr unsigned kMax = 8;
	void add(const i16 *in, usize frames, unsigned voices)
	{
		if (voices > kMax)
			voices = kMax;
		voices_ = voices;
		for (usize f = 0; f < frames; f++)
			for (unsigned c = 0; c < voices; c++) {
				i32 v = in[f * voices + c];
				sum_[c] += (u64)(v < 0 ? -v : v);
			}
		frames_ += frames;
	}
	// Mean absolute value of channel c, 0 with no frames.
	unsigned mean(unsigned c) const
	{
		return frames_ == 0 || c >= kMax ? 0 : (unsigned)(sum_[c] / frames_);
	}
	unsigned voices() const { return voices_; }
	u64 frames() const { return frames_; }
	void reset()
	{
		for (u64 &s : sum_)
			s = 0;
		frames_ = 0;
	}

private:
	u64 sum_[kMax] = {};
	u64 frames_ = 0;
	unsigned voices_ = 0;
};

// The buffer in front of the car's speech output (at the device's rate).
// A piece starts once `prebuf` samples are in, so a late USB transfer now
// and then does not cut words; if it runs dry in the middle it gives
// silence (the device never underruns) and collects `prebuf` again before
// going on. After `idle` samples' worth of silence with nothing new the
// piece is over: the output closes and Audi gets its device and
// connection back. end() says nothing more is coming for now (the phone's
// STOP, or a pause in the data): what is queued plays without waiting for
// prebuf, so a click shorter than prebuf is heard too.
class SpeechQueue {
public:
	SpeechQueue(usize prebuf, usize idle, usize cap) : prebuf_(prebuf), idle_(idle), cap_(cap) {}

	// New samples from the phone. Returns the samples dropped because the
	// queue was full (oldest first).
	usize push(const i16 *p, usize n)
	{
		usize dropped = 0;
		for (usize i = 0; i < n; i++) {
			if (q_.size() - head_ >= cap_) {
				head_++;
				dropped++;
			}
			q_.push_back(p[i]);
		}
		if (n > 0)
			ended_ = false;
		compact();
		return dropped;
	}
	void end() { ended_ = true; }
	bool ended() const { return ended_; }

	enum class State { Idle, Buffering, Playing };

	// The next n samples to write: real ones, or silence while buffering
	// in the middle of a piece. Returns false (and writes nothing) while
	// idle, or once the piece is over (silence for idle samples).
	bool pull(i16 *out, usize n)
	{
		usize have = q_.size() - head_;
		bool enough = have > 0 && (have >= prebuf_ || ended_);
		if (state_ == State::Idle) {
			if (!enough)
				return false;
			state_ = State::Playing;
			silent_ = 0;
		}
		if (state_ == State::Buffering && enough)
			state_ = State::Playing;
		usize k = 0;
		if (state_ == State::Playing) {
			for (; k < n && head_ < q_.size(); k++)
				out[k] = q_[head_++];
			if (k < n)
				state_ = State::Buffering;   // ran dry: collect again
		}
		for (usize i = k; i < n; i++)
			out[i] = 0;
		if (k > 0)
			silent_ = 0;
		else
			silent_ += n;
		compact();
		if (state_ == State::Buffering && silent_ >= idle_) {
			// over: what is left (less than prebuf) plays next time
			state_ = State::Idle;
			return false;
		}
		return true;
	}
	State state() const { return state_; }
	usize queued() const { return q_.size() - head_; }
	void clear()
	{
		q_.clear();
		head_ = 0;
		state_ = State::Idle;
		silent_ = 0;
		ended_ = false;
	}

private:
	void compact()
	{
		if (head_ > 4096 && head_ * 2 > q_.size()) {
			q_.erase(q_.begin(), q_.begin() + (isize)head_);
			head_ = 0;
		}
	}

	usize prebuf_, idle_, cap_;
	std::vector<i16> q_;
	usize head_ = 0;
	State state_ = State::Idle;
	usize silent_ = 0;
	bool ended_ = false;
};

} // namespace pcm

#endif
