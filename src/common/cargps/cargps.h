// cargps.h - the car's GPS for any app: one thread reads ndr's AllGps node
// (fix.h) every 250 ms and keeps the newest record. Reading only: ndr serves
// every reader the same bytes, the navigation is not disturbed.
//
// Not started, or no node (an older unit, ndr not up yet): latest() says
// nothing, and the thread tries the node again every 5 s.
#ifndef CARGPS_CARGPS_H
#define CARGPS_CARGPS_H

#include "fix.h"
#include "types.h"

namespace cargps {

void start();
void stop();

struct Latest {
	Fix fix;
	u32 seq = 0;               // counts new records (ndr's time changed); 0: none yet
	u32 read_ms = 0;           // log_ms() when it was read
};
// False until the first record.
bool latest(Latest &out);

} // namespace cargps

#endif
