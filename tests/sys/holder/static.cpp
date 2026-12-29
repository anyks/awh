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
	// Блок отказа прямого сравнения со стеком без изменений
	{
		// Холдер прямого сравнения с множеством без вершины
		awh::holder_t <status_t> strict(this->_status, this->_mtx);
		// Захват при вершине вне множества обязан отказать
		ASSERT_FALSE(strict.access({status_t::STATUS2}, status_t::STATUS3));
		// Стек обязан остаться из одного статуса после отказа
		ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
		// Вершина стека обязана остаться прежней после отказа
		ASSERT_EQ(this->_status.top(), status_t::STATUS1);
	}
	// Стек после разрушения отказавшего холдера обязан остаться прежним
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	// Блок успешного инверсного захвата с восстановлением стека разрушением
	{
		// Холдер инверсного сравнения с тем же множеством
		awh::holder_t <status_t> inverse(this->_status, this->_mtx);
		// Захват при вершине вне запрещённого множества обязан разрешиться
		ASSERT_TRUE(inverse.access({status_t::STATUS2}, status_t::STATUS3, false));
		// Стек обязан вырасти захваченным статусом
		ASSERT_EQ(this->_status.size(), static_cast <size_t> (2));
		// Вершина стека обязана стать захваченным статусом
		ASSERT_EQ(this->_status.top(), status_t::STATUS3);
	}
	// Стек после разрушения успешного холдера обязан вернуться к одному статусу
	ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	// Вершина стека после разрушения успешного холдера обязана стать прежней
	ASSERT_EQ(this->_status.top(), status_t::STATUS1);
	// Блок отказа инверсного сравнения с вершиной внутри множества
	{
		// Холдер инверсного сравнения с вершиной внутри множества
		awh::holder_t <status_t> invertedOut(this->_status, this->_mtx);
		// Захват при вершине внутри запрещённого множества обязан отказать
		ASSERT_FALSE(invertedOut.access({status_t::STATUS1}, status_t::STATUS2, false));
		// Стек обязан остаться из одного статуса после инверсного отказа
		ASSERT_EQ(this->_status.size(), static_cast <size_t> (1));
	}
	// Снимаем единственный seeded статус при отсутствии живых холдеров
	this->_status.pop();
	// Блок захвата поверх пустого стека с восстановлением разрушением
	{
		// Холдер пустого стека обязан разрешить захват без сравнения
		awh::holder_t <status_t> first(this->_status, this->_mtx);
		// Захват поверх пустого стека обязан пройти
		ASSERT_TRUE(first.access({}, status_t::STATUS4));
		// Стек обязан содержать захваченный статус внутри блока
		ASSERT_EQ(this->_status.top(), status_t::STATUS4);
	}
	// Стек после разрушения холдера пустого стека обязан опустеть
	ASSERT_TRUE(this->_status.empty());
}
