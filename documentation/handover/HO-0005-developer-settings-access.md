# HO-0005: قابل دسترس کردن کامل تنظیمات توسعهدهنده از رابط کاربری

- **Date:** 2026-12-13
- **Branch:** `ps3_HEVC`
- **Commits:** `fb7f28d32` fix(settings): expose Developer settings in the main Settings list
- **WP/Gate:** ابزار توسعه / دسترسی به تنظیمات / —
- **ADR:** — (تغییری در تصمیم معماری نیست؛ فقط یک ورودی به صفحهٔ موجود اضافه شد)
- **Skills used:** `ponytail` (کمترین تغییر: تبدیل والد ریشه به والد پیشفرض)، `verification-loop` (بیلد + غربال warning).

## Scope

داخل این تغییر:

- صفحهٔ **Developer settings** (`settings:dev`) بهعنوان یک ورودی معمولی در لیست اصلی Settings ظاهر میشود.
- بنابراین تمام گزینههایی که Movian و PS3 port برای توسعهدهنده قرار دادهاند (`add_dev_bool`
  و سایر موارد داخل `init_dev_settings()`) بدون دانستن URI و بدون ویرایش فایل قابل دسترساند.
- گزینهٔ `Per-video telemetry log` هم اکنون از مسیر `Home → Settings → Developer settings` قابل روشن کردن است.

خارج از این تغییر:

- هیچ گزینهٔ توسعهدهندهجدیدی اضافه نشد؛ فقط ورودی به صفحهٔ موجود اضافه شد.
- منطق ذخیرهسازی (`SETTING_STORE("dev", ...)`) و فایل `settings/settings/dev` تغییری نکرد.
- هیچ تغییری در تلمتری، دیکودر یا مسیر پخش.

## What changed (files)

| فایل | تغییر |
|---|---|
| `src/settings.c` | `init_dev_settings()` بهجای `prop_create_root(NULL)` از والد پیشفرض `settings_nodes` استفاده میکند؛ آیکون `ic_extension_48px.svg` و توضیح بهروز شد |
| `documentation/handover/HO-0005-...md` | همین گزارش |

## Verification (commands + results)

```text
make -j12 all     → EXIT=0، صفر error، صفر warning جدید در src/settings.c
                    (warningهای موجود در ext/polarssl، ext/sqlite، src/misc/rstr.c مربوط به قبلاند)
build/movian-next-20261213_212156.pkg → 8,196,976 بایت
build/pkg/USRDIR/EBOOT.BIN            → SHA256 77e29ed6...92d8
```

## Tests not run (reason)

- رفتار بصری منو روی RPCS3/PS3 توسط این ایجنت اجرا نشد (RPCS3 نصب نیست؛ PS3 در دسترس است ولی بررسی گزینهها نیاز به اقدام کاربر دارد).
- موفقیت Build بهمعنای تأیید چیدمان منو نیست.

## Parallel-path check

- [x] بدون دیکودر/مسیر رندر/حافظهٔ موازی؛ فقط ورودی به منوی موجود.
- [x] همان صفحهٔ `settings:dev` و همان مدل `gconf.settings_dev` استفاده میشود.
- [x] بدون Thread و I/O جدید.

## Open items / next step

- کاربر از `Home → Settings → Developer settings` گزینهٔ تلمتری را روشن کند و سه کلیپ تست پخش کند.
