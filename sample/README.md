# Сэмплы AWH — как запускать

Каталог `sample/` держит отдельные демонстрационные приложения по модулям
фреймворка. Эта памятка описывает **все сэмплы, у которых есть параметры
запуска**: что означает каждый довод, какие значения допустимы и как собрать
из них рабочую команду. Сэмплы без параметров просто запускаются без доводов.

## Общие правила запуска

- Сборка сэмплов включается опцией CMake `-DCMAKE_BUILD_SAMPLES=YES`
  (сэмплы DNS дополнительно строятся при `-DCMAKE_BUILD_UNIT_DNS_APP_SAMPLE=ON`,
  она включена по умолчанию).
- **Запускать сэмплы нужно из каталога сборки** (`build`): пути к тестовым
  сертификатам и файлам в них относительные — `../sh/certificates/...`,
  `../hosts`, `../dump.adb`. Из корня репозитория те же команды дадут ошибки
  сертификатов и падения TLS.
- Бинарники лежат по каталогам групп: `build/samples/unit/unit-dot`,
  `build/samples/client/client-awh`, `build/samples/net/sctp/...`,
  `build/samples/cryptography/...`. Команды ниже считают, что вы уже в `build`
  (`cd build`), поэтому начинаются с `./samples/...`.
- Сэмплы на модуле `args` принимают и `--имя=значение`, и `--имя значение`,
  и короткий синоним `-x значение`. Ручные разборщики (`net-tun-*`, `net-xdp-*`,
  `net-sctp-transfer-*`, `net-sctp-multihome`, `sys-procre`, `client-http-*`,
  `client-web-scenarios`, `cryptography-honey`) понимают только перечисленные
  в разделах формы записи.
- Тестовые сертификаты для TLS-сэмплов лежат в `sh/certificates`:
  `../sh/certificates/server/{cert,key}.pem` — сервер,
  `../sh/certificates/ca.pem` — доверенный CA, `../sh/certificates/client/...` —
  клиентский сертификат.
- SCTP-сэмплы (`*-sctp`, `transport=sctp|sctpseq|sctph3`, `net-sctp-*`)
  собираются и работают только на Linux, FreeBSD, Solaris и illumos; на macOS
  и MS Windows они отвечают «SCTP is not available on this platform» или не
  собираются.
- Справка по параметрам: `--help`/`-h` явно объявлен у `client-web-curl`,
  `cryptography-anchor`, `cryptography-tool`, `net-tun-client`,
  `net-tun-server`, `net-xdp-generic`, `net-xdp-zerocopy`. Остальные
  `args`-сэмплы печатают `usage` при ошибке разбора или недопустимом значении
  параметра.

---

## Отладочная печать обмена

В отладочной сборке (`-DCMAKE_BUILD_TYPE=Debug`, макрос `DEBUG_MODE`) модули
web, websocket, единый AWH и резолверы DoT/DoH печатают в стандартный поток
вывода входящие и исходящие сообщения блоками `^^^^^^^^^ REQUEST ^^^^^^^^^`,
`RESPONSE`, `REQUEST BODY`, `RESPONSE BODY` (WebSocket — ещё и кадры
`SEND MESSAGE` / `RECEIVE MESSAGE`). Для DoT выводится разобранное
DNS-сообщение в формате dig; для DoH — HTTP/2-заголовки POST-запроса и ответа
плюс DNS-тело. В выпускной сборке (`Release`) эта печать не компилируется.

---

## unit

### unit-dot — DNS over TLS (RFC 7858)

Демонстрирует DoT-резолвер `unit::dns_t`: запрос записи к серверу имён по
TLS с проверкой сертификата и опциональной маскировкой рукопожатия.

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--server`, `-s` | `77.88.8.8` | IPv4/IPv6-адрес DoT-сервера |
| `--port`, `-p` | `853` | Порт DoT-сервера |
| `--server-name`, `-n` | `common.dot.dns.yandex.net` | SNI и имя проверки сертификата |
| `--ca`, `-c` | системное хранилище | Файл доверенных CA (PEM) |
| `--domain`, `-d` | `ya.ru` | Запрашиваемое доменное имя |
| `--record`, `-r` | `A` | Тип записи: `A`, `AAAA`, `CNAME`, `MX`, `TXT`, `NS`, `SOA`, `PTR`, `ANY` |
| `--attempts`, `-a` | `2` | Число попыток обращения к серверу |
| `--timeout`, `-t` | `8000` | Сторожевой таймаут демонстрации, мс |
| `--grease` | выкл. | Добавить GREASE-значения RFC 8701 в ClientHello |
| `--compress[=zlib,brotli,zstd]` | выкл. | Сжатие цепочки сертификатов RFC 8879; без значения — все три; список через запятую |
| `--ocsp` | выкл. | Запросить `status_request` и проверить OCSP-сшивку |
| `--ech-file FILE` | нет | Файл с сериализованным ECHConfigList (сырые байты из HTTPS-записи TYPE65) |

Примеры:

```bash
# Значения по умолчанию: 77.88.8.8:853, common.dot.dns.yandex.net, ya.ru A
./samples/unit/unit-dot

# AAAA по IPv4 и обоим IPv6-адресам Яндекса
./samples/unit/unit-dot --record AAAA
./samples/unit/unit-dot --server 2a02:6b8::feed:0ff --record AAAA
./samples/unit/unit-dot --server 2a02:6b8:0:1::feed:0ff --record AAAA

# Все типы записей
for r in A AAAA CNAME MX TXT NS SOA PTR ANY; do
    ./samples/unit/unit-dot --domain ya.ru --record "$r"
done

# Нестандартные сервер, порт, имя и CA
./samples/unit/unit-dot --server 192.0.2.10 --port 8853 \
    --server-name dns.example.net --ca /etc/ssl/certs/ca-certificates.crt \
    --domain example.com --record MX --attempts 3 --timeout 5000

# Маскировка: каждый довод отдельно и все вместе
./samples/unit/unit-dot --grease
./samples/unit/unit-dot --compress=zlib
./samples/unit/unit-dot --compress=brotli
./samples/unit/unit-dot --compress=zstd
./samples/unit/unit-dot --compress=zlib,brotli
./samples/unit/unit-dot --compress          # все поддерживаемые алгоритмы
./samples/unit/unit-dot --ocsp
./samples/unit/unit-dot --grease --compress --ocsp

# ECH по готовому ECHConfigList (провайдер, публикующий HTTPS-запись с ech)
./samples/unit/unit-dot --server 174.138.29.175 --server-name dot.tiar.app \
    --ech-file ./ech.bin --grease --compress --ocsp
```

Замечания: без `--ech-file` ECH не включается (GREASE при этом продолжает
работать). Негодный ECHConfigList даёт асинхронный отказ через `error`/`failure`.
`--compress` объявлен как необязательный по значению, поэтому безопаснее писать
`--compress=zlib` (или ставить `--compress` последним доводом).

### unit-doh — DNS over HTTPS (RFC 8484, HTTP/2)

Тот же резолвер в режиме DoH поверх HTTP/2. Отличается портом по умолчанию и
наличием `--path`.

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--server`, `-s` | `77.88.8.8` | IPv4/IPv6-адрес DoH-сервера |
| `--port`, `-p` | `443` | Порт DoH-сервера |
| `--server-name`, `-n` | `common.dot.dns.yandex.net` | SNI и `:authority` запроса |
| `--path` | `/dns-query` | Путь HTTP-ресурса (`:path`) |
| `--ca`, `-c` | системное хранилище | Файл доверенных CA (PEM) |
| `--domain`, `-d` | `ya.ru` | Запрашиваемое доменное имя |
| `--record`, `-r` | `A` | Тип записи: `A`, `AAAA`, `CNAME`, `MX`, `TXT`, `NS`, `SOA`, `PTR`, `ANY` |
| `--attempts`, `-a` | `2` | Число попыток обращения к серверу |
| `--timeout`, `-t` | `8000` | Сторожевой таймаут демонстрации, мс |
| `--grease` | выкл. | GREASE-значения RFC 8701 |
| `--compress[=zlib,brotli,zstd]` | выкл. | Сжатие цепочки сертификатов RFC 8879 |
| `--ocsp` | выкл. | Запрос и проверка OCSP-сшивки |
| `--ech-file FILE` | нет | Сериализованный ECHConfigList |

