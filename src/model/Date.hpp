#ifndef DATE_HPP
#define DATE_HPP

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace lstu {

using Date = std::chrono::year_month_day;

/** Строгий формат хранения: ДД-ММ-ГГГГ. */
Date dateFromIso(std::string_view s);
std::string dateToIso(Date d);

/**
 * Разбирает дату так, как её обычно вводит пользователь.
 * Поддерживаются ДД-ММ-ГГГГ, ДД.ММ.ГГГГ, ДД/ММ/ГГГГ, ГГГГ-ММ-ДД,
 * а также «сегодня», «завтра», «послезавтра», «через неделю» и «+N».
 *
 * @throws std::invalid_argument если дату распознать не удалось
 */
Date dateFromUserInput(std::string_view s);

Date todayDate();
Date addDays(Date d, std::int64_t days);

/** Количество дней от сегодняшнего дня до d (может быть отрицательным). */
std::int64_t daysUntil(Date d);

} // namespace lstu

#endif // DATE_HPP
