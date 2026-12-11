> **سند مرجع معماری — FROZEN**
> نسخهٔ ۱.۰ | ۲۰۲۶-۱۲-۱۱ | مالک پروژه: parsaferdosi
>
> این سند مسیر توسعهٔ پروژهٔ `ps3_HEVC` است. طبق `agent.md`، محتوای معماری آن تغییر نمی‌کند.
> تصمیم‌های جدید یا تغییر تصمیم‌های قبلی فقط از طریق ADR در `documentation/adr/` ثبت می‌شوند.
> گزارش هر پیاده‌سازی در `documentation/handover/` نگه‌داری می‌شود.

# نقشهٔ کامل: HEVC روی PS3 با SPE + RSX

> پروژه: افزودن دیکودر HEVC (8-bit و 10-bit) به Movian Next با استفاده از ۶ SPE و RSX
> پلتفرم هدف: PS3 با CFW Evilnat 4.93 (CEX)
> تاریخ: ۱۱ دسامبر ۲۰۲۶
> وضعیت: نقشهٔ اجرایی، نسخهٔ ۱

---

## ۰. تصمیم فوری: CEX یا DEX؟

**نیازی به تبدیل CEX به DEX نداری. با همان Evilnat 4.93 CEX کار را شروع کن.**

| موضوع | CEX (وضعیت فعلی تو) | DEX |
|---|---|---|
| اجرای هوم‌برو PSL1GHT | ✅ کامل | ✅ |
| نصب `.pkg` با NPDRM fake sign | ✅ | ✅ |
| اجرای `.self` با `ps3load` | ✅ | ✅ |
| دسترسی به ۶ SPE | ✅ | ✅ |
| لود ماژول VDEC | ✅ | ✅ |
| دیباگ با SDK رسمی سونی (ProDG / Target Manager) | ❌ محدود | ✅ |
| دیباگ سطح کرنل | ❌ | ✅ |
| ریسک بریک شدن | — | بالا |

DEX فقط زمانی معنا پیدا می‌کند که بخواهی با **SDK رسمی سونی و دیباگر Target Manager** کار کنی یا دیباگ سطح کرنل لازم داشته باشی. برای PSL1GHT، SPU، VDEC و Movian هیچ‌کدام لازم نیست.

**توصیه:** CEX بمان. اگر روزی DEX لازم شد، قبلش backup فلش با پروگرامر سخت‌افزاری و بررسی سازگاری Evilnat؛ تبدیل اشتباه = بریک.

---

## ۱. دامنه

### داخل دامنه

- HEVC **Main (8-bit)** و **Main 10 (10-bit)**، ۴:۲:۰
- رزولوشن تا **1080p**
- کانتینرهای MKV/MP4/TS (demux با FFmpeg موجود)
- خروجی 1080p روی HDMI (8-bit + dither)
- زیرنویس/صدا/UI از Movian موجود
- fallback به FFmpeg نرم‌افزاری اگر دیکودر SPE نشد

### خارج از دامنه

- 4K، 4:2:2، 4:4:4، 12-bit
- AV1، VP9، VVC
- HDR metadata passthrough (فقط tone-map ساده به SDR)
- رمزگشایی همزمان HEVC و VDEC H.264 در یک اپ (منابع SPE کافی نیست)

### اهداف کیفی

| هدف | معیار |
|---|---|
| پخش 1080p HEVC 8-bit | ۲۴fps پایدار، بدون دراپ |
| پخش 1080p HEVC 10-bit | ۱۵fps+ یا 720p24 (فاز دوم) |
| صحت | bit-exact با مرجع روی streams conformant |
| پایداری | ۲ ساعت پخش، ۱۰ seek، بدون کرش |
| مصرف حافظه | زیر سقف heap/VRAM با حاشیهٔ ۲۰٪ |

---

## ۲. معماری کلی

