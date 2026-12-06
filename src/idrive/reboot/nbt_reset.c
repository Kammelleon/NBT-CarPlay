/* nbt_reset - reboot the NBT head unit from the head unit itself.
 * Sends UDS 11 01 (hardReset) to ECU 0x63 (head unit) through the gateway's HSFZ port 6801, the same request as
 * nbt_reset.py on the laptop and Tool32's STEUERGERAETE_RESET.
 *   nbt_reset            find the gateway (below), then reset
 *   nbt_reset <ip>       try this gateway address first (the plugin passes the package's gateway file)
 *   nbt_reset -n [ip]    only find / connect to the gateway, no reset (test)
 * Car 2026-11-12: from the head unit, 169.254.255.255 gives "No route to host"; 255.255.255.255 is tried next.
 * With the address given, the reset was accepted and the head unit rebooted.
 * Run by the HMI plugin from Advanced > Reboot.
 *
 * Finding the gateway (2026-12-06, user: "the gateway is not always that IP, so sometimes reboot doesn't work"): the
 * installer stores the address it found from the laptop, but the gateway's link-local 169.254 address is its own pick
 * and can change, and until now a stored address that no longer answered ended it without searching. Now, in this
 * order, the first address that accepts a connection on the diagnostic port 6801 is taken:
 *   1. the address given (2 s);
 *   2. the HSFZ identification broadcast (UDP 6811) on each interface's own broadcast address, from each interface
 *      address to 255.255.255.255, then to 169.254.255.255 and 255.255.255.255 as before (every answer is tried);
 *   3. the head unit's ARP table (`arp -an`: the addresses it talked to lately), each tried on port 6801 (1 s).
 * An address found that differs from the one given is written to the package's gateway file, so the next run tries it
 * first. Every step goes to stdout (the plugin: /fs/ram3/nbt-reboot.log). Not car-tested.
 *
 * Right before the reset (2026-12-06, user): the running slot's "unproven" mark goes (/fs/ram3/nbt-aa-slot/unproven,
 * through the loader's link, see src/idrive/aa_loader.c). A reboot of ours is no crash: without this, a reboot within
 * 2 minutes of iDrive's start would leave the mark, and the loader would take the slot for broken.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define TESTER 0xF4
#define HU 0x63
#define GATEWAY_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/gateway"
#define MAX_CANDIDATES 32

static int wait_fd(int fd, int write, int ms)
{
    fd_set set;
    struct timeval tv;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return select(fd + 1, write ? NULL : &set, write ? &set : NULL, NULL, &tv);
}

/* a connected socket to a:6801 within ms, or -1 */
static int try_connect(struct in_addr a, int ms)
{
    struct sockaddr_in gw;
    int s, flags, err = 0;
    socklen_t elen = sizeof(err);
    memset(&gw, 0, sizeof(gw));
    gw.sin_family = AF_INET;
    gw.sin_port = htons(6801);
    gw.sin_addr = a;
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }
    flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
    if (connect(s, (struct sockaddr *)&gw, sizeof(gw)) < 0 && errno != EINPROGRESS) {
        printf("  %s:6801: %s\n", inet_ntoa(a), strerror(errno));
        close(s);
        return -1;
    }
    if (wait_fd(s, 1, ms) <= 0) { printf("  %s:6801: no answer within %d ms\n", inet_ntoa(a), ms); close(s); return -1; }
    getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &elen);
    if (err) { printf("  %s:6801: %s\n", inet_ntoa(a), strerror(err)); close(s); return -1; }
    fcntl(s, F_SETFL, flags);
    printf("  %s:6801: connected\n", inet_ntoa(a));
    return s;
}

static int seen(const struct in_addr* list, int n, struct in_addr a)
{
    int i;
    for (i = 0; i < n; ++i)
        if (list[i].s_addr == a.s_addr) return 1;
    return 0;
}

/* HSFZ identification broadcast to bcast (from src unless INADDR_ANY); every answer within 2 s is added to list */
static void discover_at(struct in_addr bcast, struct in_addr src, struct in_addr* list, int* n)
{
    static const unsigned char ident[6] = {0, 0, 0, 0, 0x00, 0x11};
    unsigned char buf[512];
    struct sockaddr_in to, from, me;
    socklen_t len;
    int on = 1, s = socket(AF_INET, SOCK_DGRAM, 0);
    char b[20], f[20];
    if (s < 0) return;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    snprintf(b, sizeof(b), "%s", inet_ntoa(bcast));
    snprintf(f, sizeof(f), "%s", src.s_addr ? inet_ntoa(src) : "any");
    if (src.s_addr) {
        memset(&me, 0, sizeof(me));
        me.sin_family = AF_INET;
        me.sin_addr = src;
        if (bind(s, (struct sockaddr *)&me, sizeof(me)) < 0) {
            printf("  broadcast %s from %s: bind: %s\n", b, f, strerror(errno));
            close(s);
            return;
        }
    }
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(6811);
    to.sin_addr = bcast;
    if (sendto(s, ident, sizeof(ident), 0, (struct sockaddr *)&to, sizeof(to)) < 0) {
        printf("  broadcast %s from %s: %s\n", b, f, strerror(errno));
        close(s);
        return;
    }
    while (*n < MAX_CANDIDATES && wait_fd(s, 0, 2000) > 0) {
        len = sizeof(from);
        if (recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&from, &len) <= 0) break;
        if (!seen(list, *n, from.sin_addr)) {
            list[(*n)++] = from.sin_addr;
            printf("  broadcast %s from %s: answer from %s\n", b, f, inet_ntoa(from.sin_addr));
        }
    }
    close(s);
}

