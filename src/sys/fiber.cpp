/**
 * @file fiber.cpp
 * @date 2026-08-26
 *
 * @license{LicenseRef-AWH-1.0}
 *
 * @author Yuriy Lobarev
 *
 * @telegram{forman}
 * @phone{+7 (910) 983-95-90}
 *
 * @email forman@anyks.com
 * @site https://anyks.com
 *
 * @brief Файл реализации модуля волокон
 *
 * @details Подкладок три, и выбираются они по системе:
 *          - ucontext: macOS, FreeBSD, DragonFly, NetBSD, Solaris, illumos, Linux
 *          - родные волокна: MS Windows
 *          - свой переключатель стека: OpenBSD, где ucontext удалён из системы вовсе.
 *
 * @note На процессоре Эльбрус ветвь ucontext идёт своим вызовом: `makecontext`
 *       у тамошней glibc нет, вместо неё `makecontext_e2k`, выделяющая волокну ещё
 *       и аппаратные стеки. Снимает их ядро само вместе со стеком волокна - почему
 *       парная ей `freecontext_e2k` не зовётся, сказано при уничтожении волокна
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Если операционной системой является macOS
 */
#if defined(__APPLE__)
	/**
	 * Если признак стека системой не заведён, обходимся без него
	 */
	#if !defined(_XOPEN_SOURCE)
		/**
		 * Отпираем ucontext: у macOS они помечены устаревшими и без этого не видны
		 */
		#define _XOPEN_SOURCE 700
	#endif
	/**
	 * @brief Возвращаем расширения BSD
	 *
	 * @warning Отпирание строгого POSIX выше прячет MAP_ANON ВМЕСТЕ с MAP_ANONYMOUS,
	 *          и отображение безымянной памяти становится недоступно вовсе
	 */
	#if !defined(_DARWIN_C_SOURCE)
		/**
		 * Возвращаем расширения BSD
		 */
		#define _DARWIN_C_SOURCE 1
	#endif
#endif

/**
 * Стандартные модули
 */
#include <new>
#include <cerrno>
#include <cstring>
#include <utility>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/sys/fiber.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Если операционной системой является macOS
 *
 * @note Функции ucontext помечены там устаревшими с версии 10.6 и предупреждают о
 *       себе на каждом вызове. Замены им у системы нет: обещанной заменой считаются
 *       потоки, а нам нужно ровно обратное - переключение стека БЕЗ потоков.
 *       Предупреждение потому и снимается здесь целиком, а не правкой по месту
 */
#if defined(__APPLE__)
	/**
	 * Добавляем в стек предупреждений о вызове устаревшей функции
	 */
	#pragma clang diagnostic push
	/**
	 * Игнорируем предупреждение о вызове устаревшей функции
	 */
	#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif

/**
 * Если операционной системой является Linux
 */
#if defined(__linux__)
	/**
	 * Заголовок этот заводит признак __GLIBC__, если стандартной библиотекой служит
	 * glibc, и НЕ заводит его у musl. Нужен он выбору подкладки ниже, где наличие
	 * ucontext выясняется по библиотеке, а не по названию системы
	 */
	#include <features.h>
#endif

/**
 * Выбираем подкладку переключения стека
 */
#if defined(AWH_FIBER_FORCE_ASM)
	/**
	 * Подкладка выбрана принудительно: своим переключателем стека
	 */
	#define AWH_FIBER_ASM 1
/**
 * Если операционной системой является MS Windows
 */
#elif defined(_WIN32) || defined(_WIN64)
	/**
	 * Подкладкой служат родные волокна системы
	 */
	#define AWH_FIBER_WINAPI 1

	/**
	 * @warning Подключать <windows.h> напрямую нельзя: rpcndr.h заводит собственный
	 *          typedef byte, и при уже подключённом <cstddef> обращение к byte
	 *          становится двусмысленным — сборка у MinGW рассыпается прямо в заголовках
	 *          системы. Посредник win32.hpp ставит WIN32_LEAN_AND_MEAN, NOMINMAX
	 *          и порядок winsock2.h → windows.h за нас
	 *
	 */
	#include "../../include/sys/macro/win32.hpp"
/**
 * Если операционной системой является OpenBSD
 */
#elif defined(__OpenBSD__)
	/**
	 * У OpenBSD ucontext удалён из системы: заголовка нет вовсе,
	 * и переключать стек приходится самим
	 */
	#define AWH_FIBER_ASM 1
/**
 * @brief Если операционной системой является DragonFly, а набор команд свой переключатель несёт
 *
 * @warning У DragonFly `makecontext` МОЛЧА отказывает при стеке меньше MINSIGSTKSZ
 *          (8192 октета, `sys/signal.h`): управление возвращается, а обстановка
 *          остаётся неподготовленной - указатель стека в ней от зовущей стороны,
 *          вход волокна не выставлен. Возврата об отказе у `makecontext` нет, она
 *          `void`; `swapcontext` после этого отвечает -1, и errno при этом НОЛЬ,
 *          то есть и по нему причину не назвать. Замерено щупом на стенде
 *          DragonFly 6.4: при 4096 октетах тело волокна не исполняется, при 8192
 *          и выше исполняется, страж и TLS на исход не влияют
 *
 * @note Порог этот вверх НЕ кругляется: заказчик считает стек под свою работу, а
 *       страж отводится СВЕРХ заказанного, и заказ «ровно одна страница» законен.
 *       Своему переключателю он впору - на x86-64 подготовка кладёт 64 октета
 *       (выравнивание, адрес входа, шесть сберегаемых регистров), на ARM64 -
 *       двадцать регистров со входом в x30
 *
 * @note Набор команд ограждён тем же перечнем, что несёт сам переключатель: за
 *       его пределами выбор остаётся за ucontext, и отказ там будет честным
 *       следствием отсутствия подкладки, а не молчаливой подменой
 *
 */
