#!/usr/bin/env bash

# Получаем корневую дирректорию
readonly ROOT=$(cd "$(dirname "$0")" && pwd)

# Если необходимо обновить или удалить зависимости
if [ -n "$1" ]; then
	# Если необходимо установить или удалить зависимости
	if [ "$1" = "--install" ] || [ "$1" = "--clean" ]; then

		# Удаляем директорию с исходниками libev
		rm -rf $ROOT/../submodules/libev
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Скачиваем архив с исходниками libev
			curl https://dist.schmorp.de/libev/libev-4.33.tar.gz -o $ROOT/../submodules/libev-4.33.tar.gz
			# Переводим в директорию с сабмодулями
			cd $ROOT/../submodules
			# Распаковываем архив с исходниками libev
			tar -xzf libev-4.33.tar.gz
			# Переименовываем директорию с исходниками libev
			mv $ROOT/../submodules/libev-4.33 $ROOT/../submodules/libev
			# Удаляем архив с исходниками libev
			rm $ROOT/../submodules/libev-4.33.tar.gz
		fi

		# Переводим в корневую директорию
		cd $ROOT

		# Удаляем сабмодуль libuv
		$ROOT/submodule.sh remove libuv
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libuv
			$ROOT/submodule.sh add libuv https://github.com/libuv/libuv.git
		fi

		# Удаляем сабмодуль libevent
		$ROOT/submodule.sh remove libevent
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libevent
			$ROOT/submodule.sh add libevent https://github.com/libevent/libevent.git
		fi

		# Удаляем сабмодуль ngtcp2
		$ROOT/submodule.sh remove ngtcp2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля ngtcp2
			$ROOT/submodule.sh add ngtcp2 https://github.com/ngtcp2/ngtcp2.git
		fi

		# Удаляем сабмодуль nghttp3
		$ROOT/submodule.sh remove nghttp3
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля nghttp3
			$ROOT/submodule.sh add nghttp3 https://github.com/ngtcp2/nghttp3.git
		fi

		# Удаляем сабмодуль nghttp2
		$ROOT/submodule.sh remove nghttp2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля nghttp2
			$ROOT/submodule.sh add nghttp2 https://github.com/nghttp2/nghttp2.git
		fi

		# Удаляем сабмодуль cityhash
		$ROOT/submodule.sh remove cityhash
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля cityhash
			$ROOT/submodule.sh add cityhash https://github.com/google/cityhash.git
		fi

		# Удаляем сабмодуль pcre2
		$ROOT/submodule.sh remove pcre2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля PCRE2
			$ROOT/submodule.sh add pcre2 https://github.com/PCRE2Project/pcre2.git
		fi

		# Удаляем сабмодуль rapidxml
		$ROOT/submodule.sh remove rapidxml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля rapidxml
			$ROOT/submodule.sh add rapidxml https://github.com/dwd/rapidxml.git
		fi

		# Удаляем сабмодуль pugixml
		$ROOT/submodule.sh remove pugixml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля pugixml
			$ROOT/submodule.sh add pugixml https://github.com/zeux/pugixml.git
		fi

		# Удаляем сабмодуль xerces
		$ROOT/submodule.sh remove xerces
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля xerces
			$ROOT/submodule.sh add xerces https://github.com/AaronNGray/xerces.git
		fi

		# Удаляем сабмодуль libexpat
		$ROOT/submodule.sh remove libexpat
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libexpat
			$ROOT/submodule.sh add libexpat https://github.com/libexpat/libexpat.git
		fi

		# Удаляем сабмодуль libxml2
		$ROOT/submodule.sh remove libxml2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libxml2
			$ROOT/submodule.sh add libxml2 https://gitlab.gnome.org/GNOME/libxml2.git
		fi

		# Удаляем сабмодуль tinyxml2
		$ROOT/submodule.sh remove tinyxml2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля tinyxml2
			$ROOT/submodule.sh add tinyxml2 https://github.com/leethomason/tinyxml2.git
		fi

		# Удаляем сабмодуль inih
		$ROOT/submodule.sh remove inih
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля inih
			$ROOT/submodule.sh add inih https://github.com/benhoyt/inih.git
		fi

		# Удаляем сабмодуль iniparser
		$ROOT/submodule.sh remove iniparser
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля iniparser
			$ROOT/submodule.sh add iniparser https://github.com/ndevilla/iniparser.git
		fi

		# Удаляем сабмодуль simpleini
		$ROOT/submodule.sh remove simpleini
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля simpleini
			$ROOT/submodule.sh add simpleini https://github.com/brofield/simpleini.git
		fi

		# Удаляем сабмодуль mINI
		$ROOT/submodule.sh remove mINI
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля mINI
			$ROOT/submodule.sh add mINI https://github.com/metayeti/mINI.git
		fi

		# Удаляем сабмодуль tomlc99
		$ROOT/submodule.sh remove tomlc99
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля tomlc99
			$ROOT/submodule.sh add tomlc99 https://github.com/cktan/tomlc99.git
		fi

		# Удаляем сабмодуль toml11
		$ROOT/submodule.sh remove toml11
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля toml11
			$ROOT/submodule.sh add toml11 https://github.com/ToruNiina/toml11.git
		fi

		# Удаляем сабмодуль cpptoml
		$ROOT/submodule.sh remove cpptoml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля cpptoml
			$ROOT/submodule.sh add cpptoml https://github.com/skystrife/cpptoml.git
		fi

		# Удаляем сабмодуль tomlplusplus
		$ROOT/submodule.sh remove tomlplusplus
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля tomlplusplus
			$ROOT/submodule.sh add tomlplusplus https://github.com/marzer/tomlplusplus.git
		fi

		# Удаляем сабмодуль boost
		$ROOT/submodule.sh remove boost
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля boost
			$ROOT/submodule.sh add boost https://github.com/boostorg/boost.git
		fi

		# Удаляем сабмодуль seastar
		$ROOT/submodule.sh remove seastar
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля seastar
			$ROOT/submodule.sh add seastar https://github.com/scylladb/seastar.git
		fi

		# Удаляем сабмодуль csv2
		$ROOT/submodule.sh remove csv2
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля csv2
			$ROOT/submodule.sh add csv2 https://github.com/p-ranav/csv2.git
		fi

		# Удаляем сабмодуль libcsv
		$ROOT/submodule.sh remove libcsv
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libcsv
			$ROOT/submodule.sh add libcsv https://github.com/rgamble/libcsv.git
		fi

		# Удаляем сабмодуль rapidcsv
		$ROOT/submodule.sh remove rapidcsv
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля rapidcsv
			$ROOT/submodule.sh add rapidcsv https://github.com/d99kris/rapidcsv.git
		fi

		# Удаляем сабмодуль csv-parser
		$ROOT/submodule.sh remove csv-parser
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля csv-parser
			$ROOT/submodule.sh add csv-parser https://github.com/vincentlaucsb/csv-parser.git
		fi

		# Удаляем сабмодуль fast-cpp-csv-parser
		$ROOT/submodule.sh remove fast-cpp-csv-parser
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля fast-cpp-csv-parser
			$ROOT/submodule.sh add fast-cpp-csv-parser https://github.com/ben-strasser/fast-cpp-csv-parser.git
		fi

		# Удаляем сабмодуль nlohmann
		$ROOT/submodule.sh remove nlohmann
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля nlohmann
			$ROOT/submodule.sh add nlohmann https://github.com/nlohmann/json.git
		fi

		# Удаляем сабмодуль yyjson
		$ROOT/submodule.sh remove yyjson
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля yyjson
			$ROOT/submodule.sh add yyjson https://github.com/ibireme/yyjson.git
		fi

		# Удаляем сабмодуль simdjson
		$ROOT/submodule.sh remove simdjson
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля simdjson
			$ROOT/submodule.sh add simdjson https://github.com/simdjson/simdjson.git
		fi

		# Удаляем сабмодуль rapidjson
		$ROOT/submodule.sh remove rapidjson
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля rapidjson
			$ROOT/submodule.sh add rapidjson https://github.com/Tencent/rapidjson.git
		fi

		# Удаляем сабмодуль libyaml
		$ROOT/submodule.sh remove libyaml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libyaml
			$ROOT/submodule.sh add libyaml https://github.com/yaml/libyaml.git
		fi

		# Удаляем сабмодуль libfyaml
		$ROOT/submodule.sh remove libfyaml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libfyaml
			$ROOT/submodule.sh add libfyaml https://github.com/pantoniou/libfyaml.git
		fi

		# Удаляем сабмодуль rapidyaml
		$ROOT/submodule.sh remove rapidyaml
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля rapidyaml
			$ROOT/submodule.sh add rapidyaml https://github.com/biojppm/rapidyaml.git
		fi

		# Удаляем сабмодуль yaml-cpp
		$ROOT/submodule.sh remove yaml-cpp
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля yaml-cpp
			$ROOT/submodule.sh add yaml-cpp https://github.com/jbeder/yaml-cpp.git
		fi

		# Удаляем сабмодуль fkYAML
		$ROOT/submodule.sh remove fkYAML
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля fkYAML
			$ROOT/submodule.sh add fkYAML https://github.com/fktn-k/fkYAML.git
		fi

		# Удаляем сабмодуль libcbor
		$ROOT/submodule.sh remove libcbor
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля libcbor
			$ROOT/submodule.sh add libcbor https://github.com/PJK/libcbor.git
		fi

		# Удаляем сабмодуль msgpack-c
		$ROOT/submodule.sh remove msgpack-c
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля msgpack-c
			$ROOT/submodule.sh add msgpack-c https://github.com/msgpack/msgpack-c.git
		fi

		# Удаляем сабмодуль pprof
		$ROOT/submodule.sh remove pprof
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля pprof
			$ROOT/submodule.sh add pprof https://github.com/google/pprof.git
		fi

		# Удаляем сабмодуль mimalloc
		$ROOT/submodule.sh remove mimalloc
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля mimalloc
			$ROOT/submodule.sh add mimalloc https://github.com/microsoft/mimalloc.git
		fi

		# Удаляем сабмодуль jemalloc
		$ROOT/submodule.sh remove jemalloc
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля jemalloc
			$ROOT/submodule.sh add jemalloc https://github.com/jemalloc/jemalloc.git
		fi

		# Удаляем сабмодуль gperftools
		$ROOT/submodule.sh remove gperftools
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля gperftools
			$ROOT/submodule.sh add gperftools https://github.com/gperftools/gperftools.git
		fi

		# Удаляем сабмодуль openssl
		$ROOT/submodule.sh remove openssl
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля OpenSSL
			$ROOT/submodule.sh add openssl https://github.com/openssl/openssl.git
		fi

		# Удаляем сабмодуль nss
		$ROOT/submodule.sh remove nss
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля NSS
			$ROOT/submodule.sh add nss https://github.com/mozilla/nss.git
		fi

		# Удаляем сабмодуль userver
		$ROOT/submodule.sh remove userver
		# Если необходимо установить сабмодуль
		if [ "$1" = "--install" ]; then
			# Выполняем пересборку сабмодуля uServer
			$ROOT/submodule.sh add userver https://github.com/userver-framework/userver.git
		fi

		# Выводим список добавленных модулей
		cat $ROOT/../.gitmodules

		# Завершаем удачно работу
		exit 0
	fi
fi

# Выводим информацию о правилах запуска скрипта
printf "Usage: config [options]\n"
printf " --clean - Cleaning all submodules and build directory\n"

exit 1
