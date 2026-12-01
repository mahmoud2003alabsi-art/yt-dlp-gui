// ============================================================
//  test_drive.cpp — unit tests for the credential-free Drive
//  layer: link parsing, public URLs, the folder-page decoder and
//  the quality hints.  No network, no Windows.
// ============================================================
#include "../src/drive.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace ytdlp_gui;

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failed;                                                      \
        }                                                                    \
    } while (0)

// Drive writes the folder JSON inside a single-quoted JS string with every
// double quote turned into \x22.
static std::string asDriveJsLiteral(const std::string& json) {
    std::string out;
    out.reserve(json.size() * 2);
    for (char c : json) {
        if (c == '"') out += "\\x22";
        else out += c;
    }
    return out;
}

int main() {
    // ---- link parsing ---------------------------------------------------
    {
        DriveRef r = parseDriveUrl("https://drive.google.com/drive/folders/1AbCdEfGhIjKlMnOpQrStUv");
        CHECK(r.valid() && r.kind == DriveRef::Kind::Folder);
        CHECK(r.id == "1AbCdEfGhIjKlMnOpQrStUv");

        r = parseDriveUrl("https://drive.google.com/drive/u/0/folders/1AbCdEfGhIjKlMnOpQrStUv?usp=sharing");
        CHECK(r.kind == DriveRef::Kind::Folder);

        r = parseDriveUrl("https://drive.google.com/file/d/1XyZ0123456789abcdef/view?usp=drivesdk");
        CHECK(r.kind == DriveRef::Kind::File);
        CHECK(r.id == "1XyZ0123456789abcdef");

        r = parseDriveUrl("https://drive.google.com/open?id=1QwErTy1234567890asdf");
        CHECK(r.kind == DriveRef::Kind::File);

        r = parseDriveUrl("https://drive.usercontent.google.com/download?id=1QwErTy1234567890asdf&export=download");
        CHECK(r.kind == DriveRef::Kind::File);

        CHECK(!parseDriveUrl("https://www.youtube.com/watch?v=abc").valid());
        CHECK(!parseDriveUrl("https://example.com/folders/1AbCdEfGhIjKlMnOp").valid());
    }

    // ---- public URLs ----------------------------------------------------
    {
        const std::string folder = driveFolderPageUrl("1AbCdEfGhIjKlMnOpQrStUv");
        CHECK(folder == "https://drive.google.com/drive/folders/1AbCdEfGhIjKlMnOpQrStUv?usp=sharing");

        const std::string embedded = driveEmbeddedFolderUrl("1AbCdEfGhIjKlMnOpQrStUv");
        CHECK(embedded.find("embeddedfolderview?id=1AbCdEfGhIjKlMnOpQrStUv") != std::string::npos);

        const std::string media = driveMediaUrl("1AbCdEfGhIjKlMnOpQrStUv");
        CHECK(media.find("drive.usercontent.google.com/download?id=1AbCdEfGhIjKlMnOpQrStUv") != std::string::npos);
        CHECK(media.find("confirm=t") != std::string::npos);
        CHECK(media.find("key=") == std::string::npos);           // no API key anywhere

        CHECK(driveFilePageUrl("1AbCdEfGhIjKlMnOpQrStUv").find("/file/d/1AbCdEfGhIjKlMnOpQrStUv/view") != std::string::npos);
    }

    // ---- escaping -------------------------------------------------------
    {
        CHECK(jsUnescape("\\x5b\\x22a\\x22\\x5d") == "[\"a\"]");
        CHECK(jsUnescape("a\\/b") == "a/b");
        CHECK(jsUnescape("a\\\\b") == "a\\b");
        CHECK(jsUnescape("a\\u0026b") == "a&b");
        // Arabic "م" = U+0645 -> D9 85 in UTF-8
        CHECK(jsUnescape("\\u0645") == "\xD9\x85");
        // UTF-8 bytes written as \xNN survive as bytes.
        CHECK(jsUnescape("\\xd9\\x85") == "\xD9\x85");
        CHECK(jsUnescape("plain") == "plain");

        CHECK(htmlUnescape("a &amp; b") == "a & b");
        CHECK(htmlUnescape("&lt;x&gt;") == "<x>");
        CHECK(htmlUnescape("it&#39;s") == "it's");
    }

    // ---- folder page: the _DRIVE_ivd listing ---------------------------
    {
        const std::string json =
            "["
            "[[\"1AbCdEfGhIjKlMnOpQrStUv\",\"0B0parent000000000000\",\"محاضرة 1.mp4\","
            "\"video/mp4\",\"1.2 MB\"],"
            "\"next-page-token\"],"
            "[[\"1XyZ0123456789abcdefGh\",\"0B0parent000000000000\",\"photo.jpg\","
            "\"image/jpeg\",\"300 KB\"]],"
            "[[\"1QwErTy1234567890asdfGh\",\"0B0parent000000000000\",\"Movie.1080p.mkv\","
            "\"video/x-matroska\",\"2.4 GB\"]]"
            "]";
        const std::string page =
            "<html><head><title>My folder - Google Drive</title></head><body><script>"
            "window['_DRIVE_ivd'] = '" + asDriveJsLiteral(json) + "';</script></body></html>";

        std::vector<DriveFile> files;
        CHECK(parseDriveFolderHtml(page, files));
        CHECK(files.size() == 3);

        int videos = 0;
        for (const auto& f : files)
            if (f.video) ++videos;
        CHECK(videos == 2);

        if (files.size() == 3) {
            CHECK(files[0].id == "1AbCdEfGhIjKlMnOpQrStUv");
            CHECK(files[0].name == "محاضرة 1.mp4");
            CHECK(files[0].mime == "video/mp4");
            CHECK(files[0].size > 1200000 && files[0].size < 1300000);   // 1.2 MB
            CHECK(files[0].quality.empty());                             // the name says nothing

            CHECK(!files[1].video);                                      // photo.jpg
            CHECK(files[2].quality == "1080p");
            CHECK(files[2].size > 2000000000LL);                         // 2.4 GB
        }
    }

    // ---- folder page: the embedded view fallback -----------------------
    {
        const std::string page =
            "<div class=\"flip-entry\" id=\"entry-1AbCdEfGhIjKlMnOpQrSt\">"
            "<div class=\"flip-entry-title\">Clip 720p &amp; more.mp4</div></div>"
            "<div class=\"flip-entry\" id=\"entry-1XyZ0123456789abcdefG\">"
            "<div class=\"flip-entry-title\">notes.pdf</div></div>";

        std::vector<DriveFile> files;
        CHECK(parseDriveFolderHtml(page, files));
        CHECK(files.size() == 2);
        if (files.size() == 2) {
            CHECK(files[0].id == "1AbCdEfGhIjKlMnOpQrSt");
            CHECK(files[0].name == "Clip 720p & more.mp4");
            CHECK(files[0].video);
            CHECK(files[0].quality == "720p");
            CHECK(!files[1].video);
        }
    }

    // ---- pages that are not a listing ----------------------------------
    {
        std::vector<DriveFile> files;
        CHECK(!parseDriveFolderHtml("<html><body>Sign in</body></html>", files));
        CHECK(files.empty());
    }

    // ---- single file page ----------------------------------------------
    {
        DriveFile f;
        CHECK(parseDriveFileHtml("<html><head><title>My clip.mp4 - Google Drive</title></head></html>",
                                 "1AbCdEfGhIjKlMnOpQrStUv", f));
        CHECK(f.name == "My clip.mp4");
        CHECK(f.id == "1AbCdEfGhIjKlMnOpQrStUv");
        CHECK(f.video);

        DriveFile g;
        CHECK(!parseDriveFileHtml("<html><head><title>Google Drive</title></head></html>",
                                  "1AbCdEfGhIjKlMnOpQrStUv", g));
    }

    // ---- quality hints --------------------------------------------------
    {
        CHECK(qualityFromName("Movie.1080p.mkv") == "1080p");
        CHECK(qualityFromName("clip 4K.mp4") == "4K");
        CHECK(qualityFromName("clip.2160p.mp4") == "4K");
        CHECK(qualityFromName("clip.720p.webm") == "720p");
        CHECK(qualityFromName("4kids.mp4").empty());        // not a resolution token
        CHECK(qualityFromName("video.mp4").empty());
        CHECK(qualityFromName("").empty());
    }

    // ---- video detection ------------------------------------------------
    {
        CHECK(looksLikeVideo("video/mp4", "x"));
        CHECK(looksLikeVideo("", "movie.MKV"));
        CHECK(looksLikeVideo("", "clip.webm"));
        CHECK(!looksLikeVideo("image/jpeg", "photo.jpg"));
        CHECK(!looksLikeVideo("application/pdf", "a.pdf"));
        CHECK(!looksLikeVideo("application/vnd.google-apps.folder", "subfolder"));
    }

    // ---- file names ------------------------------------------------------
    {
        CHECK(sanitizeFileName("a/b:c*?.mp4") == "a_b_c__.mp4");
        CHECK(sanitizeFileName("trailing. ") == "trailing");
        CHECK(sanitizeFileName("") == "drive-file");
        CHECK(sanitizeFileName("محاضرة 1.mp4") == "محاضرة 1.mp4");
    }

    std::printf(g_failed ? "\n%d of %d checks FAILED\n" : "\nALL DRIVE TESTS PASSED (%d checks)\n",
                g_failed ? g_failed : g_checks, g_checks);
    return g_failed ? 1 : 0;
}
