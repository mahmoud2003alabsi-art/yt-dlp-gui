# محمّل الفيديوهات — yt-dlp GUI / yt-dlp Video Downloader

<div dir="rtl">

## نظرة عامة

برنامج بواجهة رسومية عربية (من اليمين إلى اليسار) مكتوب بلغة **C++17** باستخدام Win32 API الخالص — بدون أي مكتبات واجهة خارجية — يعمل كواجهة أمامية لبرنامج سطر الأوامر **yt-dlp**.

## طريقة الاستخدام (ثلاث خطوات فقط)

1. **الصق رابط الفيديو** في الحقل الأول.
2. اضغط **«جلب الجودات»** (أو Enter) — يستعلم البرنامج عن الفيديو عبر `yt-dlp -J` ويعرض لك **كل الجودات المتوفرة فعليًا** لهذا الفيديو: الدقة، الامتداد، الحجم أو البت-ريت، وخيارات الصوت فقط.
3. اختر الجودة واضغط **«تنزيل」**.

## المزايا

- **جلب الجودات المتاحة فعليًا** من الفيديو نفسه (وليس قائمة ثابتة) مع عنوان الفيديو.
- **واجهة عربية RTL** كاملة مع خط واضح ولوحة سجل مباشرة.
- **نافذة قابلة للتحجيم** بتنسيق يتمدّد مع الحجم، وواضحة على الشاشات عالية الدقة (High-DPI).
- **شريط تقدم حيّ** يعرض النسبة المئوية والسرعة والوقت المتبقي والحجم المُنزَّل/الإجمالي.
- **خيارات صوت فقط** (m4a/webm) تُحمَّل كما هي بدون إعادة ترميز، مع صفّ **MP3** لمن يريد التحويل.
- **أفضل جودة** تجمع الفيديو+الصوت تلقائيًا (mp4 مع بديل mkv).
- **أسماء ملفات عربية** محفوظة كما هي (بدون تقييدها بحروف لاتينية).
- **اختيار مجلد الحفظ** (الافتراضي: `Videos\yt-dlp-gui`).
- **سجل تحميلات** بطابع زمني يعرض مخرجات yt-dlp لحظة بلحظة (بما فيها تحذيرات stderr).
- **زر إلغاء** يقتل شجرة عملية yt-dlp بالكامل (مع ffmpeg التابعة) فورًا.
- **كشف تلقائي** لـ yt-dlp و ffmpeg: يبحث بجانب البرنامج أولًا ثم في `PATH`.
- **GitHub Actions** تبني الـ EXE تلقائيًا مع كل دفعة (push) — حمّل artifact من صفحة Actions.

## المتطلبات

