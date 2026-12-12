# Bruce بالعربي 🦈 — تعريب فيرموير Bruce لجهاز LILYGO T-Embed CC1101

تعريب كامل لواجهة [Bruce](https://github.com/BruceDevices/firmware) مبني على **Bruce 1.17**، بمحرك عربي حقيقي يرسم الحروف متصلة وبالاتجاه الصحيح على شاشة الجهاز.

> نسخة غير رسمية من [NMK AI](https://nmk.sa). ما لها علاقة بفريق Bruce الرسمي.

## المزايا
- **تشكيل الحروف** حسب مكانها في الكلمة (أول / وسط / آخر / منفصل) مع **دمج لام ألف** (لا، لأ، لإ، لآ).
- **معالجة الاتجاه (BiDi):** الأرقام والكلمات الإنجليزية داخل الجمل العربية تطلع صح، مثل `التردد: 433.92 MHz` و `PN532 بلوتوث`.
- **خط عربي ناعم** (IBM Plex Sans Arabic) بحجمين: 14px للقوائم و 20px للعناوين، مرسوم بتنعيم الحواف.
- **1399 ترجمة** تغطي القوائم والإعدادات والأزرار والرسائل الشائعة.
- **القائمة الرئيسية بالعرضين:** الدائري (Carousel) والشبكي (Grid).
- **زر تبديل اللغة** (عربي / English) من: الإعدادات ← الشاشة والواجهة ← اللغة، وينحفظ تلقائياً.
- أي نص ما له ترجمة يطلع بالإنجليزي مثل الأصل، فما ينكسر شي.

## الجهاز المدعوم
| الجهاز | البيئة |
|---|---|
| LILYGO T-Embed CC1101 | `lilygo-t-embed-cc1101` |

المحرك نفسه مستقل عن الجهاز، فأي جهاز يدعمه Bruce بشاشة TFT ممكن يشتغل عليه، بس ما انجرّب إلا على T-Embed CC1101.

## التثبيت (بدون بناء)
نزّل ملف `.bin` من صفحة الـ Releases وافلشه:

```bash
pip install esptool
# نسخة احتياطية أولاً (اختياري ومهم)
python -m esptool -p COM4 read-flash 0 0x1000000 backup.bin
# الفلش
python -m esptool -p COM4 --chip esp32s3 --baud 921600 write-flash 0x0 Bruce-Arabic-T-Embed-CC1101.bin
```
بدّل `COM4` بمنفذ جهازك (في لينكس/ماك غالباً `/dev/ttyACM0`).

## البناء من المصدر
```bash
pip install platformio
pio run -e lilygo-t-embed-cc1101
# الناتج: .pio/build/lilygo-t-embed-cc1101/firmware.factory.bin  (يُفلش على 0x0)
```

## هيكل التعريب
| المسار | المحتوى |
|---|---|
| `src/core/arabic.h` / `arabic.cpp` | محرك العربي: فك UTF-8، التشكيل، لام ألف، BiDi، رسم الخط |
| `src/core/arabic_tr.h` | جدول الترجمة المضغوط (مولّد تلقائياً) |
| `src/core/arabic_font_S.inc` / `_B.inc` | الخطين بصيغة bitmap (مولّدة تلقائياً) |
| `src/core/display.cpp` | ربط المحرك بدوال الرسم: القوائم، العناوين، الرسائل |
| `nmk-arabic/translations_ar.json` | **مصدر الترجمات** — عدّل هنا |
| `nmk-arabic/tools/` | أدوات التوليد والفحص ([الشرح](nmk-arabic/tools/README.md)) |
| `nmk-arabic/nmk-arabic-1.17.patch` | كل التعديلات كـ patch على Bruce 1.17 الأصلي |

## المساهمة في الترجمة
1. عدّل `nmk-arabic/translations_ar.json` — المفتاح هو النص الإنجليزي حرفياً كما في الكود.
2. شغّل `python3 nmk-arabic/tools/gen_translations.py`.
3. اعرف وش باقي بدون ترجمة: `python3 nmk-arabic/tools/find_untranslated.py`.

## تغييرات أخرى عن الأصل
- فحص حجم تلقائي بعد البناء (`nmk_check_app_size.py`): يوقف البناء إذا `firmware.bin` أكبر من قسم التطبيق (4,653,056 بايت)، لأن الجهاز ما يقلع وقتها.
- تردد إضاءة الشاشة (PWM) رُفع من 1 كيلوهرتز إلى 10 كيلوهرتز في `src/hal/bright/bright.h`.

## المشاكل المعروفة
- المساحة: النسخة تاخذ 99.8% من قسم التطبيق (باقي ~7 كيلوبايت). لإضافة ترجمات كثيرة لاحقاً لازم تكبير قسم التطبيق في `custom_16Mb.csv`، وهذا يمسح الذاكرة الداخلية (LittleFS).
- وميض خفيف في إضاءة الشاشة على T-Embed CC1101 — قيد الفحص.
- رسائل كثيرة داخل الأدوات لسا بالإنجليزي — القائمة الكاملة في [UNTRANSLATED.md](nmk-arabic/UNTRANSLATED.md).
- متجر التطبيقات وواجهة الويب تجي من سيرفر Bruce فتبقى بالإنجليزي.

## الترخيص والشكر
- **Bruce** — © فريق Bruce والمساهمين، مرخّص تحت [AGPL-3.0](LICENSE). هذا المشروع مشتق منه وبنفس الترخيص. ملف README الأصلي: [README_BRUCE.md](README_BRUCE.md).
- **IBM Plex Sans Arabic** — © IBM Corp، مرخّص تحت [SIL Open Font License 1.1](nmk-arabic/fonts/OFL.txt).
- التعريب ومحرك العربي — NMK AI.
