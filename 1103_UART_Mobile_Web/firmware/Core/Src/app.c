#include "app.h"

#include <stdio.h>
#include <string.h>

#include "dht11.h"
#include "lcd.h"
#include "tim.h"
#include "usart.h"

#define APP_SAMPLE_PERIOD_SECONDS 1U
#define APP_UART_TIMEOUT_MS 1000U

static const uint8_t week_names[7][10] = {
    "Monday", "Tuesday", "Wednesday", "Thursday",
    "Friday", "Saturday", "Sunday"
};

static uint8_t year = 26U;
static uint8_t month = 12U;
static uint8_t day = 1U;
static uint8_t week_index = 2U;
static uint8_t hour = 13U;
static uint8_t minute = 3U;
static uint8_t second = 0U;

static volatile uint32_t display_hms = 130300UL;
static volatile uint8_t second_tick = 0U;
static volatile uint8_t display_dirty = 1U;
static volatile uint8_t sample_due = 1U;
static volatile uint8_t sample_divider = 0U;

static volatile uint32_t ack_count = 0U;
static volatile uint8_t ack_pending = 0U;
static volatile uint8_t receiving_sync = 0U;
static volatile uint8_t sync_rx_index = 0U;
static volatile uint8_t sync_ready = 0U;
static volatile uint8_t sync_rx[7] = {0};
static uint8_t uart_rx_byte = 0U;

static uint32_t sample_sequence = 0U;
static uint8_t have_sample = 0U;
static uint8_t sensor_error = 1U;
static uint8_t temperature_integer = 0U;
static uint8_t temperature_fraction = 0U;
static uint8_t humidity_integer = 0U;
static uint8_t humidity_fraction = 0U;
static uint32_t sample_age_seconds = 0U;

static void update_packed_time(void);

static uint8_t weekday_for_date(uint16_t full_year, uint8_t month_value, uint8_t day_value)
{
    static const uint8_t offsets[12] = {
        0U, 3U, 2U, 5U, 0U, 3U, 5U, 1U, 4U, 6U, 2U, 4U
    };
    uint16_t adjusted_year = full_year;

    if (month_value < 3U)
    {
        adjusted_year--;
    }

    return (uint8_t)(
        (adjusted_year +
         adjusted_year / 4U -
         adjusted_year / 100U +
         adjusted_year / 400U +
         offsets[month_value - 1U] +
         day_value) % 7U
    );
}

static void initialize_build_time(void)
{
    static const char month_names[12][4] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    char build_month[4] = {0};
    int build_day = 0;
    int build_year = 0;
    unsigned int build_hour = 0U;
    unsigned int build_minute = 0U;
    unsigned int build_second = 0U;
    uint8_t month_index;
    uint8_t sunday_based_weekday;

    if (sscanf(__DATE__, "%3s %d %d", build_month, &build_day, &build_year) != 3 ||
        sscanf(
            __TIME__,
            "%u:%u:%u",
            &build_hour,
            &build_minute,
            &build_second) != 3)
    {
        return;
    }

    for (month_index = 0U; month_index < 12U; month_index++)
    {
        if (strncmp(build_month, month_names[month_index], 3U) == 0)
        {
            month = (uint8_t)(month_index + 1U);
            day = (uint8_t)build_day;
            year = (uint8_t)(build_year % 100);
            hour = (uint8_t)build_hour;
            minute = (uint8_t)build_minute;
            second = (uint8_t)build_second;
            sunday_based_weekday = weekday_for_date(
                (uint16_t)build_year,
                month,
                day
            );
            week_index = sunday_based_weekday == 0U
                ? 7U
                : sunday_based_weekday;
            update_packed_time();
            return;
        }
    }
}

static uint8_t is_leap_year(uint8_t short_year)
{
    uint16_t full_year = (uint16_t)(2000U + short_year);
    return (uint8_t)(((full_year % 4U) == 0U && (full_year % 100U) != 0U) ||
                     (full_year % 400U) == 0U);
}

static uint8_t days_in_month(uint8_t short_year, uint8_t month_value)
{
    static const uint8_t days[12] = {
        31U, 28U, 31U, 30U, 31U, 30U,
        31U, 31U, 30U, 31U, 30U, 31U
    };

    if (month_value == 2U && is_leap_year(short_year))
    {
        return 29U;
    }
    return days[month_value - 1U];
}

static void update_packed_time(void)
{
    display_hms = ((uint32_t)hour * 10000UL) +
                  ((uint32_t)minute * 100UL) +
                  (uint32_t)second;
}

static void advance_clock_one_second(void)
{
    if (++second < 60U)
    {
        return;
    }

    second = 0U;
    if (++minute < 60U)
    {
        return;
    }

    minute = 0U;
    if (++hour < 24U)
    {
        return;
    }

    hour = 0U;
    week_index = (uint8_t)((week_index % 7U) + 1U);
    if (++day <= days_in_month(year, month))
    {
        return;
    }

    day = 1U;
    if (++month <= 12U)
    {
        return;
    }

    month = 1U;
    year = (uint8_t)((year + 1U) % 100U);
}