| المتطلب | ملاحظات |
|---|---|
| Windows 10 / 11 (64-bit) | لا يحتاج مثبّتًا — ملف EXE واحد |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) | ضع `yt-dlp.exe` في مجلد داخل `PATH` أو بجانب البرنامج |
| [ffmpeg](https://www.gyan.dev/ffmpeg/builds/) | ضروري لدمج الصوت والصورة (أيضًا في `PATH`) |

## التثبيت والتشغيل

1. ثبّت `yt-dlp.exe` و `ffmpeg.exe` وأضفهما إلى `PATH` (أسهل طريقة: `winget install yt-dlp` ثم `winget install Gyan.FFmpeg`).
2. شغّل `yt-dlp-gui.exe` — لا حاجة لأي تثبيت.
3. الصق الرابط، اضغط «جلب الجودات»، اختر الجودة، ثم «تنزيل».

## البناء من المصدر

### باستخدام MinGW-w64 (التجميع التقاطعي من لينكس)

```bash
sudo apt install g++-mingw-w64-x86-64-posix mingw-w64-x86-64-dev
cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build -j
```

### باستخدام MSYS2 على ويندوز

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake
cmake -B build -G "MinGW Makefiles"
cmake --build build -j
```

### باستخدام Visual Studio

افتح المجلد في VS (File → Open → CMake...) واختر بنية x64-Release ثم Build.

### بنية سطر الأوامر المباشرة (بدون CMake)

```bash
# 1) الموارد: ملفّ البيان (visual styles + دعم DPI) يُدمج داخل الـ EXE
windres -I resources resources/app.rc -O coff -o app.res

# 2) البرنامج
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -municode -mwindows \
    src/main.cpp src/downloader.cpp src/parser.cpp app.res \
    -o yt-dlp-gui.exe \
    -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -luuid
```

> ملف `resources/app.rc` يُدمج تلقائيًا عند البناء عبر CMake أو عبر GitHub Actions.

## الاختبارات

```bash
g++ -std=c++17 -o test_parser tests/test_parser.cpp src/parser.cpp && ./test_parser
# ALL TESTS PASSED
```

## بنية المشروع

```
yt-dlp-gui/
├── src/
│   ├── parser.h/.cpp    # تحليل أسطر تقدم yt-dlp (دوال نقية قابلة للاختبار)
│   ├── downloader.h/.cpp# محرك التحميل: خيط + أنبوب + رسائل للواجهة
│   └── main.cpp         # واجهة Win32 الرسومية
├── tests/
│   └── test_parser.cpp  # اختبارات وحدة للمحلل
├── resources/
│   ├── app.rc           # الموارد (يُضمّن البيان)
│   └── app.manifest     # Visual styles + دعم DPI
├── CMakeLists.txt
└── README.md
```

## كيف يعمل؟

1. عند الضغط على «تحميل» يبني البرنامج سطر أوامر yt-dlp المناسب (منتقي الصيغة حسب الجودة، أو وضع MP3، أو وضع قائمة التشغيل).
2. يُنشئ عملية yt-dlp عبر `CreateProcessW` مع أنبوب (`CreatePipe`) يلتقط `stdout` و`stderr`.
3. خيط عامل يقرأ المخرجات سطرًا بسطر؛ كل سطر تقدم `[download] 42.1% of ...` يُحلل بالدوال النقية في `parser.cpp` ثم يُرسل إلى خيط الواجهة عبر `PostMessage` (`WM_APP_PROGRESS`).
4. تعرض الواجهة شريط التقدم والسرعة والوقت المتبقي، وتضيف الأسطر الأخرى إلى السجل.
5. عند الانتهاء تصل رسالة `WM_APP_DONE` مع كود الخروج.

## ملاحظات

- تُحفظ أسماء الملفات بلغتها الأصلية (العربية وغيرها). أضف `--restrict-filenames` داخل `buildArgs()` إن أردت أسماء لاتينية فقط.
- أمر الإلغاء يستخدم `taskkill /T /F` لإنهاء yt-dlp وأي عملية ffmpeg تابعة، حتى لو ضغطت «إلغاء» قبل بدء العملية.
- مخرجات `stderr` تُقرأ في خيط منفصل، لذلك لا تُفسِد بيانات `yt-dlp -J` ولا تُوقف التحميل عند امتلاء الأنبوب.
- البرنامج لا يحتوي على أي تتبّع أو إعلانات؛ إنه غلاف بسيط حول yt-dlp.

## الترخيص

الكود متاح تحت رخصة MIT — استخدمه وعدّله بحرية. احترم شروط استخدام المواقع التي تحمل منها المحتوى وحقوق النشر في بلدك.

</div>

---

# yt-dlp Video Downloader (English)

## Overview

A C++17 Windows GUI front-end for **yt-dlp**, written against the raw Win32 API — no external GUI frameworks. The UI is fully in Arabic with right-to-left layout.

## Usage (three steps)

1. **Paste the video URL**.
2. Press **"Fetch qualities"** (or Enter) — the app queries the video with `yt-dlp -J` and lists **the qualities actually available for that exact video**: resolution, extension, size or bitrate, plus audio-only options.
3. Pick a quality and press **"Download"**.

## Features

- **Real available qualities** fetched from the video itself (not a fixed list), with the video title.
- Native **RTL Arabic interface** with a live log panel.
- **Resizable window** with a responsive layout, crisp on **high-DPI** screens.
- **Live progress bar**: percent, speed, ETA and downloaded/total size.
- **Audio-only options** (m4a/webm) kept as-is, plus an **MP3** conversion row.
- **Best quality** merges video+audio automatically (mp4, falling back to mkv).
- **Unicode file names** preserved (Arabic titles stay readable).
- **Output folder picker** (default: `Videos\yt-dlp-gui`).
- **Timestamped download log** streaming yt-dlp output, stderr warnings included.
- **Cancel button** that kills the whole yt-dlp process tree immediately.
- **Automatic yt-dlp / ffmpeg detection**: next to the app first, then `PATH`.

## Requirements

| Requirement | Notes |
|---|---|
| Windows 10 / 11 (64-bit) | Single portable EXE, no installer |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) | `yt-dlp.exe` in `PATH` or next to the app |
| [ffmpeg](https://www.gyan.dev/ffmpeg/builds/) | Required for merging and MP3 conversion (also in `PATH`) |

## Install & Run

1. Install yt-dlp and ffmpeg and add them to `PATH` (easiest: `winget install yt-dlp`, then `winget install Gyan.FFmpeg`).
2. Run `yt-dlp-gui.exe` — no installation needed.
3. Paste a URL, pick a quality, press **Download**.

## Building from Source

### Cross-compile from Linux (MinGW-w64)

```bash
sudo apt install g++-mingw-w64-x86-64-posix mingw-w64-x86-64-dev
cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build -j
```

### MSYS2 on Windows

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake
cmake -B build -G "MinGW Makefiles"
cmake --build build -j
```

### Visual Studio

Open the folder (File → Open → CMake...), select the x64-Release configuration and build.

### Plain command line (no CMake)

```bash
# 1) Resources: the manifest (visual styles + DPI awareness) goes into the EXE
windres -I resources resources/app.rc -O coff -o app.res

# 2) The app
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -municode -mwindows \
    src/main.cpp src/downloader.cpp src/parser.cpp app.res \
    -o yt-dlp-gui.exe \
    -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -luuid
```

> `resources/app.rc` is compiled automatically by CMake and by the GitHub Actions build.

## Tests

```bash
g++ -std=c++17 -o test_parser tests/test_parser.cpp src/parser.cpp && ./test_parser
# ALL TESTS PASSED
```

## Project Layout

```
yt-dlp-gui/
├── src/
│   ├── parser.h/.cpp     # yt-dlp progress-line parsing (pure, testable)
│   ├── downloader.h/.cpp # engine: thread + pipe + GUI messages
│   └── main.cpp          # Win32 GUI
├── tests/
│   └── test_parser.cpp   # parser unit tests
├── resources/
│   ├── app.rc            # resources (embeds the manifest)
│   └── app.manifest      # visual styles + DPI awareness
├── CMakeLists.txt
└── README.md
```

## How It Works

1. On "Download" the app builds the yt-dlp command line (format selector for the chosen quality, or MP3 mode, or playlist mode).
2. It spawns yt-dlp with `CreateProcessW`, capturing `stdout`/`stderr` through an anonymous pipe.
3. A worker thread reads the stream line by line; every `[download] 42.1% of ...` line is parsed by the pure functions in `parser.cpp` and posted to the GUI thread via `PostMessage` (`WM_APP_PROGRESS`).
4. The GUI updates the progress bar, speed and ETA, and appends everything else to the log.
5. `WM_APP_DONE` arrives with the process exit code when finished.

## Notes

- File names keep their original language (Arabic and others); add `--restrict-filenames` in `buildArgs()` if you prefer ASCII-only names.
- Cancel uses `taskkill /T /F` so yt-dlp and any child ffmpeg processes all die — even when Cancel is pressed before the process has started.
- stdout and stderr are read on separate threads, so a chatty stderr never corrupts `yt-dlp -J` output nor blocks the pipe.
- No telemetry, no ads — just a thin wrapper around yt-dlp.

## License

MIT. Use and modify freely. Respect the terms of service of the sites you download from and the copyright laws of your country.