Примеры:

```bash
# По умолчанию: 77.88.8.8:443, common.dot.dns.yandex.net, /dns-query, ya.ru A
./samples/unit/unit-doh

# IPv6 и разные типы записей
./samples/unit/unit-doh --server 2a02:6b8::feed:0ff --record AAAA
./samples/unit/unit-doh --server 2a02:6b8:0:1::feed:0ff --record AAAA
for r in A AAAA CNAME MX TXT NS SOA PTR ANY; do
    ./samples/unit/unit-doh --domain ya.ru --record "$r"
done

# Свой путь, имя, порт и CA
./samples/unit/unit-doh --server 192.0.2.10 --port 8443 \
    --server-name dns.example.net --path /custom-query \
    --ca /etc/ssl/certs/ca-certificates.crt --domain example.com --record TXT

# Маскировка во всех сочетаниях
./samples/unit/unit-doh --grease
./samples/unit/unit-doh --compress=zlib
./samples/unit/unit-doh --compress=brotli
./samples/unit/unit-doh --compress=zstd
./samples/unit/unit-doh --compress=zlib,zstd
./samples/unit/unit-doh --ocsp
./samples/unit/unit-doh --grease --compress --ocsp

# ECH
./samples/unit/unit-doh --server 174.138.29.175 --server-name dot.tiar.app \
    --ech-file ./ech.bin --grease --compress --ocsp
```

Примечание: остальные сэмплы `unit-*` (`unit-dns`, `unit-ntp`, `unit-ping`,
`unit-portmap`, `unit-watchdog`, `unit-timer`, `unit-fs`, `unit-notifier`,
`unit-cluster`) параметров командной строки не имеют и запускаются без доводов
(например, `./samples/unit/unit-dns`).

---

## client

### client-awh — единый клиент AWH (HTTP и WebSocket)

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--url`, `-u URL` | обязателен* | Адрес назначения: `http://`, `https://`, `ws://`, `wss://` |
| `--sync`, `-s` | выкл. | Синхронный HTTP GET (выводит код и тело, возвращает итог) |
| `--mode`, `-m` | `auto` | Режим: `auto`, `http`, `websocket` (принимаются также `ws` и `WEBSOCKET`) |
| `--message`, `-d` | `hello` | Текст сообщения WebSocket |
| `--cacert`, `-c FILE` | автопоиск системного CA | Файл доверенных CA для TLS цели |
| `--insecure`, `-k` | выкл. | Отключить проверку сертификата и имени цели |
| `--proxy`, `-p URL` | нет | Адрес прокси: `http://`, `https://` или `socks5://` |
| `--dns-server ADDR` | серверы резолвера по умолчанию | Явный IPv4/IPv6-адрес DNS-сервера (один) |
| `--dns-protocol` | `udp` | Транспорт DNS: `udp`, `dot` или `doh` |
| `--dns-port N` | `53` / `853` / `443` | Порт DNS-сервера (по протоколу) |
| `--dns-server-name NAME` | `common.dot.dns.yandex.net` для DoT/DoH | SNI/имя проверки и `:authority` DoH |
| `--dns-path PATH` | `/dns-query` | Путь HTTP-ресурса DoH |
| `--dns-ca FILE` | системное хранилище | Файл доверенных CA для TLS DNS |
| `--dns-grease` | выкл. | GREASE RFC 8701 в рукопожатии DNS TLS |
| `--dns-compress[=zlib,brotli,zstd]` | выкл. | Сжатие цепочки сертификатов DNS TLS (без значения — все) |
| `--dns-ocsp` | выкл. | Запрос и проверка OCSP-сшивки DNS TLS |
| `--dns-ech-file FILE` | нет | Сериализованный ECHConfigList для DNS TLS |

\* Адрес можно передать и единственным позиционным доводом: `client-awh https://anyks.com`.
Если `--url` не задан, позиционный адрес берётся вместо него.

Примеры:

```bash
# HTTP: синхронно и асинхронно, параметром и позиционно
./samples/client/client-awh --url http://127.0.0.1:8080/hello --sync
./samples/client/client-awh http://127.0.0.1:8080/hello --sync
./samples/client/client-awh --url http://anyks.com/
./samples/client/client-awh --url http://anyks.com/ --mode http
./samples/client/client-awh --url http://anyks.com/ --mode auto

# HTTPS: системное хранилище, свой CA, отключение проверки
./samples/client/client-awh https://anyks.com --sync
./samples/client/client-awh https://anyks.com --sync --cacert /path/to/ca.pem
./samples/client/client-awh https://127.0.0.1:18443 --sync --insecure

# WebSocket: auto по схеме ws/wss, явный режим и сообщение
./samples/client/client-awh ws://127.0.0.1:8080/chat
./samples/client/client-awh ws://127.0.0.1:8080/chat --mode websocket --message hello
./samples/client/client-awh wss://127.0.0.1:18443/chat --insecure --message test
./samples/client/client-awh --url wss://anyks.com/ws --mode websocket --message ping

# Прокси: HTTP/HTTPS/SOCKS5 (учётные данные — в URL)
./samples/client/client-awh http://anyks.com/ --sync --proxy http://user:pass@127.0.0.1:3128
./samples/client/client-awh https://anyks.com --sync --proxy http://user:pass@127.0.0.1:3128
./samples/client/client-awh http://anyks.com/ --sync --proxy socks5://user:pass@127.0.0.1:1080

# DNS: UDP явным сервером (IPv4 и IPv6)
./samples/client/client-awh https://anyks.com --sync \
    --dns-server 77.88.8.8 --dns-protocol udp
./samples/client/client-awh https://anyks.com --sync \
    --dns-server 2a02:6b8::feed:0ff --dns-protocol udp

# DNS: DoT к Яндексу с маскировкой
./samples/client/client-awh https://anyks.com --sync \
    --dns-protocol dot --dns-grease --dns-compress=zlib --dns-ocsp

# DNS: DoH к Яндексу, свой путь и все опции маскировки
./samples/client/client-awh https://anyks.com --sync \
    --dns-protocol doh --dns-port 443 --dns-path /dns-query \
    --dns-grease --dns-compress=zlib,brotli --dns-ocsp

# DNS: нестандартный провайдер или CA/ECH
./samples/client/client-awh https://anyks.com --sync \
    --dns-server 174.138.29.175 --dns-server-name dot.tiar.app \
    --dns-protocol doh --dns-ca ./provider-ca.pem \
    --dns-ech-file ./ech.bin --dns-grease
```

Сэмпл `client-awh` работает как с внешними серверами, так и с парным
`./samples/server/server-awh` (например, `server-awh https://127.0.0.1:18443`
и `client-awh https://127.0.0.1:18443 --sync --insecure`). Остальные сэмплы
семейства `client-awh-*` (`web`, `websocket`, `basic`, `bearer`, `digest`,
`hmac`, `deflate`, `stream`, `multi`, `modes`, `proxy`, `scenarios`) параметров
не имеют и запускаются без доводов.

### client-web-curl — аналог curl на клиентском фасаде WEB

URL передаётся позиционным доводом (ровно один), остальные параметры — флаги.

```bash
./samples/client/client-web-curl [ОПЦИИ] URL
```

