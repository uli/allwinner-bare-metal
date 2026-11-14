// SPDX-License-Identifier: MIT
// Copyright (c) 2021 Ulrich Hecht

#include "rtc.h"
#include <stdint.h>

#ifdef AWBM_PLATFORM_h3
# define RTC_BASE	0x01f00000
#elif defined(AWBM_PLATFORM_h616)
# define RTC_BASE	0x07000000
#else
# error unknown platform
#endif

#define RTC_REG(n) (*(volatile uint32_t *)(RTC_BASE + (n)))

#define RTC_LOSC_CTRL_REG RTC_REG(0x00)
#define RTC_YY_MM_DD_REG  RTC_REG(0x10)
#define RTC_HH_MM_SS_REG  RTC_REG(0x14)

#ifdef AWBM_PLATFORM_h3

// H3: RTC_YY_MM_DD_REG carries year (6 bit, offset 2000), month (4 bit) and
// day (5 bit); RTC_HH_MM_SS_REG carries the hour, minute, second and a
// weekday field in bits 31:29.

static void wait_for_time_write(void)
{
    while (RTC_LOSC_CTRL_REG & (1 << 8)) {
        // XXX: timeout
    }
}

static void wait_for_date_write(void)
{
    while (RTC_LOSC_CTRL_REG & (1 << 7)) {
        // XXX: timeout
    }
}

void rtc_set_date(int day, int month, int year)
{
    RTC_YY_MM_DD_REG =
        (RTC_YY_MM_DD_REG & (1 << 22)) | 	// preserve leap year
        // Y2.064K, anyone?
        (((year - 2000) & 0x3f) << 16) |
        ((month 	& 0x0f) << 8) |
        ((day		& 0x1f) << 0);
    // XXX: leap year?
    wait_for_date_write();
}

void rtc_set_weekday(int wday)
{
    RTC_HH_MM_SS_REG =
        (RTC_HH_MM_SS_REG & 0x1fffffff) |	// preserve time
        ((wday & 0x7) << 29);
    wait_for_time_write();
}

void rtc_set_time(int hour, int minute, int second)
{
    RTC_HH_MM_SS_REG =
        (RTC_HH_MM_SS_REG & (7 << 29))	|	// preserve weekday
        ((hour   & 0x1f) << 16) |
        ((minute & 0x3f) << 8) |
        ((second & 0x3f) << 0);
    wait_for_time_write();
}

int rtc_get_year(void) {
    return ((RTC_YY_MM_DD_REG >> 16) & 0x3f) + 2000;
}

int rtc_get_month(void) {
    return (RTC_YY_MM_DD_REG >> 8) & 0x0f;
}

int rtc_get_day(void) {
    return (RTC_YY_MM_DD_REG >> 0) & 0x1f;
}

int rtc_get_weekday(void) {
    return RTC_HH_MM_SS_REG >> 29;
}

int rtc_get_hour(void) {
    return (RTC_HH_MM_SS_REG >> 16) & 0x1f;
}

int rtc_get_minute(void) {
    return (RTC_HH_MM_SS_REG >> 8) & 0x3f;
}

int rtc_get_second(void) {
    return (RTC_HH_MM_SS_REG >> 0) & 0x3f;
}

#endif	// AWBM_PLATFORM_h3

#ifdef AWBM_PLATFORM_h616

// H616: RTC_DAY_REG (0x10) is a plain 16 bit day counter counting days
// since 1970-01-01 (UDF = undefined after power-on, so 0 also means
// "not set"), RTC_HH_MM_SS_REG (0x14) has hour[20:16], minute[13:8] and
// second[5:0]. There is no year/month/day and no weekday field; those are
// computed here.
// LOSC_CTRL_REG bit 7 (DAY access busy) and bit 8 (HH-MM-SS access busy)
// are set by a write and cleared when the value has latched - the
// registers must not be written while they are set.

static void wait_for_time_write(void)
{
    while (RTC_LOSC_CTRL_REG & (1 << 8)) {
        // XXX: timeout
    }
}

static void wait_for_date_write(void)
{
    while (RTC_LOSC_CTRL_REG & (1 << 7)) {
        // XXX: timeout
    }
}

// days since 1970-01-01 -> yyyy-mm-dd (Howard Hinnant's civil_from_days)
static void days_to_date(unsigned days, int *year, int *month, int *day)
{
    days += 719468;
    unsigned era = days / 146097;
    unsigned doe = days - era * 146097;            // [0, 146096]
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned y = yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);  // [0, 365]
    unsigned mp = (5 * doy + 2) / 153;             // [0, 11]
    unsigned d = doy - (153 * mp + 2) / 5 + 1;     // [1, 31]
    unsigned m = mp + (mp < 10 ? 3 : -9);          // [1, 12]

    *year = (int)(y + (m <= 2));
    *month = (int)m;
    *day = (int)d;
}

// yyyy-mm-dd -> days since 1970-01-01 (days_from_civil)
static unsigned date_to_days(int year, int month, int day)
{
    int y = year - (month <= 2);
    unsigned era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = y - era * 400;                  // [0, 399]
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + doe - 719468;
}

static unsigned rtc_read_day_counter(void)
{
    return RTC_YY_MM_DD_REG & 0xffff;
}

void rtc_set_date(int day, int month, int year)
{
    wait_for_date_write();

    RTC_YY_MM_DD_REG = date_to_days(year, month, day);

    wait_for_date_write();
}

// The H616 has no weekday register - the weekday follows from the day
// counter, so setting it means shifting the day counter. 1970-01-01 was a
// Thursday, and, as on H3, wday 0 == Sunday.
void rtc_set_weekday(int wday)
{
    unsigned days = rtc_read_day_counter();
    unsigned cur = (days + 4) % 7;

    wait_for_date_write();

    RTC_YY_MM_DD_REG = days + ((wday & 7) + 7 - cur) % 7;

    wait_for_date_write();
}

void rtc_set_time(int hour, int minute, int second)
{
    wait_for_time_write();

    RTC_HH_MM_SS_REG =
        ((hour   & 0x1f) << 16) |
        ((minute & 0x3f) << 8) |
        ((second & 0x3f) << 0);

    wait_for_time_write();
}

int rtc_get_year(void)
{
    int year, month, day;

    days_to_date(rtc_read_day_counter(), &year, &month, &day);

    return year;
}

int rtc_get_month(void)
{
    int year, month, day;

    days_to_date(rtc_read_day_counter(), &year, &month, &day);

    return month;
}

int rtc_get_day(void)
{
    int year, month, day;

    days_to_date(rtc_read_day_counter(), &year, &month, &day);

    return day;
}

int rtc_get_weekday(void)
{
    return (rtc_read_day_counter() + 4) % 7;
}

int rtc_get_hour(void) {
    return (RTC_HH_MM_SS_REG >> 16) & 0x1f;
}

int rtc_get_minute(void) {
    return (RTC_HH_MM_SS_REG >> 8) & 0x3f;
}

int rtc_get_second(void) {
    return (RTC_HH_MM_SS_REG >> 0) & 0x3f;
}

#endif	// AWBM_PLATFORM_h616