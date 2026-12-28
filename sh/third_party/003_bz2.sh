#!/usr/bin/env bash

# Если команда указана
if [ -n "$1" ]; then
	# Если необходимо удалить или очистить модуль
	if [ $1 = "--clean" ]; then
		# Очищаем сабмодуль
		clean_submodule "bz2"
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
		rm -rf "$PREFIX/include/bz2"

		# Переходим обратно в рабочий каталог
		cd "$ROOT" || exit 1
	# Если необходимо выполнить переключение на указанную ветку
	elif [ $1 = "--switch" ] && [ -n "$2" ]; then
		# Переключение ветки
		src="$ROOT/../submodules/bz2"
		printf "\n****** ANYKS BZip2 ******\n"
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
		# Сборка BZip2
		src="$ROOT/../submodules/bz2"
		if [ ! -f "$src/.stamp_done" ]; then
			printf "\n****** ANYKS BZip2 ******\n"
			cd "$src" || exit 1

			# Устанавливаем название флага
			FLAG="--v"
			# Устанавливаем название ветки/тега/версии по умолчанию
			NAME="1.0.8"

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
				git tag -d bzip2-${NAME}
				# Закачиваем все изменения
				git fetch --all
				# Закачиваем все теги
				git fetch --all --tags
				# Удаляем старую ветку
				git branch -D v${NAME}-branch
				# Выполняем переключение на указанную версию
				git checkout -b v${NAME}-branch bzip2-${NAME}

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

			# Создаём каталог сборки
			mkdir -p "build" || exit 1
			# Переходим в каталог
			cd "build" || exit 1

			# Удаляем старый файл кэша
			rm -rf "$src/build/CMakeCache.txt"

			# Если операционная система принадлежит к MS Windows
			if [[ $OS = "Windows" ]]; then
				# Выполняем конфигурацию проекта
				"$CMAKE_BIN" \
				 -DENABLE_LIB_ONLY="ON" \
				 -DENABLE_DOCS="OFF" \
				 -DENABLE_TESTS="OFF" \
				 -DENABLE_DEBUG="OFF" \
				 -DENABLE_SHARED_LIB="OFF" \
				 -DENABLE_STATIC_LIB="ON" \
				 -DCMAKE_BUILD_TYPE=Release \
				 -DCMAKE_INSTALL_PREFIX="$PREFIX" \
				 -G "$GENERATOR" \
				 .. || exit 1
			# Если это другая Unix-подобная операционная система
			else
				# Выполняем конфигурацию проекта
				"$CMAKE_BIN" \
				 -DENABLE_LIB_ONLY="ON" \
				 -DENABLE_DOCS="OFF" \
				 -DENABLE_TESTS="OFF" \
				 -DENABLE_DEBUG="OFF" \
				 -DENABLE_SHARED_LIB="OFF" \
				 -DENABLE_STATIC_LIB="ON" \
				 -DCMAKE_BUILD_TYPE=Release \
				 -DCMAKE_INSTALL_PREFIX="$PREFIX" \
				 -G "$GENERATOR" \
				 .. || exit 1
			fi

			# Выполняем сборку на всех логических ядрах
			$BUILDER -j"$numproc" || exit 1
			# Выполняем установку проекта
			$BUILDER install || exit 1

			# Выполняем компенсацию каталогов
			restorelibs $PREFIX

			# Создаём каталог BZip2
			mkdir "$PREFIX/include/bz2"

			# Производим установку заголовочных файлов по нужному пути
			for i in $(ls "$PREFIX/include" | grep ".*\.h$");
			do
				echo "Move \"$PREFIX/include/$i\" to \"$PREFIX/include/bz2/$i\""
				mv "$PREFIX/include/$i" "$PREFIX/include/bz2/$i" || exit 1
			done

			# Помечаем флагом, что сборка и установка произведена
			touch "$src/.stamp_done"

			# Переходим обратно в рабочий каталог
			cd "$ROOT" || exit 1
		fi
	fi
fi
