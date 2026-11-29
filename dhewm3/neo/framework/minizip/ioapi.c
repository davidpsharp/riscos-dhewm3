/* ioapi.h -- IO base function header for compress/uncompress .zip
   part of the MiniZip project - ( http://www.winimage.com/zLibDll/minizip.html )

         Copyright (C) 1998-2010 Gilles Vollant (minizip) ( http://www.winimage.com/zLibDll/minizip.html )

         Modifications for Zip64 support
         Copyright (C) 2009-2010 Mathias Svensson ( http://result42.com )

         For more info read MiniZip_info.txt

*/

#if defined(_WIN32) && (!(defined(_CRT_SECURE_NO_WARNINGS)))
        #define _CRT_SECURE_NO_WARNINGS
#endif

#if defined(__APPLE__) || defined(IOAPI_NO_64) || defined(__HAIKU__) || defined(MINIZIP_FOPEN_NO_64) || defined(__OpenBSD__)
// In darwin and perhaps other BSD variants off_t is a 64 bit value, hence no need for specific 64 bit functions
#define FOPEN_FUNC(filename, mode) fopen(filename, mode)
#define FTELLO_FUNC(stream) ftello(stream)
#define FSEEKO_FUNC(stream, offset, origin) fseeko(stream, offset, origin)
#else
#define FOPEN_FUNC(filename, mode) fopen64(filename, mode)
#define FTELLO_FUNC(stream) ftello64(stream)
#define FSEEKO_FUNC(stream, offset, origin) fseeko64(stream, offset, origin)
#endif


#include "ioapi.h"

voidpf call_zopen64 (const zlib_filefunc64_32_def* pfilefunc, const void*filename, int mode) {
    if (pfilefunc->zfile_func64.zopen64_file != NULL)
        return (*(pfilefunc->zfile_func64.zopen64_file)) (pfilefunc->zfile_func64.opaque,filename,mode);
    else
    {
        return (*(pfilefunc->zopen32_file))(pfilefunc->zfile_func64.opaque,(const char*)filename,mode);
    }
}

long call_zseek64 (const zlib_filefunc64_32_def* pfilefunc,voidpf filestream, ZPOS64_T offset, int origin) {
    if (pfilefunc->zfile_func64.zseek64_file != NULL)
        return (*(pfilefunc->zfile_func64.zseek64_file)) (pfilefunc->zfile_func64.opaque,filestream,offset,origin);
    else
    {
        uLong offsetTruncated = (uLong)offset;
        if (offsetTruncated != offset)
            return -1;
        else
            return (*(pfilefunc->zseek32_file))(pfilefunc->zfile_func64.opaque,filestream,offsetTruncated,origin);
    }
}

ZPOS64_T call_ztell64 (const zlib_filefunc64_32_def* pfilefunc, voidpf filestream) {
    if (pfilefunc->zfile_func64.zseek64_file != NULL)
        return (*(pfilefunc->zfile_func64.ztell64_file)) (pfilefunc->zfile_func64.opaque,filestream);
    else
    {
        uLong tell_uLong = (uLong)(*(pfilefunc->ztell32_file))(pfilefunc->zfile_func64.opaque,filestream);
        if ((tell_uLong) == MAXU32)
            return (ZPOS64_T)-1;
        else
            return tell_uLong;
    }
}

void fill_zlib_filefunc64_32_def_from_filefunc32(zlib_filefunc64_32_def* p_filefunc64_32, const zlib_filefunc_def* p_filefunc32) {
    p_filefunc64_32->zfile_func64.zopen64_file = NULL;
    p_filefunc64_32->zopen32_file = p_filefunc32->zopen_file;
    p_filefunc64_32->zfile_func64.zread_file = p_filefunc32->zread_file;
    p_filefunc64_32->zfile_func64.zwrite_file = p_filefunc32->zwrite_file;
    p_filefunc64_32->zfile_func64.ztell64_file = NULL;
    p_filefunc64_32->zfile_func64.zseek64_file = NULL;
    p_filefunc64_32->zfile_func64.zclose_file = p_filefunc32->zclose_file;
    p_filefunc64_32->zfile_func64.zerror_file = p_filefunc32->zerror_file;
    p_filefunc64_32->zfile_func64.opaque = p_filefunc32->opaque;
    p_filefunc64_32->zseek32_file = p_filefunc32->zseek_file;
    p_filefunc64_32->ztell32_file = p_filefunc32->ztell_file;
}



