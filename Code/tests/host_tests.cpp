#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>

#include "button_events.hpp"
#include "ota_image.hpp"
#include "rgbw_color_math.hpp"
#include "rgbw_led.hpp"
#include "rgbw_pwm_math.hpp"
#include "zigbee_firmware_version.hpp"

struct EventRecord {
    uint8_t button;
    ButtonEvent event;
};

static void recordEvent(uint8_t button, ButtonEvent event, void *context)
{
    static_cast<std::vector<EventRecord> *>(context)->push_back({button, event});
}

class FakeEncoder final : public RgbwEncoder {
public:
    esp_err_t encode(const RgbwColor &next) override
    {
        if (fail) {
            return ESP_FAIL;
        }
        color = next;
        ++calls;
        return ESP_OK;
    }

    RgbwColor color{0, 0, 0, 0};
    unsigned calls{0};
    bool fail{false};
};

static void testLedStateChangesOnlyAfterSuccessfulEncode()
{
    FakeEncoder encoder;
    RgbwLed led(encoder);
    const RgbwColor next{10, 20, 30, 40};

    assert(led.setColor(next) == ESP_OK);
    assert(encoder.calls == 1);
    assert(led.color().red == 10 && led.color().green == 20);
    assert(led.color().blue == 30 && led.color().white == 40);

    encoder.fail = true;
    const RgbwColor rejected{1, 2, 3, 4};
    assert(led.setColor(rejected) == ESP_FAIL);
    assert(led.color().red == 10 && led.color().white == 40);
}

static void testPwmValueMapping()
{
    constexpr uint32_t max_duty = 8191;
    assert(rgbwPwmDuty(0, max_duty) == 0);
    assert(rgbwPwmDuty(255, max_duty) == max_duty);
    assert(rgbwPwmDuty(127, max_duty) == 4079);
    assert(rgbwPwmDuty(128, max_duty) == 4112);
}

static void testMiredColorTemperatureMapping()
{
    const RgbwColor warm = rgbwColorFromMireds(500, 73);
    const RgbwColor cool = rgbwColorFromMireds(153, 73);

    assert(warm.red > warm.green && warm.green > warm.blue);
    assert(cool.blue > warm.blue);
    assert(cool.red >= cool.green && cool.green >= cool.blue);
    assert(warm.white == 73 && cool.white == 73);
}

static void testHueSaturationColorMapping()
{
    const RgbwColor red = rgbwColorFromHueSaturation(0, 254, 73);
    const RgbwColor green = rgbwColorFromHueSaturation(85, 254, 73);
    const RgbwColor blue = rgbwColorFromHueSaturation(170, 254, 73);
    const RgbwColor white = rgbwColorFromHueSaturation(123, 0, 73);

    assert(red.red == 255 && red.green == 0 && red.blue == 0);
    assert(green.green == 255 && green.red < 4 && green.blue < 4);
    assert(blue.blue == 255 && blue.red < 4 && blue.green < 4);
    assert(white.red == 255 && white.green == 255 && white.blue == 255);
    assert(red.white == 73 && green.white == 73 && blue.white == 73 && white.white == 73);
}

static void testSingleDoubleLongAndBounce()
{
    const ButtonTiming timing{20, 300, 700};
    std::vector<EventRecord> events;
    ButtonEvents button(1, timing, recordEvent, &events);

    button.update(0, true);
    button.update(20, true);
    button.update(100, false);
    button.update(120, false);
    button.update(419, false);
    assert(events.empty());
    button.update(420, false);
    assert(events.size() == 1 && events[0].event == ButtonEvent::SinglePress);

    button.update(500, true);
    button.update(520, true);
    button.update(600, false);
    button.update(620, false);
    button.update(700, true);
    button.update(720, true);
    button.update(800, false);
    button.update(820, false);
    assert(events.size() == 2 && events[1].event == ButtonEvent::DoublePress);

    button.update(1000, true);
    button.update(1020, true);
    button.update(1720, true);
    button.update(1800, false);
    button.update(1820, false);
    assert(events.size() == 3 && events[2].event == ButtonEvent::LongPress);

    button.update(2000, true);
    button.update(2010, false);
    button.update(2030, false);
    button.update(2330, false);
    assert(events.size() == 3);
    for (const EventRecord &event : events) {
        assert(event.button == 1);
    }
}

