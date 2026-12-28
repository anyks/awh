/**
 * @file real.cpp
 * @date 2026-07-26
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
 * @brief Тесты вещественных длинных чисел — проверка побитового совпадения с аппаратными типами,
 *        арифметики, специальных значений, предельных величин и нестандартных разрядностей формата IEEE-754
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <string>
#include <vector>
#include <limits>
#include <cstring>
#include <cstdint>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "bignum.hpp"

/**
 * @brief Тест побитового совпадения вещественного числа двойной точности с аппаратным типом
 *
 */
TEST_F(BigNumFixture, RealStoreBigNumTest){
	/**
	 * В цикле сверяем битовый образ вещественного числа с аппаратным типом
	 */
	for(const double sample : std::vector <double> ({
		0.0, 1.0, -1.0, 0.5, 2.0, 3.0, 0.1, -0.1, 1e300, 1e-300,
		123456.789, 3.141592653589793, (1.0 / 3.0), 1e16, 2.5, -1024.0
	})){
		// Создаём вещественное длинное число из аппаратного значения
		awh::real64_t number = sample;

		// Проверяем побитовое совпадение с аппаратным значением
		ASSERT_TRUE(this->identical(number, sample)) << "value = " << sample;
		// Проверяем обратное приведение к аппаратному значению
		ASSERT_EQ(static_cast <double> (number), sample);
	}
}

/**
 * @brief Тест арифметики вещественного числа двойной точности против аппаратного типа
 *
 */
TEST_F(BigNumFixture, RealArithmeticBigNumTest){
	// Список первых операндов для проверки арифметики
	const std::vector <double> first = {1.0, 3.0, 0.1, 1e10, -7.5, (1.0 / 3.0)};
	// Список вторых операндов для проверки арифметики
	const std::vector <double> second = {7.0, 0.25, 1e-5, 3.0, 2.0, 6.0};

	/**
	 * В цикле сверяем результаты арифметических операций с аппаратным типом
	 */
	for(size_t i = 0; i < first.size(); i++){
		// Создаём первый операнд в виде длинного числа
		awh::real64_t number1 = first.at(i);
		// Создаём второй операнд в виде длинного числа
		awh::real64_t number2 = second.at(i);

		// Проверяем побитовое совпадение результата сложения
		ASSERT_TRUE(this->identical(number1 + number2, (first.at(i) + second.at(i)))) << "add " << first.at(i) << " " << second.at(i);
		// Проверяем побитовое совпадение результата вычитания
		ASSERT_TRUE(this->identical(number1 - number2, (first.at(i) - second.at(i)))) << "sub " << first.at(i) << " " << second.at(i);
		// Проверяем побитовое совпадение результата умножения
		ASSERT_TRUE(this->identical(number1 * number2, (first.at(i) * second.at(i)))) << "mul " << first.at(i) << " " << second.at(i);
		// Проверяем побитовое совпадение результата деления
		ASSERT_TRUE(this->identical(number1 / number2, (first.at(i) / second.at(i)))) << "div " << first.at(i) << " " << second.at(i);
		// Проверяем побитовое совпадение остатка от деления
		ASSERT_TRUE(this->identical(number1 % number2, ::fmod(first.at(i), second.at(i)))) << "mod " << first.at(i) << " " << second.at(i);
	}
	// Проверяем остаток от деления вещественных чисел
	ASSERT_EQ((awh::real64_t(10.5) % awh::real64_t(3.0)).print(), "1.5");
	// Проверяем сравнение вещественных чисел по возрастанию
	ASSERT_TRUE(awh::real64_t(3.0) < awh::real64_t(10.5));
	// Проверяем сравнение вещественных чисел по убыванию
	ASSERT_TRUE(awh::real64_t(10.5) > awh::real64_t(3.0));
	// Проверяем равенство вещественных чисел
	ASSERT_TRUE(awh::real64_t(1.0) == awh::real64_t(1.0));
}

/**
 * @brief Тест извлечения корня вещественного числа
 *
 */
