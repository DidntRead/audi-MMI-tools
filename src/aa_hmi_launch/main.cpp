// aa_hmi - zero-flash Phase 2 runner entry for MMI 3G+ P1001.
// Stages the IBM J9 2.3 runtime (because MU9411 ifs-root marks
// /mnt/ifs-root/j9/bin/j9 auto-unlink on first exec) and apps/android_auto
// into /tmp, generates /tmp/lsd_aa.sh from stock /lsd/lsd.sh pointing
// DSITRACER directly at <sd>/aa/aa_hmi.jar (not /tmp — /tmp is /dev/shmem on
// QNX and opening a bootclasspath JAR there breaks ldqnx.so bare-soname
// dlopen lookups for libj9zlib23.so and libFF-T2K.so.2), restarts j9 at stock
// priority 9 in its own detached process group, verifies the new j9 PID is
// alive, then execv()s /tmp/android_auto <sd> hmi=1.
#include "types.h"

#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sched.h>
#include <spawn.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" {
#include "lmgr.h"
#include "log.h"
#include "lmstate.h"
}

extern char **environ;

namespace {

constexpr const char *kTmpBin = "/tmp/android_auto";
constexpr const char *kTmpJ9 = "/tmp/j9";
constexpr const char *kTmpJ9Vm = "/tmp/libj9vm23.so";
constexpr const char *kTmpLsd = "/tmp/lsd_aa.sh";
constexpr const char *kTmpLsdFallback = "/tmp/lsd_stock_aa.sh";
constexpr const char *kTmpLsdLog = "/tmp/lsd_aa.log";
constexpr const char *kTmpJ9Pid = "/tmp/j9_aa.pid";
// The lsd script records j9's final argv / environment here instead of
// starting j9 (start_j9_at_stock_prio starts it)
constexpr const char *kTmpJ9Args = "/tmp/j9_aa.args";
constexpr const char *kTmpJ9Env = "/tmp/j9_aa.env";
constexpr const char *kJ9RecordFn = "aa_j9";
constexpr const char *kStockMarker = "DSITRACER=/lsd/DSITracer.jar";
constexpr const char *kLdLibPrefix = "export LD_LIBRARY_PATH=";
constexpr const char *kTimeLoggerLine = "$TIMELOGGER \"Before J9 start\"";
constexpr const char *kJ9Cmd = "j9 $VMOPTIONS";
constexpr const char *kTmpJ9Cmd = "/tmp/j9 $VMOPTIONS";
constexpr const char *kIfsJ9Dir = "/mnt/ifs-root/j9/bin";
constexpr const char *kDsiDbgPath = "/dev/dsi/dbg";
// j9's first thread (and the threads that inherit its priority: 3 of 36,
// among them the one that handles input). srv-starter starts lsd.sh at 9, but
// after a restart NavCore and other prio-10 processes stay READY and keep the
// CPU at 100 %, even once the HMI is back: at 9 j9 never runs (before the HMI
// is up) or freezes (dropped to 9 after it). 11 is just above them; j9 gives
// its other threads their own priorities (10-16).
constexpr i32 kJ9Prio = 11;
constexpr i32 kDsiCloseTimeoutMs = 5000;
constexpr i32 kDsiPollStepMs = 50;
constexpr i32 kHmiShowTimeoutMs = 45000;
constexpr i32 kHmiShowPollStepMs = 250;
constexpr i32 kLsdScriptTimeoutMs = 20000; // the script only records j9's command line
constexpr i32 kLsdScriptPollStepMs = 100;
constexpr u32 kLmUnregisterTimeoutMs = 3000;

std::string g_sd; // card path, for mirroring lsd_aa.log while waiting
void mirror_lsd_log_to_sd(const std::string &sd);
constexpr i32 kHmiMainCid = 16; // IDisplayManager.displayableMapping[0]
constexpr i32 kHmiRseCid = 36;  // IDisplayManager.displayableMapping[15]

struct J9File {
	const char *name;
	mode_t mode;
};

constexpr J9File kJ9Files[] = {
	{"j9", 0755},
	{"java.properties", 0644},
	{"libiverel23.so", 0755},
	{"libj9bcv23.so", 0755},
	{"libj9dyn23.so", 0755},
	{"libj9gc23.so", 0755},
	{"libj9hookable23.so", 0755},
	{"libj9jit23.so", 0755},
	{"libj9jpi23.so", 0755},
	{"libj9prf23.so", 0755},
	{"libj9prt23.so", 0755},
	{"libj9thr23.so", 0755},
	{"libj9vm23.so", 0755},
	{"libj9zlib23.so", 0755},
	{"libjclfoun10_23.so", 0755},
};

bool copy_file(const std::string &src, const std::string &dst, mode_t mode)
{
	i32 in = open(src.c_str(), O_RDONLY);
	if (in < 0) {
		std::fprintf(stderr, "FAIL: open %s: %s\n", src.c_str(), std::strerror(errno));
		return false;
	}
	i32 out = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (out < 0) {
		i32 e = errno;
		close(in);
		std::fprintf(stderr, "FAIL: create %s: %s\n", dst.c_str(), std::strerror(e));
		return false;
	}
	u8 buf[16384];
	bool ok = true;
	for (;;) {
		isize n = read(in, buf, sizeof(buf));
		if (n == 0)
			break;
		if (n < 0) {
			std::fprintf(stderr, "FAIL: read %s: %s\n", src.c_str(), std::strerror(errno));
			ok = false;
			break;
		}
		isize off = 0;
		while (off < n) {
			isize w = write(out, buf + off, (usize)(n - off));
			if (w <= 0) {
				std::fprintf(stderr, "FAIL: write %s: %s\n", dst.c_str(), std::strerror(errno));
				ok = false;
				break;
			}
			off += w;
		}
		if (!ok)
			break;
	}
	close(in);
	if (close(out) != 0) {
		std::fprintf(stderr, "FAIL: close %s: %s\n", dst.c_str(), std::strerror(errno));
		ok = false;
	}
	if (ok)
		chmod(dst.c_str(), mode);
	return ok;
}

bool read_all(const std::string &path, std::string &out)
{
	out.clear();
	FILE *f = std::fopen(path.c_str(), "rb");
	if (f == nullptr)
		return false;
	char buf[4096];
	usize n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		out.append(buf, n);
	std::fclose(f);
	return !out.empty();
}

bool write_all(const std::string &path, const std::string &data, mode_t mode)
{
	i32 fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (fd < 0) {
		std::fprintf(stderr, "FAIL: create %s: %s\n", path.c_str(), std::strerror(errno));
		return false;
	}
	usize off = 0;
	while (off < data.size()) {
		isize w = write(fd, data.data() + off, data.size() - off);
		if (w <= 0) {
			i32 e = errno;
			close(fd);
			std::fprintf(stderr, "FAIL: write %s: %s\n", path.c_str(), std::strerror(e));
			return false;
		}
		off += (usize)w;
	}
	if (close(fd) != 0) {
		std::fprintf(stderr, "FAIL: close %s: %s\n", path.c_str(), std::strerror(errno));
		return false;
	}
	chmod(path.c_str(), mode);
	return true;
}

void replace_all(std::string &s, const char *from, const char *to)
{
	usize flen = std::strlen(from);
	usize tlen = std::strlen(to);
	usize pos = 0;
	while ((pos = s.find(from, pos)) != std::string::npos) {
		s.replace(pos, flen, to);
		pos += tlen;
	}
}

bool env_key_matches(const char *entry, const char *key)
{
	usize klen = std::strlen(key);
	return std::strncmp(entry, key, klen) == 0 && entry[klen] == '=';
}

// Build child environment matching QNX srv-starter's settings for /lsd/lsd.sh.
std::vector<std::string> build_lsd_env()
{
	static const char *const kOverrideKeys[] = {
		"DSI_MODE",
		"DSI_PARAMFILE",
		"DSI_RESPONSEFILTER",
		"MALLOC_ARENA_SIZE",
		"MALLOC_ARENA_CACHE_MAXSZ",
		"MALLOC_ARENA_CACHE_MAXBLK",
		"LD_PRELOAD",
		"PATH",
		"LD_LIBRARY_PATH",
	};
	std::vector<std::string> env;
	if (environ != nullptr) {
		for (usize i = 0; environ[i] != nullptr; i++) {
			bool skip = false;
			for (const char *k : kOverrideKeys) {
				if (env_key_matches(environ[i], k)) {
					skip = true;
					break;
				}
			}
			if (!skip)
				env.emplace_back(environ[i]);
		}
	}
	env.emplace_back("DSI_MODE=m");
	env.emplace_back("DSI_PARAMFILE=/HBpersistence/channels.bin");
	env.emplace_back("DSI_RESPONSEFILTER=1");
	env.emplace_back("MALLOC_ARENA_SIZE=32768");
	env.emplace_back("MALLOC_ARENA_CACHE_MAXSZ=32768");
	env.emplace_back("MALLOC_ARENA_CACHE_MAXBLK=32");
	if (access("/usr/lib/libmc.so", R_OK) == 0)
		env.emplace_back("LD_PRELOAD=/usr/lib/libmc.so");
	env.emplace_back("PATH=/j9/bin:/proc/boot:/bin:/sbin:/usr/sbin:/usr/bin:/tmp");
	env.emplace_back("LD_LIBRARY_PATH=.:/proc/boot:/lib:/lib/dll:/usr/lib:/usr/lib/dll:/j9/bin:/mnt/ifs-root/j9/bin:/lsd:/tmp");
	// j9 runs in /lsd (read-only): javacores from SIGQUIT (sd/run.sh on a
	// card reinsert) go to /tmp
	env.emplace_back("IBM_JAVACOREDIR=/tmp");
	return env;
}

// Spawn a command in its own detached process group with an empty signal mask
// and stdin/stdout/stderr redirected so child background processes (j9) never
// inherit runner's fds or process group.
// Waits for the command at most timeout_ms (< 0: no limit). Returns its exit
// status, -1 on failure, or -2 when it is still running at the deadline (it is
// then left running: a foreground j9 in the lsd script must not be killed).
i32 run_detached_cmd(const std::vector<std::string> &args, const char *log_path,
                     bool truncate_log,
                     const std::vector<std::string> *custom_env, i32 timeout_ms = -1)
{
	i32 flags = O_WRONLY | O_CREAT | (truncate_log ? O_TRUNC : O_APPEND);
	i32 out = open(log_path, flags, 0644);
	i32 in = open("/dev/null", O_RDONLY);
	i32 fd_map[3] = {
		in >= 0 ? in : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
	};

	struct inheritance inh;
	std::memset(&inh, 0, sizeof(inh));
	inh.flags = SPAWN_SETGROUP | SPAWN_SETSIGMASK;
	inh.pgroup = SPAWN_NEWPGROUP;
	sigemptyset(&inh.sigmask);

	std::vector<char *> argv;
	for (const std::string &a : args)
		argv.push_back(const_cast<char *>(a.c_str()));
	argv.push_back(nullptr);

	std::vector<char *> envp;
	char **use_env = environ;
	if (custom_env != nullptr) {
		for (const std::string &e : *custom_env)
			envp.push_back(const_cast<char *>(e.c_str()));
		envp.push_back(nullptr);
		use_env = envp.data();
	}

	if (timeout_ms >= 0)
		std::printf("aa_hmi: spawning %s\n", argv[argv.size() - 2]);
	pid_t pid = spawn(argv[0], 3, fd_map, &inh, argv.data(), use_env);
	i32 err = errno;
	if (timeout_ms >= 0 && pid >= 0)
		std::printf("aa_hmi: spawned pid %d\n", (int)pid);
	if (out >= 0)
		close(out);
	if (in >= 0)
		close(in);
	if (pid < 0) {
		std::fprintf(stderr, "FAIL: spawn %s: %s\n", argv[0], std::strerror(err));
		return -1;
	}
	i32 st = 0;
	for (i32 waited = 0;;) {
		pid_t r = waitpid(pid, &st, timeout_ms < 0 ? 0 : WNOHANG);
		if (r == pid)
			break;
		if (r < 0) {
			if (errno == EINTR)
				continue;
			std::fprintf(stderr, "FAIL: waitpid %s: %s\n", argv[0], std::strerror(errno));
			return -1;
		}
		if (waited >= timeout_ms) {
			std::fprintf(stderr, "WARN: %s still running after %d ms, not waiting for it\n",
			             argv[argv.size() - 2], timeout_ms);
			return -2;
		}
		usleep((useconds_t)(kLsdScriptPollStepMs * 1000));
		waited += kLsdScriptPollStepMs;
		if (waited % 5000 == 0)
		{
			std::printf("aa_hmi: pid %d still running after %d ms\n", (int)pid, waited);
			if (!g_sd.empty())
				mirror_lsd_log_to_sd(g_sd);
		}
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool stage_j9_runtime(const std::string &sd)
{
	std::string sd_j9 = sd + "/aa/j9";
	i32 copied = 0;
	for (const J9File &jf : kJ9Files) {
		std::string dst = std::string("/tmp/") + jf.name;
		std::string src_sd = sd_j9 + "/" + jf.name;
		std::string src_ifs = std::string(kIfsJ9Dir) + "/" + jf.name;
		const std::string *chosen = nullptr;
		if (access(src_sd.c_str(), R_OK) == 0)
			chosen = &src_sd;
		else if (access(src_ifs.c_str(), R_OK) == 0)
			chosen = &src_ifs;
		if (chosen == nullptr) {
			std::fprintf(stderr, "FAIL: missing J9 runtime file %s (checked %s and %s)\n",
			             jf.name, src_sd.c_str(), src_ifs.c_str());
			return false;
		}
		if (!copy_file(*chosen, dst, jf.mode))
			return false;
		copied++;
	}
	if (access(kTmpJ9, X_OK) != 0) {
		std::fprintf(stderr, "FAIL: %s is not executable after staging: %s\n",
		             kTmpJ9, std::strerror(errno));
		return false;
	}
	if (access(kTmpJ9Vm, R_OK) != 0) {
		std::fprintf(stderr, "FAIL: %s is not readable after staging: %s\n",
		             kTmpJ9Vm, std::strerror(errno));
		return false;
	}
	std::printf("aa_hmi: staged %d J9 runtime file(s) into /tmp\n", copied);
	return true;
}

bool build_lsd_script(const char *out_path, const std::string *aa_jar_path)
{
	std::string script;
	const char *used = "/lsd/lsd.sh";
	if (!read_all(used, script)) {
		used = "/lsd/lsd_production.sh";
		if (!read_all(used, script)) {
			std::fprintf(stderr, "FAIL: cannot read /lsd/lsd.sh or /lsd/lsd_production.sh\n");
			return false;
		}
	}
	if (aa_jar_path != nullptr && !aa_jar_path->empty()) {
		usize pos = script.find(kStockMarker);
		if (pos == std::string::npos) {
			std::fprintf(stderr, "FAIL: %s does not contain %s\n", used, kStockMarker);
			return false;
		}
		std::string patched = std::string("DSITRACER=\"") + *aa_jar_path + "\"";
		script.replace(pos, std::strlen(kStockMarker), patched);
	}
	// Append :/tmp as a fallback after stock /j9/bin and /lsd so stock libs win
	// while still supporting firmwares that unlink J9 .so files from ifs-root.
	usize ld_pos = script.find(kLdLibPrefix);
	if (ld_pos != std::string::npos) {
		usize eol = script.find('\n', ld_pos);
		usize insert_at = (eol == std::string::npos) ? script.size() : eol;
		if (insert_at > ld_pos && script[insert_at - 1] == '\r')
			insert_at--;
		script.insert(insert_at, ":/tmp");
	}
	replace_all(script, kTimeLoggerLine, "[ -x \"$TIMELOGGER\" ] && $TIMELOGGER \"Before J9 start\"");
	replace_all(script, kJ9Cmd, kTmpJ9Cmd);

	// Do not start j9 here: record its argv and environment (aa_j9) and let
	// start_j9_at_stock_prio() spawn it. A process spawned at prio 9 loads at
	// prio 9 (spawn() waits for that), and NavCore etc. at 10-12 READY starve
	// the load for good on the single core: pidin showed "(Loading) 9r READY"
	// with the launcher REPLY-blocked on procnto.
	usize search = 0;
	while ((search = script.find(kTmpJ9Cmd, search)) != std::string::npos) {
		usize eol = script.find('\n', search);
		usize line_end = (eol == std::string::npos) ? script.size() : eol;
		usize trim = line_end;
		while (trim > search && (script[trim - 1] == '\r' || script[trim - 1] == ' ' || script[trim - 1] == '\t'))
			trim--;
		if (trim > search && script[trim - 1] == '&')
			script.erase(trim - 1, 1);   // run the recorder in the foreground
		script.replace(search, std::strlen(kTmpJ9), kJ9RecordFn);
		search += std::strlen(kJ9RecordFn);
	}
	// The unit has no env(1): record the variables the script exports, by name
	// (start_j9 lays them over build_lsd_env(), which the script started from)
	std::string env_lines;
	for (usize pos = 0; pos < script.size();) {
		usize eol = script.find('\n', pos);
		if (eol == std::string::npos)
			eol = script.size();
		usize b = pos;
		while (b < eol && (script[b] == ' ' || script[b] == '\t'))
			b++;
		if (script.compare(b, 7, "export ") == 0) {
			usize n0 = b + 7, n1 = n0;
			while (n1 < eol && (std::isalnum((u8)script[n1]) || script[n1] == '_'))
				n1++;
			std::string name = script.substr(n0, n1 - n0);
			if (!name.empty() && env_lines.find("\"" + name + "=") == std::string::npos)
				env_lines += "  print -r -- \"" + name + "=$" + name + "\"\n";
		}
		pos = eol + 1;
	}
	std::string fn = std::string("\n") + kJ9RecordFn + "() {\n"
	                 "  {\n" + env_lines + "  } > " + kTmpJ9Env + "\n"
	                 "  for a in \"$@\"; do print -r -- \"$a\"; done > " + kTmpJ9Args + "\n"
	                 "}\n";
	usize first_eol = script.find('\n');
	script.insert(first_eol == std::string::npos ? 0 : first_eol, fn);

	if (!write_all(out_path, script, 0755))
		return false;
	std::printf("aa_hmi: generated %s from %s\n", out_path, used);
	return true;
}

bool dsi_dbg_has_zero_open(const std::string &text)
{
	usize pos = 0;
	while ((pos = text.find("open=0", pos)) != std::string::npos) {
		bool before_ok = (pos == 0 || text[pos - 1] == '\n' || text[pos - 1] == '\r');
		usize end = pos + 6;
		bool after_ok = (end == text.size() || text[end] == ',' ||
		                 text[end] == '\n' || text[end] == '\r' || text[end] == ' ');
		if (before_ok && after_ok)
			return true;
		pos = end;
	}
	return false;
}

// Poll /dev/dsi/dbg until CDSIMsgChannelThread has finished tearing down the
// previous j9's open fds (open=0) and reset its message queue, avoiding EBUSY
// on /dev/dsi/data under load. Falls back to a 1s sleep if /dev/dsi/dbg is absent.
void wait_dsi_channel_closed()
{
	std::string text;
	if (!read_all(kDsiDbgPath, text)) {
		usleep(1000 * 1000);
		return;
	}
	for (i32 elapsed = 0; elapsed <= kDsiCloseTimeoutMs; elapsed += kDsiPollStepMs) {
		if (dsi_dbg_has_zero_open(text)) {
			std::printf("aa_hmi: %s open=0 after %d ms\n", kDsiDbgPath, elapsed);
			return;
		}
		if (elapsed >= kDsiCloseTimeoutMs)
			break;
		usleep((useconds_t)(kDsiPollStepMs * 1000));
		if (!read_all(kDsiDbgPath, text))
			return;
	}
	std::fprintf(stderr, "WARN: %s did not reach open=0 within %d ms\n", kDsiDbgPath, kDsiCloseTimeoutMs);
}

// layermanagerV2 does not install an io_funcs.close_ocb handler, so displayables
// registered by a killed j9 remain registered forever and cause the restarted
// j9's libhybrid.so to fail with "Window surface creation failed".
void unregister_hmi_displayables()
{
	int rc = lm_open();
	if (rc != 0) {
		std::fprintf(stderr, "WARN: lm_open failed: %s (%d)\n", std::strerror(rc), rc);
		return;
	}
	// A layer manager still busy with the killed j9 can sit on a request for
	// the full 20 s; the restarted j9 must not wait behind that.
	lm_set_timeout_ms(kLmUnregisterTimeoutMs);
	unsigned t0 = log_ms();
	int rc_main = lm_unregister_displayable(kHmiMainCid);
	std::printf("aa_hmi: layermanager unregister cid=%d (rc=%d) in %llu ms\n", kHmiMainCid, rc_main,
	            (unsigned long long)(unsigned)(log_ms() - t0));
	t0 = log_ms();
	int rc_rse = lm_unregister_displayable(kHmiRseCid);
	std::printf("aa_hmi: layermanager unregister cid=%d (rc=%d) in %llu ms\n", kHmiRseCid, rc_rse,
	            (unsigned long long)(unsigned)(log_ms() - t0));
	lm_set_timeout_ms(0);
	lm_close();
}

// After unregister_hmi_displayables() detaches Layer 0, MMI3GApplication still
// considers display 0 to be in context 0 (cid=16), so restarted j9's
// DSIDisplayManagement.switchContext(0) becomes a no-op and cid=16 remains
// "Not visible". Wait for restarted j9 to re-register cid=16, then re-attach
// it to Display 0 Layer 0 unless something else (e.g. rear camera) already is.
bool wait_and_show_hmi_displayable(i32 j9_pid)
{
	int rc = lm_open();
	if (rc != 0) {
		std::fprintf(stderr, "WARN: lm_open failed before show: %s (%d)\n", std::strerror(rc), rc);
		return false;
	}
	bool registered = false;
	i32 elapsed = 0;
	for (; elapsed <= kHmiShowTimeoutMs; elapsed += kHmiShowPollStepMs) {
		if (j9_pid > 0 && kill((pid_t)j9_pid, 0) != 0) {
			std::fprintf(stderr, "WARN: /tmp/j9 (pid=%d) exited while waiting for cid=%d\n",
			             j9_pid, kHmiMainCid);
			lm_close();
			return false;
		}
		struct lm_vfb vfb;
		if (lm_get_vfb(kHmiMainCid, &vfb) == 0) {
			registered = true;
			break;
		}
		if (elapsed >= kHmiShowTimeoutMs)
			break;
		usleep((useconds_t)(kHmiShowPollStepMs * 1000));
	}
	if (!registered) {
		std::fprintf(stderr, "WARN: cid=%d not registered within %d ms\n", kHmiMainCid, kHmiShowTimeoutMs);
		lm_close();
		return false;
	}

	// Give libhybrid / ShowFirstScreen a moment to finish its first swap.
	usleep(500 * 1000);

	static char state[65536];
	usize len = 0;
	int fg = -1;
	if (lm_read_state(state, sizeof(state), &len, nullptr) == 0 && len > 0)
		fg = lm_state_layer_cid(state, 0);

	if (fg >= 0) {
		std::printf("aa_hmi: layermanager layer 0 already attached to cid=%d after %d ms\n",
		            fg, elapsed);
	} else {
		int cid = kHmiMainCid;
		int show_rc = lm_show_displayables(0, &cid, 1);
		std::printf("aa_hmi: layermanager show cid=%d after %d ms (rc=%d)\n",
		            kHmiMainCid, elapsed, show_rc);
	}
	lm_close();
	return true;
}

bool read_lines(const char *path, std::vector<std::string> &out)
{
	std::string text;
	if (!read_all(path, text))
		return false;
	usize pos = 0;
	while (pos < text.size()) {
		usize eol = text.find('\n', pos);
		if (eol == std::string::npos)
			eol = text.size();
		std::string line = text.substr(pos, eol - pos);
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		out.push_back(line);
		pos = eol + 1;
	}
	return true;
}

// Start /tmp/j9 with the argv the lsd script recorded and base_env plus the
// variables it exported, without starving its load: spawn it held
// (SPAWN_HOLD: stopped before its first instruction) at our own priority, so
// the load runs at 64r, then move its only thread to RR kJ9Prio and
// continue it.
// Writes kTmpJ9Pid. Returns the pid, or -1.
i32 start_j9(const std::vector<std::string> &base_env)
{
	std::vector<std::string> args, exported;
	if (!read_lines(kTmpJ9Args, args) || args.empty()) {
		std::fprintf(stderr, "FAIL: %s missing or empty (the lsd script did not reach j9)\n", kTmpJ9Args);
		return -1;
	}
	if (!read_lines(kTmpJ9Env, exported))
		std::fprintf(stderr, "WARN: %s missing, j9 gets the script's starting environment\n", kTmpJ9Env);
	std::vector<std::string> env = base_env;
	for (const std::string &e : exported) {
		usize eq = e.find('=');
		if (eq == std::string::npos || eq == 0)
			continue;
		bool replaced = false;
		for (std::string &b : env)
			if (b.compare(0, eq + 1, e, 0, eq + 1) == 0) {
				b = e;
				replaced = true;
				break;
			}
		if (!replaced)
			env.push_back(e);
	}

	i32 out = open(kTmpLsdLog, O_WRONLY | O_CREAT | O_APPEND, 0644);
	i32 in = open("/dev/null", O_RDONLY);
	i32 fd_map[3] = {
		in >= 0 ? in : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
	};
	struct inheritance inh;
	std::memset(&inh, 0, sizeof(inh));
	inh.flags = SPAWN_SETGROUP | SPAWN_SETSIGMASK | SPAWN_HOLD;
	inh.pgroup = SPAWN_NEWPGROUP;
	sigemptyset(&inh.sigmask);

	std::vector<char *> argv;
	argv.push_back(const_cast<char *>(kTmpJ9));
	for (std::string &a : args)
		argv.push_back(const_cast<char *>(a.c_str()));
	argv.push_back(nullptr);
	std::vector<char *> envp;
	for (std::string &e : env)
		if (!e.empty())
			envp.push_back(const_cast<char *>(e.c_str()));
	envp.push_back(nullptr);

	std::printf("aa_hmi: spawning %s held (%u args, %u env, %u exported)\n", kTmpJ9,
	            (unsigned)args.size(), (unsigned)env.size(), (unsigned)exported.size());
	unsigned t0 = log_ms();
	pid_t pid = spawn(kTmpJ9, 3, fd_map, &inh, argv.data(), envp.data());
	i32 err = errno;
	if (out >= 0)
		close(out);
	if (in >= 0)
		close(in);
	if (pid < 0) {
		std::fprintf(stderr, "FAIL: spawn %s: %s\n", kTmpJ9, std::strerror(err));
		return -1;
	}
	struct sched_param sp;
	std::memset(&sp, 0, sizeof(sp));
	sp.sched_priority = kJ9Prio;
	i32 sched_rc = SchedSet(pid, 1, SCHED_RR, &sp);
	i32 sched_err = errno;
	i32 cont_rc = kill(pid, SIGCONT);
	std::printf("aa_hmi: j9 pid %d loaded in %u ms, prio %d: %s, continued: %s\n", (int)pid,
	            (unsigned)(log_ms() - t0), kJ9Prio,
	            sched_rc == -1 ? std::strerror(sched_err) : "ok",
	            cont_rc == 0 ? "ok" : std::strerror(errno));
	char buf[16];
	std::snprintf(buf, sizeof(buf), "%d\n", (int)pid);
	(void)write_all(kTmpJ9Pid, buf, 0644);
	return (i32)pid;
}

// --- EncodeStream ---------------------------------------------------------
//
// EncodeStream (the voice encoder's native side, POI names by voice) is a
// client of the HMI's voice encoder server on 127.0.0.1:4444 (j9's
// erl/voiceencoder/SocketConnectorThread). Killing the stock j9 leaves its
// socket in CLOSE_WAIT; it never reconnects to the new j9 and, with
// io-pkt-v4-hc, keeps the unit at 100 % CPU (src/android_auto/README.md).
// So once the new j9 listens on 4444 it is restarted with its own
// arguments, at its stock priority.

constexpr const char *kEncodeStreamName = "EncodeStream";
constexpr const char *kTmpEncInfo = "/tmp/encodestream_aa.txt";
constexpr i32 kEncodeStreamPrio = 10;          // stock: 10r (pidin)
// The restarted HMI opened 4444 after ~34 s in one run; in another the
// launcher gave up at 37 s and the unit stayed at 100 %. One netstat takes
// ~1 s at 100 % CPU, so the wait runs in a copy of the launcher (`aa_hmi
// --encodestream <sd>`, started before the exec of android_auto) and polls
// every 3 s for up to 3 min, by the clock.
constexpr unsigned kEncPortWaitMs = 180000;
constexpr unsigned kEncPollStepMs = 3000;
constexpr const char *kEncWatchArg = "--encodestream";
// The stock command line (pidin arg, P1001), if pidin gives none
const char *const kEncodeStreamDefault[] = {
	"/bin/EncodeStream", "-inputfile", "/dev/shmem/sss/audiostream.pcm",
	"-outputfile", "/dev/shmem/sss/poi_name.amr", "-parallelencode",
};

// Runs a shell command with its output in kTmpEncInfo; the output, or "".
std::string shell_output(const std::string &cmd)
{
	unlink(kTmpEncInfo);
	(void)run_detached_cmd({"/bin/ksh", "-c", cmd + " > " + kTmpEncInfo + " 2>&1"}, kTmpLsdLog, false,
	                       nullptr, 5000);
	std::string text;
	(void)read_all(kTmpEncInfo, text);
	return text;
}

std::vector<std::string> split_ws(const std::string &line)
{
	std::vector<std::string> out;
	usize i = 0;
	while (i < line.size()) {
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
			i++;
		usize j = i;
		while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r')
			j++;
		if (j > i)
			out.push_back(line.substr(i, j - i));
		i = j;
	}
	return out;
}

// EncodeStream's pid and arguments from `pidin -p EncodeStream arg`
// ("<pid> /bin/EncodeStream -inputfile ..."); false when it is not running.
bool encode_stream_info(i32 &pid, std::vector<std::string> &args)
{
	std::string text = shell_output(std::string("pidin -p ") + kEncodeStreamName + " arg");
	usize pos = 0;
	while (pos < text.size()) {
		usize eol = text.find('\n', pos);
		if (eol == std::string::npos)
			eol = text.size();
		std::vector<std::string> t = split_ws(text.substr(pos, eol - pos));
		pos = eol + 1;
		if (t.size() >= 2 && std::atoi(t[0].c_str()) > 0 &&
		    t[1].size() >= std::strlen(kEncodeStreamName) &&
		    t[1].compare(t[1].size() - std::strlen(kEncodeStreamName), std::string::npos,
		                 kEncodeStreamName) == 0) {
			pid = std::atoi(t[0].c_str());
			args.assign(t.begin() + 1, t.end());
			return true;
		}
	}
	return false;
}

bool encoder_port_listening()
{
	std::string text = shell_output("netstat -an");
	usize pos = 0;
	while (pos < text.size()) {
		usize eol = text.find('\n', pos);
		if (eol == std::string::npos)
			eol = text.size();
		std::string line = text.substr(pos, eol - pos);
		pos = eol + 1;
		std::vector<std::string> t = split_ws(line);
		// "tcp 0 0 *.4444 *.* LISTEN"
		if (t.size() >= 6 && t[3] == "*.4444" && t[5] == "LISTEN")
			return true;
	}
	return false;
}

// Spawns argv detached at our priority, held, then moves it to RR prio and
// continues it (as start_j9: a load at a low priority can starve).
i32 spawn_at_prio(const std::vector<std::string> &args, i32 prio)
{
	i32 out = open(kTmpLsdLog, O_WRONLY | O_CREAT | O_APPEND, 0644);
	i32 in = open("/dev/null", O_RDONLY);
	i32 fd_map[3] = {
		in >= 0 ? in : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
	};
	struct inheritance inh;
	std::memset(&inh, 0, sizeof(inh));
	inh.flags = SPAWN_SETGROUP | SPAWN_SETSIGMASK | SPAWN_HOLD;
	inh.pgroup = SPAWN_NEWPGROUP;
	sigemptyset(&inh.sigmask);
	std::vector<char *> argv;
	for (const std::string &a : args)
		argv.push_back(const_cast<char *>(a.c_str()));
	argv.push_back(nullptr);
	pid_t pid = spawn(argv[0], 3, fd_map, &inh, argv.data(), environ);
	i32 err = errno;
	if (out >= 0)
		close(out);
	if (in >= 0)
		close(in);
	if (pid < 0) {
		std::fprintf(stderr, "WARN: spawn %s: %s\n", argv[0], std::strerror(err));
		return -1;
	}
	struct sched_param sp;
	std::memset(&sp, 0, sizeof(sp));
	sp.sched_priority = prio;
	if (SchedSet(pid, 1, SCHED_RR, &sp) == -1)
		std::fprintf(stderr, "WARN: %s prio %d: %s\n", argv[0], prio, std::strerror(errno));
	kill(pid, SIGCONT);
	return (i32)pid;
}

bool pid_alive(i32 pid)
{
	char proc_path[32];
	std::snprintf(proc_path, sizeof(proc_path), "/proc/%d", pid);
	return pid > 0 && kill((pid_t)pid, 0) == 0 && access(proc_path, F_OK) == 0;
}

void restart_encode_stream()
{
	i32 pid = -1;
	std::vector<std::string> args;
	if (!encode_stream_info(pid, args)) {
		std::printf("aa_hmi: EncodeStream not running, nothing to restart\n");
		return;
	}
	unsigned t0 = log_ms();
	bool listening = false;
	unsigned polls = 0;
	for (;;) {
		unsigned p0 = log_ms();
		polls++;
		if ((listening = encoder_port_listening()))
			break;
		if (log_ms() - t0 >= kEncPortWaitMs)
			break;
		unsigned took = log_ms() - p0;
		if (took < kEncPollStepMs)
			usleep((useconds_t)((kEncPollStepMs - took) * 1000));
	}
	if (!listening) {
		std::printf("aa_hmi: voice encoder port 4444 not listening after %u ms (%u polls): EncodeStream "
		            "left alone\n", (unsigned)(log_ms() - t0), polls);
		return;
	}
	if (args.empty() || args[0].empty() || args[0][0] != '/')
		args.assign(kEncodeStreamDefault,
		            kEncodeStreamDefault + sizeof(kEncodeStreamDefault) / sizeof(kEncodeStreamDefault[0]));
	std::printf("aa_hmi: port 4444 listening after %u ms (%u polls); restarting EncodeStream pid %d "
	            "(%u args)\n", (unsigned)(log_ms() - t0), polls, (int)pid, (unsigned)args.size());
	kill((pid_t)pid, SIGTERM);
	for (i32 i = 0; i < 10 && pid_alive(pid); i++)
		usleep(100 * 1000);
	if (pid_alive(pid)) {
		kill((pid_t)pid, SIGKILL);
		usleep(200 * 1000);
	}
	if (pid_alive(pid)) {
		std::fprintf(stderr, "WARN: EncodeStream pid %d did not stop\n", (int)pid);
		return;
	}
	// its parent may start a new one by itself: never run two
	usleep(2000 * 1000);
	i32 again = -1;
	std::vector<std::string> again_args;
	if (encode_stream_info(again, again_args) && again != pid) {
		std::printf("aa_hmi: EncodeStream came back by itself as pid %d\n", (int)again);
		return;
	}
	i32 np = spawn_at_prio(args, kEncodeStreamPrio);
	std::printf("aa_hmi: EncodeStream restarted as pid %d (prio %d)\n", (int)np, kEncodeStreamPrio);
}

// Starts `<self> --encodestream <sd>` detached, no zombie, at our own
// priority, its output in <sd>/var/aa_hmi_encodestream.log: it outlives the
// exec of android_auto below.
void start_encode_stream_watch(const char *self, const std::string &sd)
{
	std::string log = sd + "/var/aa_hmi_encodestream.log";
	i32 out = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	i32 in = open("/dev/null", O_RDONLY);
	i32 fd_map[3] = {
		in >= 0 ? in : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
		out >= 0 ? out : SPAWN_FDCLOSED,
	};
	struct inheritance inh;
	std::memset(&inh, 0, sizeof(inh));
	inh.flags = SPAWN_SETGROUP | SPAWN_SETSIGMASK | SPAWN_NOZOMBIE;
	inh.pgroup = SPAWN_NEWPGROUP;
	sigemptyset(&inh.sigmask);
	std::string self_s = self;
	std::string arg = kEncWatchArg;
	char *argv[] = {const_cast<char *>(self_s.c_str()), const_cast<char *>(arg.c_str()),
	                const_cast<char *>(sd.c_str()), nullptr};
	pid_t pid = spawn(argv[0], 3, fd_map, &inh, argv, environ);
	i32 err = errno;
	if (out >= 0)
		close(out);
	if (in >= 0)
		close(in);
	if (pid < 0)
		std::fprintf(stderr, "WARN: EncodeStream watch: spawn %s: %s\n", argv[0], std::strerror(err));
	else
		std::printf("aa_hmi: EncodeStream watch started as pid %d (var/aa_hmi_encodestream.log)\n",
		            (int)pid);
}

bool check_j9_alive(i32 &out_pid)
{
	out_pid = -1;
	std::string text;
	if (!read_all(kTmpJ9Pid, text))
		return false;
	i32 pid = std::atoi(text.c_str());
	if (pid <= 0)
		return false;
	out_pid = pid;
	if (kill((pid_t)pid, 0) != 0)
		return false;
	char proc_path[32];
	std::snprintf(proc_path, sizeof(proc_path), "/proc/%d", pid);
	return access(proc_path, F_OK) == 0;
}

void mirror_lsd_log_to_sd(const std::string &sd)
{
	if (access(kTmpLsdLog, R_OK) != 0)
		return;
	std::string dst = sd + "/var/lsd_aa.log";
	(void)copy_file(kTmpLsdLog, dst, 0644);
}

void dump_file_to_stderr(const char *path)
{
	std::string text;
	if (!read_all(path, text))
		return;
	std::fprintf(stderr, "--- %s ---\n%s\n--- end %s ---\n", path, text.c_str(), path);
}

} // namespace

i32 main(i32 argc, char *argv[])
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <sd_path> [android_auto args...]\n", argv[0]);
		return 2;
	}
	if (argc >= 3 && std::strcmp(argv[1], kEncWatchArg) == 0) {
		// the background copy: wait for the new HMI's 4444, restart EncodeStream
		std::setvbuf(stdout, nullptr, _IOLBF, 0);
		restart_encode_stream();
		return 0;
	}
	// stdout goes to a file on the card: without line buffering every step
	// after the last fflush is lost when the launcher hangs or is killed
	std::setvbuf(stdout, nullptr, _IOLBF, 0);
	std::string sd = argv[1];
	g_sd = sd;
	std::string jar_src = sd + "/aa/aa_hmi.jar";
	std::string bin_src = sd + "/apps/android_auto";

