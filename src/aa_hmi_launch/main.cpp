// aa_hmi - zero-flash Phase 2 runner entry for MMI 3G+ P1001.
// Copies aa/aa_hmi.jar and apps/android_auto to /tmp, generates /tmp/lsd_aa.sh
// from stock /lsd/lsd.sh with DSITRACER=/tmp/aa_hmi.jar, restarts j9 in its
// own detached process group, then execv()s /tmp/android_auto <sd> hmi=1 so
// runner monitors android_auto until SD pull without touching j9.
#include "types.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {

constexpr const char *kTmpJar = "/tmp/aa_hmi.jar";
constexpr const char *kTmpBin = "/tmp/android_auto";
constexpr const char *kTmpLsd = "/tmp/lsd_aa.sh";
constexpr const char *kTmpLsdLog = "/tmp/lsd_aa.log";
constexpr const char *kStockMarker = "DSITRACER=/lsd/DSITracer.jar";
constexpr const char *kPatchedMarker = "DSITRACER=/tmp/aa_hmi.jar";

bool copy_file(const std::string &src, const std::string &dst, mode_t mode)
{
	int in = open(src.c_str(), O_RDONLY);
	if (in < 0) {
		std::fprintf(stderr, "FAIL: open %s: %s\n", src.c_str(), std::strerror(errno));
		return false;
	}
	int out = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (out < 0) {
		int e = errno;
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
	int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, mode);
	if (fd < 0) {
		std::fprintf(stderr, "FAIL: create %s: %s\n", path.c_str(), std::strerror(errno));
		return false;
	}
	usize off = 0;
	while (off < data.size()) {
		isize w = write(fd, data.data() + off, data.size() - off);
		if (w <= 0) {
			int e = errno;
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

// Spawn a command in its own process group with an empty signal mask and
// stdin/stdout/stderr redirected so child background processes (j9) never
// inherit runner's fds or process group.
int run_detached_cmd(const std::vector<std::string> &args, const char *log_path)
{
	int out = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
	int in = open("/dev/null", O_RDONLY);
	int fd_map[3] = {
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

	pid_t pid = spawn(argv[0], 3, fd_map, &inh, argv.data(), environ);
	int err = errno;
	if (out >= 0)
		close(out);
	if (in >= 0)
		close(in);
	if (pid < 0) {
		std::fprintf(stderr, "FAIL: spawn %s: %s\n", argv[0], std::strerror(err));
		return -1;
	}
	int st = 0;
	while (waitpid(pid, &st, 0) < 0) {
		if (errno != EINTR) {
			std::fprintf(stderr, "FAIL: waitpid %s: %s\n", argv[0], std::strerror(errno));
			return -1;
		}
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool build_lsd_script()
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
	usize pos = script.find(kStockMarker);
	if (pos == std::string::npos) {
		std::fprintf(stderr, "FAIL: %s does not contain %s\n", used, kStockMarker);
		return false;
	}
	script.replace(pos, std::strlen(kStockMarker), kPatchedMarker);
	if (!write_all(kTmpLsd, script, 0755))
		return false;
	std::printf("aa_hmi: generated %s from %s\n", kTmpLsd, used);
	return true;
}

} // namespace

int main(int argc, char *argv[])
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <sd_path> [android_auto args...]\n", argv[0]);
		return 2;
	}
	std::string sd = argv[1];
	std::string jar_src = sd + "/aa/aa_hmi.jar";
	std::string bin_src = sd + "/apps/android_auto";

	std::printf("aa_hmi: copying %s -> %s\n", jar_src.c_str(), kTmpJar);
	if (!copy_file(jar_src, kTmpJar, 0644))
		return 1;
	std::printf("aa_hmi: copying %s -> %s\n", bin_src.c_str(), kTmpBin);
	if (!copy_file(bin_src, kTmpBin, 0755))
		return 1;
	if (!build_lsd_script())
		return 1;

	// Stop existing j9 and launch patched /tmp/lsd_aa.sh from /lsd in a
	// detached process group so runner killing/stopping android_auto leaves j9 alone.
	std::printf("aa_hmi: restarting j9 with %s\n", kTmpJar);
	std::fflush(stdout);
	run_detached_cmd({"/bin/ksh", "-c", "slay -f j9 2>/dev/null || true"}, kTmpLsdLog);
	usleep(1000 * 1000);

	if (chdir("/lsd") != 0)
		std::fprintf(stderr, "WARN: chdir /lsd: %s\n", std::strerror(errno));
	int rc = run_detached_cmd({"/bin/ksh", kTmpLsd}, kTmpLsdLog);
	if (rc != 0) {
		std::fprintf(stderr, "FAIL: %s exited %d (see %s)\n", kTmpLsd, rc, kTmpLsdLog);
		return 1;
	}

	std::string var_dir = sd + "/var";
	if (chdir(var_dir.c_str()) != 0)
		(void)chdir("/");

	std::vector<std::string> aa_args;
	aa_args.push_back(kTmpBin);
	aa_args.push_back(sd);
	aa_args.push_back("hmi=1");
	for (int i = 2; i < argc; i++)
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
