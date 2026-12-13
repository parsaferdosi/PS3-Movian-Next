# HO-0006: تغییر نام قوانین به `AGENTS.md` و انتقال blueprint قدیمی به `documentation/CHANGELOG.md`

- **Date:** 2026-12-13
- **Branch:** `ps3_HEVC`
- **Commits:** `4bf20db9d` docs: rename rules to AGENTS.md and move old blueprint to documentation/CHANGELOG.md
- **WP/Gate:** مستندات / قانون دوم / —
- **ADR:** ADR-0006 (تازهای نیاز نیست؛ جابهجایی فایل و بهروزرسانی ارجاعها است)
- **Skills used:** `ponytail` (کمترین تغییر: جابهجایی فایل + اصلاح ارجاعها)، `verification-loop` (بیلد و بررسی ارجاعها).

## Scope

داخل این تغییر:

- `agent.md` (قوانین لازمالاجرای فارسی) → `AGENTS.md` در ریشه.
- `AGENTS.md` قدیمی (Modernization Tracking & PSL1GHT v2 Migration Blueprint) →
  `documentation/CHANGELOG.md`.
- ارجاعهای زنده به `agent.md` در `AGENTS.md`، `documentation/README.md` و ADR-0006 به نام جدید
  بهروز شدند.
- فهرست اسناد و ساختار README با `CHANGELOG.md` و HO-0005 بهروز شد.

خارج از این تغییر (عمداً):

- متن Handoverهای قدیمی (HO-0001…HO-0004) بازنویسی نشد؛ طبق قانون دوم فقطadditiveاند و بازنویسی گذشته ممنوع است.
  یک یادداشت در `documentation/README.md` توضیح میدهد که منظور از `agent.md` در آنها همان
  `AGENTS.md` فعلی است.
- نقشهٔ معماری (`documentation/project/`) تغییری نکرد.
- محتوای blueprint قدیمی تغییری نکرد، فقط محل آن عوض شد و دو لینک داخلی به `../AGENTS.md` اصلاح شد.

## What changed (files)

| فایل | تغییر |
|---|---|
| `AGENTS.md` | جایگزین `agent.md`؛ عنوان و ردیف «قوانین» به نام جدید |
| `agent.md` | حذف (جابهجاشده به `AGENTS.md`) |
| `documentation/CHANGELOG.md` | همان `AGENTS.md` قدیمی، با دو لینک داخلی اصلاحشده |
| `documentation/README.md` | ارجاعها، ساختار، یادداشت تغییر نام و فهرست HO-0005 |
| `documentation/adr/ADR-0006-...md` | ارجاع `agent.md` → `AGENTS.md` |
| `README.md` | توضیح ساختار ریشه بهروز شد |
| `documentation/handover/HO-0005-...md` | ثبت SHA کامیت |
| `documentation/handover/HO-0006-...md` | همین گزارش |

## Verification (commands + results)

```text
make -j12 all   → EXIT=0، بدون warning جدید (پیشتر در HO-0005 تأیید شد؛ این تغییر فقط مستندات است)
grep -rn "agent\.md" ← فقط در Handoverهای تاریخی و README.md بهعنوان «پیشتر agent.md» باقی مانده است
git status      → AGENTS.md/new، agent.md/deleted، documentation/CHANGELOG.md/new
```

## Tests not run (reason)

- تأثیر نام فایل بر ابزارهای خارجی (مثلاً بارگذاری خودکار قوانین توسط Claude/Codex) بررسی نشد؛
  این رفتار مربوط به تنظیمات محیط ایجنت است، نه کد پروژه.

## Parallel-path check

- [x] مسیر موازی وجود ندارد؛ فقط مستندات و ارجاعها.
- [x] نقشهٔ معماری دستنخورده باقی ماند.
- [x] Handoverهای قبلی بازنویسی نشدند.

## Open items / next step

- اگر ابزار ایجنت بهطور شفاف منتظر نام دیگری است، تنظیمات آنرا به `AGENTS.md` بهروز کن.