#elif defined(__DragonFly__) && (defined(__x86_64__) || defined(__aarch64__))
	/**
	 * Подкладкой служит свой переключатель стека: порога MINSIGSTKSZ у него нет
	 */
	#define AWH_FIBER_ASM 1
/**
 * @brief Если стандартной библиотекой служит не glibc, а набор команд свой переключатель несёт
 *
 * @warning Судить о наличии ucontext по НАЗВАНИЮ СИСТЕМЫ нельзя. У musl заголовок
 *          <ucontext.h> на месте и объявления в нём есть, а самих getcontext,
 *          makecontext и swapcontext в библиотеке НЕТ - они оттуда удалены. Выбор по
 *          названию системы давал сборку, проходящую компиляцию и валящуюся
 *          связыванием: "undefined reference to getcontext". Найдено опытом на стенде
 *          OpenWRT 25.12.5 (musl, ядро 6.12), где Linux шёл ветвью ucontext.
 *
 * @note Признак __GLIBC__ заводится заголовком <features.h> выше. У musl он не
 *       заводится, у bionic тоже - и обеим библиотекам своя подкладка подходит
 *
 * @note Наборы команд перечислены те же, что несёт сам переключатель ниже: за их
 *       пределами выбор остаётся за ucontext, и отказ связывания там будет честным
 *       следствием отсутствия подкладки, а не молчаливой подменой
 *
 */
#elif defined(__linux__) && !defined(__GLIBC__) && (defined(__x86_64__) || defined(__aarch64__))
	/**
	 * Подкладкой служит свой переключатель стека
	 */
	#define AWH_FIBER_ASM 1
/**
 * Если операционной системой является Linux, FreeBSD, NetBSD, Solaris или illumos
 */
#else
	/**
	 * Подкладкой служит ucontext
	 */
	#define AWH_FIBER_UCONTEXT 1

	/**
	 * Системный заголовочный файл
	 */
	#include <ucontext.h>
#endif

/**
 * Если операционной системой является не MS Windows
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * @brief Системные заголовочные файлы
	 *
	 * @note `unistd.h` нужен `sysconf`, которым спрашивается размер страницы для
	 *       стража стека волокна: на части систем он приходил попутно, а Solaris
	 *       его не даёт
	 *
	 */
	#include <unistd.h>
	#include <sys/mman.h>

	/**
	 * @brief Если признак стека системой не заведён, обходимся без него
	 *
	 * @warning У OpenBSD признак этот ОБЯЗАТЕЛЕН: память без него стеком быть не
	 *          вправе, и переход на неё валит процесс немедленно. Проверено опытом
	 *          на стенде: обычная память из кучи давала отказ сегментации на первом
	 *          же переходе в волокно
	 *
	 */
	#if !defined(MAP_STACK)
		/**
		 * Признак стека
		 */
		#define MAP_STACK 0
	#endif
	/**
	 * Если признак безымянного отображения назван по-иному
	 */
	#if !defined(MAP_ANON) && defined(MAP_ANONYMOUS)
		/**
		 * Признак безымянного отображения
		 */
		#define MAP_ANON MAP_ANONYMOUS
	#endif
#endif

/**
 * @brief Инкапсулируем статические функции в пространство имён awh
 *
 */
namespace awh {
	/**
	 * Если подкладкой служит свой переключатель стека
	 */
	#if defined(AWH_FIBER_ASM)
		/**
		 * @brief Функция входа волокна, зовётся переключателем по первому переходу
		 *
		 */
		extern "C" void __awh_fiber_start__(void) noexcept;
		/**
		 * @brief Функция переключения стека
		 *
		 * @details Сохраняются только те регистры, которые обязан сберечь вызываемый:
		 *          прочие вызывающая сторона сберегла сама, ещё до входа сюда. Возврат
		 *          в конце снимает со стека адрес, положенный туда при подготовке, - им
		 *          и делается первый переход в волокно.
		 *
		 * @param from куда сложить указатель стека покидаемой стороны
		 * @param to   указатель стека стороны, на которую выполняется переход
		 *
		 */
		extern "C" void __awh_fiber_swap__(void ** from, void * to);