TEST_F(BigNumFixture, RealSqrtBigNumTest){
	/**
	 * В цикле сверяем извлечение корня с аппаратным типом
	 */
	for(const double sample : std::vector <double> ({0.0, 1.0, 2.0, 4.0, 0.25, 1e300, 1e-300, 3.141592653589793, 1234567.89}))
		// Проверяем побитовое совпадение результата извлечения корня
		ASSERT_TRUE(this->identical(awh::real64_t(sample).sqrt(), ::sqrt(sample))) << "value = " << sample;

	// Создаём вещественное число четверной точности
	awh::real128_t number(2);
	// Извлекаем корень из вещественного числа четверной точности
	awh::real128_t root = number.sqrt();

	// Проверяем что корень совпадает с эталоном в пределах разрядности формата
	ASSERT_EQ(root.print().compare(0, 20, "1.414213562373095048"), 0) << "root = " << root.print();
	// Проверяем что обратное возведение в квадрат укладывается в машинную точность
	ASSERT_TRUE(((root * root) - number).abs() < (awh::real128_t::epsilon() * 4));

	/**
	 * В цикле сверяем извлечение корня из отрицательных значений с аппаратным типом
	 */
	for(const double sample : std::vector <double> ({-1.0, -4.0, -0.5, -1e300})){
		// Проверяем что корень из отрицательного числа не является числом
		ASSERT_TRUE(awh::real64_t(sample).sqrt().category() == awh::bignum::class_t::UNDEFINED) << "value = " << sample;
		// Проверяем что аппаратный тип даёт тот же результат
		ASSERT_TRUE(std::isnan(::sqrt(sample))) << "value = " << sample;
	}
	// Проверяем что корень из отрицательного нуля сохраняет знак нуля
	ASSERT_TRUE(this->identical(awh::real64_t(-0.0).sqrt(), ::sqrt(-0.0)));
	// Проверяем что корень из значения не являющегося числом не является числом
	ASSERT_TRUE(awh::real64_t::undefined().sqrt().category() == awh::bignum::class_t::UNDEFINED);
	// Проверяем что корень из бесконечности является бесконечностью
	ASSERT_TRUE(awh::real64_t::unlimited().sqrt().category() == awh::bignum::class_t::UNLIMITED);
	// Проверяем что корень из отрицательной целой величины извлекается по модулю
	ASSERT_EQ(awh::int128_t(-16).sqrt().print(), "4");
}

/**
 * @brief Тест специальных значений вещественного числа
 *
 */
TEST_F(BigNumFixture, RealSpecialBigNumTest){
	// Проверяем класс значения не являющегося числом
	ASSERT_TRUE(awh::real128_t::undefined().category() == awh::bignum::class_t::UNDEFINED);
	// Проверяем класс бесконечного значения
	ASSERT_TRUE(awh::real128_t::unlimited().category() == awh::bignum::class_t::UNLIMITED);
	// Проверяем класс нулевого значения
	ASSERT_TRUE(awh::real128_t(0.0).category() == awh::bignum::class_t::ZERO);
	// Проверяем класс нормализованного значения
	ASSERT_TRUE(awh::real128_t(1.0).category() == awh::bignum::class_t::NORMAL);

	// Проверяем что значение не являющееся числом не равно самому себе
	ASSERT_TRUE(awh::real128_t::undefined() != awh::real128_t::undefined());
	// Проверяем что значение не являющееся числом не упорядочено по возрастанию
	ASSERT_FALSE(awh::real128_t::undefined() < awh::real128_t(1));
	// Проверяем что значение не являющееся числом не упорядочено по убыванию
	ASSERT_FALSE(awh::real128_t::undefined() > awh::real128_t(1));

	// Проверяем что деление на нуль даёт бесконечность
	ASSERT_EQ((awh::real128_t(1) / awh::real128_t(0)).print(), "inf");
	// Проверяем что деление нуля на нуль не является числом
	ASSERT_EQ((awh::real128_t(0) / awh::real128_t(0)).print(), "nan");
	// Проверяем что вычитание бесконечностей не является числом
	ASSERT_EQ((awh::real128_t::unlimited() - awh::real128_t::unlimited()).print(), "nan");
	// Проверяем что сложение бесконечностей даёт бесконечность
	ASSERT_EQ((awh::real128_t::unlimited() + awh::real128_t::unlimited()).print(), "inf");
}

/**
 * @brief Тест знака нуля вещественного числа
 *
 */
TEST_F(BigNumFixture, RealSignedZeroBigNumTest){
	// Создаём отрицательный нуль
	awh::real64_t number = -0.0;

	// Проверяем что знак нуля сохраняется при выводе
	ASSERT_EQ(number.print(), "-0");
	// Проверяем что отрицательный нуль равен положительному
	ASSERT_TRUE(number == awh::real64_t(0.0));
	// Проверяем что число признано нулевым
	ASSERT_TRUE(number.zero());
	// Проверяем что сложение разных нулей даёт положительный нуль
	ASSERT_EQ((number + awh::real64_t(0.0)).print(), "0");
	// Проверяем что сложение отрицательных нулей сохраняет знак
	ASSERT_EQ((awh::real64_t(-0.0) + awh::real64_t(-0.0)).print(), "-0");
	// Проверяем что деление на отрицательный нуль даёт отрицательную бесконечность
	ASSERT_EQ((awh::real64_t(1.0) / awh::real64_t(-0.0)).print(), "-inf");
}

/**
 * @brief Тест предельных величин вещественного числа
 *
 */
TEST_F(BigNumFixture, RealLimitBigNumTest){
	// Проверяем максимальное конечное значение двойной точности
	ASSERT_EQ(static_cast <double> (awh::real64_t::maximum()), 1.7976931348623157e308);
	// Проверяем минимальное конечное значение двойной точности
	ASSERT_EQ(static_cast <double> (awh::real64_t::minimum()), -1.7976931348623157e308);
	// Проверяем машинную точность двойной точности
	ASSERT_EQ(static_cast <double> (awh::real64_t::epsilon()), 2.220446049250313e-16);

	// Создаём единицу для проверки машинной точности
	awh::real64_t one = 1.0;
	// Получаем машинную точность
	awh::real64_t epsilon = awh::real64_t::epsilon();

	// Проверяем что прибавление машинной точности различимо
	ASSERT_TRUE((one + epsilon) > one);
	// Проверяем что прибавление половины машинной точности неразличимо
	ASSERT_TRUE((one + (epsilon >> 1)) == one);

	// Проверяем что превышение предела разрядности даёт бесконечность
	ASSERT_EQ((awh::real64_t::maximum() * awh::real64_t(2)).print(), "inf");
	// Проверяем что превышение предела разрядности при разборе строки даёт бесконечность
	ASSERT_EQ(awh::real64_t("1e400").print(), "inf");
	// Проверяем что значение ниже предела разрядности обнуляется
	ASSERT_EQ(awh::real64_t("1e-400").print(), "0");
}