static voidpf ZCALLBACK fopen_file_func(voidpf opaque, const char* filename, int mode) {
    FILE* file = NULL;
    const char* mode_fopen = NULL;
    (void)opaque;
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER)==ZLIB_FILEFUNC_MODE_READ)
        mode_fopen = "rb";
    else
    if (mode & ZLIB_FILEFUNC_MODE_EXISTING)
        mode_fopen = "r+b";
    else
    if (mode & ZLIB_FILEFUNC_MODE_CREATE)
        mode_fopen = "wb";

    if ((filename!=NULL) && (mode_fopen != NULL))
        file = fopen(filename, mode_fopen);
    return file;
}

static voidpf ZCALLBACK fopen64_file_func(voidpf opaque, const void* filename, int mode) {
    FILE* file = NULL;
    const char* mode_fopen = NULL;
    (void)opaque;
    if ((mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER)==ZLIB_FILEFUNC_MODE_READ)
        mode_fopen = "rb";
    else
    if (mode & ZLIB_FILEFUNC_MODE_EXISTING)
        mode_fopen = "r+b";
    else
    if (mode & ZLIB_FILEFUNC_MODE_CREATE)
        mode_fopen = "wb";

    if ((filename!=NULL) && (mode_fopen != NULL))
        file = FOPEN_FUNC((const char*)filename, mode_fopen);
    return file;
}


static uLong ZCALLBACK fread_file_func(voidpf opaque, voidpf stream, void* buf, uLong size) {
    uLong ret;
    (void)opaque;
    ret = (uLong)fread(buf, 1, (size_t)size, (FILE *)stream);
    return ret;
}

static uLong ZCALLBACK fwrite_file_func(voidpf opaque, voidpf stream, const void* buf, uLong size) {
    uLong ret;
    (void)opaque;
    ret = (uLong)fwrite(buf, 1, (size_t)size, (FILE *)stream);
    return ret;
}

static long ZCALLBACK ftell_file_func(voidpf opaque, voidpf stream) {
    long ret;
    (void)opaque;
    ret = ftell((FILE *)stream);
    return ret;
}


static ZPOS64_T ZCALLBACK ftell64_file_func(voidpf opaque, voidpf stream) {
    ZPOS64_T ret;
    (void)opaque;
    ret = (ZPOS64_T)FTELLO_FUNC((FILE *)stream);
    return ret;
}

static long ZCALLBACK fseek_file_func(voidpf opaque, voidpf stream, uLong offset, int origin) {
    int fseek_origin=0;
    long ret;
    (void)opaque;
    switch (origin)
    {
    case ZLIB_FILEFUNC_SEEK_CUR :
        fseek_origin = SEEK_CUR;
        break;
    case ZLIB_FILEFUNC_SEEK_END :
        fseek_origin = SEEK_END;
        break;
    case ZLIB_FILEFUNC_SEEK_SET :
        fseek_origin = SEEK_SET;
        break;
    default: return -1;
    }
    ret = 0;
    if (fseek((FILE *)stream, (long)offset, fseek_origin) != 0)
        ret = -1;
    return ret;
}

static long ZCALLBACK fseek64_file_func(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin) {
    int fseek_origin=0;
    long ret;
    (void)opaque;
    switch (origin)
    {
    case ZLIB_FILEFUNC_SEEK_CUR :
        fseek_origin = SEEK_CUR;
        break;
    case ZLIB_FILEFUNC_SEEK_END :
        fseek_origin = SEEK_END;
        break;
    case ZLIB_FILEFUNC_SEEK_SET :
        fseek_origin = SEEK_SET;
        break;
    default: return -1;
    }
    ret = 0;

    // DG: compat with older zlib versions
#if defined(ZLIB_VERNUM) && ZLIB_VERNUM >= 0x1243 // orig. code:
    if(FSEEKO_FUNC((FILE *)stream, (z_off64_t)offset, fseek_origin) != 0)
#else // zlib before 1.2.4.3 didn't have z_off64_t
    // DG: just remove the z_off64_t cast
    if(FSEEKO_FUNC((FILE *)stream, offset, fseek_origin) != 0)
#endif
                        ret = -1;

    return ret;
}


