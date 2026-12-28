/* Debugging over WLAN: the protocol of debug_link.h on TCP port 7190. Only while the player has chosen it the system's network modules are loaded
 * and the thread below exists. Only addresses of the own network are let in, and only reading the log goes without the code that the menu shows.
 * Nothing is encrypted. The newest connection takes the place of an older one, which may be a PC that has gone without a word.
 *   The router: the PSP's own firmware (to 6.61) knows no encryption, WEP, WPA-PSK (TKIP) and WPA-PSK (AES) on 2.4 GHz (802.11b), so the
 * router needs its mixed mode WPA/WPA2 or a guest network with WPA. WPA2 with AES only with the plugin wpa2psp, part of the custom
 * firmware ARK-4 ("WPA2" in its settings; WEP and WPA do not work while it is on).
 *   Firmware may hold the CPU at 222 MHz while WLAN is on: the log's state lines have the real clock. */
#include "debug_link.h"
#include "disc.h"
#include "host.h"
#include "options.h"
#include <errno.h>
#include <netinet/in.h>
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_apctl.h>
#include <pspnet_inet.h>
#include <psprtc.h>
#include <psputility.h>
#include <pspwlan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PORT 7190
#define STACK 0x2800 /* the network functions want 4 KB free */
/* Above the game's main thread, or nothing would answer while the game is slow or hangs; below sound, disc and vertical blank. It never
 * runs for long: it looks for data 5 to 50 times a second and waits after each piece that it sends. */
#define PRIORITY 0x30

int debug_net_profile;
char debug_net_address[16]; /* instead of the connection's own */
static struct { int socket; volatile int runs, again; int told; } s_net = { .socket = -1 }; /* again: ends this connection; told: failures */
static Link s_client;

static int chosen(void) { return debug_way == DEBUG_WLAN; }
static int going(void) { return chosen() && !s_net.again; }

/* ---------------------------------------------------------------- the socket */

static int connected(void)
{
    int state = 0;

    return sceNetApctlGetState(&state) >= 0 && state == PSP_NET_APCTL_STATE_GOT_IP;
}

static uint32_t address(const char *text)
{
    unsigned a = 0, b = 0, c = 0, d = 0;

    sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d);
    return a << 24 | b << 16 | c << 8 | d;
}

static const char *text_of(uint32_t a)
{
    static char text[16];

    sprintf(text, "%u.%u.%u.%u", (unsigned)(a >> 24), (unsigned)(a >> 16 & 255), (unsigned)(a >> 8 & 255), (unsigned)(a & 255));
    return text;
}

static int result(int n) { return n > 0 ? n : n < 0 && sceNetInetGetErrno() == EAGAIN && connected() ? 0 : -1; }
static int net_send(Link *l, const void *data, int size) { (void)l; return result(sceNetInetSend(s_net.socket, data, size, 0)); }
static int net_recv(Link *l, void *data, int size) { (void)l; return result(sceNetInetRecv(s_net.socket, data, size, 0)); }

static void hang_up(void)
{
    if (s_net.socket >= 0)
        sceNetInetClose(s_net.socket);
    s_net.socket = -1;
}

/* ---------------------------------------------------------------- the connection */

/* takes the call of a PC, if there is one */
static void take_call(int listener, uint32_t own, uint32_t mask)
{
    struct sockaddr_in from;
    socklen_t length = sizeof from;
    int on = 1, socket = sceNetInetAccept(listener, (struct sockaddr *)&from, &length);

    if (socket < 0)
        return;
    if ((ntohl(from.sin_addr.s_addr) ^ own) & mask) {
        host_log("debug: refused %s, not in the local network\n", text_of(ntohl(from.sin_addr.s_addr)));
        sceNetInetClose(socket);
        return;
    }
    hang_up();
    sceNetInetSetsockopt(socket, SOL_SOCKET, SO_NONBLOCK, &on, sizeof on);
    s_net.socket = socket;
    s_client.send = net_send;
    s_client.recv = net_recv;
    if (link_begin(&s_client, 1) < 0)
        hang_up();
}

/* as long as the WLAN connection holds */
static void serve(void)
{
    struct sockaddr_in name = { .sin_family = AF_INET, .sin_port = htons(PORT) };
    SceNetApctlInfo info;
    uint32_t own, mask;
    int listener, on = 1, n;

    if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_SUBNETMASK, &info) < 0)
        return;
    mask = address(info.subNetMask);
    if (!debug_net_address[0]) {
        if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) < 0)
            return;
        own = address(info.ip);
    } else {
        own = address(debug_net_address);
    }
    name.sin_addr.s_addr = htonl(own);
    listener = sceNetInetSocket(PF_INET, SOCK_STREAM, 0);
    sceNetInetSetsockopt(listener, SOL_SOCKET, SO_NONBLOCK, &on, sizeof on);
    sceNetInetSetsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on); /* the connection before a standby may not have ended for the PSP yet */
    if (listener < 0 || sceNetInetBind(listener, (struct sockaddr *)&name, sizeof name) < 0 || sceNetInetListen(listener, 2) < 0) {
        host_log("debug: no socket (%d)\n", sceNetInetGetErrno());
        if (listener >= 0)
            sceNetInetClose(listener);
        return;
    }
    snprintf(debug_text, sizeof debug_text, "Address %s, code %s. On the PC: \"Debug monitor\" in ffxprep.exe.", text_of(own), debug_code);
    host_log("debug: listening on %s port %d, for the local network only\n", text_of(own), PORT); /* no code here: the log can be read without it */
    s_net.told = 0;
    while (going() && connected()) {
        n = s_net.socket >= 0 ? link_step(&s_client) : 0;
        if (n < 0)
            hang_up();
        if (n <= 0)
            take_call(listener, own, mask);
        sceKernelDelayThread(n > 0 ? 1000 : s_net.socket >= 0 ? 20000 : 200000);
    }
    hang_up();
    sceNetInetClose(listener);
    host_log("debug: the WLAN connection has ended\n");
}

