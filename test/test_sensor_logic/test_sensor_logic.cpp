#include <cmath>
#include <unity.h>

#include "sensor_logic.h"

void setUp() {}
void tearDown() {}

static void test_dht11_valid_and_rounding() {
    int t = 0;
    int h = 0;
    bool corrected = true;
    SensorReadError err = processDhtReading(23.6f, 54.4f, true, 0, 50, 0, 100, t, h, &corrected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorReadError::Ok), static_cast<uint8_t>(err));
    TEST_ASSERT_EQUAL_INT(24, t);
    TEST_ASSERT_EQUAL_INT(54, h);
    TEST_ASSERT_FALSE(corrected);
}

static void test_dht11_fixes_sign_bit_noise() {
    int t = 0;
    int h = 0;
    bool corrected = false;
    SensorReadError err = processDhtReading(-23.4f, 60.0f, true, 0, 50, 0, 100, t, h, &corrected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorReadError::Ok), static_cast<uint8_t>(err));
    TEST_ASSERT_EQUAL_INT(23, t);
    TEST_ASSERT_EQUAL_INT(60, h);
    TEST_ASSERT_TRUE(corrected);
}

static void test_dht11_rejects_nan_and_out_of_range() {
    int t = 0;
    int h = 0;
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::ReadFailed),
        static_cast<uint8_t>(processDhtReading(NAN, 50.0f, true, 0, 50, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::ReadFailed),
        static_cast<uint8_t>(processDhtReading(25.0f, NAN, true, 0, 50, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::OutOfRange),
        static_cast<uint8_t>(processDhtReading(51.0f, 50.0f, true, 0, 50, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::OutOfRange),
        static_cast<uint8_t>(processDhtReading(25.0f, 101.0f, true, 0, 50, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::OutOfRange),
        static_cast<uint8_t>(processDhtReading(25.0f, -1.0f, true, 0, 50, 0, 100, t, h)));
}

static void test_dht22_negative_and_zero_preserved() {
    int t = 0;
    int h = 0;
    bool corrected = true;
    SensorReadError err = processDhtReading(-25.6f, 45.0f, false, -40, 80, 0, 100, t, h, &corrected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorReadError::Ok), static_cast<uint8_t>(err));
    TEST_ASSERT_EQUAL_INT(-26, t);
    TEST_ASSERT_EQUAL_INT(45, h);
    TEST_ASSERT_FALSE(corrected);

    err = processDhtReading(0.0f, 50.0f, false, -40, 80, 0, 100, t, h, &corrected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorReadError::Ok), static_cast<uint8_t>(err));
    TEST_ASSERT_EQUAL_INT(0, t);
    TEST_ASSERT_EQUAL_INT(50, h);
    TEST_ASSERT_FALSE(corrected);
}

static void test_dht22_bounds_and_out_of_range() {
    int t = 0;
    int h = 0;
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::Ok),
        static_cast<uint8_t>(processDhtReading(-40.0f, 0.0f, false, -40, 80, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_INT(-40, t);
    TEST_ASSERT_EQUAL_INT(0, h);

    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::Ok),
        static_cast<uint8_t>(processDhtReading(80.0f, 100.0f, false, -40, 80, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_INT(80, t);
    TEST_ASSERT_EQUAL_INT(100, h);

    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::OutOfRange),
        static_cast<uint8_t>(processDhtReading(-41.0f, 50.0f, false, -40, 80, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::OutOfRange),
        static_cast<uint8_t>(processDhtReading(81.0f, 50.0f, false, -40, 80, 0, 100, t, h)));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(SensorReadError::ReadFailed),
        static_cast<uint8_t>(processDhtReading(NAN, 50.0f, false, -40, 80, 0, 100, t, h)));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_dht11_valid_and_rounding);
    RUN_TEST(test_dht11_fixes_sign_bit_noise);
    RUN_TEST(test_dht11_rejects_nan_and_out_of_range);
    RUN_TEST(test_dht22_negative_and_zero_preserved);
    RUN_TEST(test_dht22_bounds_and_out_of_range);
    return UNITY_END();
}
