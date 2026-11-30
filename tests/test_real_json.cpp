// Integration test: parse REAL yt-dlp -J output (fetched to a file).
// Usage: test_real_json <file.json>
#include "../src/parser.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace ytdlp_gui;

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: %s <json-file>\n", argv[0]); return 2; }
    std::ifstream in(argv[1]);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string json = ss.str();
    printf("json bytes: %zu\n", json.size());

    VideoInfo v;
    if (!parseVideoInfoJson(json, v)) {
        printf("PARSE FAILED\n");
        return 1;
    }
    printf("title: %s\n", v.title.substr(0, 70).c_str());
    printf("id: %s\n", v.id.c_str());
    printf("formats: %zu\n", v.formats.size());
    int video = 0, audio = 0, both = 0;
    for (const auto& f : v.formats) {
        if (f.hasVideo() && f.hasAudio()) ++both;
        else if (f.hasVideo()) ++video;
        else if (f.hasAudio()) ++audio;
    }
    printf("video-only: %d, audio-only: %d, combined: %d\n", video, audio, both);
    // Show a few parsed rows.
    int shown = 0;
    for (size_t i = v.formats.size(); i-- > 0 && shown < 8; ) {
        const auto& f = v.formats[i];
        printf("  id=%-6s ext=%-5s h=%-5d fps=%-3d tbr=%-7.0f size=%lld\n",
               f.id.c_str(), f.ext.c_str(), f.height, f.fps, f.tbr,
               (long long)f.filesize);
        ++shown;
    }
    return 0;
}
