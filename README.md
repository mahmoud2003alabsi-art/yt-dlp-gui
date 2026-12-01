# محمّل الفيديوهات — yt-dlp GUI / yt-dlp Video Downloader

<div dir="rtl">

## نظرة عامة

برنامج بواجهة رسومية عربية (من اليمين إلى اليسار) مكتوب بلغة **C++17** باستخدام Win32 API الخالص — بدون أي مكتبات واجهة خارجية — يعمل كواجهة أمامية لبرنامج سطر الأوامر **yt-dlp**.

## طريقة الاستخدام (خطوتان فقط)

1. **الصق رابط الفيديو** في الحقل الأول — يبدأ الجلب تلقائيًا، أو اضغط Enter.
2. اختر الجودة من القائمة، ثم اضغط الزر الأزرق الكبير **«تنزيل»**.

الزر الكبير يتغيّر بنفسه حسب الحالة: «جلب الجودات» ← «جارٍ الجلب…» ← «تنزيل» ← «جارٍ التنزيل…»،
فلا تحتاج أن تعرف أي زر يجب أن تضغط. وتبقى كل الخيارات المتقدمة (المجلد، الأدوات، السجل) في مكانها
بدون أن تعترض طريقك.

## الشكل والواجهة

واجهة مسطّحة حديثة مرسومة يدويًا بـ GDI (بدون أي مكتبة واجهات):
رأس متدرّج اللون مع أيقونة التطبيق، وبطاقات بيضاء بحواف دائرية وظل خفيف،
وأزرار مرسومة بالكامل (تدرّج عند مرور المؤشر، حلقة تركيز عند استخدام لوحة المفاتيح)،
وشريط تقدم رفيع ينمو من اليمين، وسطر حالة يتلوّن حسب النتيجة (أخضر عند النجاح، أحمر عند الخطأ).
كل المقاسات تُحسب من DPI الشاشة (96 / 120 / 144 / 192) فتبقى النصوص حادّة ومرتّبة.

<p align="center">
  <img src="docs/ui-preview.png" alt="واجهة البرنامج" width="820">
  <br>
  <sub>معاينة التصميم بمقاساته الحقيقية (٨٢٠×٧٢٠) — أزرار مرسومة يدويًا وشريط تقدم ينمو من اليمين</sub>
</p>

## المزايا

- **جلب الجودات المتاحة فعليًا** من الفيديو نفسه (وليس قائمة ثابتة) مع عنوان الفيديو.
- **واجهة عربية RTL** كاملة، بخطوط نظام واضحة (Segoe UI) وأيقونات Segoe MDL2.
- **زر واحد ذكي** يتغيّر بين الجلب والتنزيل حسب الحالة — أبسط ما يمكن لمستخدم لأول مرة.
- **جلب تلقائي عند لصق الرابط**، والضغط على Enter يعمل من أي حقل.
- **نافذة قابلة للتحجيم** بتنسيق يتمدّد مع الحجم، وواضحة على الشاشات عالية الدقة (High-DPI).
- **شريط تقدم حيّ** يعرض النسبة المئوية والسرعة والوقت المتبقي والحجم المُنزَّل/الإجمالي.
- **خيارات صوت فقط** (m4a/webm) تُحمَّل كما هي بدون إعادة ترميز، مع صفّ **MP3** لمن يريد التحويل.
- **أفضل جودة** تجمع الفيديو+الصوت تلقائيًا (mp4 مع بديل mkv).
- **أسماء ملفات عربية** محفوظة كما هي (بدون تقييدها بحروف لاتينية).
- **اختيار مجلد الحفظ** (الافتراضي: `Videos\yt-dlp-gui`).
- **سجل تحميلات** بطابع زمني يعرض مخرجات yt-dlp لحظة بلحظة (بما فيها تحذيرات stderr).
- **زر إلغاء** يقتل شجرة عملية yt-dlp بالكامل (مع ffmpeg التابعة) فورًا.
- **Google Drive بلا أي مفتاح**: تصفّح مجلدًا مشتركًا برابط، واختر الفيديو من قائمة منسدلة تعرض الاسم والجودة والحجم.
- **يدير أدواته بنفسه**: ينزّل/يحدّث yt-dlp و ffmpeg داخل مجلد البرنامج بضغطة زر أو عند أول تشغيل — بدون PATH ولا تثبيت.
- **كشف تلقائي** لـ yt-dlp و ffmpeg: بجانب البرنامج ← مجلد الأدوات ← `PATH`.
- **GitHub Actions** تبني الـ EXE تلقائيًا مع كل دفعة (push) — حمّل artifact من صفحة Actions.

