// Checking and cleaning uploaded files.
#pragma once
#include <string>

namespace axiom::media {

// Decides the container from the file's bytes: "mp4" for MP4/MOV/M4V (ISO BMFF),
// "webm" for WebM/Matroska, "" for anything else.
std::string sniff_video(const std::string& data);

// "jpg", "png" or "" for anything else. SVG and other formats are never accepted.
std::string sniff_image(const std::string& data);

// Removes EXIF/XMP/comments/text chunks (GPS location, camera serials, ...) from a JPEG or PNG.
// Returns false if the file is malformed.
bool strip_image_metadata(const std::string& in, const std::string& kind, std::string& out);

// Reads width/height from a PNG header; false if not readable.
bool png_size(const std::string& data, unsigned& w, unsigned& h);

// True if an `ffmpeg` binary can be run.
bool ffmpeg_available();

// Re-encodes any video ffmpeg understands into H.264/AAC MP4 (max 1080x1920, metadata removed,
// fast start) and writes a JPEG poster frame. Returns false if the MP4 couldn't be made.
bool transcode(const std::string& in, const std::string& out_mp4, const std::string& out_poster);

}  // namespace axiom::media