/**
 * @brief Тест денормализованных значений вещественного числа
 *
 */
TEST_F(BigNumFixture, RealSubnormalBigNumTest){
	// Создаём минимальное денормализованное значение двойной точности
	awh::real64_t number = this->unpack <awh::real64_t> (static_cast <uint64_t> (1));

	// Проверяем класс денормализованного значения
	ASSERT_TRUE(number.category() == awh::bignum::class_t::SUBNORMAL);
	// Проверяем совпадение денормализованного значения с аппаратным
	ASSERT_EQ(static_cast <double> (number), 4.9406564584124654e-324);
	// Проверяем что удвоение денормализованного значения точно
	ASSERT_TRUE(this->identical(number + number, (4.9406564584124654e-324 * 2.0)));

	// Создаём максимальное денормализованное значение двойной точности
	awh::real64_t maximal = this->unpack <awh::real64_t> (static_cast <uint64_t> (0x000FFFFFFFFFFFFFull));

	// Проверяем класс максимального денормализованного значения
	ASSERT_TRUE(maximal.category() == awh::bignum::class_t::SUBNORMAL);
	// Проверяем что прибавление минимального денормализованного значения переводит число в нормализованное
	ASSERT_TRUE((maximal + number).category() == awh::bignum::class_t::NORMAL);
}

/**
 * @brief Тест вещественного числа половинной точности против аппаратного типа
 *
 */
TEST_F(BigNumFixture, RealHalfBigNumTest){
	/**
	 * Если компилятор поддерживает аппаратный тип половинной точности
	 *
	 * @note Одного макроса `__FLT16_MANT_DIG__` мало: он говорит о наличии самого
	 *       формата, а не о доступности типа в C++. GCC 12 объявляет его и на aarch64
	 *       принимает `_Float16` в C, но в C++ отвечает отказом "'_Float16' does not
	 *       name a type" - тип этот пришёл в C++ лишь с GCC 13. Проверено опытом на
	 *       стенде NetBSD 11.0 aarch64 с GCC 12.5
	 *
	 * @note Clang объявляет `__GNUC__` равным четырём, поэтому проверяется он отдельно:
	 *       тип этот он принимает и в C++
	 */
	#if defined(__FLT16_MANT_DIG__) && (defined(__clang__) || !defined(__GNUC__) || (__GNUC__ >= 13))
		/**
		 * В цикле сверяем битовый образ числа половинной точности с аппаратным типом
		 */
		for(const double sample : std::vector <double> ({
			0.0, 1.0, -1.0, 0.5, 65504.0, 6.103515625e-05, 5.960464477539063e-08, 3.14159
		})){
			// Приводим значение к аппаратному типу половинной точности
			const _Float16 reference = static_cast <_Float16> (sample);
			// Создаём длинное число половинной точности
			awh::real16_t number = sample;

			// Проверяем побитовое совпадение с аппаратным значением
			ASSERT_TRUE(this->identical(number, reference)) << "value = " << sample;
		}
	#endif
	// Проверяем что превышение предела разрядности даёт бесконечность
	ASSERT_EQ(awh::real16_t(1e6).print(), "inf");
	// Проверяем класс денормализованного значения половинной точности
	ASSERT_TRUE(awh::real16_t(5.960464477539063e-08).category() == awh::bignum::class_t::SUBNORMAL);
	// Проверяем максимальное конечное значение половинной точности
	ASSERT_EQ(static_cast <double> (awh::real16_t::maximum()), 65504.0);
	/**
	 * Кратчайшая запись максимального значения половинной точности короче его точного значения,
	 * поскольку шаг разрядной сетки в этой области равен тридцати двум и запись 65500
	 * восстанавливается в то же самое значение, обходясь тремя значащими цифрами вместо пяти
	 */
	// Проверяем кратчайшую запись максимального значения половинной точности
	ASSERT_EQ(awh::real16_t::maximum().print(), "65500");
	// Проверяем что кратчайшая запись восстанавливается в исходное значение
	ASSERT_TRUE(awh::real16_t(awh::real16_t::maximum().print()) == awh::real16_t::maximum());
}

/**
 * @brief Тест нестандартных разрядностей вещественного числа
 *
 */
