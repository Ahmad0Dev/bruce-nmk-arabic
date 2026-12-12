# أدوات التعريب

| الملف | الوظيفة |
|---|---|
| `gen_translations.py` | يولّد `src/core/arabic_tr.h` من `translations_ar.json` |
| `gen_font.py` | يولّد الخطين `arabic_font_S.inc` (14px) و `arabic_font_B.inc` (20px) من خط IBM Plex Sans Arabic |
| `find_untranslated.py` | يطلع قائمة بالنصوص اللي لسا ما لها ترجمة |
| `apply_to_upstream.py` | يطبّق تعديلات التعريب على نسخة Bruce أصلية جديدة (للتحديث مع Bruce) |
| `render_test.cpp` | يرسم نصوص عربية على الكمبيوتر للتأكد من التشكيل والاتجاه قبل الفلش |

## إضافة ترجمة
1. عدّل `nmk-arabic/translations_ar.json` (المفتاح = النص الإنجليزي حرفياً كما في الكود).
2. `python3 nmk-arabic/tools/gen_translations.py`
3. ابنِ: `pio run -e lilygo-t-embed-cc1101`

## توليد الخط
```bash
pip install pillow
python3 nmk-arabic/tools/gen_font.py 14 18 S
python3 nmk-arabic/tools/gen_font.py 20 26 B
```

## اختبار الرسم على الكمبيوتر
```bash
cd src/core
g++ -O2 -I. -o /tmp/rt ../../nmk-arabic/tools/render_test.cpp arabic.cpp
printf '%s\n' "الإعدادات" "التردد: 433.92 MHz" | /tmp/rt /tmp/out.pgm
```