		/**
		 * Если набором команд является x86-64
		 */
		#if defined(__x86_64__)
			/**
			 * Переключатель стека для x86-64
			 */
			__asm__(
				".text\n"
				".globl __awh_fiber_swap__\n"
				".globl ___awh_fiber_swap__\n"
				"__awh_fiber_swap__:\n"
				"___awh_fiber_swap__:\n"
				"	pushq %rbp\n"
				"	pushq %rbx\n"
				"	pushq %r12\n"
				"	pushq %r13\n"
				"	pushq %r14\n"
				"	pushq %r15\n"
				"	movq %rsp, (%rdi)\n"
				"	movq %rsi, %rsp\n"
				"	popq %r15\n"
				"	popq %r14\n"
				"	popq %r13\n"
				"	popq %r12\n"
				"	popq %rbx\n"
				"	popq %rbp\n"
				"	ret\n"
			);
		/**
		 * Если набором команд является ARM64
		 */
		#elif defined(__aarch64__)
			/**
			 * Переключатель стека для ARM64
			 */
			__asm__(
				".text\n"
				".globl __awh_fiber_swap__\n"
				".globl ___awh_fiber_swap__\n"
				"__awh_fiber_swap__:\n"
				"___awh_fiber_swap__:\n"
				"	sub sp, sp, #160\n"
				"	stp x19, x20, [sp, #0]\n"
				"	stp x21, x22, [sp, #16]\n"
				"	stp x23, x24, [sp, #32]\n"
				"	stp x25, x26, [sp, #48]\n"
				"	stp x27, x28, [sp, #64]\n"
				"	stp x29, x30, [sp, #80]\n"
				"	stp d8,  d9,  [sp, #96]\n"
				"	stp d10, d11, [sp, #112]\n"
				"	stp d12, d13, [sp, #128]\n"
				"	stp d14, d15, [sp, #144]\n"
				"	mov x2, sp\n"
				"	str x2, [x0]\n"
				"	mov sp, x1\n"
				"	ldp x19, x20, [sp, #0]\n"
				"	ldp x21, x22, [sp, #16]\n"
				"	ldp x23, x24, [sp, #32]\n"
				"	ldp x25, x26, [sp, #48]\n"
				"	ldp x27, x28, [sp, #64]\n"
				"	ldp x29, x30, [sp, #80]\n"
				"	ldp d8,  d9,  [sp, #96]\n"
				"	ldp d10, d11, [sp, #112]\n"
				"	ldp d12, d13, [sp, #128]\n"
				"	ldp d14, d15, [sp, #144]\n"
				"	add sp, sp, #160\n"
				"	ret\n"
			);
		#endif
	#endif

	/**
	 * @brief Класс контекста волокна
	 *
	 */
	class fiber::Context {
		public:
			/**
			 * @brief Признак роспуска волокна
			 *
			 * @note Указателя на журнал контекст НЕ хранит намеренно: уничтожение идёт
			 *       при сносе того, чему волокно принадлежало, и журнал к тому мигу
			 *       бывает снесён раньше волокна. Журнал нужен только на заведении,
			 *       и живёт он ровно столько - доводом, а не полем.
			 */
			bool dismissed;
		public:
			// Размер стека волокна
			size_t size;
		public:
			// Состояние волокна
			fiber::state_t state;
		public:
			// Функция, выполняемая волокном
			fiber::task_t task;
		public:
			/**
			 * Если подкладкой служит ucontext
			 */
			#if defined(AWH_FIBER_UCONTEXT)
				// Обстановка стороны, разбудившей волокно
				::ucontext_t caller;
				// Обстановка волокна
				::ucontext_t context;
			/**
			 * Если подкладкой служат родные волокна системы
			 */
			#elif defined(AWH_FIBER_WINAPI)
				// Волокно системы
				LPVOID handle;
				// Волокно стороны, разбудившей это волокно
				LPVOID caller;
			/**
			 * Если подкладкой служит свой переключатель стека
			 */
			#elif defined(AWH_FIBER_ASM)
				// Указатель стека волокна
				void * handle;
				// Указатель стека стороны, разбудившей волокно
				void * caller;
			#endif
		public:
			// Стек волокна
			char * stack;
		public:
			/**
			 * Если подкладкой служит ucontext
			 */
			#if defined(AWH_FIBER_UCONTEXT)
				/**
				 * @brief Конструктор структуры контекста разбора и сборки
				 *
				 */
				explicit Context() noexcept :
				 dismissed(false), size(0), 
				 state(fiber::state_t::NONE),
				 task(nullptr), stack(nullptr) {}
			/**
			 * Если подкладкой служит ucontext
			 */
			#elif defined(AWH_FIBER_WINAPI)
				/**
				 * @brief Конструктор структуры контекста разбора и сборки
				 *
				 */
				explicit Context() noexcept :
				 dismissed(false), size(0),
				 state(fiber::state_t::NONE),
				 task(nullptr), handle(nullptr),
				 caller(nullptr), stack(nullptr) {}
			/**
			 * Если подкладкой служит свой переключатель стека
			 */
			#elif defined(AWH_FIBER_ASM)
				/**
				 * @brief Конструктор структуры контекста разбора и сборки
				 *
				 */
				explicit Context() noexcept :
				 dismissed(false), size(0),
				 state(fiber::state_t::NONE),
				 task(nullptr), handle(nullptr),
				 caller(nullptr), stack(nullptr) {}
			#endif
	};

	/**
	 * Волокно, в котором идёт выполнение, своё у каждого потока
	 */
	static thread_local fiber::ctx_t * __awh_fiber_current__ = nullptr;

	/**
	 * Если подкладкой служат родные волокна системы
	 */
	#if defined(AWH_FIBER_WINAPI)
		/**
		 * @brief Функция обращения потока в волокно
		 *
		 * @details Родные волокна MS Windows переключаются только между волокнами: обычный поток
		 *          волокном не является, GetCurrentFiber() отдаёт для него мусор из области
		 *          потока, а SwitchToFiber() из него не определён вовсе. Замерено на стенде
		 *          Windows 10 x86-64: без обращения потока проверка падала с нарушением доступа
		 *          на первом же пробуждении.
		 *
		 * @warning Обратно поток не обращается намеренно: волокном он остаётся до своего конца.
		 *          Обращение туда и обратно на каждом пробуждении стоило бы двух переходов в
		 *          ядро, а вреда от того, что поток остался волокном, нет
		 *
		 */
		static __AWH_INLINE__ void __awh_fiber_thread__() noexcept {
			// Если поток волокном ещё не является
			if(!::IsThreadAFiber())
				// Обращаем поток в волокно
				::ConvertThreadToFiber(nullptr);
		}
	#endif