TEST_F(BigNumFixture, RealIntermediateBigNumTest){
	// Проверяем вывод вещественного числа 48-битной разрядности
	ASSERT_EQ(awh::real48_t(1.5).print(), "1.5");
	// Проверяем вывод вещественного числа 24-битной разрядности
	ASSERT_EQ(awh::real24_t(2.25).print(), "2.25");
	// Проверяем вывод вещественного числа половинной точности
	ASSERT_EQ(awh::real16_t(1.0).print(), "1");
	// Проверяем вывод вещественного числа 80-битной разрядности
	ASSERT_EQ(awh::real80_t(1.25).print(), "1.25");
	// Проверяем вывод вещественного числа 96-битной разрядности
	ASSERT_EQ(awh::real96_t(0.125).print(), "0.125");
	// Проверяем вывод вещественного числа 256-битной разрядности
	ASSERT_EQ(awh::real256_t("1.5").print(), "1.5");
	// Проверяем что вещественное число одинарной точности совпадает с аппаратным
	ASSERT_TRUE(this->identical(awh::real32_t(0.1), 0.1f));
}

/**
 * @brief Тест точности вещественного числа повышенной разрядности
 *
 */
TEST_F(BigNumFixture, RealPrecisionBigNumTest){
	// Вычисляем одну третью в четверной точности
	awh::real128_t third = (awh::real128_t(1) / awh::real128_t(3));
	// Получаем строковое представление одной третьей
	const std::string text = third.print();

	// Проверяем начало периодической записи одной третьей
	ASSERT_EQ(text.compare(0, 12, "0.3333333333"), 0) << "value = " << text;
	// Проверяем что разрядность формата даёт более тридцати значащих цифр
	ASSERT_GT(text.size(), 30) << "value = " << text;

	// Создаём вещественное число с тридцатью четырьмя значащими цифрами
	awh::real128_t precise("1.234567890123456789012345678901234");

	// Проверяем что значащие цифры разобраны точно
	ASSERT_EQ(precise.print().compare(0, 31, "1.23456789012345678901234567890"), 0) << "value = " << precise.print();

	// Создаём вещественное число повышенной разрядности
	awh::real768_t extended("3.14159265358979323846264338327950288419716939937510582097494459");

	// Проверяем что значащие цифры разобраны точно на повышенной разрядности
	ASSERT_EQ(extended.print().compare(0, 41, "3.141592653589793238462643383279502884197"), 0) << "value = " << extended.print();
}

/**
 * @brief Тест диапазона вещественного числа повышенной разрядности
 *
 */
TEST_F(BigNumFixture, RealRangeBigNumTest){
	// Создаём значение выходящее за пределы двойной точности
	awh::real128_t number("1e4000");

	// Проверяем что значение является нормализованным в четверной точности
	ASSERT_TRUE(number.category() == awh::bignum::class_t::NORMAL);
	// Проверяем вывод значения в научной нотации
	ASSERT_EQ(number.print(awh::bignum::format_t::SCI, 4), "1.0000e+4000");
	// Проверяем что превышение предела четверной точности даёт бесконечность
	ASSERT_EQ(awh::real128_t("1e5000").print(), "inf");
	// Проверяем что значение сохраняется при переносе в повышенную разрядность
	ASSERT_TRUE(awh::real256_t(number).category() == awh::bignum::class_t::NORMAL);
}

/**
 * @brief Тест точного переноса вещественного числа между разрядностями
 *
 */
TEST_F(BigNumFixture, RealConvertBigNumTest){
	// Создаём вещественное число двойной точности
	awh::real64_t number1 = 0.1;
	// Расширяем разрядность вещественного числа
	awh::real256_t number2(number1);

	// Проверяем что расширение разрядности выводит точное двоичное значение
	ASSERT_EQ(number2.print(), "0.1000000000000000055511151231257827021181583404541015625");

	// Сужаем разрядность вещественного числа обратно
	awh::real64_t number3(number2);

	// Проверяем что обратное сужение разрядности вернуло исходное значение
	ASSERT_EQ(number3.print(), "0.1");
	// Проверяем побитовое совпадение с аппаратным значением
	ASSERT_TRUE(this->identical(number3, 0.1));
}

/**
 * @brief Тест насыщения при извлечении целого значения вещественного числа
 *
 * @details Извлечение целого значения выполняется с насыщением предельным значением разрядной
 *          сетки результата, поэтому проверяются величины, целая часть которых заведомо
 *          превышает машинное слово, а также отрицательные величины для беззнакового результата.
 *
 */
