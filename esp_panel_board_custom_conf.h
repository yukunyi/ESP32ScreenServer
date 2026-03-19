#pragma once

#define ESP_PANEL_BOARD_DEFAULT_USE_CUSTOM  (1)

#if ESP_PANEL_BOARD_DEFAULT_USE_CUSTOM

#define ESP_PANEL_BOARD_NAME                "Custom:ESP32S3-8048S070"
#define ESP_PANEL_BOARD_WIDTH               (800)
#define ESP_PANEL_BOARD_HEIGHT              (480)

#define ESP_PANEL_BOARD_USE_LCD             (1)

#if ESP_PANEL_BOARD_USE_LCD

#define ESP_PANEL_BOARD_LCD_CONTROLLER      EK9716B
#define ESP_PANEL_BOARD_LCD_BUS_TYPE        (ESP_PANEL_BUS_TYPE_RGB)

#if ESP_PANEL_BOARD_LCD_BUS_TYPE == ESP_PANEL_BUS_TYPE_RGB

#define ESP_PANEL_BOARD_LCD_RGB_USE_CONTROL_PANEL       (0)
#define ESP_PANEL_BOARD_LCD_RGB_CLK_HZ                  (16 * 1000 * 1000)
#define ESP_PANEL_BOARD_LCD_RGB_HPW                     (30)
#define ESP_PANEL_BOARD_LCD_RGB_HBP                     (16)
#define ESP_PANEL_BOARD_LCD_RGB_HFP                     (180)
#define ESP_PANEL_BOARD_LCD_RGB_VPW                     (13)
#define ESP_PANEL_BOARD_LCD_RGB_VBP                     (10)
#define ESP_PANEL_BOARD_LCD_RGB_VFP                     (12)
#define ESP_PANEL_BOARD_LCD_RGB_PCLK_ACTIVE_NEG         (1)
#define ESP_PANEL_BOARD_LCD_RGB_DATA_WIDTH              (16)
#define ESP_PANEL_BOARD_LCD_RGB_PIXEL_BITS              (ESP_PANEL_LCD_COLOR_BITS_RGB565)
#define ESP_PANEL_BOARD_LCD_RGB_BOUNCE_BUF_SIZE         (ESP_PANEL_BOARD_WIDTH * 20)
#define ESP_PANEL_BOARD_LCD_RGB_IO_HSYNC                (39)
#define ESP_PANEL_BOARD_LCD_RGB_IO_VSYNC                (40)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DE                   (41)
#define ESP_PANEL_BOARD_LCD_RGB_IO_PCLK                 (42)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DISP                 (-1)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA0                (15)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA1                (7)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA2                (6)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA3                (5)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA4                (4)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA5                (9)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA6                (46)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA7                (3)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA8                (8)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA9                (16)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA10               (1)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA11               (14)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA12               (21)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA13               (47)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA14               (48)
#define ESP_PANEL_BOARD_LCD_RGB_IO_DATA15               (45)

#endif

#define ESP_PANEL_BOARD_LCD_COLOR_BITS          (ESP_PANEL_LCD_COLOR_BITS_RGB565)
#define ESP_PANEL_BOARD_LCD_COLOR_BGR_ORDER     (0)
#define ESP_PANEL_BOARD_LCD_COLOR_INEVRT_BIT    (0)
#define ESP_PANEL_BOARD_LCD_SWAP_XY             (0)
#define ESP_PANEL_BOARD_LCD_MIRROR_X            (0)
#define ESP_PANEL_BOARD_LCD_MIRROR_Y            (0)
#define ESP_PANEL_BOARD_LCD_GAP_X               (0)
#define ESP_PANEL_BOARD_LCD_GAP_Y               (0)
#define ESP_PANEL_BOARD_LCD_RST_IO              (-1)
#define ESP_PANEL_BOARD_LCD_RST_LEVEL           (0)

#endif

#define ESP_PANEL_BOARD_USE_TOUCH               (0)
#define ESP_PANEL_BOARD_USE_BACKLIGHT           (0)

#define ESP_PANEL_BOARD_CUSTOM_FILE_VERSION_MAJOR 1
#define ESP_PANEL_BOARD_CUSTOM_FILE_VERSION_MINOR 2
#define ESP_PANEL_BOARD_CUSTOM_FILE_VERSION_PATCH 0

#endif
