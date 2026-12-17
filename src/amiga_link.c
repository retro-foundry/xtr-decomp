#include "amiga_link.h"

#include <devices/serial.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>

/* FrontEnd $875f40, $86dfb6 and Race $91c3ee/$91c196.
 * The wire uses 8N1, unescaped bytes and even parity over each race word.
 * One control sample is in flight, so both machines apply the preceding
 * sample on the same simulation field. */
enum {
    MENU_TIMEOUT = 50000, CONNECT_TIMEOUT = 20000, RACE_TIMEOUT = 1000,
    CONTROL_MASK = 0xfffff, PAUSE = 0xfffef, PAUSE_FIRST = 0xfffff,
    FINISH = 0x7ffff, PARITY = 0x800000, RETRANSMIT = 0x400000,
    PREFS = 0x8785f2, REMOTE_PREFS = 0x8786c6,
    LOCAL_CONTROLS = 0x877eea, REMOTE_CONTROLS = 0x877f22,
    RACE_LOCAL = 0x912c26, RACE_REMOTE = 0x90ceda, RACE_DONE = 0x8e1506,
};

static struct {
    struct MsgPort *serial_port, *timer_port;
    struct IOExtSer *serial;
    struct timerequest *timer;
    bool serial_open, timer_open, connected, racing, pending, finished;
    unsigned mode;
    uint8_t sequence;
    uint32_t previous, local, queue[3];
    unsigned queued;
} link;

static const unsigned baud_rates[] = {9600, 14400, 19200, 28800, 38400, 57600};

static void close_devices(void)
{
    if (link.serial_open) CloseDevice((struct IORequest *)link.serial);
    if (link.timer_open) CloseDevice((struct IORequest *)link.timer);
    if (link.serial) DeleteIORequest((struct IORequest *)link.serial);
    if (link.timer) DeleteIORequest((struct IORequest *)link.timer);
    if (link.serial_port) DeleteMsgPort(link.serial_port);
    if (link.timer_port) DeleteMsgPort(link.timer_port);
    memset(&link, 0, sizeof link);
}

bool xtr_amiga_link_baud(unsigned baud)
{
    if (baud >= sizeof baud_rates / sizeof *baud_rates) return false;
    if (!link.serial_open) return true;
    struct IOExtSer *ser = link.serial;
    ser->io_Baud = baud_rates[baud];
    ser->io_ReadLen = ser->io_WriteLen = 8;
    ser->io_StopBits = 1;
    ser->io_SerFlags = SERF_XDISABLED;
    ser->io_ExtFlags = 0;
    ser->io_RBufLen = 4096;
    ser->IOSer.io_Command = SDCMD_SETPARAMS;
    return DoIO((struct IORequest *)ser) == 0;
}

static bool open_devices(unsigned baud)
{
    link.serial_port = CreateMsgPort();
    link.timer_port = CreateMsgPort();
    if (!link.serial_port || !link.timer_port) return false;
    link.serial = (struct IOExtSer *)CreateIORequest(link.serial_port, sizeof *link.serial);
    link.timer = (struct timerequest *)CreateIORequest(link.timer_port, sizeof *link.timer);
    if (!link.serial || !link.timer) return false;
    link.serial->io_SerFlags = SERF_XDISABLED;
    if (OpenDevice(SERIALNAME, 0, (struct IORequest *)link.serial, 0)) return false;
    link.serial_open = true;
    if (OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)link.timer, 0)) return false;
    link.timer_open = true;
    return xtr_amiga_link_baud(baud);
}

