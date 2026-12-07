// ack_counts.h - the pictures done but not yet in a VIDEO_ACKS (proto.h).
// Pure (no locking: the owner holds its own), tests/test_proto.cpp.
//
// Every done picture wakes the manager, which sends what is counted here
// (aoa.cpp), so normally a VIDEO_ACKS carries one picture. Counts, not a
// queue of ids: while the link is stalled nothing is lost, and what could
// not be sent goes out as one VIDEO_ACKS later.
#ifndef AUDI_STREAM_ACK_COUNTS_H
#define AUDI_STREAM_ACK_COUNTS_H

#include "types.h"
#include "proto.h"

class AckCounts {
public:
	static constexpr unsigned kMaxCount = 0xffff;

	struct Counts {
		unsigned shown = 0, bad = 0, dropped = 0;

		unsigned total() const { return shown + bad + dropped; }

		void encode(u8 *payload) const
		{
			proto::put_u16(payload, shown);
			proto::put_u16(payload + 2, bad);
			proto::put_u16(payload + 4, dropped);
		}
	};

	void add(proto::PicStatus status)
	{
		switch (status) {
		case proto::PicStatus::Shown: counts_.shown++; break;
		case proto::PicStatus::Bad: counts_.bad++; break;
		case proto::PicStatus::Dropped: counts_.dropped++; break;
		}
	}

	// What fits in one VIDEO_ACKS, which then is no longer counted here.
	Counts take()
	{
		Counts c;
		c.shown = take_one(counts_.shown);
		c.bad = take_one(counts_.bad);
		c.dropped = take_one(counts_.dropped);
		return c;
	}

	// A VIDEO_ACKS that could not be sent: goes out with the next one.
	void put_back(const Counts &c)
	{
		counts_.shown += c.shown;
		counts_.bad += c.bad;
		counts_.dropped += c.dropped;
	}

	void clear() { counts_ = Counts(); }

private:
	static unsigned take_one(unsigned &count)
	{
		unsigned n = count < kMaxCount ? count : kMaxCount;
		count -= n;
		return n;
	}

	Counts counts_;
};

#endif
