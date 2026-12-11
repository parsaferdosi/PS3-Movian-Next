# HO-XXXX: عنوان تغییر

- **Date:** YYYY-MM-DD
- **Branch:** ps3_HEVC
- **Commits:** `<sha>` (فهرست)
- **WP/Gate:** WPx / Gx
- **ADR:** ADR-YYYY (یا —)
- **Skills used:** نام skill(ها) و نتیجه

## Scope

چه چیزی داخل این تغییر است و چه چیزی عمداً بیرون مانده است.

## What changed (files)

| فایل | تغییر |
|---|---|
| `path/to/file` | توضیح کوتاه |

## Verification (commands + results)

```text
make -j$(nproc) all        → OK / N warnings
<unit test command>        → PASS
<conformance command>      → PASS (MD5 ...)
<RPCS3 smoke>              → PASS
<hardware test>            → PASS / NOT RUN (دلیل)
```

## Tests not run (reason)

- تست X: دلیل (مثلاً دسترسی به کنسول نبود). این مورد جایگزین حذف تست نیست.

## Parallel-path check

- [ ] فیچر در WP/Gate نقشه قرار دارد
- [ ] مسیر داده مطابق معماری است (`media_codec` → `fi_type 'RSX'` → RSX)
- [ ] هیچ دیکودر/مسیر رندر/مدیریت حافظهٔ موازی اضافه نشده
- [ ] بودجهٔ SPE/حافظه رعایت شده

## Open items / next step

- مورد باز: ...
- قدم بعدی: ...
