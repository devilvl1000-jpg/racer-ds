# Racer DS 3D для Nintendo DS Lite

Проект собирается devkitARM + libnds (devkitPro).

## Файлы
- `source/main.c`: вся игра (физика, 3D, кабина, меню, звук, соперники, ХП, бонусы, радио).
- `source/cockpit_data.h`: картинка кабины и руль для нижнего экрана.
- `source/models_data.h`: низкополигональные модели машин и револьвера.
- `icon.bmp`: иконка игры 32x32, 16 цветов (она показывается в меню DS/флешкарты). Её увеличенный просмотр: `icon_preview.png`.
- `Makefile`: сборка `make` даёт `racer-ds.nds`.

## Сборка
1. Установите devkitPro и пакет `nds-dev` (`sudo dkp-pacman -S nds-dev` или `pacman -S nds-dev`).
2. `export DEVKITPRO=/opt/devkitpro` и `export DEVKITARM=$DEVKITPRO/devkitARM`.
3. В папке проекта: `make`. Результат: `racer-ds.nds`.
4. Запустите в эмуляторе (melonDS, DeSmuME) или скопируйте на флешкарту DS Lite.

Если у вас уже есть свой Makefile от прошлого проекта: положите три файла из `source/` в `source/` проекта, а иконку подключите строкой `GAME_ICON := $(CURDIR)/icon.bmp`.

## Быстрая сборка без установки devkitPro
- **Docker:** `docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm bash -c "dkp-pacman -S --noconfirm nds-dev && make"`. Рядом появится `racer-ds.nds`.
- **GitHub Actions:** загрузите папку проекта (вместе с `.github`) в репозиторий на GitHub. Вкладка Actions, запуск build-nds, готовый `racer-ds.nds` скачивается из Artifacts.

## Управление
- Вверх: газ. Вниз: тормоз. Влево и вправо: руль.
- L и R: передачи. Рычаг H на нижнем экране тоже работает стилусом.
- A: вид из салона. X: нитро (держать), или тап по тумблеру на нижнем экране.
- B: тормоз. START: меню.
- Тап по бардачку: достать револьвер. Тап по мини-карте: выстрел. Радио: кнопки слева внизу.

## Что не проверено
Код не запускался на DS Lite и не собирался в devkitARM: проверялся только на синтаксис с заглушкой `nds.h`. Если сборка выдаст ошибки, пришлите текст.