	/**
	 * @brief Функция выполнения работы волокна
	 *
	 * @param fiber волокно, работу которого следует выполнить
	 *
	 */
	static __AWH_INLINE__ void __awh_fiber_body__(fiber::ctx_t * fiber) noexcept {
		// Если работа волокна задана
		if(fiber->task != nullptr)
			// Выполняем работу волокна
			fiber->task();
		// Отмечаем волокно доработавшим
		fiber->state = fiber::state_t::FINISHED;
		// Снимаем отметку о текущем волокне
		__awh_fiber_current__ = nullptr;
	}

	/**
	 * Если подкладкой служит ucontext
	 */
	#if defined(AWH_FIBER_UCONTEXT)
		/**
		 * @brief Функция входа волокна
		 *
		 */
		static __AWH_INLINE__ void __awh_fiber_trampoline__() noexcept {
			// Получаем волокно, в котором идёт выполнение
			fiber::ctx_t * fiber = __awh_fiber_current__;
			// Выполняем работу волокна
			__awh_fiber_body__(fiber);
			// Возвращаем управление разбудившей стороне НАВСЕГДА
			::setcontext(&fiber->caller);
		}
	/**
	 * Если подкладкой служат родные волокна системы
	 */
	#elif defined(AWH_FIBER_WINAPI)
		/**
		 * @brief Функция входа волокна
		 *
		 * @param param волокно, работу которого следует выполнить
		 *
		 */
		static __AWH_INLINE__ VOID CALLBACK __awh_fiber_trampoline__(LPVOID param){
			// Получаем волокно
			fiber::ctx_t * fiber = reinterpret_cast <fiber::ctx_t *> (param);
			// Выполняем работу волокна
			__awh_fiber_body__(fiber);
			// Возвращаем управление разбудившей стороне НАВСЕГДА
			::SwitchToFiber(fiber->caller);
		}
	/**
	 * Если подкладкой служит свой переключатель стека
	 */
	#elif defined(AWH_FIBER_ASM)
		/**
		 * @brief Функция входа волокна, зовётся переключателем по первому переходу
		 *
		 */
		extern "C" void __awh_fiber_start__(void) noexcept {
			// Получаем волокно, в котором идёт выполнение
			fiber::ctx_t * fiber = __awh_fiber_current__;
			// Выполняем работу волокна
			__awh_fiber_body__(fiber);
			// Место под указатель стека, который больше не понадобится
			void * finished = nullptr;
			// Возвращаем управление разбудившей стороне НАВСЕГДА
			__awh_fiber_swap__(&finished, fiber->caller);
		}

		/**
		 * @brief Функция подготовки стека волокна к первому переходу
		 *
		 * @details Переключатель заканчивается возвратом, и возврат этот обязан увести
		 *          управление во вход волокна. Значит на стек кладутся: адрес входа, а
		 *          под ним - место под сберегаемые регистры, которые переключатель снимет.
		 *
		 * @note Выравнивание: у x86-64 указатель стека при входе в функцию обязан быть
		 *       сравним с восемью по модулю шестнадцати - оттого над адресом входа
		 *       оставляется ещё восемь октетов пустоты
		 *
		 * @param top вершина стека волокна
		 * @return    указатель стека, готовый к первому переходу
		 *
		 */
		static __AWH_INLINE__ void * __awh_fiber_prepare__(char * top) noexcept {
			/**
			 * Если набором команд является x86-64
			 */
			#if defined(__x86_64__)
				// Количество сберегаемых регистров: rbp, rbx, r12, r13, r14, r15
				constexpr size_t registers = 6;
				// Оставляем восемь октетов пустоты ради выравнивания
				top -= sizeof(void *);
			/**
			 * Если набором команд является ARM64
			 */
			#elif defined(__aarch64__)
				// Количество сберегаемых регистров: x19..x30 и d8..d15
				constexpr size_t registers = 20;
			/**
			 * Если набор команд не поддержан
			 */
			#else
				// Сберегать нечего: подкладка для этого набора команд не заведена
				constexpr size_t registers = 0;
			#endif
			// Указатель стека волокна
			void ** result = reinterpret_cast <void **> (top);
			/**
			 * Если набором команд является x86-64
			 */
			#if defined(__x86_64__)
				// Кладём адрес входа волокна: его снимет возврат переключателя
				*(--result) = reinterpret_cast <void *> (&__awh_fiber_start__);
			#endif
			/**
			 * Отводим место под сберегаемые регистры
			 */
			for(size_t i = 0; i < registers; i++)
				// Обнуляем очередной сберегаемый регистр
				*(--result) = nullptr;
			/**
			 * Если набором команд является ARM64
			 */
			#if defined(__aarch64__)
				// Кладём адрес входа волокна полем x30: возврат уводит управление по нему
				result[11] = reinterpret_cast <void *> (&__awh_fiber_start__);
			#endif
			// Выводим указатель стека, готовый к первому переходу
			return reinterpret_cast <void *> (result);
		}
	#endif