```
┌──────────────────────────────────────────────────────────────┐
│ Movian Next (GPLv3)                                          │
│  demux (FFmpeg) → media_codec_create() → REGISTER_CODEC     │
│       ├─ prio 100  : ps3_vdec   (H.264 / MPEG-2 روی SPE)     │
│       ├─ prio 500  : ps3_hevc   ← کد جدید ما                 │
│       └─ prio 1000 : libav      (fallback نرم‌افزاری)         │
│                                                              │
│  frame_info_t 'RSX' → glw_video_rsx.c → RSX                  │
└──────────────────────────────────────────────────────────────┘
             │
             ▼
┌──────────────────────────────────────────────────────────────┐
│ ps3_hevc.c                                                   │
│  hvcC → Annex B │ parser │ DPB │ PTS │ job ring │ fallback   │
└───────┬──────────────────────────────────────┬───────────────┘
        │                                      │
        ▼                                      ▼
┌───────────────────────┐          ┌───────────────────────────┐
│ PPE (۲ رشته)          │          │ SPE 0..5                  │
│  parse + CABAC/WPP    │  صف کار  │  IQ/IT → Intra/MC →       │
│  scheduler + sync     │ ───────► │  بازسازی → Deblock → SAO  │
└───────────────────────┘          └───────────┬───────────────┘
                                               │ YUV
                                               ▼
                                  ┌───────────────────────────┐
                                  │ RSX                        │
                                  │  YUV→RGB، dither 10→8،     │
                                  │  scale، overlay زیرنویس    │
                                  └───────────────────────────┘
```

### تصمیم‌های معماری

1. **پوستهٔ Movian، نه اپ جدید.** UI، زیرنویس RTL، صدا، seek و رندر آماده‌اند.
2. **دیکودر جدید به‌عنوان کدک ثبت می‌شود.** هیچ تغییری در demux/UI لازم نیست.
3. **CABAC روی PPE.** ثابت‌شده در مقالات Cell؛ SPE برای کار پیکسلی.
4. **خروجی 8-bit در v1.** 10-bit داخلی، تبدیل و dither در SPE/RSX.
5. **RSX در v1 فقط خروجی.** MC روی RSX آزمایش فاز بعد است.
6. **fallback همیشه فعال.** اگر هر شرطی برقرار نشد، libav کار را می‌گیرد.

---

## ۳. ساختار مخزن پیشنهادی

```
ps3-movian-next/                 (fork خودت)
├── src/
│   ├── arch/ps3/
│   │   ├── ps3_vdec.c           (دست‌نخورده)
│   │   ├── ps3_video_out.c      (جدید: alloc_picture/picture_out مشترک)
│   │   ├── ps3_hevc.c           (جدید: کدک و مدیریت دیکودر)
│   │   └── ps3_hevc.h
│   ├── video/
│   │   ├── hevc_annexb.c        (جدید: hvcC → Annex B)
│   │   ├── hevc_parser.c        (جدید: NAL/slice header حداقلی)
│   │   └── ...
│   └── media/media_codec.h      (بدون تغییر یا فقط flag)
├── spu/
│   ├── Makefile
│   ├── common/                  (dma, overlay, job, debug)
│   ├── kernel_mc/
│   ├── kernel_it/
│   ├── kernel_intra/
│   ├── kernel_deblock_sao/
│   └── hevc_main/               (worker اصلی)
├── tests/
│   ├── kernels/                 (C reference + compare)
│   ├── streams/                 (لینک/اسکریپت دانلود conformance)
│   └── bench/                   (هارنس سخت‌افزار)
└── docs/
    ├── hevc-spe-roadmap.md      (همین فایل)
    ├── perf-budget.md
    └── decisions.md
```

---

## ۴. بسته‌های کاری (WBS)

| ID | بستهٔ کاری | خروجی | تخمین |
|---|---|---|---|
| WP0 | محیط و پایه | fork، بیلد، دیپلوی، بنچمارک baseline | ۱–۲ هفته |
| WP1 | اسکلت اتصال در Movian | کدک ثبت‌شده با فریم ساختگی | ۳–۴ هفته |
| WP2 | زیرساخت SPE | job ring، DMA، overlay، هارنس | ۳–۴ هفته |
| WP3 | کرنل‌ها | MC، IT/IQ، Intra، Deblock، SAO | ۸–۱۲ هفته |
| WP4 | هستهٔ دیکودر | I → P/B، DPB، WPP، conformance | ۱۲–۲۰ هفته |
| WP5 | مسیر 10-bit | بافر ۱۶بیتی، dither/tone-map | ۴–۶ هفته |
| WP6 | یکپارچه‌سازی پخش | seek، A/V sync، fallback | ۴–۶ هفته |
| WP7 | بهینه‌سازی | fast mode، حافظه، پایداری | ۶–۱۰ هفته |
| WP8 | انتشار | pkg، مستندات، تست نهایی | ۲–۳ هفته |

