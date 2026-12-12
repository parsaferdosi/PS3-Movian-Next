# HO-0003: تلمتری هر ویدیو روی PS3 (PPU/SPE، فریم‌تایم، ردیابی رویداد)

- **Date:** 2026-12-12
- **Branch:** `ps3_HEVC`
- **Commits:** `3d89d4e19` feat(telemetry): per-video PPU/SPE, frame-timing and event log؛
  `7b212cf30` docs(readme): init git submodules before building
- **WP/Gate:** ابزار توسعه (پیش‌نیاز WPهای SPE/HEVC) / —
- **ADR:** ADR-0007
- **Skills used:** `ponytail` (کوچک‌ترین تغییر کافی و بدون ترد جدید)، `typescript-patterns` استفاده نشد (C)، `verification-loop` برای چرخهٔ بیلد/بازبینی.

## Scope

داخل این تغییر:

- ماژول تلمتری per-video که PPU busy، کران پایین SPE busy، فریم‌تایم UI، latency تصویر،
  A/V sync، مصرف VRAM/سیستم، تعداد تردها و ردیابی خط‌به‌خط رویدادها را در یک فایل متنی می‌نویسد.
- گزینهٔ خاموش‌به‌صورت‌پیش‌فرض در `Settings → Developer`.
- آینهٔ یک‌خطی در هر ثانیه در `movian-0.log` با `TRACE(TRACE_INFO, "TELEM", ...)`.

بیرون از این تغییر (عمداً):

- هیچ کرنل SPU جدید یا تغییر در مسیر دیکود HEVC.
- هیچ شمارندهٔ سیستمی CPU%/SPE% (چنین API کاربری روی PS3 وجود ندارد).
- تلمتری برای پخش موسیقی یا UI بدون ویدیو.

## What changed (files)

| فایل | تغییر |
|---|---|
| `src/arch/ps3/ps3_telemetry.h` | API عمومی: init/active/begin/end، hookهای glw/vdec/audio/sync، `ps3_telemetry_spu_report`، event ring، `PS3_TELEM_EVT` |
| `src/arch/ps3/ps3_telemetry.c` | پیاده‌سازی: آمار min/avg/max با زمان رخداد، رینگ رویداد ۵۱۲ اسلاتهٔ trylock/drop، نمونه‌برداری ۱Hz با callout، بخش‌های `### SEC`/`## ROLLING`/`## SUMMARY`، burst-on-stall، سقف ۲MB، مسیر کنار ویدیو + fallback کش |
| `src/main.h` | افزودن `gconf.ps3_video_telemetry` |
| `src/arch/ps3/ps3_main.c` | ثبت گزینهٔ Developer، فراخوانی `ps3_telemetry_init()` بعد از arming تایمر memlogger |
| `src/ui/glw/glw_ps3.c` | اندازه‌گیری `waitFlip`/`drawFrame`/`flip` و گزارش به تلمتری؛ `glw_ps3_get_extent_stats()` برای آمار VRAM |
| `src/ui/glw/glw_rsx.h` | اعلان `glw_ps3_get_extent_stats()` |
| `src/arch/ps3/ps3_vdec.c` | ثبت `submit_ts` هر AU، گزارش submit/AUDONE، latency تصویر از submit تا `picture_out`، ثبت بازشدن cellVdec |
| `src/audio2/audio.c` | اندازه‌گیری زمان decode+resample هر بستهٔ صوتی |
| `src/arch/ps3/ps3_audio.c` | گزارش کانفیگ پورت صوتی و underrun |
| `src/ui/glw/glw_video_common.c` | گزارش تغییر وضعیت AVDIFF و drop های `AVDIFF_CATCH_UP` |
| `src/fileaccess/fa_video.c` | reset وضعیت vdec در شروع، `begin` با container/codec/ابعاد/fps/hw، `end` قبل از teardown، رویداد seek/EOF |
| `Makefile` | افزودن `src/arch/ps3/ps3_telemetry.c` به PS3 Core Sources |
| `documentation/adr/ADR-0007-...md` | ثبت تصمیم |
| `documentation/README.md` | به‌روزرسانی فهرست‌ها |

