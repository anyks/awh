/**
 * @file restore.hpp
 * @date 2026-08-05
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
 * \~russian
 * @brief Заголовочный файл возврата системных макросов, подавленных заголовком suppress.hpp —
 *        восстанавливает прежние определения потребителя библиотеки
 *
 * \~english
 * @brief Header file of the restoration of the system macros suppressed by the suppress.hpp header —
 *        it restores the former definitions of the consumer of the library
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * \~russian
 * @brief Возврат имён макросов лишь когда оно было сохранено снятием
 *
 * @details gtest определяет FAILED своим макросом в уже открытой единице трансляции,
 *          и тогда парного push_macro для этого имени нет: suppress.hpp открывался
 *          очередным заголовком AWH до gtest, а restore.hpp закрывает его после.
 *          Голый pop_macro в этом случае отвечает отказом «expected unqualified-id
 *          before numeric constant» на самой строке возврата. Потому имя возвращаем
 *          лишь когда в стеке push_macro действительно что-то лежит, что видно по
 *          признаку, который suppress.hpp ставит при сохранении и снимает здесь.
 *
 * \~english
 * @brief Restoration of the FAILED name only when it was saved by the suppression
 *
 * @details gtest defines FAILED by its own macro in an already open translation unit,
 *          and then there is no paired push_macro for this name: suppress.hpp was opened
 *          by the next AWH header before gtest, and restore.hpp closes it after.
 *          A bare pop_macro in this case answers with the failure «expected unqualified-id
 *          before numeric constant» on the restoration line itself. Hence the name is
 *          restored only when the push_macro stack really holds something, which is seen
 *          by the mark that suppress.hpp sets on saving and clears here.
 *
 * \~
 */
#if defined(__AWH_MACRO_PUSHED__)
	/**
	 * \~russian
	 * @brief Возврат системных макросов, подавленных заголовком suppress.hpp
	 *
	 * @details Возвращает имена в том виде, в каком они были до снятия. Если макроса не
	 *          существовало вовсе — а на платформах, отличных от MS Windows, так и есть, —
	 *          имя остаётся несуществующим, и никакого следа пара после себя не оставляет.
	 *          Проверено опытом на MinGW64.
	 *
	 *          Возврат идёт в порядке, обратном снятию.
	 *
	 * @note Охраны от повторной инициализации у заголовка нет намеренно — по той же причине,
	 *       что и у suppress.hpp: подключений столько же, сколько снятий
	 *
	 * @warning Подключать заголовок этот следует только вслед за suppress.hpp. Возврат без
	 *          предшествующего снятия поведения не определяет
	 *
	 * \~english
	 * @brief Restoration of the system macros suppressed by the suppress.hpp header
	 *
	 * @details It brings the names back in the form they had before the removal. If a macro did not
	 *          exist at all — and on the platforms other than MS Windows that is the case —
	 *          the name stays non-existent, and the pair leaves no trace behind.
	 *          Checked by experience on MinGW64.
	 *
	 *          The restoration goes in the order reverse to the removal.
	 *
	 * @note The header has no guard against repeated initialisation deliberately — for the same reason
	 *       as suppress.hpp: there are as many includes as removals
	 *
	 * @warning This header should be included only after suppress.hpp. A restoration without
	 *          a preceding removal leaves the behaviour undefined
	 *
	 * \~
	 */
	#pragma pop_macro("CS")
	#pragma pop_macro("DS")
	#pragma pop_macro("ES")
	#pragma pop_macro("FS")
	#pragma pop_macro("GS")
	#pragma pop_macro("SS")
	#pragma pop_macro("CS5")
	#pragma pop_macro("CS6")
	#pragma pop_macro("CS7")
	#pragma pop_macro("CS8")
	#pragma pop_macro("TEXT")
	#pragma pop_macro("TRUE")
	#pragma pop_macro("FALSE")
	#pragma pop_macro("ERROR")
	#pragma pop_macro("SHARED")
	#pragma pop_macro("STRICT")
	#pragma pop_macro("DELETE")
	#pragma pop_macro("FAILED")
	#pragma pop_macro("PRIVATE")
	#pragma pop_macro("OPTIONAL")
	#pragma pop_macro("NO_ERROR")
	#pragma pop_macro("CALLBACK")
	#pragma pop_macro("SUSPENDED")
	#pragma pop_macro("ALTERNATE")
	#pragma pop_macro("TRANSPARENT")
	#pragma pop_macro("INVALID_SOCKET")

	/**
	 * \~russian
	 * @brief Снимаем отметку отключения системных макросов (мы их вернули обратно)
	 *
	 * \~english
	 * @brief We are removing the setting that disables system macros (we have restored them).
	 *
	 * \~
	 */
	#undef __AWH_MACRO_PUSHED__
#endif