	/**
	 * @brief Если операционной системой является не MS Windows
	 *
	 * @note Ограда обязательна: `sysconf` берётся из `unistd.h`, а тот подключается
	 *       под этим же условием. Обращений к посреднику у MS Windows нет вовсе -
	 *       стек волокну там отводит сама система, и все четыре его вызова стоят в
	 *       ветвях `mmap`/`munmap`
	 *
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		/**
		 * @brief Функция получения размера страницы памяти
		 *
		 * @details Размер нужен стражу стека волокна: закрывать обращением наотрез система
		 *          умеет лишь целыми страницами, а размер их у систем разный - 4 КБ у
		 *          x86-64, 16 КБ у Apple Silicon.
		 *
		 * @note Спрашивается у системы ОДИН раз за процесс: в пределах процесса он
		 *       неизменен, а `sysconf` - вызов не из дешёвых
		 *
		 * @return размер страницы памяти в октетах
		 *
		 */
		static __AWH_INLINE__ size_t __awh_fiber_page__() noexcept {
			// Размер страницы памяти, спрошенный у системы однажды
			static const size_t result = static_cast <size_t> (::sysconf(_SC_PAGESIZE));
			// Выводим размер страницы памяти
			return result;
		}
	#endif
	/**
	 * @brief Функция заведения волокна
	 *
	 * @note Принудительной подстановки здесь нет намеренно: в ветви ucontext ниже
	 *       зовётся `getcontext`, который GCC считает возвращающим дважды и встраивать
	 *       в помеченную `always_inline` функцию отказывается наотрез - отказ этот
	 *       ошибкой сборки на любой ступени оптимизации, вплоть до `-O0`
	 *
	 * @param task функция, выполняемая волокном
	 * @param size размер стека волокна в октетах
	 * @return     заведённое волокно, либо nullptr при отказе
	 *
	 */
	static fiber::ctx_t * __awh_spawn__(fiber::task_t && task, const size_t size) noexcept {
		// Если работа волокна не задана, заводить нечего
		if(task == nullptr){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Fiber cannot be spawned without a task", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Fiber cannot be spawned without a task", log::flag_t::WARNING);
			#endif
			// Выводим пустой результат
			return nullptr;
		}
		// Заводим волокно
		fiber::ctx_t * result = new (std::nothrow) fiber::ctx_t();
		// Если волокно завести не удалось
		if(result == nullptr){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Fiber object cannot be allocated", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Fiber object cannot be allocated", log::flag_t::CRITICAL);
			#endif
			// Выводим пустой результат
			return nullptr;
		}
		// Запоминаем размер стека волокна
		result->size = size;
		// Запоминаем работу волокна
		result->task = ::move(task);
		/**
		 * Если операционной системой является MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Стек волокну отводит сама система
			result->stack = nullptr;
		/**
		 * Если операционной системой является не MS Windows
		 */
		#else
			/**
			 * @brief Отводим память под стек волокна отображением
			 *
			 * @warning Обычная память из кучи стеком быть не вправе у OpenBSD: там
			 *          отображение обязано нести признак MAP_STACK
			 */
			void * memory = ::mmap(nullptr, (size + __awh_fiber_page__()), (PROT_READ | PROT_WRITE), (MAP_PRIVATE | MAP_ANON | MAP_STACK), -1, 0);
			// Если память под стек отвести не удалось
			if(memory == MAP_FAILED){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Fiber stack of %zu bytes cannot be mapped", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, size);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Fiber stack of %zu bytes cannot be mapped", log::flag_t::CRITICAL, size);
				#endif
				// Освобождаем волокно
				delete result;
				// Выводим пустой результат
				return nullptr;
			}
			/**
			 * @brief Закрываем НИЖНЮЮ страницу отображения обращением наотрез
			 *
			 * @warning Без неё срыв стека волокна уходит в соседнее отображение МОЛЧА:
			 *          стек растёт вниз, за нижней границей лежит чужая память, и порча
			 *          её ничем себя не выдаёт - ни отказом, ни сигналом. Со стражем же
			 *          срыв даёт `SIGSEGV` в самой первой команде за границей, а модуль
			 *          сигналов держит запасной стек ровно ради такого случая и доносит
			 *          адрес обращения
			 *
			 * @note Страж отводится СВЕРХ заказанного размера, а не из него: заказчик
			 *       считал размер под свою работу, и молча урезать его нельзя
			 *
			 * @note Отказ `mprotect` уничтожающим не считается - волокно без стража
			 *       работает ровно так же, как работало прежде, - но в журнал заносится
			 */
			if(::mprotect(memory, __awh_fiber_page__(), PROT_NONE) != 0)
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем предупреждение в лог
					log::debug("Fiber stack guard page cannot be protected: %s", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING, ::strerror(errno));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем предупреждение в лог
					log::print("Fiber stack guard page cannot be protected: %s", log::flag_t::WARNING, ::strerror(errno));
				#endif
			// Запоминаем стек волокна, начиная его ЗА стражем
			result->stack = (reinterpret_cast <char *> (memory) + __awh_fiber_page__());
		#endif
		/**
		 * Если подкладкой служит ucontext
		 */
		#if defined(AWH_FIBER_UCONTEXT)
			// Снимаем обстановку волокна
			::getcontext(&result->context);
			// Возврата по завершении нет: вход волокна уводит управление сам
			result->context.uc_link = nullptr;
			// Устанавливаем размер стека волокна
			result->context.uc_stack.ss_size = size;
			// Устанавливаем стек волокна
			result->context.uc_stack.ss_sp = result->stack;
			/**
			 * @brief Если архитектурой процессора является Эльбрус
			 *
			 * @details Кроме стека, отведённого нами, у e2k есть АППАРАТНЫЕ стеки -
			 *          процедурный и стек связующей информации. Их выделяет система,
			 *          и выделить их может не суметь, оттого вместо `makecontext`
			 *          там `makecontext_e2k`, отвечающая исходом. Обычной
			 *          `makecontext` у glibc Эльбруса нет вовсе: вызов её давал бы
			 *          отказ связывания.
			 *
			 * @warning Отказ здесь обязан снимать и отображение стека: волокно не
			 *          завелось, и держать его память некому
			 *
			 */
			#if defined(__e2k__)
				// Если аппаратные стеки волокна выделить не удалось
				if(::makecontext_e2k(&result->context, reinterpret_cast <void (*)(void)> (&__awh_fiber_trampoline__), 0) != 0){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Fiber hardware stacks cannot be allocated: %s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, ::strerror(errno));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Fiber hardware stacks cannot be allocated: %s", log::flag_t::CRITICAL, ::strerror(errno));
					#endif
					// Снимаем отображение стека волокна вместе со стражем
					::munmap((result->stack - __awh_fiber_page__()), (result->size + __awh_fiber_page__()));
					// Освобождаем волокно
					delete result;
					// Выводим пустой результат
					return nullptr;
				}
			/**
			 * Если архитектурой процессора является любая другая
			 */
			#else
				// Устанавливаем вход волокна
				::makecontext(&result->context, reinterpret_cast <void (*)(void)> (&__awh_fiber_trampoline__), 0);
			#endif
		/**
		 * Если подкладкой служат родные волокна системы
		 */
		#elif defined(AWH_FIBER_WINAPI)
			// Заводим волокно системы
			result->handle = ::CreateFiber(size, &__awh_fiber_trampoline__, result);
			// Если волокно системы завести не удалось
			if(result->handle == nullptr){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("System fiber cannot be created", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("System fiber cannot be created", log::flag_t::CRITICAL);
				#endif
				// Освобождаем волокно
				delete result;
				// Выводим пустой результат
				return nullptr;
			}
		/**
		 * Если подкладкой служит свой переключатель стека
		 */
		#elif defined(AWH_FIBER_ASM)
			// Получаем вершину стека волокна
			char * top = (result->stack + size);
			// Выравниваем вершину стека по шестнадцати октетам
			top = reinterpret_cast <char *> (reinterpret_cast <uintptr_t> (top) & ~static_cast <uintptr_t> (15));
			// Готовим стек волокна к первому переходу
			result->handle = __awh_fiber_prepare__(top);
		#endif
		// Отмечаем волокно спящим: работа его начнётся первым пробуждением
		result->state = fiber::state_t::SUSPENDED;
		// Выводим заведённое волокно
		return result;
	}
};

