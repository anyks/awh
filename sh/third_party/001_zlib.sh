#!/usr/bin/env bash

# Если команда указана
if [ -n "$1" ]; then
	# Если необходимо удалить или очистить модуль
	if [ $1 = "--clean" ]; then
		# Очищаем сабмодуль
		clean_submodule "zlib"
		# Для операционной системы Windows
		if [[ $OS = "Windows" ]]; then
			# Удаляем все зависимости библиотеки
			rm -f "$PREFIX/lib/libdependence.lib"
		# Для всех остальных операционных систем
		else
			# Удаляем все зависимости библиотеки
			rm -f "$PREFIX/lib/libdependence.a"
		fi
		# Удаляем все зависимые заголовки библиотеки
		rm -rf "$PREFIX/include/zlib"

		# Переходим обратно в рабочий каталог
		cd "$ROOT" || exit 1
	# Если необходимо выполнить переключение на указанную ветку
	elif [ $1 = "--switch" ] && [ -n "$2" ]; then
		# Переключение ветки
		src="$ROOT/../submodules/zlib"
		printf "\n****** ANYKS ZLib ******\n"
		cd "$src" || exit 1

		# Выполняем получение данных с репозитория
		git pull origin $2 || exit 1
		git fetch origin $2 || exit 1

		# Переключаемся на указанную ветку
		git checkout $2 || exit 1

		# Переходим обратно в рабочий каталог
		cd "$ROOT" || exit 1
	# Если необходимо собрать проект
	elif [ $1 = "--build" ] || [ $1 = "--update" ]; then
		# Сборка ZLib
		src="$ROOT/../submodules/zlib"
		if [ ! -f "$src/.stamp_done" ]; then
			printf "\n****** ANYKS ZLib ******\n"
			cd "$src" || exit 1

			# Устанавливаем название флага
			FLAG="--v"
			# Устанавливаем название ветки/тега/версии по умолчанию
			NAME="1.3.1"

			# Если ветка или тег передан
			if [ -n "$2" ]; then
				# Получаем название ветки или тега
				NAME=$(echo "${2:3}")
				# Получаем флаг ветки или тега
				FLAG=$(echo "$2" | cut -c-3)
			fi

			# Если флаг передан в виде ветки
			if [ $FLAG = "--b" ]; then
				# Скачиваем зависимости
				git fetch origin $NAME
				# Переключаемся на ветку
				git checkout $NAME
				# Выполняем обновление репозитория
				git pull origin $NAME
			# Если флаг передан в виде коммита
			elif [ $FLAG = "--c" ]; then
				# Если установлена команда обновления сборки
				if [[ $1 = "--update" ]]; then
					# Выполняем обновление репозитория
					git pull origin
				fi
				# Переходим на указанный коммит
				git reset --hard $NAME
			# Если флаг передан в виде тега
			elif [ $FLAG = "--t" ]; then
				# Выполняем удаление предыдущей закаченной версии
				git tag -d $NAME
				# Закачиваем все изменения
				git fetch --all
				# Закачиваем все теги
				git fetch --all --tags
				# Удаляем старую ветку
				git branch -D $NAME-branch
				# Выполняем переключение на указанную версию
				git checkout -b $NAME-branch $NAME

				# Если установлена команда обновления сборки
				if [[ $1 = "--update" ]]; then
					# Выполняем обновление репозитория
					git pull origin
				fi
			# Если флаг передан в виде версии
			elif [ $FLAG = "--v" ]; then
				# Переключаемся на ветку
				git checkout master
				# Выполняем удаление предыдущей закаченной версии
				git tag -d v${NAME}
				# Закачиваем все изменения
				git fetch --all
				# Закачиваем все теги
				git fetch --all --tags
				# Удаляем старую ветку
				git branch -D v${NAME}-branch
				# Выполняем переключение на указанную версию
				git checkout -b v${NAME}-branch v${NAME}

				# Если установлена команда обновления сборки
				if [[ $1 = "--update" ]]; then
					# Выполняем обновление репозитория
					git pull origin master
				fi
			# Если передан непонятный флаг
			else
				# Сообщаем, что флаги не поддерживаются
				echo "Flag \"$FLAG\" is not supported"
				# Выходим из скрипта
				exit 1
			fi

			# Если операционная система принадлежит к MS Windows
			if [[ $OS = "Windows" ]]; then
				# Создаём каталог сборки
				mkdir -p "build" || exit 1
				# Переходим в каталог
				cd "build" || exit 1

				# Удаляем старый файл кэша
				rm -rf ./CMakeCache.txt

				##
				 # Систему объявляем Windows явно: cmake из MSYS2 (`/usr/bin/cmake`)
				 # называет её MSYS и не ставит MINGW, отчего ресурс DLL собирается
				 # обычным правилом CMake без GCC_WINDRES, и windres падает на
				 # win32/zlib1.rc. С объявленной Windows ветка MINGW берёт своё
				 # правило с ресурсом (проверено на стенде Windows 28.12.2026)
				 ##
				"$CMAKE_BIN" \
				 -DCMAKE_BUILD_TYPE="Release" \
				 -DCMAKE_SYSTEM_NAME="Windows" \
				 -DCMAKE_INSTALL_PREFIX="$PREFIX" \
				 -DINSTALL_INC_DIR="$PREFIX/include/zlib" \
				 -DBUILD_SHARED_LIBS="NO" \
				 -G "$GENERATOR" \
				 .. || exit 1
			# Если это другая Unix-подобная операционная система
			else
				# Выполняем конфигурацию проекта
				./configure \
				 --prefix="$PREFIX" \
				 --libdir="$PREFIX/lib" \
				 --includedir="$PREFIX/include/zlib" \
				 --static || exit 1
			fi

			##
			 # Средство сборки у систем POSIX здесь своё
			 #
			 # Настройка идёт не через CMake, а собственным configure этой зависимости,
			 # и заводит он Makefile. Общий выбор средства сборки к нему неприменим:
			 # Ninja описания для себя тут не найдёт вовсе
			 #
			 # Имя переменной своё, не общее: сценарии подключаются в ОДНУ оболочку, и
			 # присваивание общему имени досталось бы и следующим за этим зависимостям
			 ##
			ZLIB_BUILDER="$BUILDER"

			if [[ $OS != "Windows" ]]; then
				ZLIB_BUILDER="$MAKE"
			fi

			# Выполняем сборку на всех логических ядрах
			$ZLIB_BUILDER -j"$numproc" || exit 1
			# Выполняем установку проекта
			$ZLIB_BUILDER install || exit 1

			# Выполняем компенсацию каталогов
			restorelibs $PREFIX

			# Если операционной системой является Windows
			if [ $OS = "Windows" ]; then
				# Удаляем лишние библиотеки
				rm "$PREFIX/lib/libzlib.dll"
				rm "$PREFIX/lib/libzlib.dll.a"
			fi

			# Помечаем флагом, что сборка и установка произведена
			touch "$src/.stamp_done"

			# Переходим обратно в рабочий каталог
			cd "$ROOT" || exit 1
		fi
	fi
fi
