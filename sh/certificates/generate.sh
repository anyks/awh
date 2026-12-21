#!/usr/bin/env bash

# Генерация тестового набора сертификатов репозитория утилитой A-NTS (a-nts):
# собственный CA (ca.pem) и подписанные им сертификаты сервера, клиента и примера.
set -euo pipefail

# Полный адрес к текущему каталогу
readonly ROOT=$(cd "$(dirname "$0")" && pwd)

# Срок действия сертификатов и рабочий каталог временных файлов
readonly DAYS=3650
readonly WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# Утилита A-NTS: из окружения, PATH или соседней сборки anyks-tls / подмодуля a-nts
find_nts() {
	if [ -n "${A_NTS:-}" ] && [ -x "${A_NTS}" ]; then
		printf '%s\n' "${A_NTS}"
		return 0
	fi
	if command -v a-nts >/dev/null 2>&1; then
		command -v a-nts
		return 0
	fi
	local candidate
	for candidate in \
		"$ROOT/../../third_party/bin/a-nts" \
		"$ROOT/../../third_party/bin/a-nts.exe" \
		"$ROOT/../../../anyks-tls/build/samples/a-nts" \
		"$ROOT/../../../anyks-tls/build/a-nts" \
		"$ROOT/../../submodules/a-nts/build/samples/a-nts" \
		"$ROOT/../../submodules/a-nts/build/a-nts" \
		"$ROOT/../../build/samples/a-nts" \
		"$ROOT/../../build/a-nts"; do
		if [ -x "$candidate" ]; then
			printf '%s\n' "$candidate"
			return 0
		fi
	done
	printf '%s\n' "Ошибка: утилита a-nts не найдена. Укажите A_NTS=/путь/к/a-nts или добавьте её в PATH" >&2
	return 1
}
readonly NTS=$(find_nts)

# Ключи создаются закрытыми от посторонних, сертификаты раскрываются отдельно
umask 077

# Генерируем корневой сертификат центра сертификации
"$NTS" genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 \
	-out "$WORK/ca-key.pem"
"$NTS" req -new -key "$WORK/ca-key.pem" -out "$WORK/ca.csr" \
	-subj "/C=RU/ST=Moscow/L=Moscow/O=anyks.com, Inc/OU=ANYKS/CN=ca.anyks.com" \
	-addext "basicConstraints=critical,CA:TRUE" \
	-addext "keyUsage=critical,digitalSignature,cRLSign,keyCertSign" \
	-addext "subjectKeyIdentifier=hash" \
	-sha256
"$NTS" x509 -req -in "$WORK/ca.csr" -signkey "$WORK/ca-key.pem" \
	-out "$WORK/ca.pem" -days "$DAYS" -sha256
# Убеждаемся, что утилита понимает расширения и не осталась прежней версией
"$NTS" x509 -in "$WORK/ca.pem" -text | grep -q "2.5.29.19" || {
	printf '%s\n' "Ошибка: a-nts не сформировал расширения (нужна свежая сборка с -addext)" >&2
	exit 1
}
cp "$WORK/ca.pem" "$ROOT/ca.pem"
chmod 644 "$ROOT/ca.pem"

# Выпуск сертификата узла с расширениями, подписанного корневым сертификатом
issue() {
	local name="$1"
	local dir="$2"
	local subject="$3"
	local purpose="$4"
	local names="$5"
	mkdir -p "$ROOT/$dir"
	"$NTS" genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:2048 \
		-out "$ROOT/$dir/key.pem"
	"$NTS" req -new -key "$ROOT/$dir/key.pem" -out "$WORK/$name.csr" \
		-subj "$subject" \
		-addext "basicConstraints=CA:FALSE" \
		-addext "keyUsage=critical,digitalSignature,keyEncipherment" \
		-addext "extendedKeyUsage=$purpose" \
		-addext "subjectAltName=$names" \
		-sha256
	"$NTS" x509 -req -in "$WORK/$name.csr" \
		-CA "$ROOT/ca.pem" -CAkey "$WORK/ca-key.pem" \
		-out "$ROOT/$dir/cert.pem" -days "$DAYS" -sha256
	"$NTS" x509 -in "$ROOT/$dir/cert.pem" -text | grep -q "2.5.29.17" || {
		printf '%s\n' "Ошибка: a-nts не сформировал subjectAltName для $name" >&2
		exit 1
	}
	chmod 644 "$ROOT/$dir/cert.pem"
	chmod 600 "$ROOT/$dir/key.pem"
}

# Сертификат сервера anyks.com
issue server server \
	"/C=RU/ST=Moscow/L=Moscow/O=anyks.com, Inc/OU=ANYKS/CN=server.anyks.com" \
	"serverAuth" \
	"DNS:anyks.com,DNS:server.anyks.com,DNS:localhost,IP:127.0.0.1"

# Сертификат клиента anyks.com
issue client client \
	"/C=RU/ST=Moscow/L=Moscow/O=anyks.com, Inc/OU=ANYKS/CN=client.anyks.com" \
	"clientAuth" \
	"DNS:client.anyks.com,DNS:localhost"

# Сертификат примера example.com
issue example example \
	"/C=RU/ST=Moscow/L=Moscow/O=example.com, Inc/OU=ANYKS/CN=server.example.com" \
	"serverAuth" \
	"DNS:example.com,DNS:server.example.com,DNS:localhost,IP:127.0.0.1"

printf "\n****************************************"
printf "\n************   Success!!!   ************"
printf "\n****************************************\n\n"