	// Load aa_hmi.jar directly from the SD card (a real FAT32 filesystem) rather
	// than copying into /tmp (/dev/shmem), because opening a bootclasspath JAR on
	// /dev/shmem breaks QNX ldqnx.so bare-soname dlopen lookups inside J9.
	if (access(jar_src.c_str(), R_OK) != 0) {
		std::fprintf(stderr, "FAIL: %s not readable: %s\n", jar_src.c_str(), std::strerror(errno));
		return 1;
	}
	std::printf("aa_hmi: copying %s -> %s\n", bin_src.c_str(), kTmpBin);
	if (!copy_file(bin_src, kTmpBin, 0755))
		return 1;
	// Stage J9 runtime BEFORE killing stock j9: MU9411 auto-unlinks /mnt/ifs-root/j9/bin/j9
	// on first exec, so aborting here leaves stock HMI completely untouched.
	if (!stage_j9_runtime(sd)) {
		std::fprintf(stderr, "aa_hmi: aborting without stopping stock j9 (run tools/extract_j9.py -> %s/aa/j9)\n",
		             sd.c_str());
		return 1;
	}
	if (!build_lsd_script(kTmpLsd, &jar_src))
		return 1;

	unlink(kTmpJ9Pid);
	unlink(kTmpJ9Args);
	unlink(kTmpJ9Env);
	std::vector<std::string> lsd_env = build_lsd_env();

