# HO-0007: اصلاح Sampler تلمتری — حذف I/O فایل از ترد ۱Hz

- **Date:** 2026-12-13
- **Branch:** `ps3_HEVC`
- **Commits:** `d4824da8d` fix(telemetry): buffer report in RAM and flush once at session end
- **WP/Gate:** ابزار توسعه / کیفیت اندازهگیری / —
- **ADR:** ADR-0007 (همان ADR درجا بازبینی شد؛ تصمیم معماری جدیدی نیست)
- **Skills used:** `diagnosing-bugs` (ردگیری علت توقف ۵۰–۶۰ ثانهای)، `ponytail` (کوچکترین تغییر: بافر حافظهای بجای ترد جدید)، `verification-loop` (بیلد + غربال warning).

## Scope

داخل این تغییر:

- تمام نوشتن فایل تلمتری به انتهای Session منتقل شد؛ Samplerِ ۱Hz هیچ `fa_write` نمیکند.
- بافر حافظهای با همان سقف ۲MB، نشانگر `truncated` معتبر باقی ماند.
- `sec` تحت `tel_mutex` شمارش میشود؛ `SUMMARY` از timestampِ ابتدای `end` استفاده میکند.

خارج از این تغییر:

- تعریف و واحد هیچ Metricی تغییری نکرد (همان جدول ADR-0007).
- رینگ ۵۱۲ اسلاته، شمارش drop، Stall Marker، خاموشی پیشفرض و مسیر کنار ویدیو دستنخوردهاند.
- هیچ دیکودر/کرنل/Thread جدیدی اضافه نشد.

## شواهدی که باعث این اصلاح شدند

دو لاگ واقعی از USB (`ps3-benchmark-720p30-{h264,hevc}.telemetry.log`):

| مشاهدها | H.264 | HEVC |
|---|---|---|
| بلوکهای `### SEC` در حدود ۶۰–۷۷ ثانیه | فقط ۲ بلوک، دومی `dt=61,631,736us` | ۲۰ بلوک، ازجمله `dt=49,538,158us` و `dt=25,654,526us` |
| Callout trace | — | `ps3_telemetry.c:1123 executed for 48982247us` / `51451417us` |
| events_dropped | **934** | ۰ |
| مدتSUMMARY در مقابل TRACE | ۶۲s / ۶۲s | **۱۲۷٫۶s / ۷۷٫۲s** |
| `SEC 19` دوبار چاپ شد | — | بله |

نتیجه: ترد callout هنگام لاگنویسی (USB) بلاک میشده و Sampling و event draining را متوقف میکرده است.

نتایج مفید همان لاگها (بعد از اصلاح معتبرتر هم میشوند):

- H.264 (Hardware, 4 SPUs): ۱٬۸۳۱ AU / ۱٬۸۲۹ تصویر، ۰ drop، `audone_wait` avg ۶٫۱ms، `submit` avg ۷۵µs، A/V locked، ~۵۹fps UI.
- HEVC (Software): `lavc_send` avg **۸۱٫۵ms/فریم**، ۹۱۱ فریم در ۷۷s (~۱۱٫۸fps)، ۶۲۷ drop، `errors=0`، حافظه پایدار — تأیید عملی محدودیت PPE.

## What changed (files)

| فایل | تغییر |
|---|---|
| `src/arch/ps3/ps3_telemetry.c` | `tel_out/tel_out_len/tel_out_cap`، `tel_write` بافری، `tel_close_locked` → flush یکبارهای، حذف `bytes`، `sec++` تحت قفل، `tel_write_summary_locked(dur_us)`، یادداشت buffering در هدر |
| `documentation/adr/ADR-0007-...md` | بازبینی درجا: Context + بندهای ۱۲ و ۱۳ |
| `documentation/handover/HO-0007-...md` | همین گزارش |

## Verification (commands + results)

```text
make -j12 all   → EXIT=0، صفر error، صفر warning جدید در src/arch/ps3/ps3_telemetry.c
build/movian-next-20261213_220902.pkg → 8,197,488 بایت
build/pkg/USRDIR/EBOOT.BIN            → SHA256 1a4c6ec5...de4397f
```

## Tests not run (reason)

- **اجرا روی PS3/USB:** کنسول توسط کاربر خاموش شد؛ استقرار و تست رفتار Samplerِ新 فردا انجام میشود.
- موفقیت Build بهمعنای تأیید Sampling ۱Hz نیست؛ فردا باید `### SEC`ها دوباره فاصلهٔ ۱s نشان دهند و
  `events_dropped` نزدیک صفر بماند.

## Parallel-path check

- [x] بدون Thread جدید، بدون کرنل SPU، بدون تغییر مسیر دیکود.
- [x] همان سقف ۲MB و همان رینگ ۵۱۲ اسلاته.
- [x] تک نقطهٔ I/O در `end`، خارج از مسیر پخش و خارج از Sampler.

## Open items / next step

1. فردا EBOOT新 استقرار شود، تلمتری روشن بماند و همان دو کلیپ پخش شوند.
2. بررسی شود که فاصلهٔ `### SEC`ها ~۱s است، `SEC` تکراری وجود ندارد، `events_dropped` صفر است و
   `SUMMARY duration` با `TRACE session end` مطابقت دارد.
3. در صورت تأیید، پروندهٔ لاگها بهعنوان مرجع benchmark ارزیابی در HO بعدی ثبت شود.
