# HO-0002: حذف ریپوی خالی باقی‌مانده

- **Date:** 2026-12-11
- **Branch:** `ps3_HEVC`
- **Commits:** این کامیت
- **WP/Gate:** WP0 (پاک‌سازی محیط)
- **ADR:** —
- **Skills used:** —

## Scope

حذف ریپوی خالی و بدون استفادهٔ `parsaferdosi/ps3-movian-next-private` که در تلاش اول برای ساخت fork دستی ایجاد شده بود. این ریپو هیچ کامیت و هیچ محتوایی نداشت و ارتباطی با پروژه ندارد.

بیرون از دامنه: هیچ تغییری در fork اصلی، برنچ‌ها، سورس یا مستندات پروژه.

## What changed (files)

| فایل | تغییر |
|---|---|
| `documentation/README.md` | افزودن HO-0002 به فهرست Handoverها |
| `documentation/handover/HO-0002-remove-stray-private-repo.md` | همین گزارش |

خارج از ریپو:

```text
parsaferdosi/ps3-movian-next-private   →  حذف شد
```

## Verification (commands + results)

```text
gh auth status
→ scopes: 'delete_repo', 'gist', 'read:org', 'repo', 'workflow'

gh repo delete parsaferdosi/ps3-movian-next-private --yes
→ موفق

gh repo view parsaferdosi/ps3-movian-next-private
→ GraphQL: Could not resolve to a Repository ... (یعنی حذف شده)

gh repo list parsaferdosi --limit 100 | grep -i movian
→ parsaferdosi/PS3-Movian-Next   public, fork
```

## Tests not run (reason)

- Unit/Conformance/Functional/Hardware: هیچ تغییر کد یا رفتاری وجود ندارد.

## Parallel-path check

- [x] کاری خارج از معماری انجام نشد (پاک‌سازی محیط)
- [x] مسیر داده و کد دست‌نخورده است
- [x] هیچ مسیر موازی ایجاد نشد

## Open items / next step

- مورد باز: ندارد.
- قدم بعدی: WP0 — `make prepare`، بیلد کامل، نصب pkg، تست H.264/VDEC و ثبت baseline FFmpeg HEVC.