	// Stop existing j9, run the patched /tmp/lsd_aa.sh from /lsd for j9's
	// command line, and start j9 in a detached process group at stock priority
	// 9 so the runner stopping android_auto leaves j9 alone.
	std::printf("aa_hmi: restarting /tmp/j9 (prio %d) with %s\n", kJ9Prio, jar_src.c_str());
	std::fflush(stdout);
	// The stock HMI's sockets and open files, before the restart: after it
	// the unit stays at 100 % CPU (io-pkt-v4-hc, EncodeStream); sd/run.sh
	// saves the same as aa_state_net.txt on the next card insert
	std::string net_cmd = "{ echo '--- netstat -an'; netstat -an; "
	                      "echo '--- pidin -p EncodeStream fds'; pidin -p EncodeStream fds; "
	                      "echo '--- pidin -p EncodeStream arg'; pidin -p EncodeStream arg; "
	                      "echo '--- pidin -p io-pkt-v4-hc fds'; pidin -p io-pkt-v4-hc fds; } > '" +
	                      sd + "/var/net_stock.txt' 2>&1";
	i32 net_rc = run_detached_cmd({"/bin/ksh", "-c", net_cmd}, kTmpLsdLog, true, nullptr, kLsdScriptTimeoutMs);
	std::printf("aa_hmi: stock network state -> var/net_stock.txt (rc=%d)\n", net_rc);
	i32 slay_rc = run_detached_cmd({"/bin/ksh", "-c", "slay -f j9 2>/dev/null || true"}, kTmpLsdLog, false,
	                               nullptr, kLsdScriptTimeoutMs);
	std::printf("aa_hmi: slay j9 done (rc=%d)\n", slay_rc);
	mirror_lsd_log_to_sd(sd);
	std::printf("aa_hmi: waiting for %s open=0\n", kDsiDbgPath);
	unsigned t_dsi = log_ms();
	wait_dsi_channel_closed();
	std::printf("aa_hmi: DSI wait done in %u ms\n", (unsigned)(log_ms() - t_dsi));
	std::printf("aa_hmi: unregistering HMI displayables\n");
	unregister_hmi_displayables();