TEST_F(BigNumFixture, RealSaturationBigNumTest){
	// Проверяем насыщение беззнакового результата величиной заведомо шире машинного слова
	ASSERT_EQ(static_cast <uint64_t> (awh::real128_t("1267650600228229401496703205376")), UINT64_MAX);
	// Проверяем насыщение беззнакового результата величиной немного шире машинного слова
	ASSERT_EQ(static_cast <uint64_t> (awh::real64_t(1e20)), UINT64_MAX);
	// Проверяем насыщение беззнакового результата предельной величиной разрядности
	ASSERT_EQ(static_cast <uint64_t> (awh::real64_t(1e300)), UINT64_MAX);
	// Проверяем насыщение беззнакового результата бесконечностью
	ASSERT_EQ(static_cast <uint64_t> (awh::real64_t::unlimited()), UINT64_MAX);
	// Проверяем что отрицательная величина насыщается нижним пределом беззнакового результата
	ASSERT_EQ(static_cast <uint64_t> (awh::real64_t(-1.0)), 0u);
	// Проверяем что отрицательная бесконечность насыщается нижним пределом беззнакового результата
	ASSERT_EQ(static_cast <uint64_t> (-awh::real64_t::unlimited()), 0u);
	// Проверяем что значение не являющееся числом даёт нуль
	ASSERT_EQ(static_cast <uint64_t> (awh::real64_t::undefined()), 0u);

	// Проверяем насыщение знакового результата величиной на разряд шире его разрядной сетки
	ASSERT_EQ(static_cast <int64_t> (awh::real64_t(9223372036854775808.0)), INT64_MAX);
	// Проверяем насыщение знакового результата предельной величиной разрядности
	ASSERT_EQ(static_cast <int64_t> (awh::real64_t(1e300)), INT64_MAX);
	// Проверяем насыщение знакового результата отрицательной предельной величиной
	ASSERT_EQ(static_cast <int64_t> (awh::real64_t(-1e300)), INT64_MIN);
	// Проверяем насыщение знакового результата бесконечностью
	ASSERT_EQ(static_cast <int64_t> (awh::real64_t::unlimited()), INT64_MAX);
	// Проверяем насыщение знакового результата отрицательной бесконечностью
	ASSERT_EQ(static_cast <int64_t> (-awh::real64_t::unlimited()), INT64_MIN);
	// Проверяем что минимальное представимое значение извлекается точно
	ASSERT_EQ(static_cast <int64_t> (awh::real64_t(-9223372036854775808.0)), INT64_MIN);

	/**
	 * В цикле сверяем извлечение представимых величин с аппаратным типом
	 */
	for(const double sample : std::vector <double> ({0.0, 1.0, -1.0, 3.7, -3.7, 1e15, -1e15, 4611686018427387904.0}))
		// Проверяем что представимая величина извлекается с отбрасыванием дробной части
		ASSERT_EQ(static_cast <int64_t> (awh::real64_t(sample)), static_cast <int64_t> (sample)) << "value = " << sample;

	/**
	 * В цикле проверяем насыщение на всех степенях двойки в пределах разрядности
	 *
	 * @details Проверка обходит весь диапазон показателей степени, поскольку значащие разряды
	 *          величины могут оказаться ровно за границей рабочего буфера мантиссы и проверка
	 *          разрядности после масштабирования приняла бы усечённое значение за помещающееся.
	 *
	 */
	for(int32_t i = 0; i < 1024; i++){
		// Получаем очередную степень двойки
		const double sample = ::ldexp(1.0, i);

		// Если очередная степень двойки помещается в разрядную сетку беззнакового результата
		if(i < 64)
			// Проверяем что величина извлекается точно
			ASSERT_EQ(static_cast <uint64_t> (awh::real64_t(sample)), (static_cast <uint64_t> (1) << i)) << "2^" << i;
		// Если очередная степень двойки не помещается в разрядную сетку беззнакового результата
		else ASSERT_EQ(static_cast <uint64_t> (awh::real64_t(sample)), UINT64_MAX) << "2^" << i;

		// Если очередная степень двойки помещается в разрядную сетку знакового результата
		if(i < 63)
			// Проверяем что величина извлекается точно
			ASSERT_EQ(static_cast <int64_t> (awh::real64_t(sample)), (static_cast <int64_t> (1) << i)) << "2^" << i;
		// Если очередная степень двойки не помещается в разрядную сетку знакового результата
		else ASSERT_EQ(static_cast <int64_t> (awh::real64_t(sample)), INT64_MAX) << "2^" << i;
	}
}

/**
 * @brief Тест насыщения при переносе вещественного числа в целое длинное число
 *
 */
