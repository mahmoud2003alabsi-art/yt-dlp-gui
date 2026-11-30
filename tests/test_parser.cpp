// Unit tests for parser.cpp — runs on any OS (no Windows deps).
#include "../src/parser.h"
#include <cstdio>
#include <cmath>
#include <string>

using namespace ytdlp_gui;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    // ---- progress lines ------------------------------------------------
    {
        auto p = parseProgressLine("[download]  12.3% of 45.67MiB at 1.23MiB/s ETA 00:30");
        CHECK(p.has_value());
        if (p) {
            CHECK(std::fabs(p->percent - 12.3) < 1e-9);
            CHECK(p->totalSize == static_cast<int64_t>(45.67 * 1024 * 1024));
            CHECK(std::fabs(p->speedBps - 1.23 * 1024 * 1024) < 1.0);
            CHECK(std::fabs(p->etaSec - 30.0) < 1e-9);
        }
    }
    {
        auto p = parseProgressLine("[download]  50.0% of ~ 10.00MiB at 512.00KiB/s ETA 00:20");
        CHECK(p.has_value());
        if (p) {
            CHECK(p->totalSize == static_cast<int64_t>(10.0 * 1024 * 1024));
            CHECK(std::fabs(p->speedBps - 512.0 * 1024) < 1.0);
            CHECK(std::fabs(p->etaSec - 20.0) < 1e-9);
        }
    }
    {
        auto p = parseProgressLine("[download]   3.5% of Unknown size at 123.45KiB/s ETA --:--");
        CHECK(p.has_value());
        if (p) {
            CHECK(p->totalSize == 0);
            CHECK(std::fabs(p->speedBps - 123.45 * 1024) < 1.0);
            CHECK(p->etaSec < 0);
        }
    }
    {
        // Last progress line before merge: 100%, no ETA token beyond "--:--".
        auto p = parseProgressLine("[download] 100% of 45.67MiB in 00:31 at 1.50MiB/s");
        CHECK(p.has_value());
        if (p) {
            CHECK(std::fabs(p->percent - 100.0) < 1e-9);
            CHECK(p->totalSize == static_cast<int64_t>(45.67 * 1024 * 1024));
        }
    }
    {
        auto p = parseProgressLine("[download] Destination: video.mp4");
        CHECK(!p.has_value());
    }
    {
        auto p = parseProgressLine("[youtube] Extracting URL: https://youtu.be/x");
        CHECK(!p.has_value());
    }
    {
        // Long durations "01:02:03"
        auto p = parseProgressLine("[download]  10.0% of 1.00GiB at 1.00MiB/s ETA 01:02:03");
        CHECK(p.has_value());
        if (p) CHECK(std::fabs(p->etaSec - 3723.0) < 1e-9);
    }
    {
        // Fragmented (HLS/DASH) downloads append "(frag n/m)" after the ETA.
        auto p = parseProgressLine(
            "[download]  42.1% of ~  45.67MiB at    1.23MiB/s ETA 00:30 (frag 5/10)");
        CHECK(p.has_value());
        if (p) {
            CHECK(std::fabs(p->percent - 42.1) < 1e-9);
            CHECK(std::fabs(p->etaSec - 30.0) < 1e-9);
            CHECK(p->totalSize == static_cast<int64_t>(45.67 * 1024 * 1024));
            CHECK(std::fabs(p->speedBps - 1.23 * 1024 * 1024) < 1.0);
        }
    }
    {
        // Unknown speed must not be mistaken for a byte rate.
        auto p = parseProgressLine(
            "[download]   0.0% of 10.00MiB at  Unknown B/s ETA Unknown");
        CHECK(p.has_value());
        if (p) {
            CHECK(p->speedBps == 0.0);
            CHECK(p->etaSec < 0);
        }
    }
    {
        // Downloaded bytes are derived from percent * total size.
        auto p = parseProgressLine("[download]  50.0% of 100.00MiB at 5.00MiB/s ETA 00:10");
        CHECK(p.has_value());
        if (p) CHECK(p->downloaded == static_cast<int64_t>(50.0 * 1024 * 1024));
    }

    // ---- format selectors ------------------------------------------------
    CHECK(formatSelectorFor(Quality::Best) == "bestvideo+bestaudio/best");
    CHECK(formatSelectorFor(Quality::HD720).find("height<=720") != std::string::npos);
    CHECK(formatSelectorFor(Quality::AudioOnly) == "bestaudio/best");

    // ---- JSON format listing (yt-dlp -J) ------------------------------
    {
        VideoInfo v;
        const char* json =
            "{"
            "\"id\":\"dQw4w9WgXcQ\","
            "\"title\":\"Rick Astley \\u2014 Never Gonna Give You Up\","
            "\"duration\":212,"
            "\"formats\":["
            "{\"format_id\":\"140\",\"ext\":\"m4a\",\"vcodec\":\"none\","
            " \"acodec\":\"mp4a.40.2\",\"height\":null,\"fps\":null,"
            " \"filesize\":3445886,\"tbr\":129.9,"
            " \"format_note\":\"audio medium\",\"resolution\":\"audio only\"},"
            "{\"format_id\":\"160\",\"ext\":\"mp4\",\"vcodec\":\"avc1.4d400c\","
            " \"acodec\":\"none\",\"height\":144,\"fps\":25,"
            " \"filesize\":800000,\"tbr\":100.0,"
            " \"format_note\":\"144p\",\"resolution\":\"256x144\"},"
            "{\"format_id\":\"137\",\"ext\":\"mp4\",\"vcodec\":\"avc1.640028\","
            " \"acodec\":\"none\",\"height\":1080,\"fps\":25,"
            " \"filesize\":50000000,\"tbr\":2000.0,"
            " \"format_note\":\"1080p\",\"resolution\":\"1920x1080\"}"
            "]"
            "}";
        CHECK(parseVideoInfoJson(json, v));
        CHECK(v.id == "dQw4w9WgXcQ");
        CHECK(v.title == "Rick Astley \xE2\x80\x94 Never Gonna Give You Up");
        CHECK(v.formats.size() == 3);
        if (v.formats.size() == 3) {
            const auto& f140 = v.formats[0];
            CHECK(f140.id == "140" && f140.ext == "m4a");
            CHECK(!f140.hasVideo() && f140.hasAudio());
            CHECK(f140.filesize == 3445886);
            CHECK(std::fabs(f140.tbr - 129.9) < 0.01);
            const auto& f160 = v.formats[1];
            CHECK(f160.height == 144 && f160.fps == 25);
            CHECK(f160.hasVideo() && !f160.hasAudio());
            const auto& f137 = v.formats[2];
            CHECK(f137.height == 1080);
            CHECK(f137.hasVideo());
        }
    }
    {
        // filesize null + filesize_approx fallback + unknown fields skipped
        VideoInfo v;
        const char* json =
            "{\"id\":\"x\",\"title\":\"t\","
            "\"unknown_thing\":{\"nested\":[1,2,{\"a\":true}]},"
            "\"formats\":[{"
            "\"format_id\":\"251\",\"ext\":\"webm\","
            "\"vcodec\":\"none\",\"acodec\":\"opus\","
            "\"filesize\":null,\"filesize_approx\":5300000,"
            "\"tbr\":130.0}]}";
        CHECK(parseVideoInfoJson(json, v));
        CHECK(v.formats.size() == 1);
        if (!v.formats.empty())
            CHECK(v.formats[0].filesize == 5300000);
    }
    {
        // broken JSON must fail, not crash
        VideoInfo v;
        CHECK(!parseVideoInfoJson("{ broken", v));
        CHECK(!parseVideoInfoJson("", v));
        CHECK(!parseVideoInfoJson("[{\"type\":\"playlist\"}]", v)); // playlists rejected
    }

    // ---- helpers -----------------------------------------------------------
    CHECK(humanSize(1536) == "1.50 KiB");
    CHECK(humanSize(0) == "0 B");
    CHECK(humanSize(3.0 * 1024 * 1024 * 1024) == "3.00 GiB");
    CHECK(humanTime(75) == "01:15");
    CHECK(humanTime(-1) == "--:--");
    CHECK(humanTime(3723) == "01:02:03");

    if (failures == 0) printf("ALL TESTS PASSED\n");
    else printf("%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