	if (chdir("/lsd") != 0)
		std::fprintf(stderr, "WARN: chdir /lsd: %s\n", std::strerror(errno));
	std::printf("aa_hmi: running %s\n", kTmpLsd);
	// at our own priority: the script only computes j9's command line
	i32 rc = run_detached_cmd({"/bin/ksh", kTmpLsd}, kTmpLsdLog, false, &lsd_env, kLsdScriptTimeoutMs);
	std::printf("aa_hmi: %s returned rc=%d\n", kTmpLsd, rc);
	if (rc == 0)
		(void)start_j9(lsd_env);
	usleep(1500 * 1000);
	mirror_lsd_log_to_sd(sd);

	i32 j9_pid = -1;
	// -2: the script still runs (j9 in the foreground); the pid file decides
	bool alive = (rc == 0 || rc == -2) && check_j9_alive(j9_pid);
	if (!alive && rc == -2) {
		// no pid file (j9 not backgrounded): never start a second j9 next to it
		std::printf("aa_hmi: %s still running, no j9 pid; waiting for cid=%d\n", kTmpLsd, kHmiMainCid);
		alive = true;
		j9_pid = -1;
	}
	if (!alive) {
		std::fprintf(stderr, "FAIL: /tmp/j9 did not start cleanly (rc=%d, pid=%d)\n", rc, j9_pid);
		dump_file_to_stderr(kTmpLsdLog);
		std::fprintf(stderr, "aa_hmi: attempting fallback restart of stock HMI via /tmp/j9...\n");
		wait_dsi_channel_closed();
		unregister_hmi_displayables();
		if (build_lsd_script(kTmpLsdFallback, nullptr)) {
			unlink(kTmpJ9Args);
			unlink(kTmpJ9Env);
			if (run_detached_cmd({"/bin/ksh", kTmpLsdFallback}, kTmpLsdLog, false, &lsd_env,
			                     kLsdScriptTimeoutMs) == 0)
				(void)start_j9(lsd_env);
			usleep(1500 * 1000);
			mirror_lsd_log_to_sd(sd);
			i32 fb_pid = -1;
			if (check_j9_alive(fb_pid))
				(void)wait_and_show_hmi_displayable(fb_pid);
		}
		return 1;
	}
	std::printf("aa_hmi: /tmp/j9 running (pid=%d)\n", j9_pid);
	std::fflush(stdout);
	if (wait_and_show_hmi_displayable(j9_pid))
		start_encode_stream_watch(argv[0], sd);
	mirror_lsd_log_to_sd(sd);

	std::string var_dir = sd + "/var";
	if (chdir(var_dir.c_str()) != 0)
		(void)chdir("/");

	std::vector<std::string> aa_args;
	aa_args.push_back(kTmpBin);
	aa_args.push_back(sd);
	aa_args.push_back("hmi=1");
	for (i32 i = 2; i < argc; i++)
		aa_args.push_back(argv[i]);

	std::vector<char *> exec_argv;
	for (std::string &a : aa_args)
		exec_argv.push_back(const_cast<char *>(a.c_str()));
	exec_argv.push_back(nullptr);

	std::printf("aa_hmi: exec %s %s hmi=1\n", kTmpBin, sd.c_str());
	std::fflush(stdout);
	execv(kTmpBin, exec_argv.data());
	std::fprintf(stderr, "FAIL: execv %s: %s\n", kTmpBin, std::strerror(errno));
	return 127;
}