**جمع:** حدود ۴۳–۶۷ نفر‑هفته؛ برای یک نفر با کمک AI: **۱۲ تا ۱۸ ماه** واقع‌بینانه.

---

## ۵. جزئیات هر WP

### WP0 — محیط و پایه (۱–۲ هفته)

- [ ] `gh repo fork Cruslan/PS3-Movian-Next` و برنچ `hevc-spe`
- [ ] `make prepare && make -j$(nproc) all`
- [ ] نصب pkg روی کنسول؛ اجرای H.264 با VDEC و تأیید پایداری
- [ ] اندازه‌گیری baseline: FFmpeg HEVC 1080p روی PPE چند fps می‌دهد؟
- [ ] راه‌اندازی RPCS3 برای تست عملکردی
- [ ] راه‌اندازی کانال لاگ (FTP / ps3mapi / debug bridge)

**پذیرش:** اپ روی کنسول بالا بیاید، H.264 روان پخش شود، لاگ قابل خواندن باشد.

### WP1 — اسکلت اتصال (۳–۴ هفته)

- [ ] استخراج `alloc_picture` / `picture_out` از `ps3_vdec.c` به `ps3_video_out.c`
- [ ] `ps3_hevc.c` با `REGISTER_CODEC(NULL, ps3_hevc_open, 500)`
- [ ] `open()` فقط `AV_CODEC_ID_HEVC` را بپذیرد و در غیر این صورت `1` برگرداند
- [ ] `hvcC` → Annex B (استخراج VPS/SPS/PPS + تبدیل length-prefix)
- [ ] پارسر حداقلی NAL/slice header
- [ ] تحویل فریم ساختگی (رنگ ثابت) با `fi_type='RSX'` و PTS درست
- [ ] DPB و reorder ساده
- [ ] fallback: اگر `hevc_spe_init()` شکست خورد، `return 1`

**پذیرش:** یک MKV HEVC باز شود، UI/صدا/زیرنویس کار کند، فریم ساختگی با زمان‌بندی درست نمایش داده شود.

### WP2 — زیرساخت SPE (۳–۴ هفته)

- [ ] گروه SPU با `sysSpuThreadGroupCreate` (۵ worker + ۱ یدکی)
- [ ] job ring: mailbox/signal، صف CTU، backpressure
- [ ] DMA double/triple buffering + tag management
- [ ] code overlay manager (چند سگمنت، sync کش دستور)
- [ ] software cache برای بلوک‌های مرجع MC
- [ ] هارنس بنچمارک مستقل (خارج از Movian)
- [ ] ابزار اندازه‌گیری: decrementer، DMA tag، per-kernel ms

**پذیرش:** یک کرنل ساده (مثلاً کپی/IDCT) روی هر ۶ SPE اجرا و زمان‌گیری شود.

### WP3 — کرنل‌ها (۸–۱۲ هفته)

| کرنل | نکته | اولویت |
|---|---|---|
| MC luma ۸تپ + chroma ۴تپ | بیشترین سهم؛ vectorize + list DMA | ۱ |
| IQ + IDCT 4/8/16/32 | butterfly، fixed-point | ۲ |
| Deblock | ۸×۸ موازی، مقایسهٔ برداری | ۳ |
| SAO | edge/band offset، table-driven | ۴ |
| Intra (۳۵ مود) | branchless/table-driven | ۵ |

- [ ] نسخهٔ C مرجع برای هر کرنل
- [ ] نسخهٔ SPE با `-O2 -mcpu=cell` و intrinsics
- [ ] تست bit-exact روی بلوک‌های تصادفی
- [ ] پارامتری برای ۸/۱۰بیت از همان ابتدا
- [ ] بنچمارک هر کرنل روی سخت‌افزار

