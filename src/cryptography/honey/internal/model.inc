/**
 * @file model.inc
 * @date 2026-12-04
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
 * @brief Внутренние помощники модели honey-контейнера — выборка узла битового дерева по контексту,
 *        которая нужна и обучению, и кодеру, и декодеру
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

/**
 * @brief Основное пространство имён
 *
 */
namespace awh {
	/**
	 * @brief Пространство имён модуля honey-контейнера
	 *
	 */
	namespace honey {
		/**
		 * @brief Функция вычисления индекса контекста
		 *
		 * @details Последние три символа сворачиваются умножением на нечётную константу и
		 *          старшими разрядами произведения: младшие разряды произведения зависят только
		 *          от младших же разрядов истории, а контекст обязан различать все три символа.
		 *
		 * @param history последние три символа, младшим символом вниз
		 * @return        индекс контекста в таблице вероятностей
		 *
		 */
		static __AWH_INLINE__ size_t index(const uint32_t history) noexcept {
			// Выводим индекс контекста по последним трём символам
			return static_cast <size_t> (((history * 0x9E3779B1u) >> 24) & (CONTEXTS - 1));
		}
		/**
		 * @brief Функция вычисления смещения узла битового дерева в таблице
		 *
		 * @param context  индекс контекста
		 * @param position положение узла в битовом дереве, корень - единица
		 * @return         смещение узла в таблице вероятностей
		 *
		 */
		static __AWH_INLINE__ size_t node(const size_t context, const size_t position) noexcept {
			// Выводим смещение узла битового дерева в таблице вероятностей
			return ((context * NODES) + (position - 1));
		}
	};
};