static int ZCALLBACK fclose_file_func(voidpf opaque, voidpf stream) {
    int ret;
    (void)opaque;
    ret = fclose((FILE *)stream);
    return ret;
}

static int ZCALLBACK ferror_file_func(voidpf opaque, voidpf stream) {
    int ret;
    (void)opaque;
    ret = ferror((FILE *)stream);
    return ret;
}

void fill_fopen_filefunc(zlib_filefunc_def* pzlib_filefunc_def) {
    pzlib_filefunc_def->zopen_file = fopen_file_func;
    pzlib_filefunc_def->zread_file = fread_file_func;
    pzlib_filefunc_def->zwrite_file = fwrite_file_func;
    pzlib_filefunc_def->ztell_file = ftell_file_func;
    pzlib_filefunc_def->zseek_file = fseek_file_func;
    pzlib_filefunc_def->zclose_file = fclose_file_func;
    pzlib_filefunc_def->zerror_file = ferror_file_func;
    pzlib_filefunc_def->opaque = NULL;
}

#ifdef __riscos__
/* RISC OS port: pk4 files are read without stdio, through a buffer of our own.
   - minizip reads zip headers a few bytes at a time, and each UnixLib fread costs ~9 us: about
     a million of them (8.7 s) as the game starts, reading the pk4s' directories.
   - dhewm3 reopens a pk4 (unzReOpen) for each file it reads from it, ~1.4 ms on a Pi 4, over
     7,000 times while Mars City 1 loads: closed files are kept open for the next open of the
     same pk4 (up to PoolSize of them).
   unzip only reads, so only read-only opens are handled. */
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <sys/time.h>

#define BufferSize 65536
#define SmallFill 16384
#define PoolSize 32

typedef struct {
    int fd;
    ZPOS64_T pos;		/* where the next read starts */
    ZPOS64_T size;
    ZPOS64_T buffer_start;	/* the file offset of buffer[0] */
    uLong buffer_length;	/* bytes valid in buffer */
    int error;
    char name[256];
    int pooled, in_use;
    const char* directory;	/* the zip's central directory, shared by every handle on the file */
    ZPOS64_T directory_start, directory_length;
    char buffer[BufferSize];
} riscos_file;

/* Each pk4's central directory, read once and kept: dhewm3 reads a file's entry in it every time
   it opens a file in the pk4 (unzReOpen, unzGetCurrentFileInfo64), a disc read at a new place
   each time. Never freed: the pk4s stay open while the game runs (a few MB in all). */
#define DirectoryCount 32
static struct {
    char name[256];
    char* data;
    ZPOS64_T start, length;
} Directories[DirectoryCount];

static riscos_file* Pool[PoolSize];
static pthread_mutex_t PoolLock = PTHREAD_MUTEX_INITIALIZER;

long long riscos_read_us, riscos_read_bytes;	/* the time and bytes of reads from the disc */
int riscos_read_calls;
int riscos_opens_pooled, riscos_opens_new;	/* opens served from the pool, and the others */

static long long riscos_now_us_c(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000000 + tv.tv_usec;
}

static long riscos_disc_read(riscos_file* f, ZPOS64_T at, void* to, uLong size) {
    long long const start = riscos_now_us_c();
    long got = -1;
    if (lseek(f->fd, (off_t)at, SEEK_SET) == (off_t)at)
        got = (long)read(f->fd, to, size);
    riscos_read_us += riscos_now_us_c() - start;
    riscos_read_calls++;
    if (got > 0)
        riscos_read_bytes += got;
    return got;
}

static long riscos_disc_read(riscos_file* f, ZPOS64_T at, void* to, uLong size);

