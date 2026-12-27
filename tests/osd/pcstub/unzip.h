#ifndef UNZIP_H
#define UNZIP_H
#include <stddef.h>
typedef void *unzFile;
typedef struct { unsigned long uncompressed_size; } unz_file_info;
#define UNZ_OK 0
static inline unzFile unzOpen(const char *p) { (void)p; return 0; }
static inline int unzLocateFile(unzFile f, const char *p, int c)
{ (void)f; (void)p; (void)c; return -1; }
static inline int unzGetCurrentFileInfo(unzFile f, unz_file_info *i,
	void *a, int b, void *c, int d, void *e, int g)
{ (void)f; (void)i; (void)a; (void)b; (void)c; (void)d; (void)e; (void)g;
  return -1; }
static inline int unzOpenCurrentFile(unzFile f) { (void)f; return -1; }
static inline int unzReadCurrentFile(unzFile f, void *b, unsigned n)
{ (void)f; (void)b; (void)n; return -1; }
static inline int unzCloseCurrentFile(unzFile f) { (void)f; return 0; }
static inline int unzClose(unzFile f) { (void)f; return 0; }
#endif
