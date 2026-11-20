#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"
#include "console.h"
#include "driver/bk4819.h"
#include "driver/uart.h"
#include "radio.h"
#include "settings.h"
#include "version.h"

#define LINE_MAX 40
#define FIFO_READ_MAX 32

static char    sLine[LINE_MAX];
static uint8_t sLineLen;
static bool    sOverflow;
static uint8_t sAutoRead = 4;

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

static void PutDec(uint32_t v)
{
    char buf[10];
    int n = 0;
    do {
        buf[sizeof(buf) - 1 - n++] = '0' + (v % 10);
        v /= 10;
    } while (v && n < (int)sizeof(buf));
    UART_Send(buf + sizeof(buf) - n, n);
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

    case 't':
        if (!ParseNumber(&p, 10, &a) || !RADIO_IsValidFrequency(a)) { Error("usage: t FREQ_10HZ (decimal)"); return; }
        gSettings.frequency = a;
        RADIO_Apply();
        APP_Redraw();
        UART_Print("T "); PutDec(a); Newline();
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
        if (c == '\r' || c == '\n') {
            if (sOverflow)
                Error("line too long");
            else if (sLineLen) {
                sLine[sLineLen] = '\0';
                Execute(sLine);
            }
            sLineLen  = 0;
            sOverflow = false;
        } else if (sLineLen < LINE_MAX - 1) {
            sLine[sLineLen++] = (char)c;
        } else {
            sOverflow = true;
        }
    }
}

void CONSOLE_OnRadioInterrupt(uint16_t status)
{
    UART_Print("I ");
    PutHex(status, 4);
    Newline();

    if ((status & BK4819_REG_02_FSK_FIFO_ALMOST_FULL) && sAutoRead)
        DumpFifo(sAutoRead);
}