static void send_line(const char *line)
{
    HAL_UART_Transmit(
        &huart1,
        (uint8_t *)line,
        (uint16_t)strlen(line),
        APP_UART_TIMEOUT_MS
    );
}

static void update_time_screen(void)
{
    char date_line[32];
    char time_line[32];

    sprintf(
        date_line,
        "20%02u-%02u-%02u  %-9s",
        (unsigned int)year,
        (unsigned int)month,
        (unsigned int)day,
        week_names[week_index - 1U]
    );
    sprintf(
        time_line,
        " %02u:%02u:%02u ",
        (unsigned int)hour,
        (unsigned int)minute,
        (unsigned int)second
    );

    LCD_ShowString(12U, 88U, (u8 *)date_line, WHITE, BLUE, 16U, 0U);
    LCD_ShowString(14U, 112U, (u8 *)time_line, WHITE, BLUE, 32U, 0U);
}

static void update_sensor_screen(void)
{
    char temperature_line[40];
    char humidity_line[40];
    char status_line[40];

    if (have_sample)
    {
        sprintf(
            temperature_line,
            "TEMP  %2u.%u C       ",
            (unsigned int)temperature_integer,
            (unsigned int)temperature_fraction
        );
        sprintf(
            humidity_line,
            "HUMI  %2u.%u %%RH     ",
            (unsigned int)humidity_integer,
            (unsigned int)humidity_fraction
        );
    }
    else
    {
        strcpy(temperature_line, "TEMP  --.- C        ");
        strcpy(humidity_line, "HUMI  --.- %RH      ");
    }

    if (sensor_error)
    {
        sprintf(
            status_line,
            "DHT11 ERROR  AGE %2lus   ",
            (unsigned long)sample_age_seconds
        );
    }
    else
    {
        sprintf(
            status_line,
            "DHT11 LIVE # %lu         ",
            (unsigned long)sample_sequence
        );
    }

    LCD_ShowString(14U, 168U, (u8 *)temperature_line, BLUE, WHITE, 24U, 0U);
    LCD_ShowString(14U, 200U, (u8 *)humidity_line, GREEN, WHITE, 24U, 0U);
    LCD_ShowString(
        14U,
        224U,
        (u8 *)status_line,
        sensor_error ? RED : BLUE,
        WHITE,
        16U,
        0U
    );
}

static void sample_sensor(void)
{
    uint8_t temperature[2] = {0U, 0U};
    uint8_t humidity[2] = {0U, 0U};
    uint8_t read_status;
    char line[64];

    sample_sequence++;
    sample_age_seconds = 0U;

    /*
     * TIM7 scans the seven-segment display at 1 kHz. It must be paused
     * during the microsecond-sensitive DHT11 transaction.
     */
    (void)HAL_TIM_Base_Stop_IT(&htim7);
    read_status = DHT11_Read_Data(temperature, humidity);
    (void)HAL_TIM_Base_Start_IT(&htim7);

    if (read_status == 0U)
    {
        temperature_integer = temperature[0];
        temperature_fraction = temperature[1] % 10U;
        humidity_integer = humidity[0];
        humidity_fraction = humidity[1] % 10U;
        have_sample = 1U;
        sensor_error = 0U;

        sprintf(
            line,
            "ENV,%lu,%u.%u,%u.%u,OK\r\n",
            (unsigned long)sample_sequence,
            (unsigned int)temperature_integer,
            (unsigned int)temperature_fraction,
            (unsigned int)humidity_integer,
            (unsigned int)humidity_fraction
        );
    }
    else
    {
        sensor_error = 1U;
        sprintf(
            line,
            "ERR,DHT11_READ,%lu\r\n",
            (unsigned long)sample_sequence
        );
    }

    send_line(line);
    update_sensor_screen();
}

static uint8_t validate_sync_packet(const uint8_t packet[7])
{
    if (packet[1] < 1U || packet[1] > 12U)
    {
        return 0U;
    }
    if (packet[2] < 1U ||
        packet[2] > days_in_month(packet[0], packet[1]))
    {
        return 0U;
    }
    if (packet[3] < 1U || packet[3] > 7U)
    {
        return 0U;
    }
    if (packet[4] > 23U || packet[5] > 59U || packet[6] > 59U)
    {
        return 0U;
    }
    return 1U;
}

