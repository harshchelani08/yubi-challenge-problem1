#pragma once
// Civil-calendar date arithmetic on integer day serials (days since 1970-01-01).
// Pure integer math (Hinnant's algorithms): no locale, no timezone, no libc time functions.
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace ypx {

struct CivilDate {
    int year;
    int month;
    int day;
};

inline bool isLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

inline int daysInMonth(int year, int month) {
    static const int daysPerMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (month == 2 && isLeapYear(year)) ? 29 : daysPerMonth[month - 1];
}

inline int64_t daysFromCivil(int year, int month, int day) {
    year -= (month <= 2) ? 1 : 0;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const int64_t yearOfEra = year - era * 400;
    const int64_t dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + dayOfEra - 719468;
}

inline CivilDate civilFromDays(int64_t serial) {
    serial += 719468;
    const int64_t era = (serial >= 0 ? serial : serial - 146096) / 146097;
    const int64_t dayOfEra = serial - era * 146097;
    const int64_t yearOfEra =
        (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int64_t year = yearOfEra + era * 400;
    const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const int64_t monthPrime = (5 * dayOfYear + 2) / 153;
    const int day = static_cast<int>(dayOfYear - (153 * monthPrime + 2) / 5 + 1);
    const int month = static_cast<int>(monthPrime < 10 ? monthPrime + 3 : monthPrime - 9);
    return {static_cast<int>(year + (month <= 2 ? 1 : 0)), month, day};
}

class Date {
public:
    Date() : serial_(0) {}

    static Date fromSerial(int32_t serial) {
        Date date;
        date.serial_ = serial;
        return date;
    }

    static Date fromCivil(int year, int month, int day) {
        if (year < 1900 || year > 2300) throw std::invalid_argument("year out of range 1900..2300");
        if (month < 1 || month > 12) throw std::invalid_argument("month out of range");
        if (day < 1 || day > daysInMonth(year, month)) throw std::invalid_argument("day out of range");
        return fromSerial(static_cast<int32_t>(daysFromCivil(year, month, day)));
    }

    // Strict "YYYY-MM-DD" only.
    static Date parseIso(const std::string& text) {
        if (text.size() != 10 || text[4] != '-' || text[7] != '-')
            throw std::invalid_argument("date must be YYYY-MM-DD: '" + text + "'");
        auto digitsToInt = [&](size_t from, size_t count) {
            int value = 0;
            for (size_t i = from; i < from + count; ++i) {
                if (text[i] < '0' || text[i] > '9')
                    throw std::invalid_argument("date must be YYYY-MM-DD: '" + text + "'");
                value = value * 10 + (text[i] - '0');
            }
            return value;
        };
        return fromCivil(digitsToInt(0, 4), digitsToInt(5, 2), digitsToInt(8, 2));
    }

    int32_t serial() const { return serial_; }
    CivilDate civil() const { return civilFromDays(serial_); }

    // 0 = Sunday ... 6 = Saturday. 1970-01-01 was a Thursday (4).
    int weekday() const { return static_cast<int>(((serial_ % 7) + 7 + 4) % 7); }

    bool isEndOfMonth() const {
        const CivilDate parts = civil();
        return parts.day == daysInMonth(parts.year, parts.month);
    }

    Date addMonths(int monthsToAdd, bool snapToEndOfMonth) const {
        const CivilDate parts = civil();
        const int totalMonths = parts.year * 12 + (parts.month - 1) + monthsToAdd;
        const int newYear = (totalMonths >= 0) ? totalMonths / 12 : -((-totalMonths + 11) / 12);
        const int newMonth = totalMonths - newYear * 12 + 1;
        const int lastDay = daysInMonth(newYear, newMonth);
        int newDay = parts.day < lastDay ? parts.day : lastDay;
        if (snapToEndOfMonth && isEndOfMonth()) newDay = lastDay;
        return fromCivil(newYear, newMonth, newDay);
    }

    Date addDays(int days) const { return fromSerial(serial_ + days); }

    std::string toIso() const {
        const CivilDate parts = civil();
        char buffer[16];
        std::snprintf(buffer, sizeof buffer, "%04d-%02d-%02d", parts.year, parts.month, parts.day);
        return buffer;
    }

    int daysSince(const Date& earlier) const { return serial_ - earlier.serial_; }

    bool operator==(const Date& other) const { return serial_ == other.serial_; }
    bool operator!=(const Date& other) const { return serial_ != other.serial_; }
    bool operator<(const Date& other) const { return serial_ < other.serial_; }
    bool operator<=(const Date& other) const { return serial_ <= other.serial_; }
    bool operator>(const Date& other) const { return serial_ > other.serial_; }
    bool operator>=(const Date& other) const { return serial_ >= other.serial_; }

private:
    int32_t serial_;
};

}  // namespace ypx