/* the broadcasts of step 2: answers into list */
static void discover(struct in_addr* list, int* n)
{
    struct ifaddrs *ifs = 0, *i;
    struct in_addr any, all, ll;
    any.s_addr = htonl(INADDR_ANY);
    all.s_addr = htonl(INADDR_BROADCAST);
    ll.s_addr = inet_addr("169.254.255.255");
    if (getifaddrs(&ifs) == 0) {
        for (i = ifs; i; i = i->ifa_next) {
            struct in_addr own, brd;
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
                !(i->ifa_flags & IFF_UP))
                continue;
            own = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
            printf("interface %s %s\n", i->ifa_name, inet_ntoa(own));
            if ((i->ifa_flags & IFF_BROADCAST) && i->ifa_broadaddr && i->ifa_broadaddr->sa_family == AF_INET) {
                brd = ((struct sockaddr_in *)i->ifa_broadaddr)->sin_addr;
                discover_at(brd, own, list, n);
            }
            discover_at(all, own, list, n);
        }
        freeifaddrs(ifs);
    } else
        printf("getifaddrs: %s\n", strerror(errno));
    discover_at(ll, any, list, n);
    discover_at(all, any, list, n);
}

/* step 3: the ARP table's addresses into list */
static void from_arp(struct in_addr* list, int* n)
{
    char line[256];
    FILE* p = popen("arp -an 2>/dev/null", "r");
    if (!p) { printf("arp: not run\n"); return; }
    while (*n < MAX_CANDIDATES && fgets(line, sizeof(line), p)) {
        char* o = strchr(line, '(');
        char* c = o ? strchr(o, ')') : 0;
        struct in_addr a;
        if (!o || !c || c - o > 16) continue;
        *c = 0;
        a.s_addr = inet_addr(o + 1);
        if (a.s_addr == htonl(INADDR_NONE) || seen(list, *n, a)) continue;
        list[(*n)++] = a;
        printf("  arp: %s\n", o + 1);
    }
    pclose(p);
}

/* the address found, for the next run (only when it differs from the one given) */
static void remember(struct in_addr a, const char* given)
{
    FILE* f;
    if (given && !strcmp(given, inet_ntoa(a))) return;
    f = fopen(GATEWAY_FILE, "w");
    if (!f) { printf("gateway %s not stored: %s\n", inet_ntoa(a), strerror(errno)); return; }
    fprintf(f, "%s\n", inet_ntoa(a));
    fclose(f);
    printf("gateway %s stored in %s\n", inet_ntoa(a), GATEWAY_FILE);
}

static int read_exact(int s, unsigned char *b, int n, int ms)
{
    int got = 0;
    while (got < n) {
        int r;
        if (wait_fd(s, 0, ms) <= 0) return -1;
        r = read(s, b + got, n - got);
        if (r <= 0) return -1;
        got += r;
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const unsigned char req[10] = {0, 0, 0, 4, 0x00, 0x01, TESTER, HU, 0x11, 0x01};
    struct in_addr list[MAX_CANDIDATES], gw;
    unsigned char hdr[6], body[256];
    const char* given = 0;
    int s = -1, n = 0, i, tries, test = 0;

    gw.s_addr = 0;
    if (argc > 1 && strcmp(argv[1], "-n") == 0) { test = 1; --argc; ++argv; }
    if (argc > 1 && argv[1][0]) {
        given = argv[1];
        gw.s_addr = inet_addr(given);
        printf("1. the address given: %s\n", given);
        if (gw.s_addr != htonl(INADDR_NONE)) s = try_connect(gw, 2000);
        if (s >= 0) list[n++] = gw;
    }
    if (s < 0) {
        printf("2. HSFZ broadcast\n");
        fflush(stdout);
        discover(list, &n);
        for (i = 0; i < n && s < 0; ++i)
            if (!given || list[i].s_addr != inet_addr(given)) { gw = list[i]; s = try_connect(gw, 2000); }
    }
    if (s < 0) {
        const int before = n;
        printf("3. the ARP table\n");
        fflush(stdout);
        from_arp(list, &n);
        for (i = before; i < n && s < 0; ++i) { gw = list[i]; s = try_connect(gw, 1000); }
    }
    if (s < 0) {
        fprintf(stderr, "no gateway found (address given, broadcast, ARP table); pass its address: nbt_reset <ip>\n");
        return 1;
    }
    printf("gateway %s\n", inet_ntoa(gw));
    remember(gw, given);
    fflush(stdout);
    if (test) { printf("connected to the gateway's diagnostic port, no reset sent (-n)\n"); return 0; }
    if (unlink("/fs/ram3/nbt-aa-slot/unproven") == 0) printf("the running slot's mark removed\n");

    if (write(s, req, sizeof(req)) != (int)sizeof(req)) { perror("send"); return 1; }
    for (tries = 0; tries < 8; ++tries) {
        unsigned len, ctrl;
        if (read_exact(s, hdr, 6, 5000) < 0) break;
        len = ((unsigned)hdr[0] << 24) | ((unsigned)hdr[1] << 16) | ((unsigned)hdr[2] << 8) | hdr[3];
        ctrl = ((unsigned)hdr[4] << 8) | hdr[5];
        if (len < 2 || len > sizeof(body) || read_exact(s, body, (int)len, 5000) < 0) break;
        if (ctrl == 0x0002) continue;                           /* the gateway's ack of our request */
        if (len >= 4 && body[2] == 0x51 && body[3] == 0x01) { printf("reset accepted (51 01), rebooting\n"); return 0; }
        if (len >= 5 && body[2] == 0x7F && body[3] == 0x11) {
            if (body[4] == 0x78) continue;                      /* responsePending */
            printf("reset refused: 7F 11 %02X\n", body[4]);
            return 2;
        }
        printf("unexpected answer, %u bytes\n", len);
    }
    printf("no answer from the gateway\n");
    return 3;
}