/**
 * @brief Функция усыпления текущего волокна
 *
 */
void awh::fiber::yield() noexcept {
	// Получаем волокно, в котором идёт выполнение
	ctx_t * fiber = __awh_fiber_current__;
	// Если выполнение идёт вне волокна, усыплять нечего
	if(fiber == nullptr)
		// Выходим, так как вызов сделан вне волокна
		return;
	// Отмечаем волокно спящим
	fiber->state = state_t::SUSPENDED;
	/**
	 * Если подкладкой служит ucontext
	 */
	#if defined(AWH_FIBER_UCONTEXT)
		// Возвращаем управление разбудившей стороне
		::swapcontext(&fiber->context, &fiber->caller);
	/**
	 * Если подкладкой служат родные волокна системы
	 */
	#elif defined(AWH_FIBER_WINAPI)
		// Возвращаем управление разбудившей стороне
		::SwitchToFiber(fiber->caller);
	/**
	 * Если подкладкой служит свой переключатель стека
	 */
	#elif defined(AWH_FIBER_ASM)
		// Возвращаем управление разбудившей стороне
		__awh_fiber_swap__(&fiber->handle, fiber->caller);
	#endif
	// Отмечаем волокно выполняющимся: сюда управление попадает уже после пробуждения
	fiber->state = state_t::RUNNING;
	// Возвращаем отметку о текущем волокне
	__awh_fiber_current__ = fiber;
}
/**
 * @brief Функция пробуждения волокна
 *
 * @param fiber волокно для пробуждения
 * @return      результат пробуждения
 *
 */
