#include <stdio.h>

typedef unsigned long long u64;
typedef unsigned short u16;

#define BSIZE 4096
#define NDIRECT 12

struct DiskInode {
    u16 type;
    u16 major;
    u16 minor;
    u16 n_link;
    u64 size;
    u64 addrs[NDIRECT + 1];
    u64 pad;
};

#define DIRSIZ 14
struct DirEntry {
    u16 inum;
    char name[DIRSIZ];
};

int main() {
    printf( "BSIZE = %d\n", BSIZE );
    printf( "sizeof(struct DiskInode) = %lu\n", sizeof( struct DiskInode ) );
    printf( "sizeof(struct DirEntry) = %lu\n", sizeof( struct DirEntry ) );
    printf( "BSIZE %% sizeof(DiskInode) = %d\n", BSIZE % sizeof( struct DiskInode ) );
    printf( "BSIZE %% sizeof(DirEntry) = %d\n", BSIZE % sizeof( struct DirEntry ) );
    printf( "IPB = %lu\n", BSIZE / sizeof( struct DiskInode ) );
    return 0;
}
