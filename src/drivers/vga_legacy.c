/* vga.c - Implementacion de operaciones de E/S sobre el framebuffer VGA
   y el controlador CRTC para modo texto 80x25. */

#include "drivers/vga_legacy.h"

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void write_letter_to_buffer(uint8_t letter, uint16_t row, uint16_t col, uint8_t fg_color,
                            uint8_t bg_color)
{
    volatile uint16_t *framebuffer = (volatile uint16_t *)FRAMEBUFFER;

    uint16_t attribute = ((uint32_t)bg_color << 4U) | ((uint32_t)fg_color & 0x0FU);
    uint16_t character_with_attribute = ((uint32_t)attribute << 8U) | ((uint32_t)letter & 0x00FFU);

    uint16_t position = (row * 80) + col;
    // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference)
    framebuffer[position] = character_with_attribute;
}

void move_cursor(uint16_t pos)
{
    uint16_t pos_low_byte = pos & 0x00FFU;
    uint16_t pos_high_byte = ((uint32_t)pos >> 8U) & 0x00FFU;

    outb(CRTC_CMD_PORT, CURSOR_POS_HIGH_BYTE_CMD);
    outb(CRTC_DATA_PORT, pos_high_byte);
    outb(CRTC_CMD_PORT, CURSOR_POS_LOW_BYTE_CMD);
    outb(CRTC_DATA_PORT, pos_low_byte);
}

void scroll(uint16_t row)
{
    uint16_t pos = 80 * row;
    uint16_t pos_low_byte = pos & 0x00FFU;
    uint16_t pos_high_byte = ((uint32_t)pos >> 8U) & 0x00FFU;

    outb(CRTC_CMD_PORT, SCREEN_START_POS_HIGH_BYTE_CMD);
    outb(CRTC_DATA_PORT, pos_high_byte);
    outb(CRTC_CMD_PORT, SCREEN_START_POS_LOW_BYTE_CMD);
    outb(CRTC_DATA_PORT, pos_low_byte);
}

void write_letter_to_screen(const char c, uint16_t pos)
{
    write_letter_to_buffer(c, 0, pos, WHITE, BLACK);
}

void write_to_screen(const char *buf, uint16_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        write_letter_to_buffer(buf[i], 0, i, WHITE, BLACK);
    }
    move_cursor(len);
}

void print_byte(const uint8_t *pbyte, uint32_t pos)
{
    for (int16_t bit = 0; bit < 8; bit++) {
        uint8_t mask = (uint8_t)(0x1U << (7U - bit));
        if (*pbyte & mask) {
            write_letter_to_screen('1', pos + bit);
        } else {
            write_letter_to_screen('0', pos + bit);
        }
    }
}

void style_cursor(CursorStyle cstyle)
{
    uint8_t start;
    switch (cstyle) {
    case BIG:
        outb(CRTC_CMD_PORT, CURSOR_STYLE_START_CMD);
        outb(CRTC_DATA_PORT, 0x00);
        break;

    case SMALL:
        outb(CRTC_CMD_PORT, CURSOR_STYLE_START_CMD);
        outb(CRTC_DATA_PORT, 0x0C);
        break;

    case DISABLE:
        outb(CRTC_CMD_PORT, CURSOR_STYLE_START_CMD);
        start = inb(CRTC_DATA_PORT);
        outb(CRTC_DATA_PORT, start | 0x20U);
        break;

    case ENABLE:
        outb(CRTC_CMD_PORT, CURSOR_STYLE_START_CMD);
        start = inb(CRTC_DATA_PORT);
        outb(CRTC_DATA_PORT, start & 0xBFU);
        break;

    default:
        break;
    }
}
