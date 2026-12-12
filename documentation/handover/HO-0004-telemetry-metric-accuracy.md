# HO-0004: بازبینی و اصلاح دقت Telemetry (حذف درصدهای ساختگی، پوشش libav، همزمانی)

- **Date:** 2026-12-12
- **Branch:** `ps3_HEVC`
- **Commits:** `8ee20a707` fix(telemetry): report measurements honestly and cover software decode
- **WP/Gate:** ابزار توسعه / پیشنیاز اندازهگیری WP3–WP7 / —
- **ADR:** ADR-0007 (همان ADR بازبینی شد، مطابق قانون اصلاحشدهٔ `agent.md`)
- **Skills used:** `ponytail-review` (بازبینی با معیار correct/safe/lean)، `ponytail` (کمترین تغییر کافی، حذف لایهٔ اضافی)، `verification-loop` (بیلد + غربال warning).

## Scope

داخل این تغییر:

- حذف کامل `PPU Utilization` و `SPE Utilization` از خروجی و کد (هیچ عدد درصدی چاپ نمیشود).
- تغییر نام و معنی معیار AUDONE به `audone_wait_us` با تصریح اینکه SPE Busy Time نیست.
- ابزارگذاری مسیر دیکود نرمافزاری `libav.c` (send/receive/drain + شمارندهها).
- تبدیل Burst-on-Stall به Stall Marker صادقانه.
- اصلاح هماهنگسازی چرخهٔ Session و Event Ring (پرچم atomic، قفل، تخلیهٔ نهایی).
- تعریف دقیق `busy_cycles` در `ps3_telemetry_spu_report()` و حذف فرمول Utilization.
- اصلاح قانون ADR در `agent.md` و `documentation/README.md`: تصحیح بدون تغییر تصمیم در همان ADR نوشته میشود.

خارج از این تغییر (عمداً):

- هیچ دیکودر HEVC، کرنل SPU یا تغییری در معماری مسیر ویدیو.
- هیچ Thread جدید، هیچ I/O در مسیر دیکود، هیچ شمارندهٔ سیستمی جدید.
- تغییری در منطق پخش/دیکود (`libav.c` فقط اندازهگیری اطراف فراخوانیها).

## What changed (files)

| فایل | تغییر |
|---|---|
| `src/arch/ps3/ps3_telemetry.h` | قرارداد دقت، APIِ `ps3_telemetry_lavc`، تعریف `audone_wait_us` و `busy_cycles` |
| `src/arch/ps3/ps3_telemetry.c` | حذف ppu/spe% و t_ppu/t_spe، فیلدها و آمار lavc، `atomic_t tel_active`، قفل Session/Event، `tel_drain_events_final`، Stall Marker، هدر و REPORTها |
| `src/libav.c` | Helperهای کمهزینهٔ timing، ابزارگذاری `libav_decode_video` و `libav_video_eof` بدون تغییر منطق |
| `agent.md` | قانون ADR: تمایز «تغییر تصمیم» از «تصحیح» |
| `documentation/README.md` | همان قانون + بهروزرسانی عنوان ADR-0007 و فهرست HO |
| `documentation/adr/ADR-0007-...md` | بازبینی کامل با معیارها، جدول تعاریف/واحدها/قابلیت اندازهگیری، Alternatives جدید |
| `documentation/handover/HO-0004-...md` | همین گزارش |

## Verification (commands + results)

```text
make -j12 all     → EXIT=0
                    صفر error؛ صفر warning جدید در src/libav.c، ps3_telemetry.c/.h
                    warningهای موجود در ext/polarssl، ext/sqlite، src/misc/rstr.c مربوط به قبلاند
build/movian-next-20261212_213510.pkg → تولید شد
build/pkg/USRDIR/EBOOT.BIN            → 8,181,584 بایت
```

## Tests not run (reason)

- **Runtime روی RPCS3:** RPCS3 روی این ماشین نصب نیست.
- **Runtime روی PS3:** کنسول از طریق FTP در دسترس است و EBOOT新 استقرار میشود، ولی روشن کردن تلمتری
  و پخش یک فایل نیاز به اقدام کاربر دارد؛ بنابراین خروجی واقعی لاگ توسط این ایجنت بررسی نشد.
- **اعتبارسنجی دقت mm/µsها در برابر منبع خارجی:** منبع مرجع CPU/SPEای وجود ندارد (دلیل در ADR-0007).
- موفقیت Build بهمعنای موفقیت Runtime نیست.

## Parallel-path check

- [x] بدون دیکودر/مسیر رندر/مدیریت حافظهٔ موازی؛ فقط ابزار اندازهگیری است.
- [x] مسیر داده همان `demux → media_codec → RSX` باقی ماند.
- [x] بدون Thread جدید؛ نمونهگیر همان `callout` ۱Hz.
- [x] بدون I/O جدید در Hookها؛ نوشتن فایل فقط در ترد callout و در `end`.
- [x] سقف ۲MB، خاموشی پیشفرض و رینگ ۵۱۲ اسلاته حفظ شد.

## Open items / next step

- کاربر تلمتری را روشن کند و سه کلیپ (H.264 HW / MPEG-2 / DivX SW) پخش کند تا لاگها ردیابی شوند.
- در لاگ، خطوط `utilization: not measured` و `[STALL-MARK]` و میدانهای `lavc_*` / `audone_wait_us`
  بررسی شوند.
- در صورت نیاز به SPE% واقعی، ابتدا کرنل SPU و شمارندهٔ چرخه معتبر لازم است (Review trigger در ADR-0007).