| Параметр | Значение | Описание |
|---|---|---|
| `-X`, `--request` | метод | HTTP-метод (по умолчанию `GET`; при теле без `-X` — `POST`) |
| `-I`, `--head` | флаг | Метод `HEAD` и вывод заголовков ответа |
| `-i`, `--include` | флаг | Вывести заголовки ответа вместе с телом |
| `-v`, `--verbose` | флаг | Подробный вывод запросов/ответов и шагов |
| `-s`, `--silent` | флаг | Подавить сообщения об ошибках |
| `-o`, `--output` | файл | Записать тело ответа в файл |
| `-d`, `--data` | значение | Часть тела запроса (`@FILE` — из файла); можно повторять, части склеиваются через `&` |
| `--data-raw`, `--data-ascii`, `--data-binary` | значение | То же тело запроса, можно повторять |
| `--json` | JSON | Тело запроса и заголовки `Content-Type`/`Accept: application/json` |
| `-H`, `--header` | `"Name: value"` | Заголовок запроса (можно повторять) |
| `--trailer` | `"Name: value"` | Трейлер запроса (можно повторять; включает потоковую отправку; с `--pull` запрещён) |
| `--stream` | флаг | Потоковая отправка тела частями |
| `--pull` | флаг | Отправка тела из вытягивающего источника |
| `--pull-chunk` | байты | Размер порции вытягивающего источника |
| `--request-gzip` | флаг | Сжать тело запроса gzip |
| `--compressed` | флаг | Принять и декодировать `gzip`, `deflate`, `br`, `zstd` |
| `--compressor` | имя | Явно добавить кодек сжатия ответа (можно повторять) |
| `--custom-codec` | флаг | Включить произвольный кодек `x-rev` |
| `--basic` | флаг | Basic-авторизация |
| `--digest` | флаг | Digest-авторизация |
| `--hmac` | флаг | Подпись запроса HMAC |
| `--bearer` | токен | Bearer-авторизация с токеном |
| `-u`, `--user` | `USER:PASS` | Логин и пароль для Basic/Digest |
| `--hmac-key` | `ID:KEY` | Идентификатор и секретный ключ HMAC |
| `--hmac-label` | метка | Метка подписи HMAC (по умолчанию `sig1`) |
| `--auth-hash` | алгоритм | Алгоритм Digest/HMAC: `MD5`, `SHA1`, `SHA224`, `SHA256`, `SHA384`, `SHA512` (по умолчанию `SHA256`) |
| `--http1.1` | флаг | Принудительно HTTP/1.1 |
| `--http2` | флаг | HTTP/2 с откатом на HTTP/1.1 (TLS) |
| `--http3` | флаг | Принудительно HTTP/3 (QUIC) |
| `-4`, `--ipv4` | флаг | Семейство IPv4 |
| `-6`, `--ipv6` | флаг | Семейство IPv6 |
| `-L`, `--location` | флаг | Следовать перенаправлениям |
| `--no-follow` | флаг | Запретить следование (перекрывает `-L`) |
| `--max-redirs` | число | Предел перенаправлений (по умолчанию `15`) |
| `--resolve` | `HOST:ADDR` | Подменить адрес подключения хоста, сохранив `Host`/SNI |
| `--ping` | токен | Отправить служебный PING соединения |
| `--max-time` | секунды | Сторожевой таймаут (по умолчанию `15`) |
| `-k`, `--insecure` | флаг | Отключить проверку сертификата TLS |
| `--cacert` | файл | Файл доверенных CA |
| `-A`, `--user-agent` | строка | Заголовок `User-Agent` (пустая строка отключает) |
| `--dns` | список | DNS-серверы через запятую |
| `--dns-protocol` | `udp`, `dot`, `doh` | Протокол DNS-резолвера |
| `--dns-port` | число | Порт DNS-сервера (53/853/443 по протоколу) |
| `--dns-server-name` | `common.dot.dns.yandex.net` для DoT/DoH | SNI/имя проверки и `:authority` DoH |
| `--dns-path` | `/dns-query` | Путь HTTP-ресурса DoH |
| `--dns-ca` | файл | Файл доверенных CA для DNS TLS |
| `--dns-grease` | флаг | GREASE в рукопожатии DNS TLS |
| `--dns-compress[=zlib,brotli,zstd]` | флаг/список | Сжатие цепочки сертификатов DNS TLS |
| `--dns-ocsp` | флаг | OCSP-сшивка DNS TLS |
| `--dns-ech-file` | файл | Сериализованный ECHConfigList для DNS TLS |
| `-h`, `--help` | флаг | Показать справку |

Примеры по группам:

```bash
# Базовые запросы
./samples/client/client-web-curl https://anyks.com
./samples/client/client-web-curl -I https://anyks.com
./samples/client/client-web-curl -i https://anyks.com
./samples/client/client-web-curl -v -o body.html https://anyks.com
./samples/client/client-web-curl -s https://anyks.com
./samples/client/client-web-curl -X POST https://httpbin.org/post
./samples/client/client-web-curl --http1.1 https://anyks.com
./samples/client/client-web-curl --http2 https://anyks.com
./samples/client/client-web-curl --http3 https://anyks.com
./samples/client/client-web-curl -4 https://anyks.com
./samples/client/client-web-curl -6 https://anyks.com

# Тело запроса: формы, файл, JSON, повторяемые части
./samples/client/client-web-curl -d 'a=1' -d 'b=2' https://httpbin.org/post
./samples/client/client-web-curl --data @request.bin https://httpbin.org/post
./samples/client/client-web-curl --data-raw 'raw=1' https://httpbin.org/post
./samples/client/client-web-curl --data-ascii 'ascii=1' https://httpbin.org/post
./samples/client/client-web-curl --data-binary @request.bin https://httpbin.org/post
./samples/client/client-web-curl --json '{"a":1}' https://httpbin.org/post
./samples/client/client-web-curl -X PUT --data 'x=1' https://httpbin.org/put
./samples/client/client-web-curl -H 'Accept: text/plain' -H 'X-Test: 1' https://anyks.com

# Потоковая и вытягивающая отправка, трейлеры, сжатие
./samples/client/client-web-curl --stream --data 'a=1' https://httpbin.org/post
./samples/client/client-web-curl --stream --trailer 'X-Sum: abc' --data 'a=1' https://httpbin.org/post
./samples/client/client-web-curl --pull --pull-chunk=1024 --data 'a=1' https://httpbin.org/post
./samples/client/client-web-curl --request-gzip --data 'big body' https://httpbin.org/post
./samples/client/client-web-curl --compressed https://anyks.com
./samples/client/client-web-curl --compressor gzip --compressor br https://anyks.com
./samples/client/client-web-curl --custom-codec https://anyks.com

# Авторизация: все схемы и все алгоритмы Digest/HMAC
./samples/client/client-web-curl --basic --user user:pass https://httpbin.org/basic-auth/user/pass
./samples/client/client-web-curl --digest --user user:pass --auth-hash MD5 https://httpbin.org/digest-auth/auth/user/pass/MD5
for h in MD5 SHA1 SHA224 SHA256 SHA384 SHA512; do
    ./samples/client/client-web-curl --digest --user user:pass --auth-hash "$h" https://example.com/protected
    ./samples/client/client-web-curl --hmac --hmac-key 'id:secret' --hmac-label sig1 --auth-hash "$h" https://example.com/signed
done
./samples/client/client-web-curl --bearer TOKEN https://example.com/api

# Перенаправления
./samples/client/client-web-curl -L --max-redirs=3 https://anyks.com
./samples/client/client-web-curl -L --no-follow https://anyks.com

# TLS, подмена адреса, PING, User-Agent, таймаут
./samples/client/client-web-curl --cacert /path/to/ca.pem https://anyks.com
./samples/client/client-web-curl --insecure https://anyks.com
./samples/server/server-awh --url http://127.0.0.1:8080/hello &
./samples/client/client-web-curl --resolve localhost:127.0.0.1 http://localhost:8080/hello
./samples/client/client-web-curl --ping 42 --http2 https://anyks.com
./samples/client/client-web-curl --user-agent 'MyAgent/1.0' https://anyks.com
./samples/client/client-web-curl --user-agent '' https://anyks.com
./samples/client/client-web-curl --max-time 5 https://anyks.com

# DNS: все протоколы и маскировка
./samples/client/client-web-curl --dns 77.88.8.8,77.88.8.1 https://anyks.com
./samples/client/client-web-curl --dns-protocol dot --dns-grease --dns-compress=zlib --dns-ocsp https://anyks.com
./samples/client/client-web-curl --dns-protocol doh --dns-port 443 --dns-path /dns-query \
    --dns-grease --dns-compress=zlib,brotli --dns-ocsp https://anyks.com
./samples/client/client-web-curl --dns 174.138.29.175 --dns-server-name dot.tiar.app \
    --dns-protocol doh --dns-ca /path/to/ca.pem --dns-ech-file ./ech.bin https://anyks.com

# Комбинированный сценарий: JSON POST по HTTP/2 с заголовками и таймаутом
./samples/client/client-web-curl --http2 --max-time 10 \
    --header 'X-Trace: 1' --json '{"hello":"world"}' https://httpbin.org/post
```

