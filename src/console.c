#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app.h"
#include "channel.h"
#include "console.h"
#include "driver/bk4819.h"
#include "driver/uart.h"
#include "radio.h"
#include "settings.h"
#include "settings_pager.h"
#include "driver/eeprom.h"
#include "version.h"

#define LINE_MAX 40
#define FIFO_READ_MAX 32
#define CLONE_FRAME_MAX 192
// CHIRP may write the codeplug (below 0x1D00) and the pager settings (0x1D10-0x1DFF).
// The firmware settings page 0x1D00-0x1D0F and the calibration (0x1E00 and up) are never overwritten.
#define CLONE_WRITE_LIMIT 0x1E00
#define CLONE_FIRMWARE_SETTINGS_START 0x1D00
#define CLONE_PAGER_SETTINGS_START 0x1D10

static const uint8_t sObfuscation[16] = {
    0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
    0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80,
};

static char    sLine[LINE_MAX];
static uint8_t sLineLen;
static bool    sOverflow;
static uint8_t sAutoRead = 4;
static bool    sEvents;   // asynchronous "I"/"D" lines, off by default (see console.h)
static uint8_t sFrame[CLONE_FRAME_MAX];
static uint16_t sFrameLength;
static uint16_t sFrameExpected;
static bool sCloneSession;
static uint16_t sCloneQuietTicks;

// ------------------------------------------------------------ output

static void PutHex(uint32_t v, uint8_t digits)
{
    char buf[8];
    for (int i = digits - 1; i >= 0; i--) {
        buf[i] = "0123456789ABCDEF"[v & 0xF];
        v >>= 4;
    }
    UART_Send(buf, digits);
}

static void Error(const char *why);
static void Execute(const char *line);

