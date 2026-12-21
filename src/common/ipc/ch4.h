// ch4.h - shared /dev/ipc/ch4 telegram hub built on ipc.h and ipc4.h.
//
// Opens channel 4 via ipc_subscribe(4) on the first subscriber, runs one
// process-wide ipc4::Splitter, enforces the counter-gap safety guard
// (stops reading if >20% of telegrams after the first 20 have counter gaps,
// which would mean dev-ipc is sharing instead of copying telegrams), and
// fans out raw bytes + framed telegrams to any number of observers (camera,
// vehicle, diagnostic apps).
//
// Callbacks run on ipc.h's ch4 reader thread with the subscriber lock held:
// keep them short, never block, never subscribe/unsubscribe inside one.
// unsubscribe() returns once no callback of that id is running.
#ifndef COMMON_IPC_CH4_H
#define COMMON_IPC_CH4_H

#include "ipc4.h"
#include "types.h"

#include <functional>
#include <vector>

namespace ipc4 {

using Handler =
	std::function<void(u32 ms, const u8 *raw, usize n, const std::vector<Telegram> &ts)>;
using StopHandler = std::function<void(const char *why)>;

// Returns id (> 0), or -1 if channel 4 cannot be opened/started or was stopped.
int  subscribe(Handler h, const char *name = nullptr, StopHandler on_stop = nullptr);
void unsubscribe(int id);

struct Stats {
	const char *state = "not started";  // "reading", "no open", "read failed", "stopped: gaps", "stopped"
	u32 telegrams = 0, gaps = 0, missing = 0, skipped = 0;
};
Stats stats();

} // namespace ipc4

#endif
