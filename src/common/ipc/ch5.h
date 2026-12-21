// ch5.h - shared /dev/ipc/ch5 record hub built on ipc.h and ipc5.h.
//
// Opens channel 5 via ipc_subscribe(5) on the first subscriber, runs one
// process-wide ipc5::Splitter, and fans out raw bytes + framed records to
// any number of observers (vehicle, diagnostic apps).
//
// Callbacks run on ipc.h's ch5 reader thread with the subscriber lock held:
// keep them short, never block, never subscribe/unsubscribe inside one.
// unsubscribe() returns once no callback of that id is running.
#ifndef COMMON_IPC_CH5_H
#define COMMON_IPC_CH5_H

#include "ipc5.h"
#include "types.h"

#include <functional>
#include <vector>

namespace ipc5 {

using Handler =
	std::function<void(u32 ms, const u8 *raw, usize n, const std::vector<Record> &recs)>;

// Returns id (> 0), or -1 if channel 5 cannot be opened/started or was stopped.
int  subscribe(Handler h, const char *name = nullptr);
void unsubscribe(int id);

struct Stats {
	const char *state = "not started";  // "reading", "no open", "read failed", "stopped"
	u32 records = 0, skipped = 0;
};
Stats stats();

} // namespace ipc5

#endif
