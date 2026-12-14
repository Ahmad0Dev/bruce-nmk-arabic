# Bruce بالعربي — NMK

نسخة غير رسمية من [Bruce](https://github.com/BruceDevices/firmware) لجهاز **LILYGO T-Embed CC1101**، تضيف تعريب الواجهة وثيم NMK وتعديلات لإدارة ذاكرة الأدوات. بدأ التعريب على Bruce 1.17؛ يوثق [سجل التغييرات](CHANGELOG_AR.md) الإصلاحات اللاحقة.

**حالة المشروع: نسخة تطوير.** نجاح البناء والاختبارات المحلية لا يثبت تشغيل جميع الأدوات والملحقات. تُسجل نتائج كل إصدار وحدودها في [وثيقة التحقق](docs/VALIDATION.md)، بما فيها حالة فحص RAM وDMA على الجهاز.

![معاينة التعريب من سجل رسم الجهاز](docs/images/main-usb-drawing-reconstruction.png)

*معاينة أُعيد رسمها من سجل الجهاز؛ ليست صورة فوتوغرافية للشاشة.*

## التعريب والثيم

- **2773 مفتاح ترجمة** تنتج **2765 مدخلًا مضغوطًا**؛ تُستثنى المفاتيح التي تطابق قيمتها.
- تشكيل الحروف ودمج لام ألف، وخط IBM Plex Sans Arabic بحجمين للقوائم والعناوين.
- معالجة مبسطة لاتجاه العربية والنص المختلط، وتحسين قص UTF-8 والتمرير وتنسيق الرسائل.
- قائمتا عرض دائري وشبكي، وتبديل العربية والإنجليزية من إعدادات الواجهة.
- ثيم [NMK-Neon](sd_files/themes/NMK-Neon) وألوان افتراضية عند غياب ملفاته.

توثق صفحة [معاينات الواجهة](docs/SCREENSHOTS.md) الصور ومصدرها وإصدارها. المعاينات المعاد رسمها من سجل الجهاز **ليست صورًا فوتوغرافية للشاشة أو نسخًا من بكسلات LCD**؛ استُخدم محرك الخط العربي المضمن في إعادة الرسم، مع تقريب النص اللاتيني وبعض الأشكال.

تبقى أسماء الملفات والشبكات وبيانات البروتوكولات بمحتواها الأصلي. قد تظهر أسماء تقنية ونصوص سكربتات خارجية بالإنجليزية. ويحتاج ترتيب بعض أسماء الملفات التي تمزج العربية والأرقام والمسافات إلى مزيد من المراجعة البصرية.

## الأدوات والذاكرة

تشمل تعديلات إدارة الموارد مختلف مجالات الأدوات: إيقاف المهام، وإغلاق الملفات والاتصالات المملوكة، وتحرير المخازن عند الخروج أو الإلغاء أو الفشل. تُحفظ موارد المهمة التي لم تتوقف بعد لتجنب تحرير ذاكرة ما زالت تستخدمها. وتبقى خدمات النظام المشتركة موجودة.

يحتفظ Logic Analyzer بآخر التقاط للعرض والتصدير، ويستمر FM حتى اختيار الإيقاف. لا يُتوقع وصول الذاكرة المستخدمة إلى صفر بعد كل أداة.

بطاقة SD ليست بديلًا عن RAM، ولا تعوض PSRAM شرط وجود كتلة داخلية متصلة لبعض محركات العتاد. يبقى حارس بدء BLE البارد عند **48 KiB من أكبر كتلة DMA متصلة**. القياس عند بدء الأداة وتكرار الإغلاق والفتح هما ما يحدد نتيجة الإصلاح؛ راجع [النتائج الفعلية](docs/VALIDATION.md).

## الجهاز والبناء والتفليش

الهدف الحالي: **LILYGO T-Embed CC1101 / ESP32-S3**، بذاكرة Flash سعتها **16MB** وPSRAM سعتها **8MB**. البيئة هي `lilygo-t-embed-cc1101`. وجود لوحات أخرى في المصدر لا يعني قبول هذه التعديلات عليها.

تحتاج Python **3.12** وPlatformIO Core **6.1.19** وGit ومترجم GCC محلي. توضّح [تعليمات البناء](docs/BUILDING.md) إعداد البيئة على Windows وLinux وmacOS. ثُبتت إصدارات المكتبات وبصماتها في [قائمة الاعتمادات](docs/DEPENDENCIES.json).

بعد تجهيز البيئة وتفعيل `BRUCE_OFFLINE_WEB_ASSETS=1`:

```sh
python nmk-arabic/tools/gen_translations.py
python -m platformio run -e lilygo-t-embed-cc1101
```

**ملف التطبيق `.pio/build/lilygo-t-embed-cc1101/firmware.bin` يُكتب عند `0x10000` فقط، على جهاز بمحمّل إقلاع وجدول أقسام متوافقين.** لا تكتبه عند `0x0` ولا تستخدم المسح الكامل لتحديث التطبيق. للصورة المدمجة استخدام مختلف موضح في [دليل التفليش](docs/BUILDING.md)؛ امتداد `.bin` وحده لا يحدد عنوان الكتابة.

احفظ نسخة احتياطية محليًا وتحقق من بصمة الملف وجدول الأقسام قبل التحديث. لا ترفع نسخة الجهاز الاحتياطية أو إعداداته الخاصة إلى مستودع عام. تحديث التطبيق لا يثبت ملفات الثيم تلقائيًا؛ اتبع [تعليمات NMK-Neon](sd_files/themes/NMK-Neon).

## التحقق والمساهمة

تفصل [وثيقة التحقق](docs/VALIDATION.md) بين اختبارات المصدر المحلية، ونجاح البناء، وفحوص الجهاز الفعلي. أعداد تأكيدات الاختبار ليست أعداد الأدوات التي شُغلت، والمعاينات تعيد عرض الحالات المسجلة فقط. لا يُدّعى اختبار جميع الأدوات والملحقات بنسبة 100%.

للمساهمة في التعريب، عدّل [القاموس](nmk-arabic/translations_ar.json) واتبع [شرح أدوات التعريب](nmk-arabic/tools/README.md). عند الإبلاغ عن مشكلة، اذكر الإصدار والأداة وخطوات التكرار، وأزل البيانات الخاصة من الصور والسجلات.

قائمة [النصوص غير المعرّبة القديمة](nmk-arabic/UNTRANSLATED.md) سجل تاريخي لإصدار v5؛ ليست جردًا للفجوات الحالية. كذلك لا تمثل رقعة 1.17 القديمة وأداة تطبيقها جميع الإصلاحات الحالية.

## الترخيص والإسناد

- المشروع مشتق من Bruce تحت [AGPL-3.0-or-later](LICENSE)، مع حفظ [README الأصلي](README_BRUCE.md) و[إسنادات الأطراف الأخرى](THIRD_PARTY.md).
- خط IBM Plex Sans Arabic من IBM تحت [SIL Open Font License 1.1](nmk-arabic/fonts/OFL.txt).
- التعريب وثيم NMK من [NMK AI](https://nmk.sa). المشروع غير تابع لفريق Bruce الرسمي.

استخدم الأدوات على أجهزتك أو ضمن نطاق مأذون به. عند توزيع نسخة معدلة، أرفق مصدرها وتعليمات بنائها وإشعارات تراخيص مكوناتها.

---

# Bruce in Arabic — NMK

An unofficial [Bruce](https://github.com/BruceDevices/firmware) derivative for the **LILYGO T-Embed CC1101**, adding an Arabic interface, the NMK theme, and changes to tool memory management. The localization started on Bruce 1.17; subsequent repairs are recorded in the [changelog](CHANGELOG_AR.md).

**Project status: development build.** A successful build and local tests do not prove that every tool or peripheral works. The [validation document](docs/VALIDATION.md) records the results and limitations for each version, including device RAM and DMA checks.

## Arabic interface and theme

- **2,773 translation keys**, producing **2,765 compact entries**; keys identical to their values are omitted.
- Contextual letter shaping and lam-alef ligatures, using IBM Plex Sans Arabic in two sizes for menus and headings.
- Simplified bidirectional text handling, with improvements to UTF-8 clipping, scrolling, and message layout.
- Carousel and grid menus, with Arabic/English switching in interface settings.
- The [NMK-Neon theme](sd_files/themes/NMK-Neon), with default colors when its assets are unavailable.

The [interface previews](docs/SCREENSHOTS.md) document their source and firmware version. Previews reconstructed from the device's drawing log **are not photographs or copies of the LCD pixel buffer**. The reconstruction uses the embedded Arabic engine and fonts; Latin text and some shapes remain approximations.

File names, network names, and protocol data retain their original contents. Technical names and text in external scripts may remain in English. Some complex file names mixing Arabic, numbers, and spaces still need further visual review.

## Tools and memory

Resource-management changes cover multiple tool categories: stopping tasks, closing owned files and connections, and releasing buffers on exit, cancellation, or failure. Resources are retained while a background task still uses them, preventing a use-after-free. Shared system services remain allocated.

Logic Analyzer intentionally retains its latest capture for viewing and export. FM continues until Stop is selected. Used memory is not expected to fall to zero after each tool closes.

An SD card does not replace RAM, and PSRAM cannot replace the contiguous internal memory required by some hardware drivers. The cold-start BLE guard remains at **48 KiB for the largest contiguous DMA block**. Measurements at tool entry and repeated start/stop cycles determine whether a repair passes; see the [recorded results](docs/VALIDATION.md).

## Hardware, building, and flashing

The current target is **LILYGO T-Embed CC1101 / ESP32-S3**, with **16MB flash** and **8MB PSRAM**, using the `lilygo-t-embed-cc1101` environment. Other board definitions remain in the source but are not accepted targets for these changes.

Build requirements are Python **3.12**, PlatformIO Core **6.1.19**, Git, and a native GCC compiler. The [build guide](docs/BUILDING.md) covers Windows, Linux, and macOS setup. Library versions and Git revisions are pinned in the [dependency record](docs/DEPENDENCIES.json).

After preparing the environment and setting `BRUCE_OFFLINE_WEB_ASSETS=1`:

```sh
python nmk-arabic/tools/gen_translations.py
python -m platformio run -e lilygo-t-embed-cc1101
```

**The application image `.pio/build/lilygo-t-embed-cc1101/firmware.bin` must be written at `0x10000`, on a device with a compatible bootloader and partition table.** Do not write it at `0x0` or use erase-all for an application update. The merged image has a different purpose, explained in the [flashing guide](docs/BUILDING.md); a `.bin` extension alone does not identify its flash address.

Keep a local backup and verify the image checksum and partition layout before updating. Do not publish device backups or private configuration files. An application update does not install the theme assets; follow the [NMK-Neon instructions](sd_files/themes/NMK-Neon).

## Validation and contributions

The [validation document](docs/VALIDATION.md) separates local source tests, successful builds, and checks on the physical device. Assertion counts are not counts of tools executed, and previews reconstruct only the recorded UI states. This project does not claim 100% physical coverage of all tools and peripherals.

To contribute translations, edit the [dictionary](nmk-arabic/translations_ar.json) and follow the [localization tool guide](nmk-arabic/tools/README.md). For bug reports, include the firmware version, tool, and reproduction steps, and remove private data from images and logs.

The old [untranslated-text list](nmk-arabic/UNTRANSLATED.md) is a historical v5 record, not an inventory of current gaps. The legacy 1.17 patch and its application tool also do not represent all current repairs.

## License and attribution

- Derived from Bruce under [AGPL-3.0-or-later](LICENSE), with the [upstream README](README_BRUCE.md) and [third-party attribution](THIRD_PARTY.md) preserved.
- IBM Plex Sans Arabic is by IBM and licensed under the [SIL Open Font License 1.1](nmk-arabic/fonts/OFL.txt).
- Arabic localization and the NMK theme are by [NMK AI](https://nmk.sa). This project is not affiliated with the official Bruce team.

Use the tools on your own devices or within an authorized scope. When distributing a modified build, provide its corresponding source, build instructions, and component license notices.