void App_Init(void)
{
    uint8_t temperature[2] = {0U, 0U};
    uint8_t humidity[2] = {0U, 0U};

    initialize_build_time();
    LCD_Clear(WHITE);
    LCD_Fill(0U, 0U, lcddev.width, 72U, BLUE);
    LCD_ShowString(
        12U,
        16U,
        (u8 *)"ENV MONITOR / STM32F407",
        WHITE,
        BLUE,
        24U,
        0U
    );
    LCD_ShowString(
        12U,
        48U,
        (u8 *)"LOCAL DISPLAY + USART1 115200",
        WHITE,
        BLUE,
        16U,
        0U
    );
    update_time_screen();

    HAL_Delay(1200U);
    if (DHT11_Init() == 0U)
    {
        HAL_Delay(1100U);
        if (DHT11_Read_Data(temperature, humidity) == 0U)
        {
            temperature_integer = temperature[0];
            temperature_fraction = temperature[1] % 10U;
            humidity_integer = humidity[0];
            humidity_fraction = humidity[1] % 10U;
            have_sample = 1U;
            sensor_error = 0U;
        }
        else
        {
            sensor_error = 1U;
        }
    }
    else
    {
        sensor_error = 1U;
    }

    update_packed_time();
    update_sensor_screen();
    sample_divider = 0U;
    sample_due = 0U;
    (void)HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1U);
}

void App_OnSecondTick(void)
{
    advance_clock_one_second();
    update_packed_time();
    display_dirty = 1U;

    if (have_sample)
    {
        sample_age_seconds++;
        if (sensor_error)
        {
            display_dirty = 2U;
        }
    }

    if (++sample_divider >= APP_SAMPLE_PERIOD_SECONDS)
    {
        sample_divider = 0U;
        sample_due = 1U;
    }
    second_tick = 1U;
}

void App_Process(void)
{
    char line[80];
    uint8_t packet[7];
    uint8_t packet_ready = 0U;

    if (ack_pending)
    {
        uint32_t count;

        __disable_irq();
        count = ack_count;
        ack_pending = 0U;
        __enable_irq();

        sprintf(line, "ACK,%lu\r\n", (unsigned long)count);
        send_line(line);
    }

    if (sync_ready)
    {
        __disable_irq();
        memcpy(packet, (const void *)sync_rx, sizeof(packet));
        sync_ready = 0U;
        __enable_irq();
        packet_ready = 1U;
    }

    if (packet_ready)
    {
        if (validate_sync_packet(packet))
        {
            __disable_irq();
            year = packet[0];
            month = packet[1];
            day = packet[2];
            week_index = packet[3];
            hour = packet[4];
            minute = packet[5];
            second = packet[6];
            update_packed_time();
            __enable_irq();

            update_time_screen();
            sprintf(
                line,
                "TIME,OK,20%02u-%02u-%02u %02u:%02u:%02u\r\n",
                (unsigned int)year,
                (unsigned int)month,
                (unsigned int)day,
                (unsigned int)hour,
                (unsigned int)minute,
                (unsigned int)second
            );
            send_line(line);
        }
        else
        {
            send_line("TIME,INVALID,RANGE_OR_DATE\r\n");
        }
    }

    if (sample_due)
    {
        sample_due = 0U;
        sample_sensor();
    }

    if (display_dirty)
    {
        uint8_t dirty = display_dirty;
        display_dirty = 0U;
        update_time_screen();
        if (dirty == 2U)
        {
            update_sensor_screen();
        }
    }

    second_tick = 0U;
}

void App_GetTimeDigits(uint8_t digits[6])
{
    uint32_t packed = display_hms;

    digits[0] = (uint8_t)((packed / 100000UL) % 10UL);
    digits[1] = (uint8_t)((packed / 10000UL) % 10UL);
    digits[2] = (uint8_t)((packed / 1000UL) % 10UL);
    digits[3] = (uint8_t)((packed / 100UL) % 10UL);
    digits[4] = (uint8_t)((packed / 10UL) % 10UL);
    digits[5] = (uint8_t)(packed % 10UL);
}

void App_OnUartRx(uint8_t byte)
{
    if (byte == 0xFFU)
    {
        ack_count++;
        ack_pending = 1U;
        receiving_sync = 1U;
        sync_rx_index = 0U;
        return;
    }

    if (!receiving_sync)
    {
        return;
    }

    sync_rx[sync_rx_index++] = byte;
    if (sync_rx_index >= 7U)
    {
        receiving_sync = 0U;
        sync_rx_index = 0U;
        sync_ready = 1U;
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        App_OnUartRx(uart_rx_byte);
        HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1U);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        HAL_UART_Receive_IT(&huart1, &uart_rx_byte, 1U);
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    static uint32_t last_tick[3] = {0U, 0U, 0U};
    uint32_t now = HAL_GetTick();
    uint8_t index;

    switch (GPIO_Pin)
    {
        case GPIO_PIN_0:
            index = 0U;
            break;
        case GPIO_PIN_1:
            index = 1U;
            break;
        case GPIO_PIN_2:
            index = 2U;
            break;
        default:
            return;
    }

    if ((now - last_tick[index]) < 200U)
    {
        return;
    }
    last_tick[index] = now;

    if (GPIO_Pin == GPIO_PIN_0)
    {
        hour = (uint8_t)((hour + 1U) % 24U);
    }
    else if (GPIO_Pin == GPIO_PIN_1)
    {
        minute = (uint8_t)((minute + 1U) % 60U);
    }
    else
    {
        second = (uint8_t)((second + 1U) % 60U);
    }

    update_packed_time();
    display_dirty = 1U;
}