static unsigned long riscos_le32(const unsigned char* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* Finds (and the first time reads) the central directory of f's file. Called with PoolLock held. */
static void riscos_find_directory(riscos_file* f) {
    int i, slot = -1;
    static unsigned char tail[65536 + 22];	/* static: thread stacks are small; PoolLock is held */
    ZPOS64_T tail_start;
    long got;
    f->directory = NULL;
    for (i = 0; i < DirectoryCount; i++) {
        if (Directories[i].data != NULL && strcmp(Directories[i].name, f->name) == 0) {
            f->directory = Directories[i].data;
            f->directory_start = Directories[i].start;
            f->directory_length = Directories[i].length;
            return;
        }
        if (Directories[i].data == NULL && slot < 0)
            slot = i;
    }
    if (slot < 0 || f->size < 22)
        return;
    /* the end of central directory record: in the last 64 KB + 22 bytes (its comment's limit) */
    tail_start = f->size > sizeof(tail) ? f->size - sizeof(tail) : 0;
    got = riscos_disc_read(f, tail_start, tail, (uLong)(f->size - tail_start));
    if (got != (long)(f->size - tail_start))
        return;
    for (i = (int)got - 22; i >= 0; i--) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 5 && tail[i + 3] == 6) {
            ZPOS64_T const length = riscos_le32(tail + i + 12);
            ZPOS64_T const start = riscos_le32(tail + i + 16);
            char* data;
            if (start + length > f->size || length == 0 || length > 64 * 1024 * 1024)
                return;
            data = (char*)malloc((size_t)length);
            if (data == NULL)
                return;
            if (riscos_disc_read(f, start, data, (uLong)length) != (long)length) {
                free(data);
                return;
            }
            strcpy(Directories[slot].name, f->name);
            Directories[slot].data = data;
            Directories[slot].start = start;
            Directories[slot].length = length;
            f->directory = data;
            f->directory_start = start;
            f->directory_length = length;
            return;
        }
    }
}

static voidpf ZCALLBACK riscos_open_func(voidpf opaque, const void* filename, int mode) {
    const char* name = (const char*)filename;
    riscos_file* f = NULL;
    int i, slot = -1;
    (void)opaque;
    if (name == NULL || (mode & ZLIB_FILEFUNC_MODE_READWRITEFILTER) != ZLIB_FILEFUNC_MODE_READ)
        return NULL;
    pthread_mutex_lock(&PoolLock);
    for (i = 0; i < PoolSize; i++) {
        if (Pool[i] != NULL && !Pool[i]->in_use && strcmp(Pool[i]->name, name) == 0) {
            f = Pool[i];
            f->in_use = 1;
            break;
        }
        if (Pool[i] == NULL && slot < 0)
            slot = i;
    }
    pthread_mutex_unlock(&PoolLock);
    if (f != NULL) {
        f->pos = 0;
        f->error = 0;
        riscos_opens_pooled++;
        return f;	/* its buffer still holds that file's data */
    }
    riscos_opens_new++;
    f = (riscos_file*)malloc(sizeof(riscos_file));
    if (f == NULL)
        return NULL;
    f->fd = open(name, O_RDONLY);
    if (f->fd < 0) {
        free(f);
        return NULL;
    }
    f->size = (ZPOS64_T)lseek(f->fd, 0, SEEK_END);
    f->pos = 0;
    f->buffer_start = 0;
    f->buffer_length = 0;
    f->error = 0;
    f->in_use = 1;
    f->pooled = 0;
    f->name[0] = 0;
    f->directory = NULL;
    if (strlen(name) < sizeof(f->name)) {
        strcpy(f->name, name);
        pthread_mutex_lock(&PoolLock);
        riscos_find_directory(f);
        if (slot >= 0 && Pool[slot] == NULL) {
            Pool[slot] = f;
            f->pooled = 1;
        }
        pthread_mutex_unlock(&PoolLock);
    }
    return f;
}

