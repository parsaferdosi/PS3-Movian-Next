# documentation — نقشهٔ اسناد پروژه `ps3_HEVC`

> هر ایجنت قبل از هر کاری این فایل را می‌خواند. قوانین کامل در [`../AGENTS.md`](../AGENTS.md) است.

## ساختار

```
documentation/
├── README.md                     ← همین فایل (راهنما و فهرست)
├── CHANGELOG.md                  ← سابقهٔ modernization blueprint (پیشتر AGENTS.md در ریشه)
├── project/
│   └── ps3-hevc-spe-roadmap.md   ← نقشهٔ معماری مرجع (FROZEN)
├── adr/                          ← تصمیم‌های معماری (زنده)
│   ├── 0000-template.md
│   └── ADR-0001-...md
└── handover/                     ← گزارش پیاده‌سازی (فقط افزودنی)
    ├── 0000-template.md
    └── HO-0001-...md
```

> **تغییر نام:** قوانین پروژه از `agent.md` به `AGENTS.md` در ریشه تغییر نام یافتند و blueprint قدیمی
> `AGENTS.md` به `documentation/CHANGELOG.md` منتقل شد. در Handover و ADRهای قدیمی، منظور از
> `agent.md` همان `AGENTS.md` فعلی است؛ متن تاریخی آنها بازنویسی نشده است.

## ترتیب مطالعهٔ اجباری

1. `AGENTS.md` (ریشهٔ ریپو)
2. همین فایل
3. `project/ps3-hevc-spe-roadmap.md`
4. `adr/` — به ترتیب شماره، وضعیت `Accepted` و `Superseded` را جدی بگیر
5. `handover/` — از جدیدترین به قدیمی‌تر

## قواعد نام‌گذاری

| نوع | الگو | مثال |
|---|---|---|
| نقشهٔ معماری | `project/ps3-hevc-spe-roadmap.md` | — |
| ADR | `ADR-XXXX-<kebab-title>.md` | `ADR-0003-ppe-spe-work-split.md` |
| Handover | `HO-XXXX-<kebab-title>.md` | `HO-0002-skeleton-codec.md` |

- شماره‌ها چهاررقمی، پیوسته و **هرگز بازاستفاده نمی‌شوند**.
- شمارهٔ بعدی = بزرگ‌ترین شمارهٔ موجود + ۱.
- فایل‌های `0000-template.md` در شمارش حساب نمی‌شوند.

## نقشهٔ معماری (FROZEN)

`project/ps3-hevc-spe-roadmap.md` تنها مرجع معماری است: دامنه، ساختار مخزن، WPها، گیت‌ها و بودجهٔ منابع.

- تغییر محتوای معماری آن **ممنوع** است.
- اگر واقعیت فنی با آن نخواند، ADR جدید بنویس و با مالک پروژه تصمیم بگیر.
- به‌روزرسانی‌های غیرمعماری (مثلاً اصلاح غلط تایپی) هم فقط با تأیید مالک.

## ADR — گزارش تصمیم معماری

هر ADR باید این بخش‌ها را داشته باشد:

```
# ADR-XXXX: عنوان
- Status: Proposed | Accepted | Superseded by ADR-YYYY | Deprecated
- Date: YYYY-MM-DD
- Deciders: ...
- Related: roadmap §X / ADR-YYYY
- Supersedes: — (یا ADR-YYYY)

## Context
## Decision
## Consequences
## Alternatives considered
## Review trigger
```

- ADR **زنده** است، ولی دو نوع تغییر دارد:
  - **تغییر تصمیم معماری** → ADR جدید + علامت `Superseded` روی قبلی؛ متن تصمیم قبلی بازنویسی نمیشود.
  - **تصحیح/اصلاح بدون تغییر تصمیم** (مثلاً اصلاح دقت معیارها یا رفع تناقض با کد) → همان ADR ویرایش
    میشود و تاریخ بازبینی در فیلد `Date` قید میگردد. ADR جدید لازم نیست.