TEST_F(BigNumFixture, RealConvertSaturationBigNumTest){
	// Проверяем что отрицательная величина насыщается нижним пределом беззнакового приёмника
	ASSERT_EQ(awh::uint128_t(awh::real64_t(-3.7)).print(), "0");
	// Проверяем что отрицательная величина любого порядка насыщается нижним пределом
	ASSERT_EQ(awh::uint128_t(awh::real64_t(-1e30)).print(), "0");
	// Проверяем что отрицательная бесконечность насыщается нижним пределом
	ASSERT_EQ(awh::uint128_t(-awh::real64_t::unlimited()).print(), "0");
	// Проверяем что значение не являющееся числом даёт нуль
	ASSERT_EQ(awh::uint128_t(awh::real64_t::undefined()).print(), "0");
	// Проверяем что положительная величина сверх разрядной сетки насыщается верхним пределом
	ASSERT_EQ(awh::uint128_t(awh::real64_t(1e40)).print(), awh::uint128_t::maximum().print());
	// Проверяем что положительная бесконечность насыщается верхним пределом
	ASSERT_EQ(awh::uint128_t(awh::real64_t::unlimited()).print(), awh::uint128_t::maximum().print());

	// Проверяем что отрицательная величина сверх разрядной сетки насыщается нижним пределом
	ASSERT_EQ(awh::int128_t(awh::real64_t(-1e40)).print(), awh::int128_t::minimum().print());
	// Проверяем что положительная величина сверх разрядной сетки насыщается верхним пределом
	ASSERT_EQ(awh::int128_t(awh::real64_t(1e40)).print(), awh::int128_t::maximum().print());
	// Проверяем что представимая отрицательная величина переносится со знаком
	ASSERT_EQ(awh::int128_t(awh::real64_t(-3.7)).print(), "-3");
	// Проверяем что представимая положительная величина переносится с отбрасыванием дробной части
	ASSERT_EQ(awh::uint128_t(awh::real64_t(3.7)).print(), "3");

	/**
	 * Присваивание нативного вещественного значения обязано насыщать так же,
	 * как и явное преобразование из длинного вещественного числа
	 */
	// Создаём знаковое число присваиванием нативного вещественного значения
	awh::int128_t number1 = 1e40;
	// Проверяем насыщение верхним пределом разрядной сетки
	ASSERT_EQ(number1.print(), awh::int128_t::maximum().print());

	// Создаём знаковое число присваиванием отрицательного нативного значения
	awh::int128_t number2 = -1e40;
	// Проверяем насыщение нижним пределом разрядной сетки
	ASSERT_EQ(number2.print(), awh::int128_t::minimum().print());

	// Создаём беззнаковое число присваиванием отрицательного нативного значения
	awh::uint128_t number3 = -5.0;
	// Проверяем насыщение нижним пределом разрядной сетки
	ASSERT_EQ(number3.print(), "0");

	// Создаём беззнаковое число присваиванием нативного значения сверх разрядной сетки
	awh::uint128_t number4 = 1e40;
	// Проверяем насыщение верхним пределом разрядной сетки
	ASSERT_EQ(number4.print(), awh::uint128_t::maximum().print());

	// Создаём знаковое число присваиванием бесконечности
	awh::int128_t number5 = std::numeric_limits <double>::infinity();
	// Проверяем насыщение верхним пределом разрядной сетки
	ASSERT_EQ(number5.print(), awh::int128_t::maximum().print());

	// Создаём знаковое число присваиванием значения не являющегося числом
	awh::int128_t number6 = std::numeric_limits <double>::quiet_NaN();
	// Проверяем что значение не являющееся числом даёт нуль
	ASSERT_EQ(number6.print(), "0");

	// Проверяем что представимое нативное значение присваивается точно
	ASSERT_EQ(awh::int128_t(-3.7).print(), "-3");

	/**
	 * В цикле проверяем насыщение приёмника на всех степенях двойки в пределах разрядности
	 */
	for(int32_t i = 0; i < 1024; i++){
		// Получаем очередную степень двойки
		awh::real64_t number = ::ldexp(1.0, i);

		// Если очередная степень двойки помещается в разрядную сетку приёмника
		if(i < 128)
			// Проверяем что величина переносится точно
			ASSERT_EQ(awh::uint128_t(number).print(), (awh::uint128_t(1) << static_cast <uint32_t> (i)).print()) << "2^" << i;
		// Если очередная степень двойки не помещается в разрядную сетку приёмника
		else ASSERT_EQ(awh::uint128_t(number).print(), awh::uint128_t::maximum().print()) << "2^" << i;

		// Если очередная степень двойки помещается в разрядную сетку знакового приёмника
		if(i < 127)
			// Проверяем что величина переносится точно
			ASSERT_EQ(awh::int128_t(number).print(), (awh::int128_t(1) << static_cast <uint32_t> (i)).print()) << "2^" << i;
		// Если очередная степень двойки не помещается в разрядную сетку знакового приёмника
		else ASSERT_EQ(awh::int128_t(number).print(), awh::int128_t::maximum().print()) << "2^" << i;
	}
}

/**
 * @brief Тест чётности вещественного числа
 *
 * @details Чётность вещественного числа определяется по его целой части, поэтому проверка
 *          сверяется с чётностью значения, полученного отбрасыванием дробной части.
 *
 */
TEST_F(BigNumFixture, RealParityBigNumTest){
	/**
	 * В цикле сверяем чётность с чётностью целой части значения
	 */
	for(const double sample : std::vector <double> ({
		0.0, -0.0, 0.5, -0.5, 1.0, 1.9999, 2.0, 2.0001, 2.5, 3.0, 3.5, -3.5,
		4.0, 5.0, 1e15, 1e18, 4611686018427387904.0
	})){
		// Создаём вещественное длинное число
		awh::real64_t number = sample;
		// Получаем целую часть эталонного значения
		const double integer = ::trunc(sample);
		// Определяем чётность целой части эталонного значения
		const bool odd = (::fmod(::fabs(integer), 2.0) == 1.0);

		// Проверяем что нечётность определена по целой части значения
		ASSERT_EQ(number.odd(), odd) << "value = " << sample;
		// Проверяем что чётность является отрицанием нечётности
		ASSERT_EQ(number.even(), !odd) << "value = " << sample;
	}
	/**
	 * В цикле проверяем что значения без целой части чётностью не обладают
	 */
	for(const double sample : std::vector <double> ({
		std::numeric_limits <double>::quiet_NaN(),
		std::numeric_limits <double>::infinity(),
		-std::numeric_limits <double>::infinity(),
		std::numeric_limits <double>::denorm_min()
	})){
		// Создаём вещественное длинное число
		awh::real64_t number = sample;

		// Проверяем что значение нечётным не считается
		ASSERT_FALSE(number.odd()) << "value = " << sample;
		// Проверяем что значение считается чётным как отрицание нечётности
		ASSERT_TRUE(number.even()) << "value = " << sample;
	}
}

