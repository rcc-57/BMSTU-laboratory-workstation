# Библиотеки и зависимости

Основные модули программы написаны на C11. Графическая библиотека собирается на C++14 и предоставляет интерфейс C. Для запуска готовой программы нужны Windows x64, драйвер OpenGL 3.2 и драйверы подключённых приборов.

## Стандартные библиотеки языка C

| Заголовки | Где и для чего применяются |
| --- | --- |
| `stdbool.h`, `stddef.h`, `stdint.h` | Заголовки протокола и драйверов определяют bool, size_t, uint8_t, int32_t и другие типы фиксированной ширины. Так программа различает байты кадра, размер буфера и код возврата VISA. |
| `stdio.h`, `stdarg.h` | Формирование строк и диагностики через snprintf, vsnprintf, va_list. В lab_experiment.c через fprintf и fclose записывается CSV. |
| `stdlib.h` | Выделение и освобождение памяти транспорта и VISA через calloc, malloc, free. Разбор номеров портов и чисел через atoi, strtod и strtol. |
| `string.h`, `ctype.h` | Очистка и копирование структур и кадров, сравнение строк и ID, поиск разделителей, снятие пробелов в ответах SCPI. |
| `math.h` | isfinite и fabs при проверках показаний. fmin, fmax, sqrt, floor и lround при ограничении и переводе уставок в мВ и мА, расчёте ПИД и масштаба графиков. |
| `wchar.h` | Широкие строки при обработке имён портов и Windows-путей. Конвертацию UTF-8 выполняет Win32. |

В Release скрипт выбирает статическую среду выполнения MSVC /MT. Функции `_wfopen_s`, `_strnicmp`, `_stricmp` и функции с суффиксом `_s` в программе зависят от реализации Microsoft. К стандартным средствам C11 относятся математические функции, числовые типы и работа с обычными строками.

## Компоненты Windows

| Библиотека | Что использует приложение |
| --- | --- |
| `windows.h`, Kernel32 | CreateFile, ReadFile, WriteFile, CancelIoEx, GetOverlappedResult, GetLastError и CloseHandle. АКИП использует асинхронный COM с OVERLAPPED. GPD обращается к порту последовательными запросами. Через MultiByteToWideChar программа готовит имена файлов. |
| `setupapi.h`, SetupAPI.lib | Функции SetupDiGetClassDevsW, SetupDiEnumDeviceInfo и SetupDiGetDeviceRegistryPropertyW получают описание устройств для списка портов. |
| `Advapi32.lib` | RegQueryValueExW читает PortName, RegCloseKey закрывает ключ. Перечисление устройств не посылает команды в COM. |
| `User32.lib` и библиотеки окна GLFW | Окно Win32 и ввод с клавиатуры и мыши. MessageBoxW предупреждает о сбое останова опыта при закрытии. Gdi32 и другие системные зависимости добавляются при линковке Windows-программы. |
| `GL/gl.h`, OpenGL32.lib | В main.c создаётся контекст OpenGL 3.2 Core. glViewport и glClear готовят кадр. Модуль ImGui OpenGL3 рисует его. Поддержку требуемого контекста обеспечивает видеодрайвер. |

## Графический интерфейс и обмен

| Компонент | Подключение, роль и пример |
| --- | --- |
| GLFW 3.4 | В этой сборке GLFW входит в EXE через статическую библиотеку. Создаёт окно и контекст, собирает события и задаёт шкалу времени через glfwCreateWindow, glfwPollEvents, glfwGetTime и glfwSwapBuffers. CMake также умеет искать установленную GLFW от 3.3. |
| Dear ImGui | Версия 1.92.9b соответствует заголовку `imgui/imgui.h` из пакета. Выполняет компоновку вкладок, ввод, обработку нажатий и формирование списков рисования. Файлы imgui_impl_glfw.cpp и imgui_impl_opengl3.cpp связывают ввод и видеодрайвер. |
| cimgui | Обёртка C для версии Dear ImGui из этого комплекта. Вызовы igBeginTabItem, igButton, igInputDouble, igSliderFloat и ImDrawList_AddLine находятся в instrument_ui.c и lab_ui.c. Графики рисуются через ImDrawList. Каталог cimplot из репозитория в цель приложения не включён. |
| NI-VISA x64 · только ITECH | В itech_device.c модуль open_visa загружает visa64.dll из системного каталога через LoadLibraryExW и получает адреса viOpenDefaultRM, viFindRsrc, viFindNext, viOpen, viSetAttribute, viWrite, viRead, viClose. Для подключения IT6322A нужен установленный провайдер VISA с USBTMC. При отсутствии DLL другие режимы доступны. |
| COM-драйверы | Windows предоставляет COM-порт кабеля CP210x для АКИП-2205. Для GPD требуется отдельный порт соответствующего прибора. Программа использует Win32 API. Библиотеки производителя мультиметра и Python для измерений не требуются. |

## Модули приложения

| Цель или модуль | Назначение |
| --- | --- |
| `akip_protocol.lib` | Собственная статическая библиотека C. Формирует команды, собирает кадры и декодирует показания АКИП. |
| `measurement_gui_dependencies.lib` | Собирает локальные cimgui, Dear ImGui и два модуля отображения и ввода. Цель связывается с GLFW и OpenGL. |
| `akip_device.c`, `itech_device.c`, `gpd_device.c` | Сеансы устройств, чтение состояния, проверка ответов и обработка ошибок. |
| `lab_model.c`, `thermal_control.c`, `lab_experiment.c` | Ограничения, модель, ПИД на стенде и регистрация данных. |
| `main.c`, `instrument_ui.c`, `lab_ui.c` | Точка входа, цикл обмена, обработка нажатий, построение окна и графиков. |

## Что требуется для сборки

1. Для Windows x64 скрипт build-windows.ps1 использует CMake от 3.21, генератор Visual Studio 17 2022, компиляторы MSVC C и C++, Windows SDK и CTest. Сборка включает четыре теста при MSVC и BUILD_TESTING=ON.
2. GLFW берётся из deps/glfw в приложенном архиве исходников. При её отсутствии CMake использует FetchContent с зафиксированной версией 3.4 и контрольной суммой. Заголовки cimgui, каталог imgui и файлы лицензий находятся рядом с measurement_app.
3. Для запуска переносимой программы достаточно EXE и системных компонентов для выбранных приборов. Лицензии библиотек приведены в `LICENSES.txt`. Установка драйверов описана в руководстве для стенда.
4. Для формирования руководства из Markdown установите зависимости из `measurement_app/docs/requirements.txt`. Сценарий `publish.py` использует markdown-it-py и Beautiful Soup для HTML, python-docx для Word, Playwright и Microsoft Edge для PDF.