- معیار: «آیا تصمیم اتخاذشده عوض شد؟» اگر بله → ADR جدید؛ اگر خیر → ویرایش همان ADR.
- هر ADR باید «چه چیزی را رد کردیم و چرا» را نگه دارد.

## Handover — گزارش پیاده‌سازی

هر تغییر (حتی کوچک) یک فایل جدا می‌گیرد. الگو:

```
# HO-XXXX: عنوان
- Date: YYYY-MM-DD
- Branch: ps3_HEVC
- Commits: <sha> ...
- WP/Gate: WPx / Gx
- ADR: ADR-YYYY (یا —)

## Scope
## What changed (files)
## Verification (commands + results)
## Tests not run (reason)
## Parallel-path check
## Skills used
## Open items / next step
```

## فهرست ADRها

| شماره | عنوان | وضعیت |
|---|---|---|
| [ADR-0001](adr/ADR-0001-stay-on-cex-4.93.md) | ماندن روی CEX 4.93 (تبدیل به DEX لازم نیست) | Accepted |
| [ADR-0002](adr/ADR-0002-movian-as-host-shell.md) | Movian Next به‌عنوان پوستهٔ میزبان و ثبت کدک prio 500 | Accepted |
| [ADR-0003](adr/ADR-0003-ppe-spe-work-split.md) | تقسیم کار PPE/SPE و مدل زمان‌بندی | Accepted |
| [ADR-0004](adr/ADR-0004-rsx-scope-v1-output-only.md) | دامنهٔ RSX در v1: فقط خروجی و رنگ | Accepted |
| [ADR-0005](adr/ADR-0005-8bit-first-10bit-phase2.md) | اول ۸بیت، ۱۰بیت فاز دوم با کرنل پارامتری | Accepted |
| [ADR-0006](adr/ADR-0006-repo-and-docs-workflow.md) | راهبرد ریپو، برنچ و گردش‌کار مستندات | Accepted |
| [ADR-0007](adr/ADR-0007-per-video-telemetry-log.md) | لاگ تلمتری هر ویدیو روی PS3 (زمان مراحل، فریم‌تایم و ردیابی رویداد) | Accepted، بازبینی ۲۰۲۶-۱۲-۱۲ |

## فهرست Handoverها

| شماره | عنوان | تاریخ |
|---|---|---|
| [HO-0001](handover/HO-0001-bootstrap-fork-and-docs.md) | راه‌اندازی fork، برنچ `ps3_HEVC` و ساختار مستندات | 2026-12-11 |
| [HO-0002](handover/HO-0002-remove-stray-private-repo.md) | حذف ریپوی خالی باقی‌مانده | 2026-12-11 |
| [HO-0003](handover/HO-0003-per-video-telemetry.md) | تلمتری هر ویدیو روی PS3 (PPU/SPE، فریم‌تایم، ردیابی رویداد) | 2026-12-12 |
| [HO-0004](handover/HO-0004-telemetry-metric-accuracy.md) | بازبینی دقت Telemetry: حذف درصدها، پوشش libav، اصلاح همزمانی | 2026-12-12 |
| [HO-0005](handover/HO-0005-developer-settings-access.md) | قابل دسترس کردن تنظیمات توسعهدهنده از منوی Settings | 2026-12-13 |
| [HO-0006](handover/HO-0006-rules-and-changelog-move.md) | تغییر نام قوانین به `AGENTS.md` و انتقال blueprint به `documentation/CHANGELOG.md` | 2026-12-13 |
| [HO-0007](handover/HO-0007-telemetry-sampler-i-o-fix.md) | اصلاح Sampler تلمتری: حذف I/O فایل از ترد ۱Hz | 2026-12-13 |

## افزودن سند جدید

1. از الگوی `0000-template.md` کپی بگیر.
2. شمارهٔ بعدی را بده.
3. فایل را در پوشهٔ درست بگذار.
4. جدول فهرست همین فایل را به‌روز کن.
5. در Handover مربوطه به آن اشاره کن.