/**
 * @brief Тест возведения вещественного числа в степень
 *
 * @details Возведение выполняется бинарным методом, поэтому проверяются показатели с
 *          различным расположением установленных разрядов, а также показатели выводящие
 *          результат за пределы разрядной сетки и обнуляющие его.
 *
 */
TEST_F(BigNumFixture, RealPowBigNumTest){
	/**
	 * В цикле сверяем возведение в степень с аппаратным вычислением
	 */
	for(const double base : std::vector <double> ({1.5, 2.0, -2.0, 0.5, -0.5, 1.0, -1.0, 3.0, 10.0})){
		/**
		 * Выполняем перебор показателей степени с различным расположением разрядов
		 */
		for(const uint64_t exponent : std::vector <uint64_t> ({0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 32, 63, 100})){
			// Создаём вещественное длинное число
			awh::real64_t number = base;
			// Получаем эталонное значение возведения в степень
			const double expected = ::pow(base, static_cast <double> (exponent));
			// Выполняем возведение числа в степень
			const double result = static_cast <double> (number.pow(exponent));

			// Если эталонное значение вышло за пределы разрядной сетки
			if(std::isinf(expected) || (expected == 0.0))
				// Проверяем совпадение вида результата с эталонным значением
				ASSERT_EQ(std::isinf(result), std::isinf(expected)) << base << " ^ " << exponent;
			/**
			 * Если эталонное значение представимо разрядной сеткой
			 */
			else {
				// Определяем допустимое отклонение результата возведения в степень
				const double epsilon = (::fabs(expected) * 1e-12);

				// Проверяем совпадение результата с эталонным значением
				ASSERT_NEAR(result, expected, epsilon) << base << " ^ " << exponent;
			}
		}
	}
	// Проверяем что нулевой показатель степени даёт единицу для любого основания
	ASSERT_EQ(awh::real64_t(std::numeric_limits <double>::quiet_NaN()).pow(0).print(), "1");
	// Проверяем что возведение в степень выводящую за пределы разрядной сетки даёт бесконечность
	ASSERT_EQ(awh::real64_t(10.0).pow(400).print(), "inf");
	// Проверяем что возведение в степень уводящую ниже разрядной сетки обнуляет число
	ASSERT_EQ(awh::real64_t(0.1).pow(400).print(), "0");
	// Проверяем что знак результата определён чётностью показателя степени
	ASSERT_EQ(awh::real64_t(-2.0).pow(3).print(), "-8");
}

/**
 * @brief Тест остатка от деления вещественных чисел при большой разнице порядков
 *
 * @details Остаток вычисляется приведением мантиссы делимого по модулю мантиссы делителя,
 *          поэтому проверяются пары с предельной разницей показателей степени, а также
 *          денормализованные значения и величины у верхней границы разрядности.
 *
 */
TEST_F(BigNumFixture, RealModRangeBigNumTest){
	// Список делимых значений для проверки остатка
	const std::vector <double> first = {
		1e300, 1e300, 1e300, -1e-10, 1e308, -1e308, 1.7976931348623157e308,
		4.9406564584124654e-324, 2.2250738585072014e-308, 1e-300, 1e200
	};
	// Список делителей для проверки остатка
	const std::vector <double> second = {
		3.0, 3.141592653589793, 1e-300, 1e300, 3.0, 7.0, 1.4142135623730951,
		1.0, 1e-320, 1e300, 1e-200
	};

	/**
	 * В цикле сверяем остаток от деления с аппаратным типом
	 */
	for(size_t i = 0; i < first.size(); i++){
		// Создаём делимое в виде длинного числа
		awh::real64_t number1 = first.at(i);
		// Создаём делитель в виде длинного числа
		awh::real64_t number2 = second.at(i);

		/**
		 * Если платформа сбрасывает субнормальные значения, а в паре есть такое
		 * значение, то сверять не с чем: «fmod» получит на входе ноль вместо
		 * делителя и выведет ноль, тогда как real64_t считает точно
		 */
		if(flushesSubnormals() && (subnormalBits(first.at(i)) || subnormalBits(second.at(i)))){
			// Сообщаем о пропуске пары, чтобы он не выглядел проверкой
			GTEST_LOG_(INFO) << "skipped subnormal pair #" << i << ": platform flushes subnormals, fmod is unusable as reference";
			// Переходим к следующей паре
			continue;
		}
		// Проверяем побитовое совпадение остатка с аппаратным типом
		ASSERT_TRUE(this->identical(number1 % number2, ::fmod(first.at(i), second.at(i))))
			<< "value = " << first.at(i) << ", divisor = " << second.at(i);
	}
	// Проверяем что остаток от деления на нуль не является числом
	ASSERT_TRUE((awh::real64_t(1.0) % awh::real64_t(0.0)).category() == awh::bignum::class_t::UNDEFINED);
	// Проверяем что остаток от деления бесконечности не является числом
	ASSERT_TRUE((awh::real64_t::unlimited() % awh::real64_t(3.0)).category() == awh::bignum::class_t::UNDEFINED);
	// Проверяем что остаток от деления на бесконечность сохраняет делимое
	ASSERT_TRUE(this->identical(awh::real64_t(3.0) % awh::real64_t::unlimited(), ::fmod(3.0, HUGE_VAL)));
}