static bool transfer(unsigned command, void *data, unsigned size, unsigned timeout)
{
    if (!link.serial_open || (SetSignal(0, 0) & SIGBREAKF_CTRL_C)) return false;
    struct IOStdReq *serial = &link.serial->IOSer;
    struct IORequest *io = (struct IORequest *)serial;
    struct IORequest *timer = (struct IORequest *)link.timer;
    serial->io_Command = command;
    serial->io_Data = data;
    serial->io_Length = size;
    serial->io_Flags = 0;
    SendIO(io);
    if (CheckIO(io)) return WaitIO(io) == 0 && serial->io_Actual == size;

    link.timer->tr_node.io_Command = TR_ADDREQUEST;
    link.timer->tr_time.tv_secs = timeout / 1000;
    link.timer->tr_time.tv_micro = (timeout % 1000) * 1000;
    SendIO(timer);
    const ULONG mask = (1UL << link.serial_port->mp_SigBit) | (1UL << link.timer_port->mp_SigBit);
    bool cancelled = false;
    while (!CheckIO(io) && !CheckIO(timer) && !cancelled)
        cancelled = (Wait(mask | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) != 0;
    if (!CheckIO(io)) AbortIO(io);
    if (!CheckIO(timer)) AbortIO(timer);
    WaitIO(timer);
    const bool ok = WaitIO(io) == 0 && serial->io_Actual == size;
    if (cancelled) Signal(FindTask(NULL), SIGBREAKF_CTRL_C);
    return ok && !cancelled;
}

static bool send_text(const char *s)
{
    return transfer(CMD_WRITE, (void *)s, strlen(s), RACE_TIMEOUT);
}

static bool receive_text(const char *s, unsigned timeout)
{
    /* Match within a modem response or a retry of the LINK handshake. */
    unsigned pos = 0;
    for (unsigned i = 0; i < 256; ++i) {
        uint8_t byte;
        if (!transfer(CMD_READ, &byte, 1, timeout)) return false;
        if (byte == (uint8_t)s[pos]) {
            if (!s[++pos]) return true;
        } else pos = byte == (uint8_t)s[0] ? 1 : 0;
    }
    return false;
}

void xtr_amiga_link_close(void)
{
    if (link.connected && link.mode) {
        Delay(50);
        send_text("+++\r\n");
        Delay(50);
        send_text("ATH0\r\n");
    }
    close_devices();
}

bool xtr_amiga_link_connect(unsigned baud, unsigned role, unsigned mode, const char *number)
{
    xtr_amiga_link_close();
    if (!open_devices(baud)) goto failed;
    if (mode == 1) {
        if (!send_text("ATDT") || !send_text(number) || !send_text("\r\n") ||
            !receive_text("CONNECT", CONNECT_TIMEOUT)) goto failed;
    } else if (mode == 2) {
        if (!send_text("ATA\r\n") || !receive_text("CONNECT", CONNECT_TIMEOUT)) goto failed;
    } else {
        if (role) {
            if (!receive_text("CONNECT", CONNECT_TIMEOUT) || !send_text("CONNECT")) goto failed;
        } else {
            bool replied = false;
            for (unsigned attempt = 0; attempt < 20 && !replied; ++attempt) {
                if (!send_text("CONNECT")) goto failed;
                replied = receive_text("CONNECT", RACE_TIMEOUT);
            }
            if (!replied) goto failed;
        }
    }
    if (!send_text("LINK") || !receive_text("LINK", CONNECT_TIMEOUT)) goto failed;
    link.connected = true;
    link.mode = mode;
    return true;
failed:
    close_devices();
    return false;
}

bool xtr_amiga_link_send(const void *data, unsigned size)
{
    return link.connected && transfer(CMD_WRITE, (void *)data, size, MENU_TIMEOUT);
}

bool xtr_amiga_link_receive(void *data, unsigned size)
{
    return link.connected && transfer(CMD_READ, data, size, MENU_TIMEOUT);
}

bool xtr_amiga_link_settings(XtrMenuMemory m)
{
    uint8_t *local = m.span(m.context, PREFS, 106);
    uint8_t *remote = m.span(m.context, REMOTE_PREFS, 106);
    uint8_t *controls = m.span(m.context, LOCAL_CONTROLS, 56);
    uint8_t *other = m.span(m.context, REMOTE_CONTROLS, 56);
    bool slave = local[0x48] != 0;
    if (!slave && (!xtr_amiga_link_send(local, 106) || !xtr_amiga_link_send(controls, 56))) return false;
    if (!xtr_amiga_link_receive(remote, 106) || !xtr_amiga_link_receive(other, 56)) return false;
    if (slave && (!xtr_amiga_link_send(local, 106) || !xtr_amiga_link_send(controls, 56))) return false;
    const unsigned home = slave ? xtr_menu_read16(m, REMOTE_PREFS + 0xa) : xtr_menu_read16(m, PREFS + 0xa);
    const unsigned away = slave ? xtr_menu_read16(m, PREFS + 0xc) : xtr_menu_read16(m, REMOTE_PREFS + 0xc);
    if (home < 1 || home > 4 || away < 1 || away > 4 || remote[0x48] != !slave || !remote[0x4a]) return false;
    if (slave) {
        const unsigned mode = xtr_menu_read16(m, REMOTE_PREFS);
        if (mode != 3 && mode != 4) return false;
        /* Preserve the local display, audio and controller preferences. */
        static const uint8_t words[] = {0, 2, 4, 6, 0xa, 0xe, 0x4e, 0x5c, 0x5e, 0x62, 0x64};
        for (unsigned i = 0; i < sizeof words; ++i) memcpy(local + words[i], remote + words[i], 2);
        memcpy(local + 8, remote + 8, 2);
        memcpy(local + 0x66, remote + 0x66, 4);
    } else xtr_menu_write16(m, PREFS + 0xc, away);
    return true;
}

static uint32_t with_parity(uint32_t word)
{
    uint32_t bits = word;
    bits ^= bits >> 16;
    bits ^= bits >> 8;
    bits ^= bits >> 4;
    return word ^ (((0x6996u >> (bits & 15u)) & 1u) << 23);
}

static bool send_word(uint32_t word)
{
    uint8_t data[] = {word >> 24, word >> 16, word >> 8, word};
    return transfer(CMD_WRITE, data, sizeof data, RACE_TIMEOUT);
}

static bool exchange(uint32_t value, uint32_t *received)
{
    *received = 0;
    if (!link.racing) return false;
    if (link.pending) {
        bool ok = false;
        for (unsigned attempt = 0; attempt < 6 && !ok; ++attempt) {
            uint8_t data[4];
            if (!transfer(CMD_READ, data, sizeof data, RACE_TIMEOUT)) {
                if (!send_word(with_parity((uint32_t)link.sequence << 24 | RETRANSMIT))) return false;
                continue;
            }
            uint32_t word = (uint32_t)data[0] << 24 | (uint32_t)data[1] << 16 | (uint32_t)data[2] << 8 | data[3];
            if (with_parity(word) != word) continue;
            if (word & RETRANSMIT) {
                if (!send_word(link.previous)) return false;
                continue;
            }
            if (data[0] != link.sequence) continue;
            *received = word & CONTROL_MASK;
            ok = true;
        }
        if (!ok) return false;
        ++link.sequence;
    }
    link.previous = with_parity((uint32_t)link.sequence << 24 | value);
    link.pending = true;
    return send_word(link.previous);
}

bool xtr_amiga_link_race_begin(XtrEffectMemory m)
{
    if (!link.connected) return false;
    /* Both machines reload the Race segment and announce LINK again. */
    if (!send_text("LINK") || !receive_text("LINK", CONNECT_TIMEOUT) ||
        !send_text("LINK") || !receive_text("LINK", CONNECT_TIMEOUT)) return false;
    link.racing = true;
    link.pending = link.finished = false;
    link.sequence = 0;
    link.local = link.queued = 0;
    xtr_ram_write32(m, RACE_LOCAL, 0);
    xtr_ram_write32(m, RACE_REMOTE, 0);
    xtr_ram_write16(m, 0x91bf50, 0);
    return true;
}

static void race_failure(XtrEffectMemory m)
{
    xtr_ram_write16(m, RACE_DONE, 1);
    xtr_ram_write16(m, xtr_ram_read32(m, 0x8e1f60) + 0x60, 1);
    link.racing = false;
}

static uint32_t pack_controls(uint32_t value)
{
    return ((value >> 24 & 31u) << 15) | ((value >> 16 & 31u) << 10) |
           ((value >> 8 & 31u) << 5) | (value & 31u);
}

static uint32_t unpack_controls(uint32_t value)
{
    return ((value >> 15 & 31u) << 24) | ((value >> 10 & 31u) << 16) |
           ((value >> 5 & 31u) << 8) | (value & 31u);
}

void xtr_amiga_link_race_controls(XtrEffectMemory m, uint32_t controls, bool paused)
{
    if (xtr_ram_read16(m, RACE_DONE)) return;
    uint32_t sent = pack_controls(controls), received;
    if (paused) {
        sent = xtr_ram_read16(m, 0x91bf50) ? PAUSE_FIRST : PAUSE;
        xtr_ram_write16(m, 0x91bf50, 0);
    } else {
        xtr_ram_write32(m, RACE_LOCAL, link.local);
        link.local = controls;
    }
    if (!exchange(sent, &received)) goto failed;
    if (paused) {
        if ((received & 0x7ffffu) == FINISH && received != PAUSE_FIRST) goto finished;
        if (received != PAUSE && received != PAUSE_FIRST && link.queued < 3) link.queue[link.queued++] = received;
        return;
    }
    if (link.queued) {
        uint32_t queued = link.queue[0];
        memmove(link.queue, link.queue + 1, --link.queued * sizeof *link.queue);
        if (received != PAUSE && received != PAUSE_FIRST) link.queue[link.queued++] = received;
        received = queued;
    }
    while (received == PAUSE || received == PAUSE_FIRST) {
        if (!exchange(PAUSE, &received)) goto failed;
    }
    if ((received & 0x7ffffu) == FINISH) goto finished;
    xtr_ram_write32(m, RACE_REMOTE, unpack_controls(received));
    return;
finished:
    link.finished = true;
    xtr_ram_write16(m, RACE_DONE, 1);
    return;
failed:
    race_failure(m);
}

void xtr_amiga_link_race_end(XtrEffectMemory m)
{
    if (!link.racing) return;
    uint32_t received;
    if (!link.finished && (!exchange(FINISH, &received) || !exchange(FINISH, &received))) {
        race_failure(m);
        return;
    }
    link.racing = false;
    if (!send_text("LINK") || !receive_text("LINK", CONNECT_TIMEOUT)) race_failure(m);
}