static uLong ZCALLBACK riscos_read_func(voidpf opaque, voidpf stream, void* buf, uLong size) {
    riscos_file* f = (riscos_file*)stream;
    char* to = (char*)buf;
    uLong done = 0;
    (void)opaque;
    if (f->directory != NULL && f->pos >= f->directory_start
        && f->pos + size <= f->directory_start + f->directory_length) {
        memcpy(to, f->directory + (f->pos - f->directory_start), size);
        f->pos += size;
        return size;
    }
    while (done < size) {
        if (f->pos >= f->buffer_start && f->pos < f->buffer_start + f->buffer_length) {
            uLong n = (uLong)(f->buffer_start + f->buffer_length - f->pos);
            if (n > size - done)
                n = size - done;
            memcpy(to + done, f->buffer + (f->pos - f->buffer_start), n);
            f->pos += n;
            done += n;
            continue;
        }
        if (size - done >= SmallFill) {	/* bigger reads go straight to the caller */
            long got = riscos_disc_read(f, f->pos, to + done, size - done);
            if (got <= 0) {
                f->error = got < 0;
                break;
            }
            f->pos += got;
            done += got;
            continue;
        }
        {
            /* reading on from the buffer (a zip directory): a big fill; else a small one (a
               file's header, at a new place in the pk4) */
            uLong const fill = f->buffer_length > 0 && f->pos == f->buffer_start + f->buffer_length
                ? BufferSize : SmallFill;
            long got = riscos_disc_read(f, f->pos, f->buffer, fill);
            if (got <= 0) {
                f->error = got < 0;
                f->buffer_length = 0;
                break;
            }
            f->buffer_start = f->pos;
            f->buffer_length = (uLong)got;
        }
    }
    return done;
}

static uLong ZCALLBACK riscos_write_func(voidpf opaque, voidpf stream, const void* buf, uLong size) {
    (void)opaque; (void)stream; (void)buf; (void)size;
    return 0;
}

static ZPOS64_T ZCALLBACK riscos_tell_func(voidpf opaque, voidpf stream) {
    (void)opaque;
    return ((riscos_file*)stream)->pos;
}

static long ZCALLBACK riscos_seek_func(voidpf opaque, voidpf stream, ZPOS64_T offset, int origin) {
    riscos_file* f = (riscos_file*)stream;
    (void)opaque;
    switch (origin) {
    case ZLIB_FILEFUNC_SEEK_CUR: f->pos += offset; break;
    case ZLIB_FILEFUNC_SEEK_END: f->pos = f->size + offset; break;
    case ZLIB_FILEFUNC_SEEK_SET: f->pos = offset; break;
    default: return -1;
    }
    return 0;
}

static int ZCALLBACK riscos_close_func(voidpf opaque, voidpf stream) {
    riscos_file* f = (riscos_file*)stream;
    (void)opaque;
    if (f->pooled) {
        pthread_mutex_lock(&PoolLock);
        f->in_use = 0;
        pthread_mutex_unlock(&PoolLock);
        return 0;
    }
    close(f->fd);
    free(f);
    return 0;
}

static int ZCALLBACK riscos_error_func(voidpf opaque, voidpf stream) {
    (void)opaque;
    return ((riscos_file*)stream)->error;
}
#endif

void fill_fopen64_filefunc(zlib_filefunc64_def* pzlib_filefunc_def) {
#ifdef __riscos__
    pzlib_filefunc_def->zopen64_file = riscos_open_func;
    pzlib_filefunc_def->zread_file = riscos_read_func;
    pzlib_filefunc_def->zwrite_file = riscos_write_func;
    pzlib_filefunc_def->ztell64_file = riscos_tell_func;
    pzlib_filefunc_def->zseek64_file = riscos_seek_func;
    pzlib_filefunc_def->zclose_file = riscos_close_func;
    pzlib_filefunc_def->zerror_file = riscos_error_func;
    pzlib_filefunc_def->opaque = NULL;
    return;
#endif
    pzlib_filefunc_def->zopen64_file = fopen64_file_func;
    pzlib_filefunc_def->zread_file = fread_file_func;
    pzlib_filefunc_def->zwrite_file = fwrite_file_func;
    pzlib_filefunc_def->ztell64_file = ftell64_file_func;
    pzlib_filefunc_def->zseek64_file = fseek64_file_func;
    pzlib_filefunc_def->zclose_file = fclose_file_func;
    pzlib_filefunc_def->zerror_file = ferror_file_func;
    pzlib_filefunc_def->opaque = NULL;
}
