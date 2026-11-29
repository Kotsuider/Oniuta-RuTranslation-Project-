# Сборка сценария

Нужны Python 3.12, оригинальный японский `SEEN.TXT`, оригинальный `GAMEEXE.INI` и таблица перевода `oniuta.xlsx`. Входные файлы не входят в репозиторий.

Используется [Rldev-python](https://github.com/Cosetto/Rldev-python), проверенный коммит `119f3da947a6e223b61e22eb1c1e98b0bcd9b343`.
Из корня проекта:

```bat
git clone https://github.com/Cosetto/Rldev-python Rldev-p
git -C Rldev-p checkout 119f3da947a6e223b61e22eb1c1e98b0bcd9b343
py -3.12 -m pip install -r ToRldev/requirements.txt
py -3.12 ToRldev/decompile_original.py "W:\Original\SEEN.TXT"
```

Обёртка создаёт `Rldev-p/Seen3` и отключает дополнительный XOR для компилятора версии 10002. Используйте оригинальный архив, а не уже переведённый.
Положите оригинальный INI и перевод в `Rldev-p/GAMEEXE.INI` и `Rldev-p/oniuta.xlsx`. Запустите:

```bat
ToRldev\build_translation.bat
```

Результат: `Rldev-p/SEEN.TXT` и `Rldev-p/legacy_titles.h`. Обычная сборка не устанавливает архив в игру. Проверенный набор входных файлов собирает 89 сцен; архив побайтно совпадает с текущим корневым `SEEN.TXT`.

Можно скопировать содержимое `ToRldev` в папку чистого RLdev и запускать BAT оттуда. Старые `fixes` и `native_cyrillic` не требуются.

## Параметры

```bat
py -3.12 ToRldev/build_translation.py --rldev Rldev-p --source Seen3 --xlsx oniuta.xlsx --ini GAMEEXE.INI --output SEEN.TXT
```

Пути `--source`, `--resources`, `--xlsx`, `--ini`, `--output`, `--keep-sources` относительны папке RLdev; абсолютные пути тоже поддерживаются.
`--resources` задаёт папку оригинальных UTF; по умолчанию это `--source`.
`--keep-sources SeenNative` сохраняет промежуточные файлы.
`--install "W:\Games\Oniuta"` дополнительно копирует архив в игру.

Для обновления патча перенесите новый архив в его корень. Если менялись названия сцен, скопируйте новый `legacy_titles.h` в `version_src` и пересоберите DLL для совместимости заголовков окна и старых сохранений.

## Необходимые исправления

Сборщик импортирует XLSX и `names.json`, компилирует UTF-8 исходники в CP1251, переносит текст целыми словами и восстанавливает нормальные подписи сохранений по `legacy_titles.json`.
Он устанавливает три исправленных файла из `compiler` и комментирует дублирующий прототип `TONECURVE_ALLOBJECT_OFF2` в `lib/reallive.kfn`.
Четыре файла `scenario_overrides` сохраняют действующую начальную проверку и исправленные области кнопок меню.

Старый интерфейс `utfdump.py` содержит RU_F для совместимости. Основная сборка через `build_translation.py` отключает это преобразование. RU_F остаётся только ключом распознавания старых подписей.