/* 0 = connected with the network of the profile. A reason is logged once, not at every new attempt */
static int join(void)
{
    int i, r, state, last = 0;

    if (!sceWlanGetSwitchState()) {
        strcpy(debug_text, "The PSP's WLAN switch is off.");
        if (!s_net.told++)
            host_log("debug: the WLAN switch is off\n");
        return -1;
    }
    strcpy(debug_text, "Connecting...");
    for (i = 0; i < 60 && sceNetApctlGetState(&state) >= 0 && state != PSP_NET_APCTL_STATE_DISCONNECTED; i++) /* the end of the one before */
        sceKernelDelayThread(50000);
    r = sceNetApctlConnect(debug_net_profile + 1);
    for (i = 0; r >= 0 && i < 300 && going(); i++) { /* 30 seconds */
        r = sceNetApctlGetState(&state);
        if (state == PSP_NET_APCTL_STATE_GOT_IP)
            return 0;
        if (state == PSP_NET_APCTL_STATE_DISCONNECTED && last != state) /* it had begun and gave up */
            break;
        last = state;
        sceKernelDelayThread(100000);
    }
    snprintf(debug_text, sizeof debug_text, "No connection with this network (%08x). It is tried again.", r);
    if (!s_net.told++)
        host_log("debug: no connection with network profile %d (%08x)\n", debug_net_profile + 1, r);
    sceNetApctlDisconnect();
    return -1;
}

static int net_thread(SceSize size, void *args)
{
    static const char *const steps[] = { "net_common", "net_inet", "sceNetInit", "sceNetInetInit", "sceNetApctlInit" };
    int i, r = 0, intr;

    (void)size;
    (void)args;
    host_float_mode();
    link_own(1);
again:
    sceKernelDelayThread(700000); /* the player may only pass this choice */
    s_net.told = 0;
    host_memory_report("before the network modules");
    for (i = 0; i < 5 && chosen(); i++) {
        r = i == 0 ? sceUtilityLoadModule(PSP_MODULE_NET_COMMON) : i == 1 ? sceUtilityLoadModule(PSP_MODULE_NET_INET) :
            i == 2 ? sceNetInit(0x20000, 0x20, 0x1000, 0x20, 0x1000) : i == 3 ? sceNetInetInit() : sceNetApctlInit(0x1600, 0x20);
        if (r < 0) {
            host_log("debug: no WLAN, %s: %08x\n", steps[i], r);
            snprintf(debug_text, sizeof debug_text, "Not possible: %s, error %08x.", steps[i], r);
            break;
        }
    }
    while (r >= 0 && chosen()) {
        s_net.again = 0;
        if (!join()) {
            host_memory_report("with the WLAN connection");
            serve();
            sceNetApctlDisconnect();
        }
        for (r = 0; r < 100 && going(); r++)
            sceKernelDelayThread(100000);
        r = 0;
    }
    while (chosen()) /* the reason stays in the menu until the player switches it off */
        sceKernelDelayThread(100000);
    while (i-- > 0) {
        switch (i) {
        case 4: sceNetApctlTerm(); break;
        case 3: sceNetInetTerm(); break;
        case 2: sceNetTerm(); break;
        case 1: sceUtilityUnloadModule(PSP_MODULE_NET_INET); break;
        case 0: sceUtilityUnloadModule(PSP_MODULE_NET_COMMON); break;
        }
    }
    host_memory_report("without the network modules");
    intr = sceKernelCpuSuspendIntr();
    s_net.runs = chosen();
    sceKernelCpuResumeIntr(intr);
    if (s_net.runs)
        goto again;
    link_own(0);
    return sceKernelExitDeleteThread(0);
}

void debug_net_again(void) { s_net.again = 1; }

/* The thread connects while the game goes on; when it fails, it tries again and again. */
void debug_net_switch(void)
{
    SceUID thread;
    u64 tick = 0;

    if (!chosen() || s_net.runs)
        return; /* it ends by itself, or goes on */
    if (!debug_code[0]) { /* made up once, then it stays in the settings: the PC knows it again */
        sceRtcGetCurrentTick(&tick);
        tick ^= (u64)sceKernelGetSystemTimeLow() << 20;
        sprintf(debug_code, "%06u", (unsigned)(disc_crc(0, &tick, sizeof tick) % 1000000));
        setting("wlan_code", debug_code);
    }
    strcpy(debug_text, "Loading the PSP's network modules...");
    s_net.runs = 1;
    thread = sceKernelCreateThread("debug_net", net_thread, PRIORITY, STACK, PSP_THREAD_ATTR_USER, NULL);
    if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) {
        host_log("debug: no thread (%08x)\n", thread);
        snprintf(debug_text, sizeof debug_text, "Not possible: no thread (%08x).", thread);
        s_net.runs = 0;
    }
}