Несовместимые сочетания: `--stream` и `--pull` вместе дают ошибку; `--trailer`
с `--pull` даёт ошибку; `--head` перекрывает метод; из версий HTTP действует
последняя указанная проверка (`--http2`/`--http3`/`--http1.1`), из схем
авторизации приоритет у `--hmac`, затем `--bearer`, `--digest`, `--basic`.

### client-web — самодостаточные WEB-сэмплы (HTTP/1.1, HTTP/2, HTTP/3, SCTP)

Сэмплы поднимают клиент и сервер в одном процессе на петле и проверяют обмен;
внешние серверы не нужны. У всех один параметр:

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--transport`, `-t` | `http1` | Транспорт: `http1`, `http2`, `http3`, `sctp`, `sctpseq`, `sctph3` |

Что демонстрирует каждый бинарник:

| Бинарник | Режим |
|---|---|
| `client-web` | Без авторизации, без сжатия, обычный обмен |
| `client-web-basic` | Basic-авторизация |
| `client-web-bearer` | Bearer-авторизация |
| `client-web-digest` | Digest-авторизация (MD5) |
| `client-web-hmac` | HMAC-подпись (SHA256) |
| `client-web-deflate` | Ответ в gzip |
| `client-web-stream` | Потоковая отправка запроса и ответа |

Для каждого типа транспорта:

```bash
./samples/client/client-web --transport http1
./samples/client/client-web --transport http2
./samples/client/client-web --transport http3
./samples/client/client-web --transport sctp      # Linux/FreeBSD/Solaris/illumos
./samples/client/client-web --transport sctpseq   # Linux/FreeBSD/Solaris/illumos
./samples/client/client-web --transport sctph3    # Linux/FreeBSD/Solaris/illumos
```

Полная матрица «7 сэмплов × 6 транспортов»:

```bash
for sample in client-web client-web-basic client-web-bearer client-web-digest \
              client-web-hmac client-web-deflate client-web-stream; do
    for transport in http1 http2 http3 sctp sctpseq sctph3; do
        ./samples/client/$sample --transport "$transport"
    done
done
```

### client-web-scenarios — группы сценариев WEB-клиента

Параметров-флагов нет; единственный позиционный довод — имя группы. Без
аргумента запускаются все группы по очереди в дочерних процессах.

Группы: `methods`, `body`, `compression`, `auth`, `redirects`, `tls`.

```bash
./samples/client/client-web-scenarios            # все группы
./samples/client/client-web-scenarios methods
./samples/client/client-web-scenarios body
./samples/client/client-web-scenarios compression
./samples/client/client-web-scenarios auth
./samples/client/client-web-scenarios redirects
./samples/client/client-web-scenarios tls
```

`client-web-proxy` и `client-web-multi` параметров не имеют.

### client-websocket — самодостаточные WebSocket-сэмплы (loopback)

| Бинарник | Авторизация | Транспорты | Доп. параметр |
|---|---|---|---|
| `client-websocket-basic` | Basic (фиксирована) | `http1`, `http2`, `http3`, `sctp`, `sctpseq`, `sctph3` | — |
| `client-websocket-bearer` | Bearer (фиксирована) | `http1`, `http2`, `http3`, `sctp`, `sctpseq` | — |
| `client-websocket-hmac` | HMAC (фиксирована) | `http1`, `http2`, `http3`, `sctp`, `sctpseq` | — |
| `client-websocket-digest` | Digest (фиксирована) | `http1`, `http2`, `http3`, `sctp`, `sctpseq` | `--hash/-H` обязателен |
| `client-websocket-deflate` | Необязательна (`--auth`) | `http1`, `http2`, `http3`, `sctp`, `sctpseq` | `--auth/-a`, `--transport/-t` |
| `client-websocket` | Необязательна (`--auth`) | `http1`, `http2`, `http3`, `sctp`, `sctpseq` | `--auth/-a`, `--transport/-t` |
| `client-websocket-multi` | Необязательна (`--auth`) | `http1`, `http2`, `http3`, `sctp`, `sctpseq`, `multi` | `--auth/-a`, `--transport/-t` |

Общие параметры:

| Параметр | Значения | Описание |
|---|---|---|
| `--transport`, `-t` | см. таблицу | Транспорт демонстрации (по умолчанию `http1`) |
| `--auth`, `-a` | `basic`, `bearer`, `digest`, `hmac` | Схема авторизации (там, где она необязательна; без довода — без авторизации) |
| `--hash`, `-H` | `md5`, `sha1`, `sha224`, `sha256`, `sha384`, `sha512` | Алгоритм Digest для `client-websocket-digest` (обязателен) |

Внутренние алгоритмы для `--auth digest`: `client-websocket-deflate` — MD5,
`client-websocket` — SHA256, `client-websocket-multi` — SHA1.

Примеры:

```bash
# basic: все транспорты
for t in http1 http2 http3 sctp sctpseq sctph3; do
    ./samples/client/client-websocket-basic --transport "$t"
done

# bearer и hmac: все транспорты
for b in client-websocket-bearer client-websocket-hmac; do
    for t in http1 http2 http3 sctp sctpseq; do
        ./samples/client/$b --transport "$t"
    done
done

# digest: все 6 алгоритмов × 5 транспортов
for h in md5 sha1 sha224 sha256 sha384 sha512; do
    for t in http1 http2 http3 sctp sctpseq; do
        ./samples/client/client-websocket-digest --hash "$h" --transport "$t"
    done
done

# deflate и websocket: без авторизации и со всеми 4 схемами × 5 транспортов
for b in client-websocket-deflate client-websocket; do
    for a in none basic bearer digest hmac; do
        for t in http1 http2 http3 sctp sctpseq; do
            if [ "$a" = "none" ]; then
                ./samples/client/$b --transport "$t"
            else
                ./samples/client/$b --auth "$a" --transport "$t"
            fi
        done
    done
done

# multi: все схемы (включая без авторизации) × (5 транспортов + multi)
for a in none basic bearer digest hmac; do
    for t in http1 http2 http3 sctp sctpseq multi; do
        if [ "$a" = "none" ]; then
            ./samples/client/client-websocket-multi --transport "$t"
        else
            ./samples/client/client-websocket-multi --auth "$a" --transport "$t"
        fi
    done
done
```

### client-websocket-binance — публичный поток Binance

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--symbols`, `-s` | `btcusdt@aggTrade,ethusdt@aggTrade` | Потоки Binance через запятую |
| `--limit`, `-l` | `5` | Число сообщений до завершения (`0` — без предела) |
| `--timeout`, `-t` | `30000` без `--limit`; `0` при заданном `--limit` | Сторожевой таймаут, мс (`0` — без таймаута) |
| `--dns` | `77.88.8.8,77.88.8.1` | DNS-серверы через запятую; семейство определяется первым адресом |
| `--dns-protocol` | `udp` | Транспорт DNS: `udp`, `dot`, `doh` |
| `--dns-port` | `53` / `853` / `443` | Порт DNS-сервера |
| `--dns-server-name` | `common.dot.dns.yandex.net` для DoT/DoH | SNI/имя проверки и `:authority` DoH |
| `--dns-path` | `/dns-query` | Путь HTTP-ресурса DoH |
| `--dns-ca` | системное хранилище | Файл доверенных CA для DNS TLS |
| `--dns-grease` | выкл. | GREASE RFC 8701 в рукопожатии DNS TLS |
| `--dns-compress[=zlib,brotli,zstd]` | выкл. | Сжатие цепочки сертификатов DNS TLS |
| `--dns-ocsp` | выкл. | OCSP-сшивка DNS TLS |
| `--dns-ech-file` | нет | Сериализованный ECHConfigList для DNS TLS |