**پذیرش:** مجموع زمان کرنل‌ها برای یک فریم 1080p با ۵ SPE زیر ۴۲ms (بودجهٔ 24fps).

### WP4 — هستهٔ دیکودر (۱۲–۲۰ هفته)

- [ ] ساختار slice/CTU، quadtree، prediction units
- [ ] CABAC روی PPE + WPP (۲ CTU تأخیر)
- [ ] DPB، reference list، merge/AMVP
- [ ] I-frame کامل → P → B
- [ ] پشتیبانی tiles (اگر استریم داشت)
- [ ] مدیریت خطا و NAL گمشده
- [ ] conformance: مقایسهٔ MD5 خروجی YUV با HM/FFmpeg

**پذیرش:** ۲۰ استریم conformance، خروجی bit-exact؛ 1080p24 روی سخت‌افزار.

### WP5 — مسیر 10-bit (۴–۶ هفته)

- [ ] بافرهای ۱۶بیتی در XDR/VRAM
- [ ] کرنل‌های پارامتری (۸ lane در برابر ۱۶ lane)
- [ ] dither 10→8 (Bayer 8×8) در SPE یا RSX
- [ ] tone-map ساده برای HDR (اختیاری)
- [ ] تست: 720p24 هدف اول؛ 1080p15 به‌عنوان سقف

**پذیرش:** 10-bit بدون مصنوع باندینگ obvious؛ کارایی طبق بودجه.

### WP6 — یکپارچه‌سازی پخش (۴–۶ هفته)

- [ ] seek: flush کامل pipeline + reset DPB (مثل VDEC)
- [ ] A/V sync با clock موجود Movian
- [ ] frame pacing و drop policy
- [ ] سوییچ «HEVC accelerator» در تنظیمات
- [ ] پیام واضح وقتی fallback فعال شد
- [ ] زیرنویس/صدا/۱۰بیت همزمان

**پذیرش:** ۱۰ seek پشت‌سرهم، ۲ ساعت پخش، بدون desync.

### WP7 — بهینه‌سازی (۶–۱۰ هفته)

- [ ] fast mode: حذف SAO / deblock ساده، با هشدار کیفیت
- [ ] کاهش کد و overlay
- [ ] بهینه‌سازی DMA و layout (CTU-row-major)
- [ ] کاهش مصرف VRAM
- [ ] پروفایل روی ۲۰ کلیپ واقعی
- [ ] رفع نشت حافظه

### WP8 — انتشار (۲–۳ هفته)

- [ ] pkg نهایی + نسخه‌بندی
- [ ] مستندات کاربر (نصب، تنظیمات، محدودیت‌ها)
- [ ] تست روی CEX 4.93 و RPCS3
- [ ] انتشار سورس (GPLv3)

---

## ۶. دروازه‌ها (Gates) و معیار توقف

| گیت | زمان | معیار قبولی | اگر رد شد |
|---|---|---|---|
| G0 | پایان WP2/اوایل WP3 | ۳ کرنل اصلی با ۴ SPE بودجهٔ 1080p24 را رد کنند | **توقف پروژه** |
| G1 | پایان WP4 (I) | I-frame 720p30 | بازنگری معماری |
| G2 | WP4 | I-frame 1080p24 | کاهش هدف به 720p |
| G3 | WP4 | P/B 1080p24 8-bit + conformance | توقف یا fast mode |
| G4 | WP5 | 10-bit 720p24 یا 1080p15 | حذف 10-bit از v1 |
| G5 | WP6 | ۲ ساعت پخش + ۱۰ seek | توقف انتشار |
| G6 | WP8 | pkg پایدار | — |

**بودجهٔ G0:** 1080p24 = ۴۹.۸ مگاپیکسل بر ثانیه. با ۵ SPE و ۳.۲GHz × ۴ lane ≈ ۶۴ میلیارد عمل lane در ثانیه → حدود **۱۲۸۰ عمل به ازای هر پیکسل** (با ۳۰٪ بهره‌وری عملی: ~۳۸۰). اگر کرنل‌ها از این بودجه رد شدند، ادامه بی‌معنی است.

---

## ۷. طراحی فنی جزئی

### ۷.۱ حافظه و DMA

