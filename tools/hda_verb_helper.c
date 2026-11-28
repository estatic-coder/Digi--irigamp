/*
 * hda_verb_helper.c — Tiny suid-aware helper for sending raw HDA verbs.
 *
 * Build:
 *   gcc -O2 -o tools/hda_verb_helper tools/hda_verb_helper.c
 *   sudo chown root:audio tools/hda_verb_helper
 *   sudo chmod 2755 tools/hda_verb_helper   # setgid audio
 *
 * Usage: tools/hda_verb_helper /dev/snd/hwC1D0 <nid_hex> <verb_hex> <param_hex>
 *   e.g. tools/hda_verb_helper /dev/snd/hwC1D0 0x22 0x701 0x00
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

struct hda_verb_ioctl_req { uint32_t verb; uint32_t res; };
#define HDA_IOCTL_VERB_WRITE _IOWR('H', 0x11, struct hda_verb_ioctl_req)

int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <hwdev> <nid_hex> <verb_hex> <param_hex>\n", argv[0]);
        return 1;
    }
    uint32_t nid   = (uint32_t)strtoul(argv[2], NULL, 0);
    uint32_t verb  = (uint32_t)strtoul(argv[3], NULL, 0);
    uint32_t param = (uint32_t)strtoul(argv[4], NULL, 0);

    int fd = open(argv[1], O_RDWR);
    if (fd < 0) { perror("open hwdep"); return 1; }

    struct hda_verb_ioctl_req req;
    req.verb = ((nid & 0xffu) << 20) | ((verb & 0xfffu) << 8) | (param & 0xffffu);
    req.res = 0;
    if (ioctl(fd, HDA_IOCTL_VERB_WRITE, &req) < 0) { perror("ioctl"); close(fd); return 1; }

    printf("OK: nid=0x%02x verb=0x%03x param=0x%04x\n", nid, verb, param);
    close(fd);
    return 0;
}