Примеры:

```bash
# По умолчанию: UDP DNS Яндекса, 5 сообщений с двух потоков, таймаут 30 с
./samples/client/client-websocket-binance

# Один поток, одно сообщение
./samples/client/client-websocket-binance --symbols btcusdt@aggTrade --limit 1

# Без предела сообщений с ограничением времени
./samples/client/client-websocket-binance --limit 0 --timeout 10000

# DNS: UDP своим списком (IPv4 или IPv6 первым адресом)
./samples/client/client-websocket-binance --dns 77.88.8.8,77.88.8.1 --limit 1
./samples/client/client-websocket-binance --dns 2a02:6b8::feed:0ff --limit 1

# DNS: DoT и DoH (имя сервера по умолчанию — common.dot.dns.yandex.net)
./samples/client/client-websocket-binance --dns-protocol dot --dns-grease --limit 1
./samples/client/client-websocket-binance --dns-protocol doh --dns-grease --limit 1

# DNS: полная маскировка, свой путь/порт/CA/ECH
./samples/client/client-websocket-binance --dns-protocol doh --dns-port 443 \
    --dns-path /dns-query --dns-grease --dns-compress=zlib,brotli --dns-ocsp \
    --limit 1
./samples/client/client-websocket-binance --dns 174.138.29.175 \
    --dns-server-name dot.tiar.app --dns-protocol doh --dns-ca ./ca.pem \
    --dns-ech-file ./ech.bin --limit 1
```

`client-websocket-proxy` параметров не имеет.

### client-http-* — клиенты HTTP-прокси (HTTP/1.1, HTTP/2, HTTP/3)

Все клиентские сэмплы HTTP-прокси принимают одни и те же **позиционные**
аргументы (ручной разбор, флагов у них нет):

```
proxy-host proxy-port target-host target-port user password [ca-file]
```

- `proxy-host`, `proxy-port` — адрес и порт прокси-сервера;
- `target-host`, `target-port` — конечный узел туннеля (для режима CONNECT);
- `user`, `password` — учётные данные Basic-авторизации прокси (серверные
  сэмплы проверяют пару `user`/`pass`);
- `ca-file` — необязательный файл доверенных CA, по умолчанию
  `../sh/certificates/ca.pem` (нужен для TLS к прокси/цели).

| Клиентский сэмпл | Версия к прокси | Режим | Особенность |
|---|---|---|---|
| `client-http-connect` | HTTP/1.1 | TUNNEL (CONNECT) | TCP до прокси |
| `client-http-connect-tls` | HTTP/1.1 | TUNNEL | TLS до цели поверх туннеля |
| `client-http-connect-sctp` | HTTP/1.1 | TUNNEL | SCTP до прокси (Linux/FreeBSD/Solaris) |
| `client-http-forward` | HTTP/1.1 | FORWARD | TCP до прокси |
| `client-http-forward-sctp` | HTTP/1.1 | FORWARD | SCTP до прокси |
| `client-http2-connect` | HTTP/2 | TUNNEL | TLS до прокси |
| `client-http2-connect-tls` | HTTP/2 | TUNNEL | TLS до прокси и цели |
| `client-http2-connect-sctp` | HTTP/2 | TUNNEL | SCTP до прокси |
| `client-http2-forward` | HTTP/2 | FORWARD | TLS до прокси |
| `client-http2-forward-sctp` | HTTP/2 | FORWARD | SCTP до прокси |
| `client-http3-connect` | HTTP/3 (QUIC) | TUNNEL | TLS до прокси |
| `client-http3-connect-tls` | HTTP/3 (QUIC) | TUNNEL | TLS до прокси и цели |
| `client-http3-connect-sctp` | HTTP/3 | TUNNEL | SCTP SEQPACKET до прокси |
| `client-http3-forward` | HTTP/3 (QUIC) | FORWARD | TLS до прокси |
| `client-http3-forward-sctp` | HTTP/3 | FORWARD | SCTP SEQPACKET до прокси |

Парные серверные сэмплы параметров не имеют и слушают заранее заданные порты
(проверка Basic: `user`/`pass`):

| Серверный сэмпл | Порт | Режим / транспорт |
|---|---|---|
| `server-http-connect` | 3128 | HTTP/1.1 CONNECT, TCP |
| `server-http-connect-sctp` | 3128 | HTTP/1.1 CONNECT, SCTP на входе |
| `server-http-target-sctp` | 3128 | HTTP/1.1 CONNECT, TCP на входе, SCTP к цели |
| `server-http-forward` | 3138 | HTTP/1.1 FORWARD, TCP |
| `server-http-forward-sctp` | 3138 | HTTP/1.1 FORWARD, SCTP на входе |
| `server-http2-connect` | 3129 | HTTP/2 CONNECT, TCP |
| `server-http2-connect-sctp` | 3129 | HTTP/2 CONNECT, SCTP на входе |
| `server-http2-forward` | 3139 | HTTP/2 FORWARD, TCP |
| `server-http2-forward-sctp` | 3139 | HTTP/2 FORWARD, SCTP на входе |
| `server-http3-connect` | 3130 | HTTP/3 CONNECT, QUIC |
| `server-http3-connect-sctp` | 3131 | HTTP/3 CONNECT, SCTP SEQPACKET |
| `server-http3-forward` | 3140 | HTTP/3 FORWARD, QUIC |
| `server-http3-forward-sctp` | 3141 | HTTP/3 FORWARD, SCTP SEQPACKET |

Примеры (в разных терминалах из `build`):

```bash
# Цель для туннеля — локальный сервер AWH
./samples/server/server-awh --url http://127.0.0.1:8080/hello

# Простейший HTTP/1.1 CONNECT через прокси на 3128 (TCP)
./samples/server/server-http-connect &
./samples/client/client-http-connect 127.0.0.1 3128 127.0.0.1 8080 user pass

# Явный CA-файл (восьмой довод) и TLS к цели поверх туннеля
./samples/server/server-awh --url https://127.0.0.1:18443/hello &
./samples/client/client-http-connect-tls 127.0.0.1 3128 localhost 18443 user pass ../sh/certificates/ca.pem

# FORWARD-режим: абсолютная форма запроса к цели
./samples/server/server-http-forward &
./samples/client/client-http-forward 127.0.0.1 3138 127.0.0.1 8080 user pass

# HTTP/2 к прокси (TLS, ALPN h2)
./samples/server/server-http2-connect &
./samples/client/client-http2-connect 127.0.0.1 3129 127.0.0.1 8080 user pass
./samples/client/client-http2-connect-tls 127.0.0.1 3129 localhost 18443 user pass ../sh/certificates/ca.pem
./samples/server/server-http2-forward &
./samples/client/client-http2-forward 127.0.0.1 3139 127.0.0.1 8080 user pass

# HTTP/3 (QUIC) к прокси
./samples/server/server-http3-connect &
./samples/client/client-http3-connect 127.0.0.1 3130 127.0.0.1 8080 user pass
./samples/client/client-http3-connect-tls 127.0.0.1 3130 localhost 18443 user pass ../sh/certificates/ca.pem
./samples/server/server-http3-forward &
./samples/client/client-http3-forward 127.0.0.1 3140 127.0.0.1 8080 user pass

# SCTP-варианты (только Linux/FreeBSD/Solaris/illumos)
./samples/server/server-http-connect-sctp &
./samples/client/client-http-connect-sctp 127.0.0.1 3128 127.0.0.1 8080 user pass
./samples/server/server-http-forward-sctp &
./samples/client/client-http-forward-sctp 127.0.0.1 3138 127.0.0.1 8080 user pass
./samples/server/server-http2-connect-sctp &
./samples/client/client-http2-connect-sctp 127.0.0.1 3129 127.0.0.1 8080 user pass
./samples/server/server-http2-forward-sctp &
./samples/client/client-http2-forward-sctp 127.0.0.1 3139 127.0.0.1 8080 user pass
./samples/server/server-http3-connect-sctp &
./samples/client/client-http3-connect-sctp 127.0.0.1 3131 127.0.0.1 8080 user pass
./samples/server/server-http3-forward-sctp &
./samples/client/client-http3-forward-sctp 127.0.0.1 3141 127.0.0.1 8080 user pass

# Прокси с выходом через SCTP к цели (сервер слушает TCP, к цели идёт SCTP)
./samples/server/server-http-target-sctp &
./samples/client/client-http-connect 127.0.0.1 3128 127.0.0.1 8080 user pass
```

