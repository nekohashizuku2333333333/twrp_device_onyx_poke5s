/* Minimal Sahara uploader for Poke5S (SDM662).
 * Uploads a firehose loader to a device in Qualcomm 9008 mode.
 * Needs root for the raw usbfs node. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>

#define SAHARA_HELLO        0x01
#define SAHARA_HELLO_RESP   0x02
#define SAHARA_READ_DATA    0x03
#define SAHARA_END_IMAGE_TX 0x04
#define SAHARA_DONE         0x05
#define SAHARA_DONE_RESP    0x06
#define SAHARA_EXEC_CMD     0x0D
#define SAHARA_EXEC_RESP    0x0E
#define SAHARA_64B_READ_REQ 0x12
#define SAHARA_64B_READ_RESP 0x13

static int usb_fd = -1;

static int bulk(unsigned ep, void *data, unsigned len, unsigned timeout_ms) {
    struct usbdevfs_bulktransfer t;
    int r;
    t.ep = ep;
    t.len = len;
    t.timeout = timeout_ms;
    t.data = data;
    do {
        r = ioctl(usb_fd, USBDEVFS_BULK, &t);
    } while (r < 0 && errno == EINTR);
    return r;
}

/* Read one Sahara packet.
 *
 * Always ask for a full 512-byte packet: the device sends its whole HELLO in a
 * single bulk packet, and requesting only the 8-byte header makes some xHCI
 * controllers report babble (-EOVERFLOW). Returned bytes may cover header and
 * body together. */
static int recv_pkt(unsigned *cmd, unsigned char *body, unsigned body_cap,
                    unsigned *body_len) {
    unsigned char pkt[4096];
    int n = bulk(0x81, pkt, 512, 3000);
    if (n < 8) {
        if (n >= 0) fprintf(stderr, "short packet %d\n", n);
        return -1;
    }
    unsigned c = (unsigned)pkt[0] | (unsigned)pkt[1] << 8 |
                 (unsigned)pkt[2] << 16 | (unsigned)pkt[3] << 24;
    unsigned l = (unsigned)pkt[4] | (unsigned)pkt[5] << 8 |
                 (unsigned)pkt[6] << 16 | (unsigned)pkt[7] << 24;

    unsigned have = (unsigned)n - 8;
    unsigned need = l > 8 ? l - 8 : 0;
    if (need > body_cap) need = body_cap;
    memcpy(body, pkt + 8, have < need ? have : need);

    unsigned got = have < need ? have : need;
    while (got < need) {
        unsigned want = need - got;
        if (want > 512) want = 512;
        int m = bulk(0x81, body + got, want, 3000);
        if (m <= 0) return -1;
        got += (unsigned)m;
    }
    *cmd = c;
    if (body_len) *body_len = got;
    return 0;
}

static int send_pkt(unsigned cmd, const void *body, unsigned body_len) {
    unsigned char buf[512];
    unsigned total = 8 + body_len;
    if (total > sizeof(buf)) return -1;
    buf[0] = cmd & 0xff; buf[1] = (cmd >> 8) & 0xff;
    buf[2] = (cmd >> 16) & 0xff; buf[3] = (cmd >> 24) & 0xff;
    buf[4] = total & 0xff; buf[5] = (total >> 8) & 0xff;
    buf[6] = (total >> 16) & 0xff; buf[7] = (total >> 24) & 0xff;
    if (body_len) memcpy(buf + 8, body, body_len);
    return bulk(0x01, buf, total, 3000);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <node> <loader.elf>\n", argv[0]);
        return 2;
    }
    const char *node = argv[1];
    const char *loader = argv[2];

    FILE *f = fopen(loader, "rb");
    if (!f) { perror("loader"); return 1; }
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *img = malloc((size_t)fsz);
    if (fread(img, 1, (size_t)fsz, f) != (size_t)fsz) { perror("read"); return 1; }
    fclose(f);
    printf("loader %s: %ld bytes\n", loader, fsz);

    usb_fd = open(node, O_RDWR);
    if (usb_fd < 0) { perror("open"); return 1; }
    unsigned int intf = 0;
    if (ioctl(usb_fd, USBDEVFS_CLAIMINTERFACE, &intf) < 0)
        fprintf(stderr, "claim: %s\n", strerror(errno));

    unsigned cmd = 0, blen = 0;
    unsigned char body[4096];
    if (recv_pkt(&cmd, body, sizeof(body), &blen) < 0) {
        fprintf(stderr, "hello recv failed: %s\n", strerror(errno));
        return 1;
    }
    if (cmd != SAHARA_HELLO) {
        fprintf(stderr, "unexpected cmd 0x%x\n", cmd);
        return 1;
    }
    unsigned ver = 0, minver = 0, maxcmd = 0, mode = 0;
    if (blen >= 16) {
        ver = *(unsigned *)(body + 0);
        minver = *(unsigned *)(body + 4);
        maxcmd = *(unsigned *)(body + 8);
        mode = *(unsigned *)(body + 12);
    }
    printf("hello ver=0x%x minver=0x%x maxcmd=%u mode=%u\n", ver, minver, maxcmd, mode);

    unsigned hr[6] = { 2, 1, maxcmd, 0, 0, 0 };
    if (send_pkt(SAHARA_HELLO_RESP, hr, 8 * 4) < 0) {
        perror("hello resp");
        return 1;
    }

    for (;;) {
        if (recv_pkt(&cmd, body, sizeof(body), &blen) < 0) {
            fprintf(stderr, "recv failed: %s\n", strerror(errno));
            return 1;
        }
        if (cmd == SAHARA_READ_DATA) {
            unsigned addr = *(unsigned *)(body + 0);
            unsigned ln = *(unsigned *)(body + 4);
            unsigned off = *(unsigned *)(body + 8);
            (void)addr;
            if (off + ln > (unsigned)fsz) {
                unsigned char *z = calloc(1, ln);
                if (off < (unsigned)fsz)
                    memcpy(z, img + off, fsz - off);
                bulk(0x01, z, ln, 3000);
                free(z);
            } else {
                bulk(0x01, img + off, ln, 3000);
            }
            continue;
        }
        if (cmd == SAHARA_64B_READ_REQ) {
            uint64_t addr = *(uint64_t *)(body + 0);
            unsigned ln = *(unsigned *)(body + 8);
            uint64_t off = *(uint64_t *)(body + 12);
            (void)addr;
            if (off + ln > (uint64_t)fsz) {
                unsigned char *z = calloc(1, ln);
                if (off < (uint64_t)fsz)
                    memcpy(z, img + off, (size_t)((uint64_t)fsz - off));
                bulk(0x01, z, ln, 3000);
                free(z);
            } else {
                bulk(0x01, img + off, ln, 3000);
            }
            continue;
        }
        if (cmd == SAHARA_END_IMAGE_TX) {
            unsigned code = blen >= 4 ? *(unsigned *)body : 0;
            unsigned reason = blen >= 8 ? *(unsigned *)(body + 4) : 0;
            printf("image tx complete status=%u\n", code);
            unsigned r[2] = { code, reason };
            send_pkt(SAHARA_END_IMAGE_TX, r, 8);
            continue;
        }
        if (cmd == SAHARA_DONE) {
            send_pkt(SAHARA_DONE_RESP, NULL, 0);
            printf("sahara done\n");
            break;
        }
        if (cmd == SAHARA_EXEC_CMD) {
            send_pkt(SAHARA_EXEC_RESP, body, blen);
            continue;
        }
        fprintf(stderr, "unhandled sahara cmd 0x%x\n", cmd);
        break;
    }
    close(usb_fd);
    return 0;
}
