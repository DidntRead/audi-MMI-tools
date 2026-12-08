// native800.h - an 800x480 H.264 stream on the screen through the DM642,
// by changing the unit's video path in RAM for as long as the stream runs
// (docs/hw-vid-research.md §3). Nothing is written to flash; every change is
// checked before and read back after, and revert() puts each one back.
//
// The order (hello13 port800 / zoom; the owner does the streams):
//
//   prepare()     read only: the DSP image (/etc/NvDspCodecs.elf), the DSP
//                 over PCI, devg-NVTS, io-media's size-check page in RAM,
//                 the GPU's media port; the DSP words planned from the image
//                 and the live NTSC table
//   iom_on()      io-media's size check 720 -> 800 (it refuses wider video)
//   (owner)       a few seconds of 720 video at 25 fps: io-media restarts
//                 its capture only when the TV standard changes, and the DSP
//                 clears PAL frames with the pool pitch, so this comes before
//                 dsp_on()
//   dsp_on()      the DSP's decoder limits, frame pool pitch and NTSC port
//                 table for 800 (devg-NVTS stopped for a few ms)
//   (owner)       the 800x480 stream at 30 fps (NTSC)
//   size_in_on()  during the stream: devg-NVMiniRM's capture records take
//                 800 samples a line (squeezed into the 720-wide buffer);
//                 hold() once a second, io-media may send 720 again
//   set_rect()    io-media's picture rectangle (SETVIDEOPROPERTIES)
//   revert()      all of it back, in reverse order
//   (owner)       720 video at 25 fps again, so the HMI's next video gets a
//                 fresh capture
//
// One thread at a time, but revert() is also safe from quit's hard path.
// Logs "v800:" lines.
#ifndef COMMON_V800_NATIVE800_H
#define COMMON_V800_NATIVE800_H

#include "types.h"
#include "v800_hw.h"
#include "v800_pure.h"

#include <atomic>
#include <string>
#include <vector>

class Player;

namespace v800 {

// io-media's picture rectangle. Auto: its own fit (a centred source crop,
// black bars: docs/hw-vid-research.md §3.6). The others take the whole
// capture (source 0,0-720,480 on io-media's 720x480 grid) to a destination
// of 0,0-720,480 (Whole) or 0,0-800,480 (Wide); which one fills the panel
// is what hello13 zoom answers.
enum class Rect : u8 { Auto, Whole, Wide };
constexpr unsigned kRects = 3;
const char *rect_name(Rect r);
bool parse_rect(const char *s, Rect &out);

class Native {
public:
	std::string prepare();
	bool prepared() const { return prepared_; }
	std::string iom_on();
	std::string dsp_on();
	std::string size_in_on();
	void hold();
	// On the stream's graph (p), or through a graph made for it (p null).
	int set_rect(Player *p, Rect r);
	// Everything back; logs what it did. Safe to repeat.
	void revert();
	// Some change is in RAM now.
	bool any_on() const;
	unsigned size_in_rewrites() const { return rewrites_; }

private:
	std::string load_image();
	std::string plan_dsp();
	std::string rm_find(u32 pitch);
	std::string rm_set(u32 from, u32 to, unsigned *n);
	void rect_restore();

	bool prepared_ = false;
	std::vector<u8> elf_;
	std::vector<pure::DspRecord> recs_;
	std::vector<pure::WordPatch> plan_;
	hw::Gpu gpu_;
	hw::Dm642 dsp_;
	hw::IomPage size_page_{pure::kIomSizeCheck};
	int nvts_pid_ = -1, iom_pid_ = -1, rm_pid_ = -1;
	std::vector<u32> recs_at_;               // devg-NVMiniRM's capture records
	std::atomic<bool> dsp_on_{false}, rm_on_{false}, rect_custom_{false};
	unsigned rewrites_ = 0;
};

} // namespace v800

#endif