---

## server

### server-awh — единый сервер AWH (HTTP и WebSocket)

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `--url`, `-u URL` | `http://127.0.0.1:8080` | Адрес слушателя (`http://`, `https://`, `ws://`, `wss://`); можно позиционным доводом |
| `--cert`, `-c FILE` | `../sh/certificates/server/cert.pem` | Сертификат TLS для `https`/`wss` |
| `--key`, `-k FILE` | `../sh/certificates/server/key.pem` | Приватный ключ TLS для `https`/`wss` |

Примеры:

```bash
# HTTP на порту по умолчанию (127.0.0.1:8080)
./samples/server/server-awh
./samples/server/server-awh --url http://127.0.0.1:9090
./samples/server/server-awh http://0.0.0.0:8080

# HTTPS со штатными сертификатами из sh/certificates (запуск из build!)
./samples/server/server-awh --url https://127.0.0.1:18443
./samples/server/server-awh https://0.0.0.0:18443 --cert /path/to/cert.pem --key /path/to/key.pem

# WebSocket (ws без TLS, wss с TLS)
./samples/server/server-awh --url ws://127.0.0.1:8080
./samples/server/server-awh --url wss://127.0.0.1:18443

# Проверка клиентом AWH
./samples/client/client-awh https://127.0.0.1:18443 --sync --insecure
./samples/client/client-awh wss://127.0.0.1:18443 --insecure --message hello
```

### server-websocket-digest — серверный WebSocket с Digest-авторизацией

| Параметр | Значения | Описание |
|---|---|---|
| `--hash`, `-H` | `md5`, `sha1`, `sha224`, `sha256`, `sha384`, `sha512` | Алгоритм Digest (обязателен) |

Сэмпл сам прогоняет все доступные транспорты (HTTP/1.1, HTTP/2, HTTP/3,
а на Linux/FreeBSD/Solaris ещё SCTP STREAM и SEQPACKET), поэтому параметра
выбора транспорта у него нет.

```bash
for h in md5 sha1 sha224 sha256 sha384 sha512; do
    ./samples/server/server-websocket-digest --hash "$h"
done
./samples/server/server-websocket-digest -H sha256
```

Остальные серверные сэмплы (`server-awh-*`, `server-web*`, `server-websocket*`
кроме `digest`, `server-http*`, `server-socks5`, `server-tcp*`, `server-udp*`,
`server-tls*`, `server-dtls*`, `server-quic*`, `server-sctp*`, `server-vpn`,
`server-uds*`) параметров не имеют и запускаются без доводов.

---

## net

### net-sctp-transfer-client и net-sctp-transfer-server

Ручной разбор позиционных доводов.

Сервер:

```
net-sctp-transfer-server <STREAM|SEQPACKET> [порт] [адрес]
```

| Довод | По умолчанию | Описание |
|---|---|---|
| 1: вид сокета | обязателен | `STREAM` (1-ко-1) или `SEQPACKET` (сообщения с границами записей) |
| 2: порт | `2222` | Порт прослушивания |
| 3: адрес | `0.0.0.0` | Адрес прослушивания |

Клиент:

```
net-sctp-transfer-client <STREAM|SEQPACKET> <файл> [границы: on|off] [адрес] [порт] [размер куска] [выдержка мс]
```

| Довод | По умолчанию | Описание |
|---|---|---|
| 1: вид сокета | обязателен | `STREAM` или `SEQPACKET` |
| 2: файл | обязателен | Передаваемый файл (непустой) |
| 3: границы | `off` | `on` — одна запись на весь файл (для `STREAM`), `off` — поток без границ |
| 4: адрес | `127.0.0.1` | Адрес сервера |
| 5: порт | `2222` | Порт сервера |
| 6: размер куска | `4096` | Размер одной отправки (для `SEQPACKET` — размер записи) |
| 7: выдержка | `3000` | Пауза перед закрытием подключения, мс |

```bash
# Подготовить файл
head -c 65536 /dev/zero > /tmp/sctp.bin

# STREAM без границ записей (значения по умолчанию для адреса/порта/куска)
./samples/net/sctp/net-sctp-transfer-server STREAM &
./samples/net/sctp/net-sctp-transfer-client STREAM /tmp/sctp.bin

# STREAM с одной записью на весь файл
./samples/net/sctp/net-sctp-transfer-server STREAM 2222 0.0.0.0 &
./samples/net/sctp/net-sctp-transfer-client STREAM /tmp/sctp.bin on 127.0.0.1 2222 4096 3000

# SEQPACKET: файл нарезается на записи по размеру куска
./samples/net/sctp/net-sctp-transfer-server SEQPACKET &
./samples/net/sctp/net-sctp-transfer-client SEQPACKET /tmp/sctp.bin off 127.0.0.1 2222 1024 1000

# Свой порт, адрес и выдержка
./samples/net/sctp/net-sctp-transfer-server SEQPACKET 3333 0.0.0.0 &
./samples/net/sctp/net-sctp-transfer-client SEQPACKET /tmp/sctp.bin off 127.0.0.1 3333 512 500

# Явный признак on для SEQPACKET не меняет поведения и выдаёт предупреждение
./samples/net/sctp/net-sctp-transfer-client SEQPACKET /tmp/sctp.bin on
```

### net-sctp-multihome — многодомный (мультихоумный) узел

```
net-sctp-multihome server|client <адрес1> <адрес2> <порт> [sctp|tcp|udp] [node|family|protocol]
```

| Довод | Значение по умолчанию | Описание |
|---|---|---|
| 1: режим | обязателен | `server` или `client` |
| 2: адрес1 | обязателен | Первый адрес узла (семейство IPv4/IPv6 определяется по нему) |
| 3: адрес2 | обязателен | Второй адрес; `-` — работать с одним адресом |
| 4: порт | обязателен | Порт узла |
| 5: протокол | `sctp` | `sctp`, `tcp` или `udp` |
| 6: неоднородность (`mix`) | нет | Для клиента: `node`, `family` или `protocol` — намеренно испортить второе событие списка и проверить его отбрасывание |