bool awh::fiber::resume(ctx_t * fiber) noexcept {
	// Если волокна нет, либо оно уже доработало, либо уже выполняется
	if((fiber == nullptr) || (fiber->state == state_t::FINISHED) || (fiber->state == state_t::RUNNING))
		// Сообщаем, что будить нечего
		return false;
	/**
	 * @brief Если подкладкой служит ucontext
	 *
	 * @note Состояние запоминается ДО отметки «выполняется», а не после неё: ниже
	 *       волокно переводится в RUNNING, и снятый там снимок был бы самим RUNNING.
	 *       Отказ перехода обязан вернуть волокно в то состояние, в котором оно было
	 *       до пробуждения - спящим, а не выполняющимся
	 *
	 */
	#if defined(AWH_FIBER_UCONTEXT)
		// Запоминаем состояние волокна до пробуждения
		const state_t before = fiber->state;
	#endif
	// Запоминаем волокно, из которого идёт пробуждение
	ctx_t * previous = __awh_fiber_current__;
	// Отмечаем волокно выполняющимся
	fiber->state = state_t::RUNNING;
	// Отмечаем волокно текущим
	__awh_fiber_current__ = fiber;
	/**
	 * Если подкладкой служит ucontext
	 */
	#if defined(AWH_FIBER_UCONTEXT)
		/**
		 * @brief Переходим в волокно, сложив обстановку разбудившей стороны
		 *
		 * @warning Возврат `swapcontext` ОБЯЗАН быть прочитан. Отказ его не редкость:
		 *          у DragonFly `makecontext` молча отказывает при стеке меньше
		 *          MINSIGSTKSZ и оставляет обстановку неподготовленной (см. выбор
		 *          подкладки выше). Без чтения возврата пробуждение выдавалось за
		 *          состоявшееся, а тело волокна не исполнялось вовсе
		 *
		 * @note errno на таком отказе бывает НУЛЁМ, потому в запись он не идёт:
		 *       причина, которую можно назвать, - размер заказанного стека
		 *
		 */
		if(::swapcontext(&fiber->caller, &fiber->context) != 0){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Fiber stack of %zu bytes cannot be switched to", __PRETTY_FUNCTION__, {fiber}, log::flag_t::CRITICAL, fiber->size);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Fiber stack of %zu bytes cannot be switched to", log::flag_t::CRITICAL, fiber->size);
			#endif
			// Возвращаем прежнее текущее волокно
			__awh_fiber_current__ = previous;
			/**
			 * @brief Возвращаем волокно в состояние, в котором оно было до пробуждения
			 *
			 * @warning Оставлять его выполняющимся НЕЛЬЗЯ: переход не состоялся, тело
			 *          не начиналось, а в RUNNING волокно не будится повторно, не
			 *          распускается и не уничтожается - оно залипало бы навсегда вместе
			 *          со своим отображением стека
			 *
			 */
			fiber->state = before;
			// Сообщаем, что пробуждение не состоялось
			return false;
		}
	/**
	 * Если подкладкой служат родные волокна системы
	 */
	#elif defined(AWH_FIBER_WINAPI)
		// Обращаем поток в волокно, иначе переходить не из чего
		__awh_fiber_thread__();
		// Запоминаем волокно разбудившей стороны
		fiber->caller = ::GetCurrentFiber();
		// Переходим в волокно
		::SwitchToFiber(fiber->handle);
	/**
	 * Если подкладкой служит свой переключатель стека
	 */
	#elif defined(AWH_FIBER_ASM)
		// Переходим в волокно, сложив указатель стека разбудившей стороны
		__awh_fiber_swap__(&fiber->caller, fiber->handle);
	#endif
	// Возвращаем прежнее текущее волокно
	__awh_fiber_current__ = previous;
	// Сообщаем, что пробуждение состоялось
	return true;
}
/**
 * @brief Функция получения признака роспуска текущего волокна
 *
 * @return признак того, что волокно распущено и обязано выйти
 *
 */
bool awh::fiber::dismissed() noexcept {
	// Выводим признак роспуска волокна, в котором идёт выполнение
	return ((__awh_fiber_current__ != nullptr) ? __awh_fiber_current__->dismissed : false);
}
/**
 * @brief Функция роспуска волокна
 *
 * @param fiber волокно для роспуска
 * @return      признак того, что волокно доработало и его дозволено уничтожить
 *
 */
bool awh::fiber::dismiss(ctx_t * fiber) noexcept {
	// Если распускать нечего
	if(fiber == nullptr)
		// Сообщаем, что уничтожать нечего
		return false;
	// Взводим признак роспуска
	fiber->dismissed = true;
	/**
	 * Выполняем разбор состояния волокна
	 */
	switch(static_cast <uint8_t> (fiber->state)){
		// Если волокно уже доработало
		case static_cast <uint8_t> (state_t::FINISHED):
		/**
		 * @brief Если волокно ещё не запускалось
		 *
		 * @note Будить его незачем: тело не начиналось, кадров нет и держать оно ничего
		 *       не может. Уничтожение такого волокна дозволено сразу.
		 *
		 * @note Через открытый API состояние это НЕДОСТИЖИМО: spawn заводит волокно
		 *       сразу спящим, а NONE остаётся лишь начальным значением конструктора.
		 *       Ветвь эта - заслон на случай будущей отложенной подготовки стека, а не
		 *       живой путь. Проверкой она не закрепляется по той же причине
		 *
		 */
		case static_cast <uint8_t> (state_t::NONE):
			// Сообщаем, что волокно дозволено уничтожить
			return true;
		/**
		 * @brief Если волокно выполняется прямо сейчас
		 *
		 * @warning Будить его отсюда НЕЛЬЗЯ: переход шёл бы в стек, на котором лежит
		 *          кадр этого самого вызова. Признак взведён, и тело выйдет само,
		 *          спросив dismissed() - но выйдет оно ПОЗЖЕ возврата отсюда
		 *
		 */
		case static_cast <uint8_t> (state_t::RUNNING):
			// Сообщаем, что уничтожать волокно пока рано
			return false;
		// Если волокно спит на своём стеке
		case static_cast <uint8_t> (state_t::SUSPENDED): {
			// Будим волокно, давая ему выйти
			fiber::resume(fiber);
			/**
			 * @brief Выводим признак того, что волокно вышло
			 *
			 * @note Тело, не спрашивающее признак роспуска, уснёт снова и останется
			 *       спящим. Ответом тогда будет отказ, и это сведения потребителю, а
			 *       не молчаливая неудача: уничтожать такое волокно по-прежнему нельзя
			 *
			 */
			return (fiber->state == state_t::FINISHED);
		}
	}
	// Сообщаем, что уничтожать волокно пока рано
	return false;
}
/**
 * @brief Функция уничтожения волокна
 *
 * @param fiber волокно для уничтожения
 * @return      результат уничтожения
 *
 */
