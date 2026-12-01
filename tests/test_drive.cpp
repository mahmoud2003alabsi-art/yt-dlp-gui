// Unit tests for drive.cpp — link parsing, API URLs and JSON decoding.
// Platform independent (the API-key storage is not exercised here).
#include "../src/drive.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace ytdlp_gui;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main() {
    // ---- link parsing ---------------------------------------------------
    {
        auto r = parseDriveUrl("https://drive.google.com/drive/folders/1AbCdEfGhIjKlMnOpQrStUvWxYz012345?usp=sharing");
        CHECK(r.kind == DriveRef::Kind::Folder);
        CHECK(r.id == "1AbCdEfGhIjKlMnOpQrStUvWxYz012345");
    }
    {
        auto r = parseDriveUrl("https://drive.google.com/drive/u/0/folders/1AbCdEfGhIjKlMnOpQrStUvWxYz012345");
        CHECK(r.kind == DriveRef::Kind::Folder);
    }
    {
        auto r = parseDriveUrl("https://drive.google.com/file/d/1AbCdEfGhIjKlMnOpQrStUvWxYz012345/view?usp=drive_link");
        CHECK(r.kind == DriveRef::Kind::File);
        CHECK(r.id == "1AbCdEfGhIjKlMnOpQrStUvWxYz012345");
    }
    {
        auto r = parseDriveUrl("https://drive.google.com/open?id=1AbCdEfGhIjKlMnOpQrStUvWxYz012345");
        CHECK(r.kind == DriveRef::Kind::File);
    }
    {
        auto r = parseDriveUrl("https://drive.usercontent.google.com/download?id=1AbCdEfGhIjKlMnOpQrStUvWxYz012345&export=download");
        CHECK(r.kind == DriveRef::Kind::File);
    }
    {
        auto r = parseDriveUrl("https://www.youtube.com/watch?v=dQw4w9WgXcQ");
        CHECK(r.kind == DriveRef::Kind::None);
        CHECK(!r.valid());
    }
    {
        // A Drive link without a usable id must not be treated as valid.
        auto r = parseDriveUrl("https://drive.google.com/drive/my-drive");
        CHECK(r.kind == DriveRef::Kind::None);
    }

    // ---- API key shape --------------------------------------------------
    CHECK(isGoogleApiKey("AIzaSyB1c2D3e4F5g6H7i8J9k0L1m2N3o4P5q6R"));
    CHECK(!isGoogleApiKey("AIza-too-short"));
    CHECK(!isGoogleApiKey("BZaSyA1234567890abcdefghijklmnopqrstu"));
    CHECK(!isGoogleApiKey(""));

    // ---- URLs -----------------------------------------------------------
    {
        const std::string key = "AIzaSyB1c2D3e4F5g6H7i8J9k0L1m2N3o4P5q6R";
        const std::string list = driveListUrl("FOLDER1234567890", key);
        CHECK(list.find("https://www.googleapis.com/drive/v3/files?q=") == 0);
        CHECK(list.find("%27FOLDER1234567890%27%20in%20parents") != std::string::npos);
        CHECK(list.find("&key=" + key) != std::string::npos);
        CHECK(list.find("videoMediaMetadata") != std::string::npos);

        const std::string media = driveMediaUrl("FILE1234567890", key);
        CHECK(media.find("/files/FILE1234567890?alt=media&key=") != std::string::npos);

        const std::string meta = driveFileUrl("FILE1234567890", key);
        CHECK(meta.find("/files/FILE1234567890?fields=") != std::string::npos);

        // page tokens are opaque: "~!!x=y" must not break the query string.
        const std::string paged = driveListUrl("FOLDER1234567890", key, "~!!a=b/c+d");
        CHECK(paged.find("&pageToken=~%21%21a%3Db%2Fc%2Bd") != std::string::npos);
        CHECK(paged.find("&pageToken=") > paged.find("&key="));
        CHECK(driveListUrl("FOLDER1234567890", key, "").find("pageToken") == std::string::npos);
    }

    // ---- files.list response -------------------------------------------
    {
        const std::string json =
            "{\"files\":["
            "{\"id\":\"1AbCdEfGhIjKlMnOpQrStUvWxYz012345\","
            "\"name\":\"محاضرة 1.mp4\",\"mimeType\":\"video/mp4\","
            "\"size\":\"734003200\","
            "\"videoMediaMetadata\":{\"width\":1920,\"height\":1080,"
            "\"durationMillis\":\"3600000\"}},"
            "{\"id\":\"2AbCdEfGhIjKlMnOpQrStUvWxYz012345\","
            "\"name\":\"clip.webm\",\"mimeType\":\"video/webm\"},"
            "{\"id\":\"3AbCdEfGhIjKlMnOpQrStUvWxYz012345\","
            "\"name\":\"ملزمة.pdf\",\"mimeType\":\"application/pdf\","
            "\"size\":\"1024\"}"
            "],\"nextPageToken\":\"tok123\"}";

        std::vector<DriveFile> files;
        std::string next;
        CHECK(parseDriveListJson(json, files, next));
        CHECK(next == "tok123");
        CHECK(files.size() == 3);
        if (files.size() == 3) {
            CHECK(files[0].name == "محاضرة 1.mp4");
            CHECK(files[0].size == 734003200);
            CHECK(files[0].width == 1920);
            CHECK(files[0].height == 1080);
            CHECK(files[0].durationSec > 3599.0 && files[0].durationSec < 3601.0);
            CHECK(files[0].video);
            CHECK(files[0].mime == "video/mp4");

            CHECK(files[1].size == 0);            // no size field
            CHECK(files[1].height == 0);
            CHECK(files[1].video);                // by extension

            CHECK(!files[2].video);               // pdf
            CHECK(files[2].size == 1024);
        }
    }
    {
        // An API error object must parse without inventing files.
        std::vector<DriveFile> files;
        std::string next;
        CHECK(parseDriveListJson(
            "{\"error\":{\"code\":403,\"message\":\"The caller does not have permission\"}}",
            files, next));
        CHECK(files.empty());
    }
    {
        std::vector<DriveFile> files;
        std::string next;
        CHECK(!parseDriveListJson("not json at all", files, next));
    }

    // ---- files.get response --------------------------------------------
    {
        DriveFile f;
        CHECK(parseDriveFileJson(
            "{\"id\":\"9AbCdEfGhIjKlMnOpQrStUvWxYz012345\",\"name\":\"movie.mkv\","
            "\"mimeType\":\"video/x-matroska\",\"size\":\"1234567\","
            "\"videoMediaMetadata\":{\"width\":3840,\"height\":2160,"
            "\"durationMillis\":\"5400000\"}}", f));
        CHECK(f.name == "movie.mkv");
        CHECK(f.size == 1234567);
        CHECK(f.height == 2160);
        CHECK(f.video);
        CHECK(driveQualityLabel(f) == "4K");
    }

    // ---- quality labels -------------------------------------------------
    {
        DriveFile f;
        f.height = 1080; CHECK(driveQualityLabel(f) == "1080p");
        f.height = 720;  CHECK(driveQualityLabel(f) == "720p");
        f.height = 480;  CHECK(driveQualityLabel(f) == "480p");
        f.height = 240;  CHECK(driveQualityLabel(f) == "240p");
        f.height = 0;    CHECK(driveQualityLabel(f).empty());
    }

    // ---- video detection ------------------------------------------------
    CHECK(looksLikeVideo("video/quicktime", "x"));
    CHECK(looksLikeVideo("", "lecture.MP4"));
    CHECK(looksLikeVideo("", "a.b.webm"));
    CHECK(!looksLikeVideo("application/pdf", "notes.pdf"));
    CHECK(!looksLikeVideo("", "noext"));

    // ---- file names -----------------------------------------------------
    {
        CHECK(sanitizeFileName("a:b*c?.mp4") == "a_b_c_.mp4");
        CHECK(sanitizeFileName("  name.  ") == "  name");
        CHECK(sanitizeFileName("") == "video");
        CHECK(sanitizeFileName("محاضرة.mp4") == "محاضرة.mp4");
    }

    if (failures == 0) {
        printf("ALL DRIVE TESTS PASSED\n");
        return 0;
    }
    printf("%d check(s) failed\n", failures);
    return 1;
}