```bash
# SCTP: сервер слушает оба адреса, клиент подключается двумя событиями
./samples/net/sctp/net-sctp-multihome server 127.0.0.1 127.0.0.2 2222 &
./samples/net/sctp/net-sctp-multihome client 127.0.0.1 127.0.0.2 2222

# Один адрес (второй заменён прочерком)
./samples/net/sctp/net-sctp-multihome server 127.0.0.1 - 2222 &
./samples/net/sctp/net-sctp-multihome client 127.0.0.1 - 2222

# TCP и UDP вместо SCTP
./samples/net/sctp/net-sctp-multihome server 127.0.0.1 127.0.0.2 2222 tcp &
./samples/net/sctp/net-sctp-multihome client 127.0.0.1 127.0.0.2 2222 tcp
./samples/net/sctp/net-sctp-multihome server 127.0.0.1 127.0.0.2 2222 udp &
./samples/net/sctp/net-sctp-multihome client 127.0.0.1 127.0.0.2 2222 udp

# Проверка неоднородного списка: три вида порчи второго события
for mix in node family protocol; do
    ./samples/net/sctp/net-sctp-multihome server 127.0.0.1 127.0.0.2 2222 &
    srv=$!
    sleep 1
    ./samples/net/sctp/net-sctp-multihome client 127.0.0.1 127.0.0.2 2222 sctp "$mix"
    kill "$srv" 2>/dev/null
done

# IPv6 (семейство берётся по первому адресу)
./samples/net/sctp/net-sctp-multihome server ::1 ::1 2222 &
./samples/net/sctp/net-sctp-multihome client ::1 ::1 2222
```

### net-tun-client и net-tun-server — виртуальный туннель TUN

Требуют прав суперпользователя (заведение интерфейса TUN). Флаги только в
форме `--имя значение`; есть `--help`. Семейство IPv4/IPv6 выводится по виду
адресов (`:` в адресе — IPv6).

Общие параметры:

| Параметр | Клиент по умолчанию | Сервер по умолчанию | Описание |
|---|---|---|---|
| `--bind` | `0.0.0.0` | `127.0.0.1` | Локальный адрес транспортного соединения |
| `--port` | `2222` | `2222` | Порт транспорта |
| `--tun` | `10.0.0.2` | `10.0.0.1` | Адрес своей стороны туннеля |
| `--peer` | `10.0.0.1` | `10.0.0.2` | Адрес другой стороны туннеля |
| `--net` | `10.0.0.0` | `10.0.0.0` | Сеть маршрута через туннель |
| `--prefix` | `24` | `24` | Длина префикса сети маршрута |
| `--iface` | нет | нет | Готовое устройство туннеля (обязательно на Solaris/illumos) |
| `--driver` | `auto` | `auto` | Драйвер TUN Windows: `auto`, `wintun` или `tap` |
| `--no-up` | выкл. | выкл. | Не поднимать устройство туннеля |
| `--help` | — | — | Напечатать справку |

Параметры только клиента:

| Параметр | По умолчанию | Описание |
|---|---|---|
| `--host` | `127.0.0.1` | Адрес сервера переноса |
| `--route` | выкл. | Поставить маршрут через туннель |

Параметры только сервера:

| Параметр | По умолчанию | Описание |
|---|---|---|
| `--no-route` | маршрут включён | Не ставить маршрут через туннель |
| `--rebuild` | `0` | Пересоздать устройство туннеля через столько секунд (`0` — не пересоздавать) |

```bash
# Значения по умолчанию (сервер и клиент в разных терминалах)
sudo ./samples/net/tun/net-tun-server
sudo ./samples/net/tun/net-tun-client

# Свой порт, адреса и маршрут на клиенте
sudo ./samples/net/tun/net-tun-server --bind 0.0.0.0 --port 5555
sudo ./samples/net/tun/net-tun-client --host 127.0.0.1 --port 5555 \
    --bind 0.0.0.0 --tun 10.10.0.2 --peer 10.10.0.1 \
    --net 10.10.0.0 --prefix 24 --route

# Сервер без маршрута и без поднятия устройства
sudo ./samples/net/tun/net-tun-server --no-route --no-up

# Периодическое пересоздание устройства на сервере
sudo ./samples/net/tun/net-tun-server --rebuild 5

# IPv6-туннель
sudo ./samples/net/tun/net-tun-server --bind :: --tun fd00::1 --peer fd00::2 --net fd00:: --prefix 64
sudo ./samples/net/tun/net-tun-client --host ::1 --tun fd00::2 --peer fd00::1 --net fd00:: --prefix 64

# Solaris/illumos: готовый интерфейс и MS Windows: драйвер
sudo ./samples/net/tun/net-tun-server --iface tun0
sudo ./samples/net/tun/net-tun-client --driver wintun
sudo ./samples/net/tun/net-tun-client --driver tap
```

### net-xdp-generic — узел AF_XDP обобщённого режима (Linux)

Требует прав суперпользователя (`CAP_NET_ADMIN`), Linux с поддержкой AF_XDP.
Флаги только `--имя значение`, есть `--help`.

| Параметр | По умолчанию | Описание |
|---|---|---|
| `--iface` | обязателен | Сетевое устройство (например, `eth0`) |
| `--queue` | `0` | Номер очереди устройства |
| `--count` | `3` | Число кадров отправки |
| `--help` | — | Напечатать справку |

```bash
sudo ./samples/net/xdp/net-xdp-generic --iface eth0
sudo ./samples/net/xdp/net-xdp-generic --iface eth0 --queue 1 --count 10
sudo ./samples/net/xdp/net-xdp-generic --help
```

### net-xdp-zerocopy — узел AF_XDP нативного режима с нулевым копированием (Linux)

Требует прав суперпользователя и драйвера с поддержкой zero-copy. **Внимание:**
программа крепит BPF-программу и уводит трафик очереди в AF_XDP мимо сетевого
стека; нельзя называть очередь, несущую управление (SSH). Снять программу:
`ip link set <имя> xdp off`.

| Параметр | По умолчанию | Описание |
|---|---|---|
| `--iface` | обязателен | Сетевое устройство (например, `enp8s0`) |
| `--queue` | `0` | Номер очереди устройства |
| `--seconds` | `10` | Срок кручения цикла событий, с (число больше нуля) |
| `--marker` | нет | Метка в полезной нагрузке: цикл встаёт, приняв кадр с ней |
| `--help` | — | Напечатать справку |

```bash
sudo ./samples/net/xdp/net-xdp-zerocopy --iface enp8s0
sudo ./samples/net/xdp/net-xdp-zerocopy --iface enp8s0 --queue 1 --seconds 30
sudo ./samples/net/xdp/net-xdp-zerocopy --iface enp8s0 --queue 0 --seconds 15 --marker MAGIC
sudo ./samples/net/xdp/net-xdp-zerocopy --help
# При обрыве:
sudo ip link set enp8s0 xdp off
```

Остальные сетевые сэмплы (`client-tcp*`, `server-tcp*`, `client-udp*`,
`server-udp*`, `client-tls*`, `server-tls*`, `client-dtls*`, `server-dtls*`,
`client-quic*`, `server-quic*`, `client-sctp*`, `server-sctp*`,
`net-sctp-*-client/server`, `client-socks5*`, `server-socks5*`, `client-vpn`,
`server-vpn`, `client-uds*`, `server-uds*`, `net-bandwidth-client`,
`net-tcp-*`, `net-multicast-*`, `net-broadcast-*`, `net-splice-*`,
`net-ip-*`, `proto-http-parser`) параметров командной строки не имеют.

---

## cryptography

### cryptography-anchor — якорь срока жизни honey-контейнера

Синтаксис: `cryptography-anchor [ОПЦИИ] <команда> <операнды...>`. Есть
`--help/-h`; при ошибке команда печатает справку.

Команды:

- `stamp <container> <proof>` — подписать доказательство срока жизни
  контейнера (2 операнда после команды);
- `open <container> <payload> <proof>` — прочитать контейнер с проверкой
  доказательства (3 операнда после команды).

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `-p`, `--password` | обязателен | Пароль вывода ключа контейнера |
| `-a`, `--anchor` | обязателен | Вид якоря подписи: `token`, `tpm` или `tsa` |
| `-k`, `--clock` | нет | Якорь времени для `--anchor token`: `tsa` или `tpm` |
| `-e`, `--expires` | now + 3600 | Срок жизни в секундах (команда `stamp`) |
| `-t`, `--tsa` | нет | Узел сервиса меток времени `host:port` |
| `--tsa-path` | `/` | Путь запроса сервиса меток времени |
| `--trust` | нет | Сертификат цепочки сервиса меток в DER |
| `--tpm` | нет | Путь локального сокета модуля TPM |
| `--token-module` | `/opt/homebrew/lib/libykcs11.2.dylib` | Путь к динамическому модулю PKCS#11 |
| `--token-uri` | нет | Адрес токена и ключа в записи RFC 7512 |
| `--token-scheme` | `pkcs1` | Схема подписи токена: `pkcs1`, `pss` или `ecdsa` |
| `-h`, `--help` | — | Вывести справку |