/**
 * @brief Тест наложения буферов в операциях вычислительного движка
 *
 * @details Операции движка выполняются над буфером приёмника, поэтому передача одного и
 *          того же буфера в качестве обоих операндов обязана давать корректный результат.
 *
 */
TEST_F(BigNumFixture, RealAliasingBigNumTest){
	/**
	 * В цикле проверяем наложение буферов операндов на разных значениях
	 */
	for(const double sample : std::vector <double> ({3.25, -3.25, 0.1, 1e300, 1e-300, 0.0})){
		// Создаём буфер операнда
		std::vector <uint8_t> buffer(sizeof(double));
		// Создаём переменную результата операции
		double result = 0.0;

		// Копируем значение операнда в буфер
		::memcpy(buffer.data(), &sample, sizeof(sample));
		// Выполняем сложение буфера с самим собой
		awh::bignum::realAdd(buffer.data(), buffer.data(), buffer.size());
		// Извлекаем результат сложения
		::memcpy(&result, buffer.data(), sizeof(result));
		// Проверяем результат сложения при наложении буферов
		ASSERT_EQ(result, (sample + sample)) << "add " << sample;

		// Копируем значение операнда в буфер
		::memcpy(buffer.data(), &sample, sizeof(sample));
		// Выполняем вычитание буфера из самого себя
		awh::bignum::realSub(buffer.data(), buffer.data(), buffer.size());
		// Извлекаем результат вычитания
		::memcpy(&result, buffer.data(), sizeof(result));
		// Проверяем результат вычитания при наложении буферов
		ASSERT_EQ(result, (sample - sample)) << "sub " << sample;

		// Копируем значение операнда в буфер
		::memcpy(buffer.data(), &sample, sizeof(sample));
		// Выполняем умножение буфера на самого себя
		awh::bignum::realMul(buffer.data(), buffer.data(), buffer.size());
		// Извлекаем результат умножения
		::memcpy(&result, buffer.data(), sizeof(result));
		// Проверяем результат умножения при наложении буферов
		ASSERT_EQ(result, (sample * sample)) << "mul " << sample;

		// Если значение операнда не является нулевым
		if(sample != 0.0){
			// Копируем значение операнда в буфер
			::memcpy(buffer.data(), &sample, sizeof(sample));
			// Выполняем деление буфера на самого себя
			awh::bignum::realDiv(buffer.data(), buffer.data(), buffer.size());
			// Извлекаем результат деления
			::memcpy(&result, buffer.data(), sizeof(result));
			// Проверяем результат деления при наложении буферов
			ASSERT_EQ(result, (sample / sample)) << "div " << sample;
		}
	}
}

/**
 * @brief Тест масштабирования вещественного числа сдвигом
 *
 */
TEST_F(BigNumFixture, RealShiftBigNumTest){
	// Создаём вещественное число для масштабирования
	awh::real64_t number = 3.0;

	// Проверяем что сдвиг влево умножает число на степень двойки
	ASSERT_EQ((number << 2).print(), "12");
	// Проверяем что сдвиг вправо делит число на степень двойки
	ASSERT_EQ((number >> 1).print(), "1.5");
	// Проверяем что сдвиг за пределы разрядности даёт бесконечность
	ASSERT_EQ((number << 4096).print(), "inf");
	// Проверяем что сдвиг за пределы разрядности обнуляет число
	ASSERT_EQ((number >> 4096).print(), "0");
}

TEST_F(BigNumFixture, RealSpecialCombinationsBigNumTest){
	// Проверяем что бесконечность, умноженная на нуль, не является числом
	ASSERT_EQ((awh::real64_t::unlimited() * awh::real64_t(0.0)).print(), "nan");
	// Проверяем что нуль, умноженный на бесконечность, не является числом
	ASSERT_EQ((awh::real64_t(0.0) * awh::real64_t::unlimited()).print(), "nan");
	// Проверяем что бесконечность, умноженная на положительное число, даёт бесконечность
	ASSERT_EQ((awh::real64_t::unlimited() * awh::real64_t(2.0)).print(), "inf");
	// Проверяем что нуль, делённый на бесконечность, даёт нуль
	ASSERT_EQ((awh::real64_t(0.0) / awh::real64_t::unlimited()).print(), "0");
	// Проверяем что число, делённое на бесконечность, даёт нуль
	ASSERT_EQ((awh::real64_t(5.0) / awh::real64_t::unlimited()).print(), "0");
	// Проверяем что отрицательный нуль, делённый на бесконечность, сохраняет знак
	ASSERT_EQ((awh::real64_t(-0.0) / awh::real64_t::unlimited()).print(), "-0");
	// Проверяем что бесконечность, делённая на конечное число, даёт бесконечность
	ASSERT_EQ((awh::real64_t::unlimited() / awh::real64_t(2.0)).print(), "inf");
}
