# Singularity Recompiled (Android ARM64)

[English](README.md) | Русский

Нативный ARM64-порт игры **Singularity (2010)** для Android, созданный методом статической рекомпиляции оригинального исполняемого файла Windows x86.

> **Правовое уведомление:** Данный репозиторий и APK-файл **не содержат** ресурсов, файлов или данных самой игры *Singularity*. Для запуска требуется ваша собственная лицензионная копия игры для ПК.

---

## О проекте

В отличие от эмуляторов x86 и слоёв совместимости вроде Wine или Box64, **Singularity Recompiled** статически преобразует оригинальный 32-битный машинный код x86 в код на языке C и компилирует его напрямую в нативный код `arm64-v8a` (`libmepc.so`).

### Как это работает

1. **Статическая рекомпиляция (`x86 -> C -> ARM64`)**
   Исполняемый файл Windows x86 дизассемблируется и переводится в C с помощью **[sp00nznet/pcrecomp](https://github.com/sp00nznet/pcrecomp)**, после чего собирается компилятором Android NDK / Clang в нативную библиотеку ARM64.
2. **Рантайм Win32 и подсистем игры**
   Лёгкий нативный рантайм реализует необходимые для Unreal Engine 3 и PhysX 2.8.3 вызовы Win32, DirectInput, XAudio2, потоков и управления памятью.
3. **Графика (`Direct3D 9 -> Vulkan`)**
   Вызовы Direct3D 9 транслируются в Vulkan через **DXVK Native**. В APK встроены драйверы **Mesa PanVK** (ARM Mali + шим совместимости для Bifrost v7), **Turnip** (Qualcomm Adreno) и **ALT Adreno** (Qualcomm Adreno 840 Vulkan 1.4), а также поддерживается импорт пользовательских драйверов AdrenoTools в формате `.zip`.
4. **Нативный Android-лаунчер и управление**
   Вертикальный лаунчер с автоматическим определением языка системы (русский / английский), пресетами и тонкой настройкой графики UE3, проверкой обновлений с GitHub, поддержкой геймпадов и полностью настраиваемым сенсорным управлением.

---

## Требуемая версия игры

- **Протестировано на:** ПК-версии **Singularity (2010) от GOG** (структура папок `Binaries` и `RvGame`).
- Другие ПК-издания (например, Steam) могут работать при совпадении структуры файлов, но на них порт не проверялся.
- **Файлы игры не входят** в состав репозитория и APK.

---

## Установка и запуск

1. Скачайте актуальный файл `Singularity_v*.apk` со страницы [Releases](https://github.com/cosmo-jar/Singularity-recompiled/releases) и установите его на Android-устройство с архитектурой ARM64.
2. Скопируйте установленную папку **Singularity (GOG)** с ПК на телефон по пути:
   ```text
   /sdcard/Games/Singularity/
   ```
   Внутри должны находиться подпапки `Binaries/` и `RvGame/`. При желании игру можно разместить в любой другой папке и указать её в лаунчере кнопкой **Папка игры…**.
3. Запустите **Singularity**, выдайте разрешение на **доступ ко всем файлам** и убедитесь, что лаунчер нашёл папку игры.
4. *(Рекомендуемые параметры в разделе «Настройки»)*:
   - **Лимит FPS:** `60` (оптимальный баланс плавности и нагрева)
   - **Пресет графики UE3:** `Макс. FPS`
   - **Апскейлер:** по умолчанию `Выкл` (при желании можно включить `FSR` или `SGSR`)
5. Нажмите **ИГРАТЬ**. Лаунчер работает в вертикальной ориентации, а сама игра автоматически разворачивается в полноэкранный горизонтальный режим.

---

## Сенсорное управление и редактор раскладки

- **Левая половина экрана:** плавающий стик движения с автобегом при дожатии вверх (повторное дожатие вверх автоматически возобновляет бег).
- **Правая половина экрана:** свободный обзор камеры 1:1, боевые кнопки (`ОГОНЬ`, `ПРИЦЕЛ`, `БЕГ`, `ПРЫЖОК`, `ПРИСЕД`, `ИСП/R`, `ОРУЖИЕ`) и блок способностей МВП (`ВОЗРАСТ [Q]`, `ИМПУЛЬС [M3]`, `ГРАВИТ. [E]`).
- **Настройка кнопок:** **удерживайте кнопку `МЕНЮ (Esc)`** во время игры (~0.5 сек), чтобы открыть полупрозрачное меню управления:
  - **Настроить раскладку:** перетаскивание любых кнопок и стика движения, изменение размера (`-` / `+`) и сохранение между запусками.
  - **Стиль кнопок:** переключение между нейтральной палитрой **Singularity** (по умолчанию) и **Цветной (классической)**.
- **Геймпады:** физические контроллеры Xbox, PlayStation и Nintendo поддерживаются автоматически.

---

## Совместимость и драйверы Vulkan

### Статус тестирования

- **ARM Mali (MediaTek):** протестировано на **MediaTek Dimensity 8350 / 8350 Ultra (Mali-G615 MC6)** (стабильные 60 FPS на пресете `Макс. FPS`) и **MediaTek Helio G100** (~30 FPS). Базовая сборка `libmepc.so` под ARMv8.0-A и встроенный PanVK Bifrost-шим поддерживают как процессоры ARMv8.2-A / старые ARM64, так и GPU линейки Bifrost (`Mali-G76` и др.).
- **Qualcomm Snapdragon (Adreno):** протестировано на **Snapdragon 8 Gen 2**, **Snapdragon 7 Gen 3** (через встроенный **ALT Adreno** / [K11MCH1/AdrenoToolsDrivers](https://github.com/K11MCH1/AdrenoToolsDrivers/releases)) и **Snapdragon 8 Elite**. В APK встроены **Turnip** и **ALT Adreno (Qualcomm 840 Vulkan 1.4)**, а также поддерживается импорт кастомных `.zip` AdrenoTools в меню **Настройки -> Драйвер графики (Vulkan) -> Импорт .zip…**. Отзывы и логи от владельцев устройств на Snapdragon приветствуются в [Issues](https://github.com/cosmo-jar/Singularity-recompiled/issues).

### Рекомендуемые драйверы Vulkan для Mali

Если игра не запускается или отображается с артефактами на встроенных драйверах **PanVK** / **PanVK-JM** / **Системный Vulkan**, попробуйте скачать один из следующих пакетов AdrenoTools и импортировать его через **Настройки -> Драйвер графики (Vulkan) -> Импорт .zip…**:

| Архив драйвера | Страница релизов на GitHub |
| :--- | :--- |
| `Mesa-PanVK-Android-v26.3.1-795ca7ff-adrenotools.zip` | [zenithblue-oss/panvk-kbase-android](https://github.com/zenithblue-oss/panvk-kbase-android/releases) |
| `mali-panvk-27.0.0-devel-r10.zip` | [JimVulkan/mali-panvk](https://github.com/JimVulkan/mali-panvk/releases) |
| `panvk_faux123_v1.1.9.adpkg.zip` | [faux123/panvk-faux123-driver-rg556](https://github.com/faux123/panvk-faux123-driver-rg556/releases) |

### Альтернативные драйверы Vulkan для Qualcomm Snapdragon (Adreno)

Если игра не запускается на встроенных **Turnip**, **ALT Adreno** или **Системный**, попробуйте скачать один из пакетов AdrenoTools и импортировать через **Настройки -> Драйвер графики (Vulkan) -> Импорт .zip…**:

- **[Папка с драйверами на Google Drive](https://drive.google.com/drive/folders/1qoyO58K1jvHeMu-GFUZJQSpywPmN6G1_?usp=sharing)**:
  - `Turnip_Gen8_V37.zip` *(Vulkan 1.4.359)*, `Turnip-A81X-V1U-PR2.zip` *(A810/A812, Vulkan 1.4.363)*, `AXXX-Y3.2.zip` *(A8XX, Vulkan 1.4.335)* — для процессоров **Snapdragon 8 Elite (Adreno 8xx)**.
  - `Turnip_v27.0.0-R3.zip` *(Mesa 27.0.0, Vulkan 1.4.368)* — свежий универсальный Turnip для **Adreno 6xx / 7xx / 8xx**.
- Другие релизы: [K11MCH1/AdrenoToolsDrivers](https://github.com/K11MCH1/AdrenoToolsDrivers/releases)

Если вы скачали драйвер K11MCH1 через [Driver Driver](https://github.com/chosen-man/driver-driver/blob/main/docs/start/ru.md), откройте **Загрузки → Driver Driver → K11MCH1** или подпапку **K11MCH1** в выбранной вами папке. Выберите ZIP-файл, не распаковывая его. После успешного импорта автоматически включится режим **Свой .zip**.

---

## Инструменты и благодарности

- **[sp00nznet/pcrecomp](https://github.com/sp00nznet/pcrecomp)** — основной инструмент статической рекомпиляции классических ПК-приложений (`x86 -> C -> native ARM64`).
- **DXVK Native**, **Mesa PanVK**, **Freedreno Turnip** и **AdrenoTools** — трансляция Direct3D 9 в Vulkan и загрузка пользовательских Vulkan-драйверов на Android.
- **[AdnanFoisal (Adnan)](https://github.com/AdnanFoisal)** ([PR #2](https://github.com/cosmo-jar/Singularity-recompiled/pull/2)) — идея и реализация шима `descriptorIndexing` для PanVK Bifrost v7, настройка лимитов памяти для Mali с малым объёмом ОЗУ и диагностика вылетов ARMv8.4 `LRCPC2` `SIGILL`.
- Порт и Android-лаунчер: **[cosmo-jar](https://github.com/cosmo-jar)**.
