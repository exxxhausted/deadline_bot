#include "Date.hpp"

#include <charconv>
#include <cstdio>
#include <ctime>
#include <optional>
#include <regex>
#include <stdexcept>

using namespace lstu;

namespace {

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string toLower(std::string s) {
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);

        if (c >= 'A' && c <= 'Z') {
            s[i] = static_cast<char>(c - 'A' + 'a');
            ++i;
            continue;
        }

        if (c == 0xD0 && i + 1 < s.size()) {
            const unsigned char next = static_cast<unsigned char>(s[i + 1]);
            if (next >= 0x90 && next <= 0x9F)
                s[i + 1] = static_cast<char>(next + 0x20);
            else if (next >= 0xA0 && next <= 0xAF) {
                s[i] = static_cast<char>(0xD1);
                s[i + 1] = static_cast<char>(next - 0x20);
            } else if (next == 0x81) {
                s[i] = static_cast<char>(0xD1);
                s[i + 1] = static_cast<char>(0x91);
            }
            i += 2;
            continue;
        }

        if (c == 0xD1 && i + 1 < s.size()) {
            i += 2;
            continue;
        }

        ++i;
    }
    return s;
}

Date makeDate(int year, unsigned month, unsigned day, std::string_view source) {
    const Date date{std::chrono::year{year},
                    std::chrono::month{month},
                    std::chrono::day{day}};
    if (!date.ok())
        throw std::invalid_argument("некорректная дата: " + std::string(source));
    return date;
}

std::optional<std::int64_t> numberAfterPrefix(const std::string& s,
                                              std::string_view prefix) {
    if (s.rfind(prefix, 0) != 0)
        return std::nullopt;

    std::size_t pos = prefix.size();
    while (pos < s.size() && s[pos] == ' ')
        ++pos;

    std::int64_t value = 0;
    const auto result = std::from_chars(s.data() + pos, s.data() + s.size(), value);
    if (result.ec != std::errc{} || result.ptr == s.data() + pos)
        return std::nullopt;
    return value;
}

const std::regex isoFormat(R"(^(\d{2})-(\d{2})-(\d{4})$)");
const std::regex dmyFormat(R"(^(\d{1,2})-(\d{1,2})-(\d{4})$)");
const std::regex ymdFormat(R"(^(\d{4})-(\d{1,2})-(\d{1,2})$)");
const std::regex plusDaysFormat(R"(^\+\s*(\d{1,4})$)");

} // namespace

Date lstu::dateFromIso(std::string_view s) {
    const std::string str(s);

    std::smatch m;
    if (std::regex_match(str, m, isoFormat)) {
        return makeDate(std::stoi(m[3].str()),
                        static_cast<unsigned>(std::stoi(m[2].str())),
                        static_cast<unsigned>(std::stoi(m[1].str())),
                        s);
    }

    throw std::invalid_argument("некорректная дата: " + str);
}

std::string lstu::dateToIso(Date d) {
    if (!d.ok())
        throw std::invalid_argument("некорректная дата (нельзя преобразовать в строку)");

    char buf[16];
    std::snprintf(buf, sizeof buf, "%02u-%02u-%04d",
                  static_cast<unsigned>(d.day()),
                  static_cast<unsigned>(d.month()),
                  static_cast<int>(d.year()));
    return buf;
}

Date lstu::dateFromUserInput(std::string_view s) {
    std::string text = trim(std::string{s});
    const std::string lower = toLower(text);

    if (lower == "сегодня" || lower == "today")
        return todayDate();
    if (lower == "завтра" || lower == "tomorrow")
        return addDays(todayDate(), 1);
    if (lower == "послезавтра")
        return addDays(todayDate(), 2);
    if (lower == "через неделю" || lower == "неделя")
        return addDays(todayDate(), 7);

    std::smatch m;
    if (std::regex_match(text, m, plusDaysFormat))
        return addDays(todayDate(), std::stoll(m[1].str()));

    if (const auto days = numberAfterPrefix(lower, "через"))
        return addDays(todayDate(), *days);

    for (char& c : text)
        if (c == '.' || c == '/')
            c = '-';

    if (std::regex_match(text, m, dmyFormat)) {
        return makeDate(std::stoi(m[3].str()),
                        static_cast<unsigned>(std::stoi(m[2].str())),
                        static_cast<unsigned>(std::stoi(m[1].str())),
                        s);
    }

    if (std::regex_match(text, m, ymdFormat)) {
        return makeDate(std::stoi(m[1].str()),
                        static_cast<unsigned>(std::stoi(m[2].str())),
                        static_cast<unsigned>(std::stoi(m[3].str())),
                        s);
    }

    throw std::invalid_argument("некорректная дата: " + std::string(s));
}

Date lstu::todayDate() {
    // Сегодняшняя дата по локальному времени пользователя, а не по UTC:
    // иначе ночью бот считал бы «сегодня» вчерашним днём.
    const std::time_t now = std::time(nullptr);
    std::tm local{};

#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif

    return Date{
        std::chrono::year{local.tm_year + 1900},
        std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)},
        std::chrono::day{static_cast<unsigned>(local.tm_mday)}
    };
}

Date lstu::addDays(Date d, std::int64_t days) {
    if (!d.ok())
        throw std::invalid_argument("некорректная дата");

    const std::chrono::sys_days shifted =
        std::chrono::sys_days{d} + std::chrono::days{days};
    const Date result{shifted};
    if (!result.ok())
        throw std::invalid_argument("дата выходит за допустимый диапазон");
    return result;
}

std::int64_t lstu::daysUntil(Date d) {
    if (!d.ok())
        throw std::invalid_argument("некорректная дата");

    const std::chrono::sys_days today{todayDate()};
    return (std::chrono::sys_days{d} - today).count();
}
