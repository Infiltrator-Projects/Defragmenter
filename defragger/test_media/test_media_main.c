// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_media.h"
#include "version.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>

static void usage(const char *program) {
    fprintf(stderr,
            "Usage: %s [--version]\n"
            "       %s --worker prepare DEVICE --catalogue SHA256 --confirmed DEVICE --fingerprint SHA256\n"
            "       %s --worker verify DEVICE\n"
            "       %s --worker qualify DEVICE\n"
            "       %s --check-providers\n"
            "       %s --create-image FORMAT NEW_IMAGE [SIZE_MIB]\n",
            program, program, program, program, program, program);
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("Defragmenter Test Media %s\n", LD_VERSION);
        return 0;
    }
    if(argc==2 && strcmp(argv[1],"--check-providers")==0){
        for(size_t i=0;i<ldtm_spec_count();++i)
            printf("ready\t%s\t%u MiB\n",ldtm_specs()[i].key,ldtm_specs()[i].size_mib);
        for(size_t i=0;i<ldtm_blocked_provider_count();++i)
            printf("unavailable\t%s\n",ldtm_blocked_provider_detail(i));
        printf("%zu/%zu creators ready\n",ldtm_spec_count(),ldtm_provider_count());
        return ldtm_spec_count()?0:2;
    }
    if((argc==4||argc==5) && strcmp(argv[1],"--create-image")==0){
        uint32_t size=0;
        if(argc==5){
            char *end=NULL;errno=0;
            unsigned long long n=strtoull(argv[4],&end,10);
            if(errno||!argv[4][0]||!end||*end||!n||n>UINT32_MAX){usage(argv[0]);return 2;}
            size=(uint32_t)n;
        }
        return ldtm_worker_create_image(argv[2],argv[3],size);
    }
    if (argc >= 2 && strcmp(argv[1], "--worker") == 0) {
        if (argc == 10 && strcmp(argv[2], "prepare") == 0 &&
            strcmp(argv[4], "--catalogue") == 0 &&
            strcmp(argv[6], "--confirmed") == 0 &&
            strcmp(argv[8], "--fingerprint") == 0) {
            return ldtm_worker_prepare(argv[3], argv[7], argv[9], argv[5]);
        }
        if (argc == 4 && strcmp(argv[2], "verify") == 0) {
            return ldtm_worker_verify(argv[3]);
        }
        if (argc == 4 && strcmp(argv[2], "qualify") == 0) {
            return ldtm_worker_qualify(argv[3]);
        }
        usage(argv[0]);
        return 2;
    }
    gtk_init(&argc, &argv);
    ldtm_apply_mb_theme();
    return ldtm_gui_main(argc, argv);
}
