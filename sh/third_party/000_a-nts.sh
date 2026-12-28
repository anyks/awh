#!/usr/bin/env bash

# Если команда указана
if [ -n "$1" ]; then
	# Если необходимо удалить или очистить модуль
	if [ $1 = "--clean" ]; then
		# Очищаем сабмодуль
		clean_submodule "a-nts"
		# Для операционной системы Windows
		if [[ $OS = "Windows" ]]; then
			# Удаляем все зависимости библиотеки
			rm -f "$PREFIX/lib/libdependence.lib"
		# Для всех остальных операционных систем
		else
			# Удаляем все зависимости библиотеки
			rm -f "$PREFIX/lib/libdependence.a"
		fi
		##
		 # Удаляем все зависимые заголовки библиотеки: A-NTS ставится в каталог nts,
		 # а не a-nts - по имени подмодуля каталог искать нечем. С сборочных пакетов
		 # раскладка экосистемная: заголовки в include/anyks/nts, архив в lib/anyks -
		 # убираем и её, иначе остатки прежней установки переживут --clean
		 ##
		rm -rf "$PREFIX/include/nts" "$PREFIX/include/anyks/nts" "$PREFIX/lib/anyks" "$PREFIX/lib/amd64/anyks"

		# Переходим обратно в рабочий каталог
		cd "$ROOT/.." || exit 1
	# Если необходимо выполнить переключение на указанную ветку
	elif [ $1 = "--switch" ] && [ -n "$2" ]; then
		# Переключение ветки
		src="$ROOT/../submodules/a-nts"
		printf "\n****** A-NTS ******\n"
		cd "$src" || exit 1

		# Выполняем получение данных с репозитория
		git pull origin $2 || exit 1
		git fetch origin $2 || exit 1

		# Переключаемся на указанную ветку
		git checkout $2 || exit 1

		# Переходим обратно в рабочий каталог
		cd "$ROOT/.." || exit 1
	# Если необходимо собрать проект
	elif [ $1 = "--build" ] || [ $1 = "--update" ]; then
		# Сборка A-NTS
		src="$ROOT/../submodules/a-nts"
		if [ ! -f "$src/.stamp_done" ]; then
			printf "\n****** A-NTS ******\n"
			cd "$src" || exit 1

			# Устанавливаем название флага
			FLAG="--v"
			# Устанавливаем название ветки/тега/версии по умолчанию
			NAME="1.0.0"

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
				# Выполняем удаление предыдущей закаченной версии
				git tag -d v${NAME}
				# Закачиваем все изменения
				git fetch --all
				# Закачиваем все теги
				git fetch --all --tags
				# Выполняем жесткое переключение на main
				git reset --hard origin/main
				# Переключаемся на main
				git checkout main
				# Выполняем обновление данных
				git pull origin main
				# Удаляем старую ветку
				git branch -D v${NAME}-branch
				# Выполняем переключение на указанную версию
				git checkout -b v${NAME}-branch v${NAME}

				# Если установлена команда обновления сборки
				if [[ $1 = "--update" ]]; then
					# Выполняем обновление репозитория
					git pull origin main
				fi
			# Если передан непонятный флаг
			else
				# Сообщаем, что флаги не поддерживаются
				echo "Flag \"$FLAG\" is not supported"
				# Выходим из скрипта
				exit 1
			fi

			# Создаём каталог сборки
			mkdir -p "build" || exit 1
			# Переходим в каталог
			cd "build" || exit 1

			# Удаляем старый файл кэша
			rm -rf "$src/build/cmake/build/CMakeCache.txt"

			##
			 # Генератор уже выбран главным скриптом: там же проверяются и CMake,
			 # и средство сборки. Переопределять его здесь нельзя: на macOS/Linux
			 # главный скрипт ставит Ninja, а жёсткий MSYS Makefiles там не существует.
			 ##
			# Если операционная система принадлежит к MS Windows
			if [[ $OS = "Windows" ]]; then
				##
				 # Выполняем конфигурацию проекта
				 # Консольная утилита a-nts ставится в bin префикса: она нужна generate.sh и тестам меток времени
				 ##
				"$CMAKE_BIN" \
				 -DCMAKE_BUILD_APP="ON" \
				 -DCMAKE_BUILD_TESTS="OFF" \
				 -DCMAKE_BUILD_SANITIZE="OFF" \
				 -DCMAKE_BUILD_BENCHMARKS="OFF" \
				 -DCMAKE_BUILD_SAMPLES="OFF" \
				 -DCMAKE_BUILD_LIBFUZZER="OFF" \
				 -DCMAKE_BUILD_TYPE="Release" \
				 -DCMAKE_SYSTEM_NAME=Windows \
				 -DCMAKE_INSTALL_PREFIX="$PREFIX" \
				 -G "$GENERATOR" \
				 .. || exit 1
			# Если это другая Unix-подобная операционная система
			else
				##
				 # Выполняем конфигурацию проекта
				 # Консольная утилита a-nts ставится в bin префикса: она нужна generate.sh и тестам меток времени
				 # Генератор задаётся явно и здесь: без -G окружение стенда может
				 # молча выбрать Ninja, а сборщик ниже обязан отвечать описанию -
				 # прежде POSIX-ветка -G не несла вовсе, и при выбранном главным
				 # скриптом Ninja конфигурация писала Makefile, сборщик же искал
				 # build.ninja и вставал намертво
				 ##
				"$CMAKE_BIN" \
				 -DCMAKE_BUILD_APP="ON" \
				 -DCMAKE_BUILD_TESTS="OFF" \
				 -DCMAKE_BUILD_SANITIZE="OFF" \
				 -DCMAKE_BUILD_BENCHMARKS="OFF" \
				 -DCMAKE_BUILD_SAMPLES="OFF" \
				 -DCMAKE_BUILD_LIBFUZZER="OFF" \
				 -DCMAKE_BUILD_TYPE="Release" \
				 -DCMAKE_INSTALL_PREFIX="$PREFIX" \
				 -G "$GENERATOR" \
				 .. || exit 1
			fi

			##
			 # Сборщик обязан отвечать описанию: конфигурация выше идёт генератором,
			 # выбранным главным скриптом (Ninja либо Makefiles), и позванное здесь
			 # средство обязано быть тем же самым BUILDER. Прежде звался MAKE всегда:
			 # при генераторе Ninja описания Makefile нет вовсе, и сборка упиралась в
			 # «Не заданы цели и не найден make-файл» уже после успешной конфигурации
			 ##
			# Выполняем сборку на всех логических ядрах
			$BUILDER -j"$numproc" || exit 1
			# Выполняем установку проекта
			$BUILDER install || exit 1

			##
			 # A-NTS ставит архив в экосистемный подкаталог lib/anyks, а на Solaris и
			 # illumos - в 64-битный lib/amd64/anyks (сборка смотрит их оба; измерено
			 # ногами веера), тогда как слияние зависимостей видит только корень
			 # каталога библиотек: архив поднимается в lib. Заголовки остаются по
			 # экосистемному адресу - их корень сообщает cmake/FindDependence
			 ##
			for arch in "$PREFIX"/lib/anyks/libnts.* "$PREFIX"/lib/anyks/nts.* \
			            "$PREFIX"/lib/amd64/anyks/libnts.* "$PREFIX"/lib/amd64/anyks/nts.*; do
				# Если архив на месте - переносим его в корень библиотек
				if [ -f "$arch" ]; then
					mv -f "$arch" "$PREFIX/lib/" || exit 1
				fi
			done

			# Выполняем компенсацию каталогов
			restorelibs $PREFIX

			# Помечаем флагом, что сборка и установка произведена
			touch "$src/.stamp_done"

			# Переходим обратно в рабочий каталог
			cd "$ROOT/.." || exit 1
		fi
	fi
fi
