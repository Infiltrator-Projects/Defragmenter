/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LD_SYSTEM_LIBRARY_H
#define LD_SYSTEM_LIBRARY_H
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>

/* Hold each descriptor for as long as its /proc/self/fd pathname may be
 * cached by the dynamic loader. Only test executables accept a fixture root. */
typedef struct { int fd; void *image; } LdLibrary;
static inline int ld_library_trusted(int fd,int directory)
{
    struct stat st;
#ifdef IFS_MODULE_TESTING
    const uid_t owner=geteuid();
#else
    const uid_t owner=0;
#endif
    return fd>=0 && !fstat(fd,&st) && st.st_uid==owner && !(st.st_mode&0022) &&
           (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}
static inline int ld_library_directory(int graphical)
{
    const char *path="/System";
#ifdef IFS_MODULE_TESTING
    const char *root=getenv("IFS_TEST_MODULE_PARENT");
    if(root && *root)path=root;
#endif
    const int flags=O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW;
    int fd=open(path,flags);
    const char *names[]={"Libraries","Interface"};
    for(int i=0;i<=(graphical?2:1);++i){
        if(!ld_library_trusted(fd,1)){if(fd>=0)close(fd);return -1;}
        if(i==(graphical?2:1))return fd;
        int next=openat(fd,names[i],flags);
        close(fd);
        fd=next;
    }
    return -1;
}
static inline int ld_library_open(LdLibrary *lib,int dir,const char *name)
{
    lib->fd=-1;
    lib->image=NULL;
    if(dir<0 || !name || !*name || strchr(name,'/'))return -1;
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return -1;
    if(!ld_library_trusted(fd,0)){close(fd);return -1;}
    char path[64];
    (void)snprintf(path,sizeof path,"/proc/self/fd/%d",fd);
    void *img=dlopen(path,RTLD_NOW|RTLD_LOCAL);
    if(!img){close(fd);return -1;}
    lib->fd=fd;
    lib->image=img;
    return 0;
}
static inline void ld_library_close(LdLibrary *lib)
{
    if(lib->image){dlclose(lib->image);close(lib->fd);}
    lib->image=NULL;
    lib->fd=-1;
}
static inline int ld_library_symbol(const LdLibrary *lib,const char *name,void *destination,size_t size)
{
    if(!lib->image || size!=sizeof(void *))return -1;
    void *symbol=dlsym(lib->image,name);
    if(!symbol)return -1;
    memcpy(destination,&symbol,size);
    return 0;
}
#define LD_LIBRARY_SYMBOL(lib,table,sym) ld_library_symbol(&(lib),#sym,&(table)->sym,sizeof (table)->sym)
#endif