static void testSecondLongPressKeepsFirstSingleEvent()
{
    const ButtonTiming timing{20, 300, 700};
    std::vector<EventRecord> events;
    ButtonEvents button(0, timing, recordEvent, &events);

    button.update(0, true);
    button.update(20, true);
    button.update(100, false);
    button.update(120, false);
    button.update(200, true);
    button.update(220, true);
    button.update(920, true);

    assert(events.size() == 2);
    assert(events[0].event == ButtonEvent::SinglePress);
    assert(events[1].event == ButtonEvent::LongPress);
}

static void testNetworkResetLongPressTiming()
{
    const ButtonTiming timing{30, 350, 3000};
    std::vector<EventRecord> events;
    ButtonEvents button(0, timing, recordEvent, &events);

    button.update(0, true);
    button.update(30, true);
    button.update(3029, true);
    assert(events.empty());
    button.update(3030, false);
    button.update(3060, false);
    button.update(3410, false);
    assert(events.size() == 1 && events[0].event == ButtonEvent::SinglePress);

    button.update(4000, true);
    button.update(4030, true);
    button.update(7029, true);
    assert(events.size() == 1);
    button.update(7030, true);
    button.update(8000, true);
    assert(events.size() == 2 && events[1].event == ButtonEvent::LongPress);
}

static std::vector<uint8_t> otaImage()
{
    std::vector<uint8_t> data(66, 0);
    data[0] = 0x1e; data[1] = 0xf1; data[2] = 0xee; data[3] = 0x0b;
    data[5] = 1; data[6] = 56;
    data[10] = 0x34; data[11] = 0x12; data[12] = 1;
    data[14] = 2; data[52] = 66; data[58] = 4;
    data[62] = 11; data[63] = 22; data[64] = 33; data[65] = 44;
    return data;
}

static void testOtaImageFragments()
{
    const auto data = otaImage();
    OtaImage image(0x1234, 1, 2, data.size(), 4);
    std::vector<uint8_t> output;
    for (size_t offset = 0; offset < data.size();)
    {
        const size_t size = std::min<size_t>(7, data.size() - offset);
        const uint8_t *payload = nullptr;
        size_t length = 0;
        assert(image.consume(offset, data.data() + offset, size, payload, length));
        if (length)
            output.insert(output.end(), payload, payload + length);
        offset += size;
    }
    assert(image.complete());
    assert((output == std::vector<uint8_t>{11, 22, 33, 44}));
}

static void testOtaImageRejectsInvalidData()
{
    const auto original = otaImage();
    const uint8_t *payload = nullptr;
    size_t length = 0;

    for (const size_t index : {size_t(0), size_t(10), size_t(14), size_t(52), size_t(56), size_t(58)})
    {
        auto data = original;
        data[index] ^= 0x01;
        OtaImage image(0x1234, 1, 2, data.size(), 4);
        assert(!image.consume(0, data.data(), data.size(), payload, length));
        assert(!image.complete());
    }
    OtaImage oversized(0x1234, 1, 2, original.size(), 3);
    assert(!oversized.consume(0, original.data(), original.size(), payload, length));
    OtaImage offset(0x1234, 1, 2, original.size(), 4);
    assert(!offset.consume(1, original.data(), 1, payload, length));
    OtaImage truncated(0x1234, 1, 2, original.size(), 4);
    assert(truncated.consume(0, original.data(), original.size() - 1, payload, length));
    assert(!truncated.complete());
}

static void testZigbeeFirmwareVersion()
{
    constexpr auto release = zigbeeFirmwareVersion("1.2.3");
    assert(release[0] == 5 && std::memcmp(release.data() + 1, "1.2.3", 5) == 0);
    constexpr auto development = zigbeeFirmwareVersion("1.2.3-abcd");
    assert(development[0] == 10 && std::memcmp(development.data() + 1, "1.2.3-abcd", 10) == 0);
    constexpr auto maximum = zigbeeFirmwareVersion("255.255.255.254");
    assert(maximum[0] == 15 && std::memcmp(maximum.data() + 1, "255.255.255.254", 15) == 0);
}

int main(int argc, char **argv)
{
    if (argc == 2 && std::strcmp(argv[1], "--ota") == 0)
    {
        testOtaImageFragments();
        testOtaImageRejectsInvalidData();
        testZigbeeFirmwareVersion();
        return 0;
    }
    testLedStateChangesOnlyAfterSuccessfulEncode();
    testPwmValueMapping();
    testMiredColorTemperatureMapping();
    testHueSaturationColorMapping();
    testSingleDoubleLongAndBounce();
    testSecondLongPressKeepsFirstSingleEvent();
    testNetworkResetLongPressTiming();
    testOtaImageFragments();
    testOtaImageRejectsInvalidData();
    testZigbeeFirmwareVersion();
    return 0;
}