bool awh::fiber::destroy(ctx_t * fiber) noexcept {
	// Если уничтожать нечего
	if(fiber == nullptr)
		// Сообщаем, что уничтожение не выполнено
		return false;
	/**
	 * Если волокно ещё спит, уничтожать его нельзя
	 *
	 * @warning Кадры спящего волокна не раскручены, и всё, что они держат, осталось
	 *          бы неосвобождённым: от объектов на его стеке до захваченных им ресурсов
	 *
	 */
	if(fiber->state == state_t::SUSPENDED)
		/**
		 * @brief Отказ выводится ТОЛЬКО кодом возврата
		 *
		 * @warning Писать отсюда в журнал НЕЛЬЗЯ. Уничтожение идёт при сносе того, чему
		 *          волокно принадлежало, и журнал к этому мигу бывает снесён раньше
		 *          волокна: запись отказа шла бы по снесённому объекту. Найдено это
		 *          обвалом набора, а не рассуждением. Причину звавший узнаёт вызовом
		 *          state(), а спящее волокно доводит до уничтожимого вызовом dismiss()
		 *
		 */
		return false;
	/**
	 * @brief Если волокно выполняется прямо сейчас, уничтожать его нельзя
	 *
	 * @warning Уничтожение снимает отображение стека волокна, а на этом самом стеке
	 *          лежит кадр текущего вызова: возврат пошёл бы по снятому отображению.
	 *          Отметка о текущем волокне указывала бы при этом на снесённый объект
	 *
	 * @note Достижимо это стало вместе с выводом наружу `current()`: пока указателя
	 *       на выполняющееся волокно взять было неоткуда, состояние это в уничтожение
	 *       не попадало вовсе, и проверки не требовалось
	 *
	 */
	if(fiber->state == state_t::RUNNING)
		// Сообщаем, что уничтожение не выполнено
		return false;
	/**
	 * Если подкладкой служат родные волокна системы
	 */
	#if defined(AWH_FIBER_WINAPI)
		// Если волокно системы заведено
		if(fiber->handle != nullptr)
			// Удаляем волокно системы
			::DeleteFiber(fiber->handle);
	/**
	 * Если операционной системой является не MS Windows
	 */
	#else
		/**
		 * @brief Если стек волокна отведён
		 *
		 * @note На процессоре Эльбрус аппаратные стеки волокна, выделенные
		 *       `makecontext_e2k`, ядро снимает САМО - вместе со снятием отображения
		 *       стека ниже. Парную ей `freecontext_e2k` здесь НЕ зовём намеренно, и
		 *       это решено замером на стенде Эльбрус-8С2, ядро 6.1:
		 *
		 *       - без неё: 26 934 волокна в секунду, аппаратных отображений в пике 4;
		 *       - с ней:    7 672 волокна в секунду, аппаратных отображений в пике 5 840.
		 *
		 *       Она освобождает стеки С ЗАДЕРЖКОЙ, и до того они висят отображениями:
		 *       сто тысяч волокон подряд держали их тысячами, а предел отображений на
		 *       процесс - 65 530, по два на волокно. Снятие же стека отпускает их сразу
		 *
		 */
		if(fiber->stack != nullptr)
			/**
			 * @brief Снимаем отображение стека волокна ВМЕСТЕ со стражем
			 *
			 * @warning Снимается отображение от начала СТРАЖА и на размер стека вместе с
			 *          ним. Сними мы его от `stack` и на `size`, страж остался бы висеть
			 *          страницей на волокно навсегда
			 *
			 */
			::munmap((fiber->stack - __awh_fiber_page__()), (fiber->size + __awh_fiber_page__()));
	#endif
	// Освобождаем волокно
	delete fiber;
	// Сообщаем, что уничтожение выполнено
	return true;
}
/**
 * @brief Функция получения состояния волокна
 *
 * @param fiber волокно для проверки
 * @return      состояние волокна
 *
 */
awh::fiber::state_t awh::fiber::state(const ctx_t * fiber) noexcept {
	// Выводим состояние волокна, считая несуществующее доработавшим
	return ((fiber != nullptr) ? fiber->state : state_t::FINISHED);
}
/**
 * @brief Функция получения волокна, в котором идёт выполнение
 *
 * @return волокно, либо nullptr, если выполнение идёт вне волокна
 *
 */
awh::fiber::Context * awh::fiber::current() noexcept {
	// Выводим волокно, в котором идёт выполнение
	return __awh_fiber_current__;
}
/**
 * @brief Функция заведения волокна
 *
 * @details Волокно заводится СПЯЩИМ: работа его начнётся первым пробуждением.
 *
 * @param task функция, выполняемая волокном
 * @return     заведённое волокно, либо nullptr при отказе
 *
 */
awh::fiber::Context * awh::fiber::spawn(task_t task) noexcept {
	// Выводим заведённое волокно
	return __awh_spawn__(::move(task), STACK_SIZE);
}
/**
 * @brief Функция заведения волокна
 *
 * @param task функция, выполняемая волокном
 * @param size размер стека волокна в октетах
 * @return     заведённое волокно, либо nullptr при отказе
 *
 */
awh::fiber::Context * awh::fiber::spawn(task_t task, const size_t size) noexcept {
	// Выводим заведённое волокно
	return __awh_spawn__(::move(task), size);
}

/**
 * Если операционной системой является macOS, возвращаем разбор предупреждений
 */
#if defined(__APPLE__)
	/**
	 * Возвращаем разбор предупреждений о вызове устаревшей функции
	 */
	#pragma clang diagnostic pop
#endif