- Local Store هر SPE: **۲۵۶KB**
  - کد: ۱۲۰–۱۸۰KB (با overlay)
  - استک: ۲۴–۳۲KB
  - بافر CTU ۶۴×۶۴: ۸KB (10-bit) + کروم ۴KB
  - پنجرهٔ مرجع MC: ۱۶–۲۴KB
  - بافرهای دوگانه: ۲×
- فریم‌ها: **tile/CTU-row-major** با padding ۱۶ بایتی تا DMA پیوسته شود.
- list DMA برای بلوک‌های پراکندهٔ مرجع.
- alignment: ۱۲۸ بایت برای DMA، ۱۶ بایت برای ساختارها.

### ۷.۲ زمان‌بندی

- **Wavefront (WPP):** هر SPE یک نوار CTU؛ وابستگی دو CTU تأخیر.
- **Ring-Line** اگر WPP کافی نبود (مقالهٔ ICS'10: ۱۳۹ در برابر ۷۶ فریم).
- PPE: ۲ رشته (parse + CABAC)؛ صف کار با mailbox.
- backpressure: اگر DPB پر شد، `decode` مکث می‌کند (مثل VDEC).

### ۷.۳ خروجی

- v1: YUV420 8-bit در `rsx_alloc`، `fi_type='RSX'`.
- 10-bit: تبدیل + dither در SPE قبل از تحویل.
- v2 (اختیاری): `fi_type='R10'` و شیدر RSX برای 16-bit + dither سخت‌افزاری.

### ۷.۴ RSX

- v1: YUV→RGB (BT.709)، scale، overlay زیرنویس، dither.
- فاز بعد (فقط اگر اندازه‌گیری توجیه کرد): MC روی RSX
  - فرضیه: MC ~۴۰٪ زمان؛ آفلود آن ~۲ SPE آزاد می‌کند.
  - ریسک: فریم‌های مرجع در GDDR3؛ رفت‌وبرگشت به XDR گران است؛ shaderهای G70 عملیات صحیح/بیتی ندارند.
  - تصمیم: فقط پس از G3 و با A/B measurement.

### ۷.۵ bit-depth

- `typedef int16_t sample_t` برای ۱۰بیت؛ `uint8_t` برای ۸بیت.
- کرنل‌ها با ماکرو/تمپلیت برای هر دو نسخه generate شوند.
- تمام محاسبات میانی ۱۶بیتی؛ خروجی نهایی ۸بیتی dither شده.

---

## ۸. تست و پذیرش

### UNIT
- هر کرنل در برابر C reference روی ۱۰٬۰۰۰ بلوک تصادفی؛ اختلاف صفر.

### CONFORMANCE
- streams JCT-VC (کلاس‌های A–F) + نمونه‌های واقعی.
- مقایسهٔ MD5 خروجی YUV با HM/FFmpeg.
- 8-bit: bit-exact. 10-bit: bit-exact قبل از dither.

### FUNCTIONAL
- RPCS3: باز شدن، seek، تغییر زیرنویس/صدا.
- سخت‌افزار: ۲ ساعت پخش، ۱۰ seek، خروج از اپ، بازگشت.

### PERF
- ۲۰ کلیپ (ساده/پیچیده/bitrate بالا/motion زیاد).
- گزارش per-stage: ms/frame، DMA stall، SPE occupancy.
- رگرسیون: هر PR عدد قبل/بعد را دارد.

### MEMORY
- heap و VRAM با حاشیهٔ ۲۰٪؛ ۱۰۰ بار open/close بدون نشتی.

---

## ۹. بیلد و دیپلوی

```bash
# تولچین
cd ~/Projects/ps3-movian-next
make prepare

# بیلد
make -j$(nproc) all

# خروجی
build/movian-next-<TIMESTAMP>.pkg
build/pkg/USRDIR/EBOOT.BIN
```

**دیپلوی:**
1. pkg روی فلش → Package Manager → Install.
2. یا `ps3load` برای `.self` در حین توسعه.
3. یا FTP به `/dev_hdd0/game/HTSS00004/USRDIR/`.

**لاگ:** خروجی TRACE را به فایل/USB یا از طریق debug bridge بخوان.

**RPCS3:** برای صحت و CI؛ برای کارایی بی‌فایده.

---

## ۱۰. ریسک‌ها

| ریسک | اثر | کاهش |
|---|---|---|
| CABAC روی PPE گلوگاه شود | کاهش fps | WPP، ۲ رشته، بهینه‌سازی جدول‌ها |
| latency DMA | SPE بیکار | prefetch، double buffer، list DMA |
| کد در ۲۵۶KB جا نشود | توقف | overlay از روز اول |
| 10-bit از بودجه رد شود | حذف از v1 | هدف 720p، fast mode |
| کد Movian ناپایدار باشد | وقت تلف | تست H.264 قبل از شروع؛ upstream دست‌نخورده |
| نبود دیباگ | زمان‌بر | لاگ دقیق، تست روی RPCS3، هارنس مستقل |
| پتنت HEVC | حقوقی | استفادهٔ شخصی؛ توزیع با احتیاط |
| CEX→DEX وسوسه | بریک | انجام نده |

---

## ۱۱. حقوقی

- Movian Next: **GPLv3** → کد شما هم GPLv3.
- `libde265`: LGPL-2.1 → سازگار با GPLv3 (به شرط رعایت).
- HEVC: پتنت‌های MPEG LA / Access / Velos؛ برای استفادهٔ شخصی خاکستری، برای انتشار عمومی ریسک دارد.
- SDK رسمی سونی را استفاده نکن؛ PSL1GHT مسیر تمیز است.

---

## ۱۲. ۱۴ روز اول (برنامهٔ دقیق)

| روز | کار |
|---|---|
| ۱ | fork + برنچ + `make prepare` |
| ۲ | بیلد کامل و نصب pkg روی کنسول |
| ۳ | تست H.264/VDEC + لاگ‌گیری |
| ۴ | بنچمارک FFmpeg HEVC 1080p (baseline) |
| ۵ | مطالعهٔ `ps3_vdec.c` و استخراج `ps3_video_out.c` |
| ۶–۷ | `ps3_hevc.c` با ثبت کدک و فریم ساختگی |
| ۸–۹ | `hvcC`→Annex B + پارسر |
| ۱۰ | تست باز شدن MKV HEVC با فریم ساختگی |
| ۱۱–۱۲ | اسکلت گروه SPU + job ring |
| ۱۳ | هارنس بنچمارک |
| ۱۴ | کرنل MC نسخهٔ C + شروع SPE؛ گزارش وضعیت |

---

## ۱۳. لاگ تصمیم‌ها

| # | تصمیم | دلیل | تاریخ |
|---|---|---|---|
| ۱ | CEX می‌مانیم | DEX لازم نیست و ریسک بریک دارد | 2026-12-11 |
| ۲ | Movian به‌عنوان پوسته | UI/زیرنویس/صدا/seek آماده | 2026-12-11 |
| ۳ | ثبت کدک با prio 500 | بین VDEC و libav | 2026-12-11 |
| ۴ | CABAC روی PPE | تجربهٔ مقالات Cell | 2026-12-11 |
| ۵ | RSX فقط خروجی در v1 | MC روی RSX پرهزینه/پرریسک | 2026-12-11 |
| ۶ | 10-bit فاز دوم | بودجهٔ SPE | 2026-12-11 |

---

## ۱۴. منابع

- [Movian Next](https://github.com/Cruslan/PS3-Movian-Next)
- [PSL1GHT](https://github.com/ps3dev/PSL1GHT) / [ps3dev](https://github.com/ps3dev/ps3dev)
- [libde265](https://github.com/strukturag/libde265)
- [HEVC Complexity (TCSTV 2012)](https://scispace.com/pdf/hevc-complexity-and-implementation-analysis-1t56u7d1tf.pdf)
- [ISCAS 2012 complexity](https://doi.org/10.1109/iscas.2012.6272182)
- [H.264 on Cell, 3 SPE](https://dl.acm.org/doi/epdf/10.1145/1291233.1291340)
- [Ring-Line on Cell](https://dl.acm.org/doi/10.1145/1810085.1810102)
- [RSX specs](https://www.psdevwiki.com/ps3/RSX)
- [RPCS3](https://rpcs3.net/)
