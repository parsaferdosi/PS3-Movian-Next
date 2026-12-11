# HO-0001: راه‌اندازی fork، برنچ `ps3_HEVC` و ساختار مستندات

- **Date:** 2026-12-11
- **Branch:** `ps3_HEVC`
- **Commits:** این کامیت (bootstrap)
- **WP/Gate:** WP0 (محیط و پایه) — پیش‌نیاز
- **ADR:** ADR-0006 (راهبرد ریپو و مستندات)
- **Skills used:** `deep-research` (تحقیق امکان‌سنجی؛ ابزارهای Firecrawl/Exa در محیط موجود نبود و با websearch/webfetch جایگزین شد)

## Scope

- ایجاد fork شخصی از upstream و تنظیم remotes.
- ایجاد برنچ توسعهٔ `ps3_HEVC`.
- استقرار نقشهٔ معماری در `documentation/project/`.
- ایجاد ساختار ADR و Handover و قواعد `agent.md`.

بیرون از دامنه: هیچ کد دیکودر، هیچ تغییر Makefile، هیچ کرنل SPE. این Handover فقط زیرساخت است.

## What changed (files)

| فایل | تغییر |
|---|---|
| `agent.md` | قوانین لازم‌الاجرا (۶ قانون + جریان کار + DoD) |
| `documentation/README.md` | نقشهٔ اسناد، نام‌گذاری، فهرست‌ها |
| `documentation/project/ps3-hevc-spe-roadmap.md` | نقشهٔ معماری مرجع (FROZEN) — کپی سند تأییدشدهٔ مالک |
| `documentation/adr/ADR-0001..0006` | تصمیم‌های معماری پایه |
| `documentation/adr/0000-template.md` | الگوی ADR |
| `documentation/handover/0000-template.md` | الگوی Handover |
| `documentation/handover/HO-0001-...md` | همین گزارش |

remotes (خارج از ریپو):

```text
origin   https://github.com/parsaferdosi/PS3-Movian-Next.git   (fork)
upstream https://github.com/Cruslan/PS3-Movian-Next.git
```

## Verification (commands + results)

```text
gh repo view parsaferdosi/PS3-Movian-Next --json isFork,parent,visibility,defaultBranchRef
→ isFork: true | parent: Cruslan/PS3-Movian-Next | visibility: PUBLIC | default: main

git remote -v
→ origin = fork شخصی | upstream = Cruslan/PS3-Movian-Next

git log --oneline -1
→ 8725d8859 feat(smb,core): migrate to libsmb2, harden MKV fast-scroll, and fix static-analysis bugs

git switch -c ps3_HEVC
→ Switched to a new branch 'ps3_HEVC'
```

بیلد اجرا نشد: هیچ فایل کد یا Makefile تغییر نکرد؛ کامیت صرفاً مستندات است. اولین بیلد در HO بعدی (WP0) ثبت می‌شود.

## Tests not run (reason)

- Unit/Conformance/Functional/Hardware: تغییری در کد یا رفتار وجود ندارد. طبق قانون ۵، این موارد حذف نشده‌اند؛ در اولین تغییر کد اجرا و ثبت می‌شوند.

## Parallel-path check

- [x] فیچر در WP0 نقشه قرار دارد (پیش‌نیاز محیط)
- [x] مسیر داده دست‌نخورده است
- [x] هیچ دیکودر/رندر/مدیریت حافظهٔ موازی اضافه نشده
- [x] بودجهٔ منابع مصرف نشده

## Open items / next step

- مورد باز: ریپوی خالی `parsaferdosi/ps3-movian-next-private` (باقی‌ماندهٔ تلاش اول) باید حذف شود؛ توکن فعلی scope `delete_repo` ندارد.
- قدم بعدی: WP0 — `make prepare`، بیلد کامل، نصب pkg، تست H.264/VDEC و ثبت baseline FFmpeg HEVC.
