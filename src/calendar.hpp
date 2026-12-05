#pragma once
#include <string>
#include <unordered_set>

#include "date.hpp"

namespace ypx {

enum class BusinessDayConvention { None, Following, ModifiedFollowing, Preceding };

inline BusinessDayConvention parseBusinessDayConvention(const std::string& name) {
    if (name == "NONE") return BusinessDayConvention::None;
    if (name == "FOLLOWING") return BusinessDayConvention::Following;
    if (name == "MODFOLLOWING") return BusinessDayConvention::ModifiedFollowing;
    if (name == "PRECEDING") return BusinessDayConvention::Preceding;
    throw std::invalid_argument("unknown business day convention: " + name);
}

// Saturday/Sunday weekends plus an explicit holiday set.
class Calendar {
public:
    void addHoliday(Date holiday) { holidays_.insert(holiday.serial()); }

    bool isBusinessDay(Date date) const {
        const int weekday = date.weekday();
        if (weekday == 0 || weekday == 6) return false;
        return holidays_.find(date.serial()) == holidays_.end();
    }

    Date adjust(Date date, BusinessDayConvention convention) const {
        if (convention == BusinessDayConvention::None) return date;
        const int searchLimit = 400;  // bounded: a pathological holiday set cannot hang the engine
        auto walk = [&](Date start, int step) {
            Date cursor = start;
            for (int i = 0; i < searchLimit && !isBusinessDay(cursor); ++i) cursor = cursor.addDays(step);
            if (!isBusinessDay(cursor)) throw std::invalid_argument("no business day found near date");
            return cursor;
        };
        if (convention == BusinessDayConvention::Following) return walk(date, +1);
        if (convention == BusinessDayConvention::Preceding) return walk(date, -1);
        const Date following = walk(date, +1);
        if (following.civil().month != date.civil().month) return walk(date, -1);
        return following;
    }

private:
    std::unordered_set<int32_t> holidays_;
};

}  // namespace ypx