PIN токена берётся из переменной окружения `AWH_HONEY_TOKEN_PIN` либо из файла
`AWH_HONEY_TOKEN_PIN_FILE` (по умолчанию `~/.awh-honey-token-pin`).

```bash
# Якорь TSA: подписать и проверить
./samples/cryptography/cryptography-anchor --password secret \
    --anchor tsa --tsa 127.0.0.1:8080 --tsa-path /tsa --trust tsa.der \
    stamp container.bin proof.bin
./samples/cryptography/cryptography-anchor --password secret \
    --anchor tsa --tsa 127.0.0.1:8080 --tsa-path /tsa --trust tsa.der \
    open container.bin payload.bin proof.bin

# Якорь TSA со сроком жизни
./samples/cryptography/cryptography-anchor -p secret -a tsa \
    -t 127.0.0.1:8080 --trust tsa.der -e 7200 \
    stamp container.bin proof.bin

# Якорь TPM (подпись и время от модуля TPM)
./samples/cryptography/cryptography-anchor --password secret \
    --anchor tpm --tpm /run/tpm.sock stamp container.bin proof.bin
./samples/cryptography/cryptography-anchor --password secret \
    --anchor tpm --tpm /run/tpm.sock open container.bin payload.bin proof.bin

# Якорь токена PKCS#11 с часами TSA
AWH_HONEY_TOKEN_PIN=123456 ./samples/cryptography/cryptography-anchor \
    --password secret --anchor token --clock tsa \
    --tsa 127.0.0.1:8080 --tsa-path /tsa --trust tsa.der \
    --token-module /usr/lib/libykcs11.so --token-uri 'pkcs11:token=MyToken;id=%01' \
    --token-scheme pss stamp container.bin proof.bin

# Якорь токена PKCS#11 с часами TPM и схемой ECDSA
AWH_HONEY_TOKEN_PIN=123456 ./samples/cryptography/cryptography-anchor \
    -p secret -a token -k tpm --tpm /run/tpm.sock \
    --token-module /usr/lib/libykcs11.so --token-uri 'pkcs11:token=MyToken;id=%01' \
    --token-scheme ecdsa stamp container.bin proof.bin

./samples/cryptography/cryptography-anchor --help
```

### cryptography-tool — архивы и honey-контейнеры

Синтаксис: `cryptography-tool [ОПЦИИ] <команда> <источник> <результат>`.
Пароль обязателен для всех команд.

Команды:

- `pack <source> <archive>` — собрать архив из каталога или файла;
- `unpack <archive> <target>` — распаковать архив в каталог;
- `seal <source> <container>` — записать контейнер (можно с каркасом);
- `open <container> <target>` — прочитать контейнер в файл.

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `-p`, `--password` | обязателен | Пароль вывода ключа |
| `-c`, `--corpus` | нет | Путь корпуса обманки |
| `-f`, `--frame` | `none` | Каркас контейнера (команда `seal`): `none`, `jpeg`, `mp3`, `pe`, `elf` |
| `-d`, `--decoy` | нет | Путь файла-обманки для каркаса |
| `-h`, `--help` | — | Вывести справку |

```bash
# Архивы
./samples/cryptography/cryptography-tool --password secret pack ./src-dir archive.bin
./samples/cryptography/cryptography-tool --password secret unpack archive.bin ./out-dir

# Контейнер без каркаса
./samples/cryptography/cryptography-tool -p secret seal ./payload.bin container.bin
./samples/cryptography/cryptography-tool -p secret open container.bin ./payload-out.bin

# Все виды каркаса
for f in none jpeg mp3 pe elf; do
    ./samples/cryptography/cryptography-tool --password secret --frame "$f" \
        seal ./payload.bin "container-$f.bin"
    ./samples/cryptography/cryptography-tool --password secret \
        open "container-$f.bin" "payload-$f.bin"
done

# Корпус обманки и файл-обманка
./samples/cryptography/cryptography-tool -p secret -c ./corpus -d ./cover.jpg \
    -f jpeg seal ./payload.bin container.bin

./samples/cryptography/cryptography-tool --help
```

### cryptography-honey — сборка корпуса обманки и запись/чтение контейнера

Единственный параметр — необязательный позиционный путь к каталогу корпуса
обманки; без него корпус генерируется автоматически.

```bash
./samples/cryptography/cryptography-honey
./samples/cryptography/cryptography-honey ./corpus-dir
```

Остальные сэмплы `cryptography-*` (`cryptography-archive`, `cryptography-crypto`,
`cryptography-hash`, `cryptography-signature`) параметров не имеют.

---

## sys

### sys-procre — резолвер процессов

Один необязательный позиционный довод — PID процесса.

```bash
./samples/sys/sys-procre          # информация о текущем процессе/проекте
./samples/sys/sys-procre $$       # информация о текущей оболочке
./samples/sys/sys-procre 1        # информация о процессе PID 1
```

Остальные `sys-*` (`sys-date`, `sys-fiber`, `sys-filesystem`) параметров не
имеют.

---

## args

### args — демонстрация модуля args

| Параметр | Значение по умолчанию | Описание |
|---|---|---|
| `-v`, `--verbose` | выкл. | Подробный вывод в журнал |
| `-c`, `--config FILE` | нет | Файл настроек; формат определяется расширением (`.json`, `.yaml`, `.toml`, `.ini`, `.xml`) |
| `-p`, `--port PORT` | обязателен | Порт службы |

Сэмпл также читает переменные окружения с приставкой `AWH`
(`AWH_PORT`, `AWH_VERBOSE`, `AWH_CONFIG`). Старшинство источников:
`CLI > окружение > файл` (при отсутствии параметра `port` вызывается
`verify()` и печатается справка/usage).

```bash
# Явные параметры
./samples/args/args --port 8080
./samples/args/args --port 8080 --verbose
./samples/args/args -p 8080 -v

# Переменные окружения
AWH_PORT=9090 ./samples/args/args
AWH_PORT=9090 AWH_VERBOSE=1 ./samples/args/args

# Файл настроек (JSON)
printf '{"port": 8443, "verbose": true}\n' > /tmp/args.json
./samples/args/args --config /tmp/args.json

# Другие форматы: YAML, TOML, INI, XML
printf 'port: 8443\nverbose: true\n' > /tmp/args.yaml
printf 'port = 8443\nverbose = true\n' > /tmp/args.toml
printf 'port=8443\nverbose=true\n' > /tmp/args.ini
printf '<config><port>8443</port><verbose>true</verbose></config>\n' > /tmp/args.xml
./samples/args/args --config /tmp/args.yaml
./samples/args/args --config /tmp/args.toml
./samples/args/args --config /tmp/args.ini
./samples/args/args --config /tmp/args.xml

# Приоритет: файл < окружение < командная строка
AWH_PORT=9090 ./samples/args/args --config /tmp/args.json --port 7070 --verbose
```

---

## Сэмплы без параметров

Большинство сэмплов репозитория параметров не имеют и запускаются без доводов
из каталога `build`. Например:

```bash
./samples/unit/unit-dns
./samples/unit/unit-ntp
./samples/client/client-web-proxy
./samples/client/client-web-multi
./samples/client/client-websocket-proxy
./samples/server/server-web
./samples/server/server-websocket
./samples/proto/proto-socks5
./samples/codec/abc/codec-abc-document
```

Их назначение и ожидаемые результаты описаны в комментариях к исходникам
(`sample/**/*.cpp`) и в корневом `README.md`.
