/**
 * @file static.cpp
 * @date 2026-12-29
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
 * @brief Статические тесты модуля холдера — отказ захвата при несовпадении
 *        вершины стека, инверсия множества сравнения и восстановление
 *        стека при разрушении холдера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл
 */
#include "holder.hpp"

/**
 * @brief Проверка отказа холдера при вершине вне разрешённого множества
 *
 * @details Вершина стека вне множества сравнения при прямом сравнении
 *          обязана отказать захвату без изменения стека, при инверсном
 *          сравнении обязана захват разрешить, а разрушение отказавшего
 *          холдера обязано оставить стек как был
 *
 */
TEST_F(HolderFixture, RefusalAndInverseAccessTest){
	// Заводим вершину стека первым статусом
	this->_status.push(status_t::STATUS1);
	// Холдер прямого сравнения с множеством без вершины
	awh::holder_t <status_t> strict(this->_status, this->_mtx);
	// Захват при вершине вне множества обязан отказать
	ASSERT_FALSE(strict.access({status_t::STATUS2}, status_t::STATUS3));
	// Стек обязан остаться из одного статуса после отказа
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	// Вершина стека обязана остаться прежней после отказа
	ASSERT_EQ(this->_status.top(), status_t::STATUS1);
	// Разрушение отказавшего холдера обязано оставить стек прежним
	{
		// Блочный холдер прямого сравнения повторяет отказ
		awh::holder_t <status_t> scoped(this->_status, this->_mtx);
		// Захват обязан отказать и внутри блока
		ASSERT_FALSE(scoped.access({status_t::STATUS2}, status_t::STATUS4));
	}
	// Стек после блока обязан остаться из одного статуса
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	// Холдер инверсного сравнения с тем же множеством
	awh::holder_t <status_t> inverse(this->_status, this->_mtx);
	// Захват при вершине вне запрещённого множества обязан разрешиться
	ASSERT_TRUE(inverse.access({status_t::STATUS2}, status_t::STATUS3, false));
	// Стек обязан вырасти захваченным статусом
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (2));
	// Вершина стека обязана стать захваченным статусом
	ASSERT_EQ(this->_status.top(), status_t::STATUS3);
	// Снимаем вершину стека для восстановления исходного состояния
	this->_status.pop();
	// Холдер инверсного сравнения с вершиной внутри множества
	awh::holder_t <status_t> invertedOut(this->_status, this->_mtx);
	// Захват при вершине внутри запрещённого множества обязан отказать
	ASSERT_FALSE(invertedOut.access({status_t::STATUS1}, status_t::STATUS2, false));
	// Стек обязан остаться из одного статуса после инверсного отказа
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	// Захват на пустом стеке обязан разрешиться без сравнения
	this->_status.pop();
	// Пустой стек обязан разрешить захват первым статусом
	awh::holder_t <status_t> first(this->_status, this->_mtx);
	// Захват поверх пустого стека обязан пройти
	ASSERT_TRUE(first.access({}, status_t::STATUS4));
	// Стек обязан содержать захваченный статус
	ASSERT_EQ(this->_status.top(), status_t::STATUS4);
}