static uint16_t CloneCrc16(const uint8_t *data, uint16_t length)
{
    uint16_t crc = 0;
    for (uint16_t i = 0; i < length; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void CloneSend(const uint8_t *message, uint8_t length)
{
    uint8_t frame[CLONE_FRAME_MAX];
    const uint16_t crc = CloneCrc16(message, length);
    frame[0] = 0xAB;
    frame[1] = 0xCD;
    frame[2] = length;
    frame[3] = 0;

    for (uint16_t i = 0; i < length; i++) {
        frame[4 + i] = message[i] ^ sObfuscation[i % sizeof(sObfuscation)];
    }
    frame[4 + length] = (uint8_t)crc ^ sObfuscation[length % sizeof(sObfuscation)];
    frame[5 + length] = (uint8_t)(crc >> 8) ^ sObfuscation[(length + 1) % sizeof(sObfuscation)];
    frame[6 + length] = 0xDC;
    frame[7 + length] = 0xBA;
    UART_Send(frame, length + 8);
}

static void CloneHandleMessage(const uint8_t *message, uint8_t length)
{
    if (length < 4) {
        return;
    }

    const uint16_t id = (uint16_t)message[0] | ((uint16_t)message[1] << 8);
    const uint16_t body_length = (uint16_t)message[2] | ((uint16_t)message[3] << 8);
    if ((uint16_t)(body_length + 4) != length) {
        return;
    }

    sCloneSession = true;
    sCloneQuietTicks = 0;

    if (id == 0x0514 && body_length == 4) {
        uint8_t reply[28] = { 0x15, 0x05, 0x18, 0x00 };
        static const char firmware[] = CHIRP_FIRMWARE_ID;
        _Static_assert(sizeof(firmware) - 1 <= sizeof(reply) - 4, "CHIRP firmware ID too long");
        memcpy(reply + 4, firmware, sizeof(firmware) - 1);
        CloneSend(reply, sizeof(reply));
        return;
    }

    if (id == 0x051B && body_length == 8) {
        const uint16_t address = (uint16_t)message[4] | ((uint16_t)message[5] << 8);
        const uint8_t size = message[6];
        if (size == 0 || size > 0x80 || (uint32_t)address + size > 0x2000) {
            return;
        }

        uint8_t reply[140] = { 0x1C, 0x05, 0, 0, 0, 0, 0, 0 };
        const uint8_t reply_length = size + 8;
        reply[2] = reply_length - 4;
        reply[4] = address & 0xFF;
        reply[5] = address >> 8;
        reply[6] = size;
        EEPROM_ReadBuffer(address, reply + 8, size);
        CloneSend(reply, reply_length);
        return;
    }

    if (id == 0x051D && body_length >= 8) {
        const uint16_t address = (uint16_t)message[4] | ((uint16_t)message[5] << 8);
        const uint8_t size = message[6];
        if (size == 0 || size > 0x80 || body_length != (uint16_t)(size + 8)
            || (address & 7u) != 0 || (size & 7u) != 0
            || (uint32_t)address + size > CLONE_WRITE_LIMIT) {
            return;
        }

        for (uint8_t offset = 0; offset < size; offset += 8) {
            const uint16_t page = address + offset;
            if (page >= CLONE_FIRMWARE_SETTINGS_START && page < CLONE_PAGER_SETTINGS_START) {
                continue;   // acknowledged but kept: CHIRP holds a stale copy of these settings
            }
            EEPROM_WriteBuffer(page, message + 12 + offset);
        }

        uint8_t reply[8] = { 0x1E, 0x05, 0x04, 0x00,
            (uint8_t)address, (uint8_t)(address >> 8), size, 0 };
        CloneSend(reply, sizeof(reply));
        return;
    }

    if (id == 0x05DD) {
        SETTINGS_PAGER_Load();   // CHIRP may have changed the pager settings
        RadioChannel_t channel;
        if (gSettings.channel_number > 0
            && CHANNEL_Read(gSettings.channel_number - 1, &channel)) {
            CHANNEL_ApplyToSettings(gSettings.channel_number - 1, &channel);
            SETTINGS_Save();
            RADIO_Apply();
        }
    }
}

static void CloneProcessFrame(void)
{
    const uint8_t payload_length = sFrame[2];
    if (sFrame[3] != 0 || payload_length + 2 >= CLONE_FRAME_MAX
        || sFrame[4 + payload_length + 2] != 0xDC
        || sFrame[5 + payload_length + 2] != 0xBA) {
        return;
    }

    uint8_t decoded[CLONE_FRAME_MAX];
    for (uint16_t i = 0; i < payload_length + 2; i++) {
        decoded[i] = sFrame[4 + i] ^ sObfuscation[i % sizeof(sObfuscation)];
    }
    const uint16_t received_crc = (uint16_t)decoded[payload_length]
        | ((uint16_t)decoded[payload_length + 1] << 8);
    if (received_crc != CloneCrc16(decoded, payload_length)) {
        return;
    }

    CloneHandleMessage(decoded, payload_length);
}

static void ConsoleProcessByte(uint8_t c)
{
    if (c == '\r' || c == '\n') {
        if (sOverflow)
            Error("line too long");
        else if (sLineLen) {
            sLine[sLineLen] = '\0';
            Execute(sLine);
        }
        sLineLen = 0;
        sOverflow = false;
    } else if (sLineLen < LINE_MAX - 1) {
        sLine[sLineLen++] = (char)c;
    } else {
        sOverflow = true;
    }
}

static void Newline(void) { UART_Send("\r\n", 2); }

static void DumpFifo(uint8_t words)
{
    UART_Send("D", 1);
    for (uint8_t i = 0; i < words; i++) {
        UART_Send(" ", 1);
        PutHex(BK4819_ReadRegister(BK4819_REG_5F), 4);
    }
    Newline();
}

// ------------------------------------------------------------ parsing

static const char *SkipSpaces(const char *p)
{
    while (*p == ' ')
        p++;
    return p;
}

static bool ParseNumber(const char **pp, uint32_t base, uint32_t *out)
{
    const char *p = SkipSpaces(*pp);
    uint32_t v = 0;
    bool any = false;
    for (;; p++) {
        uint32_t d;
        const char c = *p;
        if (c >= '0' && c <= '9')                      d = c - '0';
        else if (base == 16 && c >= 'a' && c <= 'f')  d = c - 'a' + 10;
        else if (base == 16 && c >= 'A' && c <= 'F')  d = c - 'A' + 10;
        else break;
        v = v * base + d;
        any = true;
    }
    *pp = p;
    *out = v;
    return any;
}

static void Error(const char *why)
{
    UART_Print("E ");
    UART_Print(why);
    Newline();
}

static void Execute(const char *line)
{
    const char *p = SkipSpaces(line);
    const char cmd = *p;
    if (cmd == '\0')
        return;
    p++;

    uint32_t a, b;
    switch (cmd) {
    case 'r':
        if (!ParseNumber(&p, 16, &a) || a > 0x7F) { Error("usage: r RR"); return; }
        UART_Print("R "); PutHex(a, 2); UART_Print(" ");
        PutHex(BK4819_ReadRegister((BK4819_REGISTER_t)a), 4); Newline();
        return;

    case 'w':
        if (!ParseNumber(&p, 16, &a) || a > 0x7F || !ParseNumber(&p, 16, &b) || b > 0xFFFF) {
            Error("usage: w RR VVVV");
            return;
        }
        BK4819_WriteRegister((BK4819_REGISTER_t)a, (uint16_t)b);
        UART_Print("W "); PutHex(a, 2); UART_Print(" "); PutHex(b, 4); Newline();
        return;

    case 'd':
        if (!ParseNumber(&p, 16, &a) || a == 0 || a > FIFO_READ_MAX) { Error("usage: d N (1..20)"); return; }
        DumpFifo((uint8_t)a);
        return;

    case 'p':
        if (!ParseNumber(&p, 16, &a) || a > FIFO_READ_MAX) { Error("usage: p N (0..20)"); return; }
        sAutoRead = (uint8_t)a;
        UART_Print("P "); PutHex(a, 2); Newline();
        return;

    case 'e':
        if (!ParseNumber(&p, 16, &a) || a > 1) { Error("usage: e 0|1"); return; }
        sEvents = a != 0;
        UART_Print("S "); PutHex(a, 1); Newline();
        return;

    case 'v':
        UART_Print("V k5-minimal " VERSION_STRING " (" BUILD_ID ")");
        Newline();
        return;

    default:
        Error("unknown command");
        return;
    }
}

// ------------------------------------------------------------ public

void CONSOLE_Poll(void)
{
    int c;
    while ((c = UART_ReadByte()) >= 0) {
        if (sFrameLength == 0) {
            if (c == 0xAB && sLineLen == 0) {
                sFrame[sFrameLength++] = c;
                // Silence asynchronous debug lines before the frame is complete,
                // otherwise they can corrupt the reply CHIRP is waiting for.
                sCloneSession = true;
                sCloneQuietTicks = 0;
            } else {
                ConsoleProcessByte((uint8_t)c);
            }
            continue;
        }

        if (sFrameLength >= CLONE_FRAME_MAX) {
            sFrameLength = 0;
            sFrameExpected = 0;
            continue;
        }
        sFrame[sFrameLength++] = (uint8_t)c;

        if (sFrameLength == 2 && sFrame[1] != 0xCD) {
            ConsoleProcessByte(sFrame[0]);
            ConsoleProcessByte(sFrame[1]);
            sFrameLength = 0;
        } else if (sFrameLength == 4) {
            sFrameExpected = (uint16_t)sFrame[2] + 8;
            if (sFrame[3] != 0 || sFrameExpected > CLONE_FRAME_MAX) {
                sFrameLength = 0;
                sFrameExpected = 0;
            }
        } else if (sFrameExpected && sFrameLength >= sFrameExpected) {
            CloneProcessFrame();
            sFrameLength = 0;
            sFrameExpected = 0;
        }
    }

    if (sCloneSession && ++sCloneQuietTicks > 300) {
        sCloneSession = false;
        sCloneQuietTicks = 0;
    }
}

void CONSOLE_OnRadioInterrupt(uint16_t status, uint8_t tone_code, bool decode_allowed)
{
    // Off by default: the blocking UART output and the extra register reads only
    // cost time and power in normal use
    if (!sEvents || sCloneSession) {
        return;
    }
    UART_Print("I ");
    PutHex(status, 4);
    if (status & BK4819_REG_02_DTMF_5TONE_FOUND) {
        UART_Print(" C");
        PutHex(tone_code, 1);
        UART_Print(decode_allowed ? " A" : " X");
        UART_Print(" B");
        PutHex(BK4819_ReadRegister(BK4819_REG_0B), 4);
        UART_Print(" R");
        PutHex(BK4819_ReadRegister(BK4819_REG_67) & 0x1FF, 3);   // dBm = value / 2 - 160
    }
    Newline();

    if ((status & BK4819_REG_02_FSK_FIFO_ALMOST_FULL) && sAutoRead)
        DumpFifo(sAutoRead);
}
