# نت‌هک فارسی برای اندروید (NetHack-FA-Android)

پورت اندروید [NetHack-FA](https://github.com/Ahuracode/NetHack-FA): نت‌هک ۵.۰.۰ با ترجمهٔ کامل فارسی، متن راست‌به‌چپ و فونت وزیرمتن.

## نصب
آخرین APK را از بخش Actions (آرتیفکت `NetHack-FA-Android-apk`) دانلود و نصب کنید. حداقل اندروید ۷ (API 24).

## ساخت
```
cd android
./gradlew :core:test          # تست بی‌سر بازی (هاست + JNI)
./gradlew :app:assembleRelease
```
نیاز: JDK 17، Android SDK 35، NDK r27c، CMake. برای امضا با کلید خودتان، secretهای `NHA_KEYSTORE_BASE64`، `NHA_KEYSTORE_PASSWORD`، `NHA_KEY_ALIAS` و `NHA_KEY_PASSWORD` را در مخزن تنظیم کنید؛ وگرنه APK با کلید debug امضا می‌شود.

## کنترل لمسی
- لمس خانهٔ کنار قهرمان: حرکت یا حمله به هیولای آن خانه؛ لمس خانهٔ دور: سفر تا آنجا؛ نگه داشتن روی نقشه: «این چیست؟».
- دکمهٔ «حمله F» و بعد لمس هیولا یا یک جهت: حمله به آن جهت. در پرسش «به کدام سمت؟» (پرتاب، شلیک، زاپ، لگد...) هم جهت‌ها و هم لمس نقشه کار می‌کنند.
- نگه داشتن یک دکمهٔ جهت، یا Shift و بعد جهت (یا لمس نقشه): دویدن. جهت‌ها با number_pad روشن هم درست کار می‌کنند و هیچ‌وقت جواب «بله/خیر» حساب نمی‌شوند.

## ساختار
- `win/android/`: پورت پنجره‌ای اندروید (C، پل JNI)
- `sys/android/`: ساخت NDK و تست‌ها
- `android/`: پروژهٔ Gradle (Kotlin)؛ نقشه چپ‌به‌راست، پیام‌ها، منوها و وضعیت با شکل‌دهی و bidi خود اندروید

## English
Android port of NetHack-FA (Persian NetHack 5.0.0). The game core, Lua and an Android window port build into `libnethackfa.so` (arm64-v8a, armeabi-v7a, x86_64) with `NH_L10N` on; the Kotlin UI renders Persian text RTL with Vazirmatn. CI (`.github/workflows/android.yml`) runs a headless game test and builds the release APK as an artifact.

Touch: a tap next to the hero moves or attacks, a tap farther away travels, a long press looks; F then a tap (or a pad direction) fights; at "In what direction?" (throw, fire, zap, kick, ...) a map tap gives the direction towards it. Taps are resolved by the native port, which knows where the hero is and which key set is active, so the pad and taps work with `number_pad` on or off, and a pad direction never answers a y/n question. CI also runs touch-input tests on the host build (`HeadlessTouchTest`, `TouchTest`, `CommandsTest`) `android/ci/emulator_touch_test.py` taps the pad and the map of an installed APK through adb (run it by hand against an emulator or phone; it is not in CI, because emulator runs on the GitHub runners were unreliable).

Known gaps: touch UI not yet tested on a real phone or emulator (only through the native port and unit tests); multi-finger gestures (pinch zoom, a pinch ending in a tap) and the soft-keyboard inset on Android 15 are untested on hardware; worn engravings corrupt Persian letters.

---

# NetHack-FA — نت‌هک فارسی

[فارسی](#فارسی) · [English](#english)

## فارسی

**NetHack-FA** نسخهٔ فارسی‌شدهٔ بازی کلاسیک [NetHack 5.0.0](https://www.nethack.org/) است؛
یک roguelike سیاه‌چال‌گردی که در آن با یک قهرمان (جادوگر، والکیری، تکاور و…)
وارد سیاه‌چال‌های تباهی می‌شوی تا طلسم یندور را پیدا کنی. موتور بازی، قواعد،
نقشه، کاشی‌ها و کلیدهای فرمان دقیقاً همان نسخهٔ اصلی‌اند؛ فقط متن بازی فارسی
شده و رابط گرافیکی ویندوز راست‌به‌چپ واقعی دارد.

### ویژگی‌ها

- **ترجمهٔ فارسی گسترده:** پیام‌های بازی (`pline`)، پرسش‌های بله/خیر (`yn`)،
  ورودی متن (`getlin`)، منوها، خط وضعیت، گزینه‌ها، نام هیولاها و اشیا و افسون‌ها
  (با دستور زبان فارسی: اضافه، جمع با «ها»)، صفحهٔ ویژگی‌ها (`^X`)، انتخاب
  حرفه/نژاد در آغاز بازی، راهنماهای درون بازی، راهنمای کامل بازی (Guidebook)،
  شایعه‌ها، پیشگویی‌ها و دانشنامه. وضعیت دقیق پوشش در
  [`documentation/COVERAGE.md`](documentation/COVERAGE.md) است.
- **راست‌به‌چپ واقعی در ویندوز:** نمایش متن با DirectWrite و الگوریتم
  دوسویهٔ یونیکد (بدون وارونه‌کردن دستی رشته‌ها)، با جایگزین GDI/Uniscribe
  وقتی DirectWrite در دسترس نیست. نقشه چپ‌به‌راست و بدون تغییر می‌ماند.
- **قلم وزیرمتن (Vazirmatn)** همراه بازی می‌آید و فقط به‌صورت خصوصی بارگذاری
  می‌شود؛ روی سیستم نصب نمی‌شود.
- **صفحه‌کلید فارسی:** فرمان‌ها با چیدمان فارسی هم کار می‌کنند؛ کلیدها بر اساس
  جای فیزیکی‌شان مثل صفحه‌کلید آمریکایی خوانده می‌شوند، پس لازم نیست برای
  بازی‌کردن چیدمان را عوض کنی. هنگام تایپ متن (مثلاً نام‌گذاری یک خنجر)
  فارسی همان‌طور که تایپ می‌کنی وارد می‌شود.
- **بدون بومی‌سازی = نسخهٔ اصلی:** ساخت بدون `NH_L10N=1` دقیقاً همان NetHack
  بالادستی است.
- ترجمه‌ها با کمک ماشین انجام و با ابزارهای اعتبارسنجی بررسی شده‌اند، ولی هنوز
  بازبینی انسانی کامل نشده‌اند؛ ممکن است جاهایی متن انگلیسی ببینی. گزارش
  اشکال ترجمه خوشحالمان می‌کند.

### دانلود و نصب (ویندوز x64)

1. از صفحهٔ [Releases](https://github.com/Ahuracode/NetHack-FA/releases)
   آخرین فایل zip نسخهٔ ویندوز x64 را دانلود کن. (اگر هنوز ریلیزی منتشر نشده،
   از زبانهٔ Actions آخرین اجرای موفق workflow به نام `build`، آرتیفکت
   `nethack-fa-win-x64-l10n-on` را بگیر.)
2. zip را در یک پوشهٔ دلخواه باز کن (مثلاً `C:\Games\NetHack-FA`). نصب‌کننده
   ندارد و چیزی روی سیستم نصب نمی‌کند.
3. `NetHackW.exe` را اجرا کن؛ بازی به‌صورت پیش‌فرض فارسی شروع می‌شود.
   پوشهٔ `fonts` و فایل `nhl10n-fa.mo` باید کنار فایل اجرایی بمانند.
4. برای بازی به انگلیسی، متغیر محیطی `NETHACK_LANG=en` را ست کن
   (در PowerShell: `$env:NETHACK_LANG="en"; .\NetHackW.exe`).
5. اگر ویندوز هشدار SmartScreen داد، چون فایل اجرایی امضای دیجیتال ندارد؛
   «More info» و بعد «Run anyway» را بزن — یا خودت از سورس بساز (پایین).

نسخهٔ کنسولی `NetHack.exe` هم در همان بسته هست.

### ساخت از سورس

**ویندوز (رابط گرافیکی، x64):** به Visual Studio با ابزارهای C++ و `nmake`
نیاز داری (روش رسمی بالادستی، `sys\windows\build-nmake.txt`):

```bat
mkdir binary
copy /Y dat\license binary\license
copy /Y sys\windows\Makefile.nmake src\Makefile
cd src
nmake TARGET_CPU=x64 DEBUGINFO=N INTERNET_AVAILABLE=Y GIT_AVAILABLE=N NH_L10N=1 package
```

خروجی در پوشهٔ `binary` و بستهٔ zip در پوشهٔ `package` ساخته می‌شود.
`INTERNET_AVAILABLE=Y` باعث می‌شود Lua و pdcursesmod خودکار دانلود شوند.

**لینوکس (tty):**

```sh
sudo apt-get install libncurses-dev gettext
cd sys/unix && sh setup.sh hints/linux.500 && cd ../..
make fetch-lua
make WANT_WIN_TTY=1 NH_L10N=1 all
make WANT_WIN_TTY=1 NH_L10N=1 install
```

بازی فارسی شروع می‌شود؛ `NETHACK_LANG=en` نسخهٔ انگلیسی می‌دهد. جزئیات ابزارهای
بومی‌سازی در [`tools/l10n/README.md`](tools/l10n/README.md) آمده است.

### نکته‌های صفحه‌کلید

- کلیدهای فرمان هرگز ترجمه نمی‌شوند: حرکت با `h j k l` (و مورب‌ها `y u b n`)،
  برداشتن با `,`، موجودی با `i`، ویژگی‌ها با `^X` و راهنما با `?` — با
  چیدمان فارسی هم همین کلیدهای فیزیکی کار می‌کنند.
- در پرسش‌های بله/خیر پاسخ‌ها همان `y` / `n` / `q` هستند.
- فقط هنگام تایپ آزاد متن (نام‌گذاری، آرزو و…) متن فارسی وارد می‌شود؛
  Backspace یک نویسهٔ کامل را پاک می‌کند، نه یک بایت را.

### اسکرین‌شات‌ها

از آزمون خودکار نمایش راست‌به‌چپ در CI (رابط گرافیکی ویندوز):

| منوی موجودی | پنجرهٔ متن راست‌به‌چپ | پرسش بله/خیر و نقشه |
|---|---|---|
| ![منوی موجودی فارسی](docs/assets/menu-inventory-fa.png) | ![متن فارسی راست‌به‌چپ](docs/assets/text-rtl-fa.png) | ![پرسش بله/خیر فارسی](docs/assets/prompt-yn-fa.png) |

### مستندات

- [`documentation/PLAN.fa.md`](documentation/PLAN.fa.md) — برنامهٔ بومی‌سازی فارسی
- [`documentation/COVERAGE.md`](documentation/COVERAGE.md) — پوشش ترجمه
- [`documentation/RTL.md`](documentation/RTL.md) — نمایش راست‌به‌چپ در ویندوز
- [`documentation/AUDIT.md`](documentation/AUDIT.md) — ممیزی متن و کد بالادستی
- [`tools/l10n/README.md`](tools/l10n/README.md) — ابزارهای استخراج/ترجمه/اعتبارسنجی
- [`README`](README) — README اصلی بالادستی NetHack 5.0.0 (انگلیسی، دست‌نخورده)

### مجوز و انتساب

NetHack © Stichting Mathematisch Centrum و M. Stephenson و دیگر دارندگان
حقوق NetHack؛ تحت مجوز عمومی NetHack (فایل [`LICENSE`](LICENSE) و
`dat/license`). بومی‌سازی فارسی NetHack-FA هم تحت همان مجوز منتشر می‌شود.
قلم وزیرمتن (Vazirmatn) اثر Saber Rastikerdar و Vazirmatn Project Authors،
تحت مجوز SIL Open Font License 1.1 (پوشهٔ [`fonts/`](fonts/)).

---

## English

**NetHack-FA** is a Persian (Farsi) localization of the classic roguelike
[NetHack 5.0.0](https://www.nethack.org/). The game engine, rules, map, tiles
and command keys are exactly upstream's; what changes is the language of the
text and a true right-to-left Windows GUI.

### Features

- **Broad Persian translation:** game messages (`pline`), yes/no prompts
  (`yn`), text entry (`getlin`), menus, the status line, options,
  monster/object/spell names (with Persian noun-phrase grammar), the `^X`
  attributes screen, role/race selection, in-game help, the Guidebook,
  rumors, oracles and the encyclopedia. Exact coverage:
  [`documentation/COVERAGE.md`](documentation/COVERAGE.md).
- **True RTL on Windows:** DirectWrite with the Unicode Bidirectional
  Algorithm (no manual string reversal), GDI/Uniscribe fallback. The map
  stays left-to-right and untouched.
- **Vazirmatn font** ships with the game and is loaded privately, never
  installed system-wide.
- **Persian keyboard layout:** command keys are read by physical position as
  on a US keyboard, so you don't have to switch layouts to play; free-text
  entry (naming an item, wishing, …) accepts Persian as typed.
- **Off-build = upstream:** building without `NH_L10N=1` gives plain upstream
  NetHack.
- Translations are machine-assisted and machine-validated, not yet fully
  human-reviewed; some English may still show. Translation bug reports are
  welcome.

### Download and install (Windows x64)

1. Download the latest Windows x64 zip from
   [Releases](https://github.com/Ahuracode/NetHack-FA/releases). (If no
   release is published yet, take the `nethack-fa-win-x64-l10n-on` artifact
   from the latest successful `build` run in the Actions tab.)
2. Unzip it anywhere (e.g. `C:\Games\NetHack-FA`). No installer, nothing is
   installed system-wide.
3. Run `NetHackW.exe`; the game starts in Persian by default. Keep the
   `fonts` folder and `nhl10n-fa.mo` next to the executable.
4. For English, set `NETHACK_LANG=en`
   (PowerShell: `$env:NETHACK_LANG="en"; .\NetHackW.exe`).
5. SmartScreen may warn because the binary is unsigned: “More info” →
   “Run anyway”, or build from source below.

The console build `NetHack.exe` is in the same package.

### Build from source

**Windows (GUI, x64)** — Visual Studio C++ tools + `nmake`
(upstream method, `sys\windows\build-nmake.txt`):

```bat
mkdir binary
copy /Y dat\license binary\license
copy /Y sys\windows\Makefile.nmake src\Makefile
cd src
nmake TARGET_CPU=x64 DEBUGINFO=N INTERNET_AVAILABLE=Y GIT_AVAILABLE=N NH_L10N=1 package
```

Output lands in `binary`, the zip package in `package`.
`INTERNET_AVAILABLE=Y` lets the build fetch Lua and pdcursesmod itself.

**Linux (tty):**

```sh
sudo apt-get install libncurses-dev gettext
cd sys/unix && sh setup.sh hints/linux.500 && cd ../..
make fetch-lua
make WANT_WIN_TTY=1 NH_L10N=1 all
make WANT_WIN_TTY=1 NH_L10N=1 install
```

The game starts in Persian; `NETHACK_LANG=en` gives English. Localization
tooling is documented in [`tools/l10n/README.md`](tools/l10n/README.md).

### Keyboard notes

- Command keys are never translated: move with `h j k l` (diagonals
  `y u b n`), pick up with `,`, inventory `i`, attributes `^X`, help `?` —
  the same physical keys work on a Persian layout.
- Yes/no prompts still answer to `y` / `n` / `q`.
- Persian text is entered only in free-text prompts (naming, wishing, …);
  Backspace removes a whole character, not a byte.

### Screenshots

From the automated RTL rendering selftest in CI (Windows GUI):

| Inventory menu | RTL text window | Yes/no prompt and map |
|---|---|---|
| ![Persian inventory menu](docs/assets/menu-inventory-fa.png) | ![Persian RTL text](docs/assets/text-rtl-fa.png) | ![Persian yes/no prompt](docs/assets/prompt-yn-fa.png) |

### Documentation

- [`documentation/PLAN.fa.md`](documentation/PLAN.fa.md) — localization plan (Persian)
- [`documentation/COVERAGE.md`](documentation/COVERAGE.md) — translation coverage
- [`documentation/RTL.md`](documentation/RTL.md) — RTL rendering on Windows
- [`documentation/AUDIT.md`](documentation/AUDIT.md) — upstream text/code audit
- [`tools/l10n/README.md`](tools/l10n/README.md) — extraction/translation/validation tools
- [`README`](README) — original upstream NetHack 5.0.0 README (unchanged)

### License and attribution

NetHack © Stichting Mathematisch Centrum, M. Stephenson and other NetHack
copyright holders, under the NetHack General Public License
([`LICENSE`](LICENSE), also `dat/license`). The NetHack-FA Persian
localization is distributed under the same license. The Vazirmatn font by
Saber Rastikerdar and the Vazirmatn Project Authors is under the SIL Open
Font License 1.1 (see [`fonts/`](fonts/)).
