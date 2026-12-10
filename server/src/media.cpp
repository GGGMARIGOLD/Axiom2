#include "media.hpp"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <vector>

extern char** environ;

namespace axiom::media {

std::string sniff_video(const std::string& d) {
  if (d.size() > 12 && d.compare(4, 4, "ftyp") == 0) return "mp4";
  if (d.size() > 4 && d.compare(0, 4, "\x1A\x45\xDF\xA3") == 0) return "webm";
  return "";
}

std::string sniff_image(const std::string& d) {
  if (d.size() > 4 && static_cast<unsigned char>(d[0]) == 0xFF && static_cast<unsigned char>(d[1]) == 0xD8 &&
      static_cast<unsigned char>(d[2]) == 0xFF)
    return "jpg";
  if (d.size() > 8 && d.compare(0, 8, "\x89PNG\r\n\x1A\n") == 0) return "png";
  return "";
}

static uint32_t be32(const std::string& d, size_t i) {
  return (uint32_t(static_cast<unsigned char>(d[i])) << 24) | (uint32_t(static_cast<unsigned char>(d[i + 1])) << 16) |
         (uint32_t(static_cast<unsigned char>(d[i + 2])) << 8) | uint32_t(static_cast<unsigned char>(d[i + 3]));
}

static bool strip_jpeg(const std::string& d, std::string& out) {
  out.assign("\xFF\xD8", 2);
  size_t i = 2;
  while (i + 1 < d.size()) {
    if (static_cast<unsigned char>(d[i]) != 0xFF) return false;
    while (i < d.size() && static_cast<unsigned char>(d[i]) == 0xFF) i++;  // fill bytes
    if (i >= d.size()) return false;
    unsigned char m = d[i++];
    if (m == 0xDA) {  // start of scan: the rest is image data
      out.append("\xFF", 1);
      out.append(d, i - 1, std::string::npos);
      return true;
    }
    if (m == 0xD9) { out.append("\xFF\xD9", 2); return true; }
    if ((m >= 0xD0 && m <= 0xD7) || m == 0x01) {
      out.push_back('\xFF');
      out.push_back(static_cast<char>(m));
      continue;
    }
    if (i + 2 > d.size()) return false;
    size_t len = (size_t(static_cast<unsigned char>(d[i])) << 8) | static_cast<unsigned char>(d[i + 1]);
    if (len < 2 || i + len > d.size()) return false;
    // Drop APP1 (EXIF/XMP, incl. GPS), APP3-APP15 and comments. Keep APP0 (JFIF), APP2 (colour profile).
    bool drop = m == 0xE1 || (m >= 0xE3 && m <= 0xEF) || m == 0xFE;
    if (!drop) {
      out.push_back('\xFF');
      out.push_back(static_cast<char>(m));
      out.append(d, i, len);
    }
    i += len;
  }
  return false;
}

static bool strip_png(const std::string& d, std::string& out) {
  out = d.substr(0, 8);
  size_t i = 8;
  while (i + 12 <= d.size()) {
    uint32_t len = be32(d, i);
    if (len > d.size() || i + 12 + len > d.size()) return false;
    std::string type = d.substr(i + 4, 4);
    bool drop = type == "tEXt" || type == "zTXt" || type == "iTXt" || type == "eXIf" || type == "tIME";
    if (!drop) out.append(d, i, 12 + len);
    i += 12 + len;
    if (type == "IEND") return true;
  }
  return false;
}

bool strip_image_metadata(const std::string& in, const std::string& kind, std::string& out) {
  if (kind == "jpg") return strip_jpeg(in, out);
  if (kind == "png") return strip_png(in, out);
  return false;
}

bool png_size(const std::string& d, unsigned& w, unsigned& h) {
  if (d.size() < 24 || d.compare(12, 4, "IHDR") != 0) return false;
  w = be32(d, 16);
  h = be32(d, 20);
  return true;
}

// Runs a program directly (no shell, so no injection) with a time limit.
static bool run(std::vector<std::string> args, int timeout_s) {
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
  pid_t pid;
  int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  if (rc != 0) return false;
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_s);
  int status = 0;
  for (;;) {
    pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (r < 0) return false;
    if (std::chrono::steady_clock::now() > deadline) {
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}

bool ffmpeg_available() { return run({"ffmpeg", "-version"}, 10); }

bool transcode(const std::string& in, const std::string& out_mp4, const std::string& out_poster, double poster_at) {
  namespace fs = std::filesystem;
  bool ok = run({"ffmpeg", "-nostdin", "-y", "-hide_banner", "-loglevel", "error", "-i", in,
                 "-map", "0:v:0", "-map", "0:a:0?", "-t", "3600", "-threads", "2",
                 // Fit inside 1920x1080 (landscape) or 1080x1920 (portrait); keep even dimensions.
                 "-vf",
                 "scale='if(gt(iw,ih),min(1920,iw),min(1080,iw))':'if(gt(iw,ih),min(1080,ih),min(1920,ih))'"
                 ":force_original_aspect_ratio=decrease,scale=trunc(iw/2)*2:trunc(ih/2)*2",
                 "-c:v", "libx264", "-preset", "veryfast", "-crf", "23", "-pix_fmt", "yuv420p",
                 "-c:a", "aac", "-b:a", "128k", "-map_metadata", "-1", "-movflags", "+faststart", out_mp4},
                4 * 3600);
  std::error_code ec;
  if (!ok || !fs::exists(out_mp4, ec) || fs::file_size(out_mp4, ec) == 0) {
    fs::remove(out_mp4, ec);
    return false;
  }
  if (!poster_frame(out_mp4, poster_at, out_poster)) poster_frame(out_mp4, 0, out_poster);
  return true;
}

bool poster_frame(const std::string& video, double at, const std::string& out_jpg) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::remove(out_jpg, ec);
  char t[32];
  std::snprintf(t, sizeof t, "%.2f", at < 0 ? 0 : at);
  return run({"ffmpeg", "-nostdin", "-y", "-hide_banner", "-loglevel", "error", "-ss", t, "-i", video,
              "-frames:v", "1", "-vf", "scale='if(gt(iw,ih),1280,540)':-2", "-q:v", "3", "-map_metadata", "-1", out_jpg},
             60) &&
         fs::exists(out_jpg, ec) && fs::file_size(out_jpg, ec) > 0;
}

// Runs a program and captures its standard output (small outputs only).
static bool run_capture(std::vector<std::string> args, std::string& out, int timeout_s) {
  int fds[2];
  if (pipe(fds) != 0) return false;
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
  posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addclose(&fa, fds[0]);
  pid_t pid;
  int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  close(fds[1]);
  if (rc != 0) { close(fds[0]); return false; }
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_s);
  char buf[512];
  fcntl(fds[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  for (;;) {
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0 && out.size() < 4096) out.append(buf, n);
    pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) {
      while ((n = read(fds[0], buf, sizeof buf)) > 0 && out.size() < 4096) out.append(buf, n);
      break;
    }
    if (r < 0 || std::chrono::steady_clock::now() > deadline) {
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      close(fds[0]);
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  close(fds[0]);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

double duration(const std::string& video) {
  std::string out;
  if (!run_capture({"ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", video}, out, 30))
    return 0;
  try {
    return std::stod(out);
  } catch (...) {
    return 0;
  }
}

static const std::vector<std::string> kEncode = {"-c:v", "libx264", "-preset", "veryfast", "-crf", "23",
                                                 "-pix_fmt", "yuv420p", "-map_metadata", "-1", "-movflags", "+faststart"};

bool duet(const std::string& original, const std::string& reply, const std::string& out_mp4) {
  std::vector<std::string> a = {"ffmpeg", "-nostdin", "-y", "-hide_banner", "-loglevel", "error", "-i", original,
                                "-i", reply, "-t", "600", "-threads", "2", "-filter_complex",
                                "[0:v]scale=540:960:force_original_aspect_ratio=increase,crop=540:960,setsar=1[a];"
                                "[1:v]scale=540:960:force_original_aspect_ratio=increase,crop=540:960,setsar=1[b];"
                                "[a][b]hstack=inputs=2:shortest=1,pad=1080:1920:0:480:black[v]",
                                "-map", "[v]", "-map", "1:a?", "-c:a", "aac", "-b:a", "128k", "-shortest"};
  a.insert(a.end(), kEncode.begin(), kEncode.end());
  a.push_back(out_mp4);
  return run(a, 600);
}

bool replace_audio(const std::string& video, const std::string& sound_source, const std::string& out_mp4) {
  std::string out;
  run_capture({"ffprobe", "-v", "error", "-select_streams", "a", "-show_entries", "stream=index", "-of", "csv=p=0",
               sound_source},
              out, 30);
  if (out.empty()) return false;
  return run({"ffmpeg", "-nostdin", "-y", "-hide_banner", "-loglevel", "error", "-i", video, "-stream_loop", "-1",
              "-i", sound_source, "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a", "aac", "-b:a", "128k",
              "-shortest", "-map_metadata", "-1", "-movflags", "+faststart", out_mp4},
             300);
}

}  // namespace axiom::media