## المتطلبات

| المتطلب | ملاحظات |
|---|---|
| Windows 10 / 11 (64-bit) | لا يحتاج مثبّتًا — مجلد واحد فقط |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) | **يُجهَّز تلقائيًا** — لا حاجة لتثبيته يدويًا |
| [ffmpeg](https://github.com/BtbN/FFmpeg-Builds/releases) | **يُجهَّز تلقائيًا** (للدمج ولتحويل MP3) |

## التشغيل — طريقتان، كلتاهما بدون أي إعداد

> ### ⚠ ظهرت شاشة زرقاء: «Windows protected your PC» والناشر غير معروف؟
>
> هذه شاشة **SmartScreen** من ويندوز نفسه، وليست رسالة من البرنامج: تظهر لأي ملف
> `exe` **غير موقّع رقميًا** حُمّل من الإنترنت. البرنامج سليم ولم يتغيّر شيء فيه — لكن
> ويندوز لا يعرف «الناشر» لأنه لا توجد شهادة توقيع (شراؤها يتم بهوية الشركة).
>
> **الحل الأسهل — خطوة واحدة تمنع ظهورها تمامًا:**
>
> 1. **قبل** فكّ الضغط: زر الفأرة الأيمن على `yt-dlp-gui-portable.zip` ← **خصائص / Properties**.
> 2. أسفل تبويب «عام» ضع علامة على **«إلغاء الحجب» / «Unblock»** ← **موافق / OK**.
> 3. الآن فكّ الضغط وشغّل `yt-dlp-gui.exe` — لن تظهر الشاشة الزرقاء إطلاقًا.
>
> (وللنسخة المفردة: نفس الشيء على `yt-dlp-gui.exe` مباشرة: يمين ← خصائص ← إلغاء الحجب ← موافق.)
>
> **وإن ظهرت مرة:** اضغط **More info / مزيد من المعلومات** ثم **Run anyway / تشغيل على أي حال**،
> ويتذكّر ويندوز القرار لهذا الملف ولن يعيد السؤال.
>
> **الحل الجذري (لمن يوزّع البرنامج):** توقيع الـ EXE بشهادة Code Signing. أضفت خطوة توقيع
> اختيارية في `.github/workflows/build.yml` تعمل تلقائيًا إذا وضعت السرّين
> `WINDOWS_CERT_PFX_BASE64` و`WINDOWS_CERT_PASSWORD` في إعدادات المستودع، وتُتجاهل بصمت
> إن لم يوجدا.
>
> ملاحظة: بعض أجهزة Windows 11 الحديثة تُشغّل **Smart App Control** فيمنع البرامج غير الموقّعة
> بدون خيار «تشغيل على أي حال»؛ في هذه الحالة الحل الوحيد هو التوقيع أو إيقاف هذه الميزة
> من إعدادات ويندوز.

### 1) ملف البرنامج وحده — **الافتراضي، ٤٤٦ ك.ب فقط**

1. من صفحة **Actions** ← آخر تشغيل ناجح على `main` ← نزّل الأثر `yt-dlp-gui-windows`.
2. شغّل `yt-dlp-gui.exe`: في أول تشغيل يسألك «هل تريد تنزيل الأدوات تلقائيًا؟» اضغط **نعم**،
   فينزّل `yt-dlp.exe` و`ffmpeg.exe` إلى `%LOCALAPPDATA%\yt-dlp-gui\bin` مع شريط تقدّم.
3. بعدها لا تحتاج أي شيء: البرنامج يستخدم أدواته الخاصة تلقائيًا، ويمكنك تحديثها من زر «الأدوات».

> التنزيل الأول للأدوات ≈ ٢٢٠ م.ب (مرة واحدة فقط). حجم البرنامج نفسه **أقل من نصف ميجابايت**.

### 2) الحزمة الكاملة بدون إنترنت — عند الطلب، ≈ ٩٠ م.ب

الحزمة الضخمة **لا تُبنى تلقائيًا** حتى لا تثقل صفحة Actions: معظم حجمها هو `ffmpeg.exe`
(≈ ٨٥ م.ب) و`yt-dlp.exe` (≈ ١٧ م.ب)، أما البرنامج فـ ٤٤٦ ك.ب. لبنائها عند الحاجة:

1. تبويب **Actions** ← **Build Windows EXE** ← زر **Run workflow**.
2. ✔ ضع علامة على خيار **«Also build the offline bundle»** ثم شغّل.
3. نزّل الأثر `yt-dlp-gui-portable`، فكّ ضغطه، وشغّل `yt-dlp-gui.exe` — كل شيء بجانبه ويعمل بلا إنترنت.

### ترتيب البحث عن الأدوات

`مجلد البرنامج` ← `%LOCALAPPDATA%\yt-dlp-gui\bin` ← `PATH` — ويظهر المسار المستخدم في السجل عند بدء التشغيل.

### زر «⚙ الأدوات»

- إن كانت الأدوات ناقصة: ينزّلها.
- إن كانت موجودة: يحدّثها (مفيد جدًا إذا توقّف التنزيل لأن المواقع تغيّرت).

## Google Drive — تصفّح المجلد ونزّل ما تختاره (بلا مفتاح API)

لا مفتاح، ولا تسجيل دخول، ولا مشروع Google Cloud. البرنامج يقرأ **نفس الصفحة العامة**
التي يفتحها المتصفح عندما تفتح رابط المجلد، ثم يستخرج منها أسماء الفيديوهات وأحجامها.

1. شارك المجلد في Drive بخيار **«أي شخص لديه الرابط»** (Viewer يكفي).
2. الصق رابط المجلد في البرنامج واضغط **«جلب الجودات»**.
3. تظهر **قائمة منسدلة بسهم ▼** فيها كل فيديو في المجلد، وكل سطر يعرض:
   `الاسم — الجودة • الحجم`
   مثال: `محاضرة 1.mp4 — 1080p • 1.2 GB`، وإن لم يذكر الاسم جودة معيّنة يُكتب
   `الجودة الأصلية` (أي أن الملف يُنزَّل كما رفعه صاحبه، دون إعادة ترميز).
4. اختر الفيديو واضغط **«تنزيل»** — يُنزَّل مباشرة من Drive مع شريط تقدّم وإلغاء.

**ملاحظات صريحة:**
- تعرض Google للزائر غير المسجّل الاسم والحجم، ولا تعرض دقّة الفيديو نفسها (1080p/720p)؛
  لذلك تُستخرج الجودة من اسم الملف إن كانت مكتوبة فيه، وإلا تُكتب «الجودة الأصلية».
- يظهر ما يعرضه Drive للزائر: الملفات من نوع فيديو. مستندات Google (Docs/Sheets) لا تُعرض.
- مجلد بحسابك **غير** مشترك برابط لا يمكن قراءته بدون تسجيل دخول، وهذا خارج نطاق البرنامج.
- المجلدات الكبيرة جدًا: يُدمج ما تعرضه الصفحة الرئيسية (أول دفعة مع الأحجام) مع صفحة
  `embeddedfolderview` (كل الملفات بالأسماء) لتعطي أطول قائمة ممكنة.
- إن أعاد Google صفحة تحذير بدل ملف الفيديو، يحذف البرنامج الملف الناتج وينبّهك بدل أن
  يحفظ صفحة HTML باسم فيديو.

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
    src/main.cpp src/downloader.cpp src/parser.cpp src/tools.cpp src/theme.cpp \
    src/drive.cpp src/http.cpp app.res \
    -o yt-dlp-gui.exe \
    -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -luuid -lurlmon -lwinhttp
```

> ملف `resources/app.rc` يُدمج تلقائيًا عند البناء عبر CMake أو عبر GitHub Actions.

## الاختبارات

```bash
g++ -std=c++17 -o test_parser tests/test_parser.cpp src/parser.cpp && ./test_parser
# on Windows add: -lole32 -luuid
g++ -std=c++17 -o test_drive  tests/test_drive.cpp  src/drive.cpp  && ./test_drive
# ALL TESTS PASSED / ALL DRIVE TESTS PASSED
```

## بنية المشروع

```
yt-dlp-gui/
├── src/
│   ├── parser.h/.cpp    # تحليل أسطر تقدم yt-dlp (دوال نقية قابلة للاختبار)
│   ├── downloader.h/.cpp# محرك التحميل: خيط + أنبوب + رسائل للواجهة
│   ├── tools.h/.cpp     # تنزيل yt-dlp و ffmpeg تلقائيًا + فكّ ضغط ffmpeg
│   ├── proc.h           # مساعدات تشغيل العمليات والتقاط المخرجات
│   ├── messages.h       # رسائل الخيوط إلى الواجهة (WM_APP_*)
│   ├── theme.h/.cpp     # لوحة الألوان والخطوط ورسوم الأزرار والبطاقات
│   ├── drive.h/.cpp     # روابط Google Drive + قراءة صفحة المجلد العامة
│   ├── picker.h/.cpp    # القائمة المنسدلة المرسومة يدويًا (مع سهم ▼)
│   ├── http.h/.cpp      # WinHTTP: جلب JSON وتنزيل مباشر مع تقدّم
│   ├── json.h           # قارئ JSON صغير مشترك
│   └── main.cpp         # واجهة Win32 الرسومية
├── tests/
│   └── test_parser.cpp  # اختبارات وحدة للمحلل
├── resources/
│   ├── app.rc           # الموارد (الأيقونة + البيان)
│   ├── app.ico          # أيقونة التطبيق (16 → 256 بكسل)
│   ├── app.manifest     # Visual styles + دعم DPI
│   └── PORTABLE-README.txt  # ملف التعليمات داخل الحزمة الجاهزة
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

## Usage (two steps)

1. **Paste the video URL** — fetching starts by itself, or press Enter.
2. Pick a quality and press the big blue **"Download"** button.

That one button renames itself as the work progresses (fetch → fetching → download →
downloading), so there is never a question of which control to press. Everything else
(folder, tools, log) stays available without getting in the way.

## Look and feel

A modern flat UI drawn by hand with GDI — no UI toolkit. Gradient header with the app
icon, white rounded cards with a soft contact shadow, fully custom-drawn buttons
(hover tint, focus ring), a slim right-to-left progress bar, and a status line that
turns green on success and red on failure. Every metric is derived from the monitor
DPI, so text stays crisp at 100 %, 125 %, 150 % and 200 %.

<p align="center">
  <img src="docs/ui-preview.png" alt="App window" width="820">
  <br>
  <sub>Layout preview at its real metrics (820×720) — hand-drawn buttons, right-to-left progress bar</sub>
</p>

## Features

- **Real available qualities** fetched from the video itself (not a fixed list), with the video title.
- Native **RTL Arabic interface** with Segoe UI typography and Segoe MDL2 icons.
- **One smart action button** that switches between fetch and download — the simplest possible first run.
- **Auto-fetch on paste**, and Enter works from any field.
- **Resizable window** with a responsive layout, crisp on **high-DPI** screens.
- **Live progress bar**: percent, speed, ETA and downloaded/total size.
- **Audio-only options** (m4a/webm) kept as-is, plus an **MP3** conversion row.
- **Best quality** merges video+audio automatically (mp4, falling back to mkv).
- **Unicode file names** preserved (Arabic titles stay readable).
- **Output folder picker** (default: `Videos\yt-dlp-gui`).
- **Timestamped download log** streaming yt-dlp output, stderr warnings included.
- **Cancel button** that kills the whole yt-dlp process tree immediately.
- **Google Drive, no key needed**: browse a link-shared folder and pick a video from a drop-down that shows the name, quality and size.
- **Self-managing tools**: downloads/updates yt-dlp and ffmpeg into its own folder on demand — no `PATH`, no installers.
- **Automatic detection** order: app folder → app tool folder → `PATH`.

## Requirements

| Requirement | Notes |
|---|---|
| Windows 10 / 11 (64-bit) | One portable folder, no installer |
| [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) | **Installed automatically** — nothing to do by hand |
| [ffmpeg](https://github.com/BtbN/FFmpeg-Builds/releases) | **Installed automatically** (merging + MP3) |

## Run it — two ways, both zero-setup

> ### ⚠ Blue screen saying "Windows protected your PC" / Unknown publisher?
>
> That is **SmartScreen**, a Windows feature — not a message from this app. It appears
> for any **unsigned** `exe` downloaded from the internet, because Windows cannot name a
> publisher without a code-signing certificate.
>
> **One-step fix that removes it for good:**
>
> 1. **Before** unzipping, right-click `yt-dlp-gui-portable.zip` → **Properties**.
> 2. At the bottom of the *General* tab tick **Unblock** → **OK**.
> 3. Unzip and run `yt-dlp-gui.exe` — the blue screen will not appear at all.
>
> (Single EXE: do the same on `yt-dlp-gui.exe` itself.)
>
> **If it already appeared:** *More info* → *Run anyway*; Windows remembers that choice
> for the file.
>
> **Real fix for distributors:** sign the EXE. `.github/workflows/build.yml` contains an
> optional signing step that activates when the repository secrets
> `WINDOWS_CERT_PFX_BASE64` and `WINDOWS_CERT_PASSWORD` exist, and is skipped silently
> when they don't.
>
> Note: some fresh Windows 11 installs enable **Smart App Control**, which blocks unsigned
> apps outright with no "Run anyway" button. The only fixes there are signing the binary or
> turning that feature off in Windows settings.

### 1) The bare EXE — **default, 446 KB**

1. **Actions** tab → last green run on `main` → download the `yt-dlp-gui-windows` artifact.
2. Run `yt-dlp-gui.exe`; on first start it asks "download the tools automatically?" —
   press **Yes** and it fetches `yt-dlp.exe` + `ffmpeg.exe` into
   `%LOCALAPPDATA%\yt-dlp-gui\bin`, with progress in the window.
3. That's it: the app always prefers its own copies and «الأدوات» updates them.

> The one-time tool download is ≈ 220 MB. The application itself is under half a megabyte.

### 2) Offline bundle — on request, ≈ 90 MB

The big bundle is **not built automatically** so the Actions page stays light: almost all of
its size is `ffmpeg.exe` (≈ 85 MB) plus `yt-dlp.exe` (≈ 17 MB); the app is 446 KB.
To produce it:

1. **Actions** → **Build Windows EXE** → **Run workflow**.
2. Tick **"Also build the offline bundle"** and run.
3. Download `yt-dlp-gui-portable`, unzip, run `yt-dlp-gui.exe` — everything is beside it and
   works without internet.

### Tool lookup order

`app folder` → `%LOCALAPPDATA%\yt-dlp-gui\bin` → `PATH`; the path in use is
logged at startup.

### The "⚙ Tools" button

- Missing tools → it downloads them.
- Tools present → it updates them (handy whenever a site change breaks downloads).

## Google Drive — browse a folder and download what you pick (no API key)

No key, no sign-in, no Google Cloud project. The app reads **the same public page a
browser shows** for a shared folder link and takes the names and sizes from it.

1. Share the folder in Drive as **"Anyone with the link"** (Viewer is enough).
2. Paste the folder link and press the fetch button.
3. A **drop-down with a wide ▼ arrow** lists every video in the folder, one row each:
   `name — quality • size`, e.g. `lecture 1.mp4 — 1080p • 1.2 GB`. When the name does not
   carry a resolution the row says `original quality` (the file is downloaded exactly as
   it was uploaded, no re-encoding).
4. Pick one and press **Download** — it streams straight from Drive with progress and cancel.

**Honest limits:** Google shows a signed-out visitor the name and size, but not the video
resolution, so the quality column is read from the file name when it is there. Only video
files are listed; a folder that is not link-shared needs a sign-in and is out of scope.
Very large folders are assembled from two public pages (the folder page, which carries
sizes, plus `embeddedfolderview`, which carries names only).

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
    src/main.cpp src/downloader.cpp src/parser.cpp src/tools.cpp src/theme.cpp \
    src/drive.cpp src/http.cpp app.res \
    -o yt-dlp-gui.exe \
    -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32 -lole32 -luuid -lurlmon -lwinhttp
```

> `resources/app.rc` is compiled automatically by CMake and by the GitHub Actions build.

## Tests

```bash
g++ -std=c++17 -o test_parser tests/test_parser.cpp src/parser.cpp && ./test_parser
# on Windows add: -lole32 -luuid
g++ -std=c++17 -o test_drive  tests/test_drive.cpp  src/drive.cpp  && ./test_drive
# ALL TESTS PASSED / ALL DRIVE TESTS PASSED
```

## Project Layout

```
yt-dlp-gui/
├── src/
│   ├── parser.h/.cpp     # yt-dlp progress-line parsing (pure, testable)
│   ├── downloader.h/.cpp # engine: thread + pipes + GUI messages
│   ├── tools.h/.cpp      # in-app yt-dlp / ffmpeg download + unzip
│   ├── proc.h            # child-process helpers (pipes, quoting, kill)
│   ├── messages.h        # worker -> GUI messages (WM_APP_*)
│   ├── theme.h/.cpp      # palette, fonts, button/card painting
│   ├── drive.h/.cpp      # Google Drive links + public folder-page decoding
│   ├── picker.h/.cpp     # the self-drawn drop-down (visible ▼ arrow)
│   ├── http.h/.cpp       # WinHTTP: JSON fetch + streamed download with progress
│   ├── json.h            # shared minimal JSON reader
│   └── main.cpp          # Win32 GUI
├── tests/
│   └── test_parser.cpp   # parser unit tests
├── resources/
│   ├── app.rc            # resources (icon + manifest)
│   ├── app.ico           # app icon (16 -> 256 px)
│   ├── app.manifest      # visual styles + DPI awareness
│   └── PORTABLE-README.txt  # instructions shipped in the portable zip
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