## Verification (commands + results)

```text
git submodule update --init --recursive   → OK (ext/gumbo-parser و ext/rtmpdump مقداردهی شدند)
make -j12 all                             → EXIT=0، صفر error، صفر warning در کد پروژه
                                            (فقط warningهای از پیش موجود در ext/dvd،
                                             ext/duktape، ext/gumbo-parser، ext/libntfs_ext)
build/src/arch/ps3/ps3_telemetry.o        → ساخته شد (لینک با -fno-lto برای پلتفرم)
build/movian-next-20261212_210727.pkg     → 8,194,480 بایت
build/pkg/USRDIR/EBOOT.BIN                → 8,178,784 بایت
build/movian.elf                          → 19,418,472 بایت
```

- بیلد روی SDK هرمل محلی `./ps3dev` (PPU GCC 13.2.0، PSL1GHT v2، nightly-2026-11-05) انجام شد.
- در این کلون هر دو submodule (`gumbo-parser`, `rtmpdump`) خالی بودند و ابتدا init شدند؛
  این مورد قبل از اولین بیلد لازم است و در `README` بیلد هم پوشش داده می‌شود.

### استقرار روی کنسول (FTP، PS3 در `192.168.1.39`)

```text
build/movian-next-20261212_211130.pkg      → /dev_hdd0/packages/  (8,194,480 بایت)
build/pkg/USRDIR/EBOOT.BIN                 → /dev_hdd0/game/HTSS00004/USRDIR/  (8,178,784 بایت)
build/PARAM.SFO                            → /dev_hdd0/game/HTSS00004/
بازخوانی با TYPE I و مقایسهٔ SHA256        → 5b5ccfcf...e73c82 مطابق فایل محلی (تأیید صحت انتقال)
```

- اعلان روی صفحهٔ کنسول با webMAN MOD (`/popup.ps3`) ارسال شد (HTTP 200).
- نکتهٔ عملیاتی: دانلود تأییدی از FTP باید با `-Q "TYPE I"` انجام شود؛ حالت پیش‌فرض ASCII
  بایت‌های فایل را تغییر می‌دهد و هش را نامطابق نشان می‌دهد.

## Tests not run (reason)

- اجرای روی سخت‌افزار PS3: این ماشین به کنسول دسترسی ندارد.
- اجرای روی RPCS3: RPCS3 روی این ماشین نصب نیست.
- سنجش درصد واقعی SPE با کرنل اختصاصی: کرنل هنوز وجود ندارد؛ فعلاً کران پایین از AUDONE.
- قدم تست بعدی: نصب پکیج روی کنسول، فعال‌کردن گزینه از Developer، پخش سه کلیپ
  (H.264 سخت‌افزاری / MPEG-2 / DivX نرم‌افزاری) و بررسی `<name>.telemetry.log`.

## Parallel-path check

- [x] فیچر در WP/Gate نقشه قرار دارد (ابزار توسعهٔ پیش‌نیاز مسیر SPE)
- [x] مسیر داده مطابق معماری است (`media_codec` → RSX) و هیچ مسیر دیکود موازی اضافه نشده
- [x] هیچ دیکودر/مسیر رندر/مدیریت حافظهٔ موازی اضافه نشده
- [x] بودجهٔ SPE/حافظه رعایت شده (بدون SPU اضافه، بدون ترد جدید، سقف ۲MB لاگ)

## Open items / next step

- مورد باز: درصد PPU/SPE کران پایین است؛ با `ps3_telemetry_spu_report()` از کرنل آیندهٔ HEVC
  مقدار واقعی جایگزین می‌شود.
- قدم بعدی: اجرای یک کلیپ H.264 سخت‌افزاری، MPEG-2 و یک DivX نرم‌افزاری و پیوست لاگ‌ها به HO.
