#include "asset_files.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

typedef enum { FILE_REGULAR, FILE_DIRECTORY, FILE_OTHER } FileKind;
typedef struct { FileKind kind; uint64_t size; } FileInfo;
typedef enum { VISIT_NEXT, VISIT_STOP, VISIT_ERROR } VisitResult;
typedef VisitResult (*Visit)(void *, const char *);

static char *combine(const char *left, const char *separator, const char *right, size_t n)
{
    const size_t a = strlen(left), b = strlen(separator);
    if (n == SIZE_MAX || a > SIZE_MAX - n - 1 || b > SIZE_MAX - n - 1 - a) return NULL;
    char *path = malloc(a + b + n + 1);
    if (path) {
        memcpy(path, left, a);
        memcpy(path + a, separator, b);
        memcpy(path + a + b, right, n);
        path[a + b + n] = 0;
    }
    return path;
}

static bool sep(char c)
{
#ifdef _WIN32
    if (c == '\\') return true;
#endif
    return c == '/';
}

static char *join(const char *root, const char *name, size_t n)
{
    const size_t a = strlen(root);
    return combine(root, a && !sep(root[a - 1]) ? "/" : "", name, n);
}

#ifdef _WIN32
static wchar_t *wide_path(const char *path)
{
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (!length) return NULL;
    wchar_t *wide = malloc((size_t)length * sizeof *wide);
    if (!wide) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, length)) {
        free(wide);
        return NULL;
    }
    for (int i = 0; i + 1 < length; ++i) if (wide[i] == L'/') wide[i] = L'\\';
    return wide;
}

static XtrFileStatus path_info(const char *path, FileInfo *info)
{
    wchar_t *wide = wide_path(path);
    if (!wide) return XTR_FILE_IO;
    WIN32_FILE_ATTRIBUTE_DATA data;
    BOOL found = GetFileAttributesExW(wide, GetFileExInfoStandard, &data);
    DWORD error = found ? ERROR_SUCCESS : GetLastError();
    if (found && (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        /* Follow a staged symlink or junction, as stat does on POSIX. */
        HANDLE link = CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        BY_HANDLE_FILE_INFORMATION target;
        found = link != INVALID_HANDLE_VALUE && GetFileInformationByHandle(link, &target);
        if (found) {
            data.dwFileAttributes = target.dwFileAttributes;
            data.nFileSizeHigh = target.nFileSizeHigh;
            data.nFileSizeLow = target.nFileSizeLow;
        } else {
            error = GetLastError();
        }
        if (link != INVALID_HANDLE_VALUE) CloseHandle(link);
    }
    free(wide);
    if (!found)
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
             ? XTR_FILE_ABSENT : XTR_FILE_IO;
    info->kind = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? FILE_DIRECTORY :
                 (data.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) ? FILE_OTHER : FILE_REGULAR;
    info->size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    return XTR_FILE_OK;
}

static XtrFileStatus visit_directory(const char *path, Visit visit, void *context)
{
    char *pattern = join(path, "*", 1);
    if (!pattern) return XTR_FILE_NO_MEMORY;
    wchar_t *wide = wide_path(pattern);
    free(pattern);
    if (!wide) return XTR_FILE_IO;
    WIN32_FIND_DATAW data;
    HANDLE search = FindFirstFileW(wide, &data);
    const DWORD error = search == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(wide);
    if (search == INVALID_HANDLE_VALUE)
        return error == ERROR_FILE_NOT_FOUND ? XTR_FILE_OK : XTR_FILE_IO;
    XtrFileStatus status = XTR_FILE_OK;
    for (;;) {
        char name[4 * (sizeof data.cFileName / sizeof data.cFileName[0])];
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.cFileName, -1,
                                 name, (int)sizeof name, NULL, NULL)) {
            status = XTR_FILE_IO;
            break;
        }
        if (strcmp(name, ".") && strcmp(name, "..")) {
            const VisitResult result = visit(context, name);
            if (result != VISIT_NEXT) {
                status = result == VISIT_STOP ? XTR_FILE_OK : XTR_FILE_CALLBACK_FAILED;
                break;
            }
        }
        if (!FindNextFileW(search, &data)) {
            if (GetLastError() != ERROR_NO_MORE_FILES) status = XTR_FILE_IO;
            break;
        }
    }
    FindClose(search);
    return status;
}

static FILE *open_file(const char *path, bool write)
{
    wchar_t *wide = wide_path(path);
    if (!wide) return NULL;
    FILE *f = _wfopen(wide, write ? L"wb" : L"rb");
    free(wide);
    return f;
}

static bool make_directory(const char *path)
{
    wchar_t *wide = wide_path(path);
    if (!wide) return false;
    const BOOL made = CreateDirectoryW(wide, NULL);
    free(wide);
    return made != 0;
}

static bool replace_file(const char *from, const char *to)
{
    wchar_t *wide_from = wide_path(from), *wide_to = wide_path(to);
    const bool moved = wide_from && wide_to && MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING);
    free(wide_from);
    free(wide_to);
    return moved;
}
#else
static XtrFileStatus path_info(const char *path, FileInfo *info)
{
    struct stat data;
    if (stat(path, &data) != 0) return errno == ENOENT || errno == ENOTDIR ? XTR_FILE_ABSENT : XTR_FILE_IO;
    info->kind = S_ISREG(data.st_mode) ? FILE_REGULAR : S_ISDIR(data.st_mode) ? FILE_DIRECTORY : FILE_OTHER;
    info->size = data.st_size < 0 ? 0 : (uint64_t)data.st_size;
    return XTR_FILE_OK;
}

static XtrFileStatus visit_directory(const char *path, Visit visit, void *context)
{
    DIR *dir = opendir(path);
    if (!dir) return XTR_FILE_IO;
    XtrFileStatus status = XTR_FILE_OK;
    for (;;) {
        errno = 0;
        const struct dirent *member = readdir(dir);
        if (!member) {
            if (errno) status = XTR_FILE_IO;
            break;
        }
        if (!strcmp(member->d_name, ".") || !strcmp(member->d_name, "..")) continue;
        const VisitResult result = visit(context, member->d_name);
        if (result != VISIT_NEXT) {
            status = result == VISIT_STOP ? XTR_FILE_OK : XTR_FILE_CALLBACK_FAILED;
            break;
        }
    }
    closedir(dir);
    return status;
}

static FILE *open_file(const char *path, bool write) { return fopen(path, write ? "wb" : "rb"); }
static bool make_directory(const char *path) { return mkdir(path, 0777) == 0; }
#ifdef __amigaos__
static bool replace_file(const char *from, const char *to)
{
    /* AmigaDOS Rename cannot replace an existing name. Preserve the last
       complete file across both renames, including a reset between them. */
    char *backup = combine(to, "", ".bak", 4);
    if (!backup) return false;
    FileInfo info;
    const XtrFileStatus target = path_info(to, &info);
    if (target == XTR_FILE_OK && info.kind == FILE_REGULAR) {
        const XtrFileStatus previous = path_info(backup, &info);
        if ((previous == XTR_FILE_OK && (info.kind != FILE_REGULAR || remove(backup) != 0)) ||
            (previous != XTR_FILE_OK && previous != XTR_FILE_ABSENT) || rename(to, backup) != 0) {
            free(backup);
            return false;
        }
    } else if (target != XTR_FILE_ABSENT) {
        free(backup);
        return false;
    }
    const bool saved = rename(from, to) == 0;
    if (saved) {
        if (path_info(backup, &info) == XTR_FILE_OK && info.kind == FILE_REGULAR) remove(backup);
    } else if (target == XTR_FILE_OK) {
        rename(backup, to);
    }
    free(backup);
    return saved;
}
#else
static bool replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
#endif
#endif

static bool valid_relative(const char *name)
{
    if (!name || !*name || *name == '/' || strpbrk(name, ":\\") != NULL) return false;
    while (*name) {
        while (*name == '/') ++name;
        const char *end = name + strcspn(name, "/");
        const size_t n = (size_t)(end - name);
        if ((n == 1 && *name == '.') || (n == 2 && name[0] == '.' && name[1] == '.')) return false;
        name = end;
    }
    return true;
}

static unsigned char fold(unsigned char c) { return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 'a' - 'A') : c; }

typedef struct { const char *part; size_t length; const char *parent; char *match; } Match;

static VisitResult match_component(void *opaque, const char *member)
{
    Match *m = opaque;
    if (strlen(member) != m->length) return VISIT_NEXT;
    for (size_t i = 0; i < m->length; ++i)
        if (fold((unsigned char)m->part[i]) != fold((unsigned char)member[i])) return VISIT_NEXT;
    m->match = join(m->parent, member, m->length);
    return m->match ? VISIT_STOP : VISIT_ERROR;
}

/* Match each path component as the Amiga did if the exact spelling is
 * absent. An exact host spelling wins even in a user-edited data tree. */
static XtrFileStatus find_member(const char *root, const char *name, char **out, FileInfo *info)
{
    *out = NULL;
    if (!root || !*root) return XTR_FILE_ABSENT;
    char *path = join(root, name, strlen(name));
    if (!path) return XTR_FILE_NO_MEMORY;
    XtrFileStatus status = path_info(path, info);
    if (status != XTR_FILE_ABSENT) {
        if (status == XTR_FILE_OK) *out = path; else free(path);
        return status;
    }
    free(path);
    path = combine(root, "", "", 0);
    if (!path) return XTR_FILE_NO_MEMORY;
    while (*name) {
        while (*name == '/') ++name;
        if (!*name) break;
        const size_t n = strcspn(name, "/");
        char *part = join(path, name, n);
        if (!part) { free(path); return XTR_FILE_NO_MEMORY; }
        status = path_info(part, info);
        if (status == XTR_FILE_ABSENT) {
            FileInfo parent;
            const XtrFileStatus parent_status = path_info(path, &parent);
            if (parent_status == XTR_FILE_OK && parent.kind == FILE_DIRECTORY) {
                Match match = {name, n, path, NULL};
                const XtrFileStatus scan = visit_directory(path, match_component, &match);
                if (match.match) {
                    free(part);
                    part = match.match;
                    status = path_info(part, info);
                } else if (scan != XTR_FILE_OK) {
                    status = scan == XTR_FILE_CALLBACK_FAILED ? XTR_FILE_NO_MEMORY : scan;
                }
            } else if (parent_status != XTR_FILE_OK) {
                status = parent_status;
            }
        }
        free(path);
        if (status != XTR_FILE_OK) { free(part); return status; }
        path = part;
        name += n;
    }
    *out = path;
    return XTR_FILE_OK;
}

static XtrFileStatus read_sized(const char *path, size_t size, bool exact, XtrAssetFile *file)
{
    FILE *f = open_file(path, false);
    if (!f) return XTR_FILE_IO;
    uint8_t *bytes = malloc(size);
    if (!bytes) { fclose(f); return XTR_FILE_NO_MEMORY; }
    const bool complete = fread(bytes, 1, size, f) == size && (!exact || (fgetc(f) == EOF && !ferror(f)));
    const int closed = fclose(f);
    if (!complete || closed != 0) { free(bytes); return XTR_FILE_IO; }
    *file = (XtrAssetFile){bytes, size};
    return XTR_FILE_OK;
}

static XtrFileStatus read_member(char *path, FileInfo info, bool unpacked, XtrAssetFile *file)
{
    XtrFileStatus status = XTR_FILE_BAD_SIZE;
    if (info.kind == FILE_REGULAR && info.size && info.size <= 0x800000) {
        status = read_sized(path, (size_t)info.size, false, file);
        if (status == XTR_FILE_OK && unpacked && file->size >= 4 && !memcmp(file->bytes, "XPKZ", 4)) {
            xtr_asset_file_destroy(file);
            status = XTR_FILE_COMPRESSED;
        }
    }
    free(path);
    return status;
}

static char *exact_save(const XtrAssetRoots *roots, const char *name, size_t size, FileInfo *info,
                        XtrFileStatus *status)
{
    if (!roots->save || !*roots->save) return NULL;
    char *path = join(roots->save, name, strlen(name));
    if (!path) { *status = XTR_FILE_NO_MEMORY; return NULL; }
    if (path_info(path, info) == XTR_FILE_OK && info->kind == FILE_REGULAR && info->size == size) return path;
#ifdef __amigaos__
    char *backup = combine(path, "", ".bak", 4);
    free(path);
    path = backup;
    if (!path) { *status = XTR_FILE_NO_MEMORY; return NULL; }
    if (path_info(path, info) == XTR_FILE_OK && info->kind == FILE_REGULAR && info->size == size) return path;
#endif
    free(path);
    return NULL;
}

XtrFileStatus xtr_asset_file_read(const XtrAssetRoots *roots, const char *name, XtrFileRequest request,
                                  XtrAssetFile *file)
{
    *file = (XtrAssetFile){0};
    if (!valid_relative(name)) return XTR_FILE_INVALID_PATH;
    char *path = NULL;
    FileInfo info;
    XtrFileStatus status = XTR_FILE_OK;
    if (request != XTR_FILE_ASSET && !strcmp(name, ".laptimes"))
        path = exact_save(roots, name, 0x2600, &info, &status);
    if (status != XTR_FILE_OK) return status;
    if (!path && request == XTR_FILE_LEGACY_PACKED) {
        status = find_member(roots->packed, name, &path, &info);
        if (status != XTR_FILE_OK && status != XTR_FILE_ABSENT) return status;
        if (path && info.kind != FILE_REGULAR) { free(path); path = NULL; }
        if (!path && !strcmp(name, "Gfx/Backdrop.raw")) return XTR_FILE_PACKED_BACKDROP_MISSING;
    }
    if (!path) {
        status = find_member(roots->assets, name, &path, &info);
        if (status != XTR_FILE_OK) return status;
    }
    return read_member(path, info, request != XTR_FILE_LEGACY_PACKED, file);
}

void xtr_asset_file_destroy(XtrAssetFile *file)
{
    free(file->bytes);
    *file = (XtrAssetFile){0};
}

XtrFileStatus xtr_file_read_bounded(const char *path, size_t limit, XtrAssetFile *file)
{
    *file = (XtrAssetFile){0};
    FileInfo info;
    const XtrFileStatus status = path_info(path, &info);
    if (status != XTR_FILE_OK) return status;
    if (info.kind != FILE_REGULAR) return XTR_FILE_ABSENT;
    if (!info.size || info.size > limit) return XTR_FILE_BAD_SIZE;
    return read_sized(path, (size_t)info.size, true, file);
}

XtrFileStatus xtr_asset_read_exact(const char *root, const char *name, bool fold_names, uint8_t *bytes, size_t size)
{
    if (!valid_relative(name)) return XTR_FILE_INVALID_PATH;
    if (!root || !*root) return XTR_FILE_ABSENT;
    char *path;
    FileInfo info;
    XtrFileStatus status;
    if (fold_names) {
        status = find_member(root, name, &path, &info);
    } else {
        path = join(root, name, strlen(name));
        if (!path) return XTR_FILE_NO_MEMORY;
        status = path_info(path, &info);
    }
    if (status != XTR_FILE_OK) { free(path); return status; }
    if (info.kind != FILE_REGULAR) { free(path); return XTR_FILE_ABSENT; }
    if (info.size != size) { free(path); return XTR_FILE_BAD_SIZE; }
    FILE *file = open_file(path, false);
    free(path);
    if (!file) return XTR_FILE_IO;
    const bool complete = fread(bytes, 1, size, file) == size && fgetc(file) == EOF && !ferror(file);
    const int closed = fclose(file);
    return complete && !closed ? XTR_FILE_OK : XTR_FILE_IO;
}

XtrFileStatus xtr_asset_read_setting(const XtrAssetRoots *roots, const char *name, uint8_t *bytes, size_t size)
{
    if (!valid_relative(name)) return XTR_FILE_INVALID_PATH;
    FileInfo info;
    XtrFileStatus status = XTR_FILE_OK;
    char *path = exact_save(roots, name, size, &info, &status);
    if (status != XTR_FILE_OK) return status;
    if (!path) {
        status = find_member(roots->assets, name, &path, &info);
        if (status != XTR_FILE_OK) return status;
    }
    if (info.size != size) { free(path); return XTR_FILE_BAD_SIZE; }
    XtrAssetFile file;
    status = read_member(path, info, false, &file);
    if (status == XTR_FILE_OK) {
        memcpy(bytes, file.bytes, size);
        xtr_asset_file_destroy(&file);
    }
    return status;
}

static bool ensure_directory(char *path)
{
    FileInfo info;
    const XtrFileStatus status = path_info(path, &info);
    if (status == XTR_FILE_OK) return info.kind == FILE_DIRECTORY;
    if (status != XTR_FILE_ABSENT) return false;
    size_t n = strlen(path);
    while (n && sep(path[n - 1])) path[--n] = 0;
    if (!n) return false;
    size_t split = n;
    while (split && !sep(path[split - 1])) --split;
    if (split > 1) {
#ifdef _WIN32
        if (!(split == 3 && path[1] == ':'))
#endif
        {
            const char delimiter = path[split - 1];
            path[split - 1] = 0;
            const bool parent = ensure_directory(path);
            path[split - 1] = delimiter;
            if (!parent) return false;
        }
    }
    return make_directory(path) || (path_info(path, &info) == XTR_FILE_OK && info.kind == FILE_DIRECTORY);
}

XtrFileStatus xtr_asset_write_setting(const XtrAssetRoots *roots, const char *name,
                                      const uint8_t *bytes, size_t size)
{
    if (!roots->save || !*roots->save) return XTR_FILE_OK;
    if (!valid_relative(name) || strchr(name, '/')) return XTR_FILE_INVALID_PATH;
    char *directory = combine(roots->save, "", "", 0);
    if (!directory) return XTR_FILE_NO_MEMORY;
    const bool ready = ensure_directory(directory);
    if (!ready) { free(directory); return XTR_FILE_IO; }
    char *out = join(directory, name, strlen(name));
    free(directory);
    if (!out) return XTR_FILE_NO_MEMORY;
    char *temporary = combine(out, "", ".tmp", 4);
    if (!temporary) { free(out); return XTR_FILE_NO_MEMORY; }
    XtrFileStatus status = XTR_FILE_IO;
    FILE *f = open_file(temporary, true);
    if (f) {
        const bool complete = fwrite(bytes, 1, size, f) == size;
        if (fclose(f) == 0 && complete && replace_file(temporary, out)) status = XTR_FILE_OK;
    }
    free(temporary);
    free(out);
    return status;
}

typedef struct { const char *directory; XtrAssetVisit file; void *context; XtrFileStatus error; } Files;

static VisitResult visit_regular(void *opaque, const char *name)
{
    Files *files = opaque;
    char *path = join(files->directory, name, strlen(name));
    if (!path) { files->error = XTR_FILE_NO_MEMORY; return VISIT_ERROR; }
    FileInfo info;
    const XtrFileStatus status = path_info(path, &info);
    free(path);
    if (status == XTR_FILE_ABSENT) return VISIT_NEXT;
    if (status != XTR_FILE_OK) { files->error = status; return VISIT_ERROR; }
    if (info.kind != FILE_REGULAR) return VISIT_NEXT;
    return files->file(files->context, name) ? VISIT_NEXT : VISIT_ERROR;
}

XtrFileStatus xtr_asset_visit_files(const XtrAssetRoots *roots, const char *directory,
                                    XtrAssetVisit visit, void *context)
{
    if (!valid_relative(directory)) return XTR_FILE_INVALID_PATH;
    char *path;
    FileInfo info;
    XtrFileStatus status = find_member(roots->assets, directory, &path, &info);
    if (status != XTR_FILE_OK) return status;
    if (info.kind != FILE_DIRECTORY) { free(path); return XTR_FILE_IO; }
    Files files = {path, visit, context, XTR_FILE_OK};
    status = visit_directory(path, visit_regular, &files);
    free(path);
    return files.error != XTR_FILE_OK ? files.error : status;
}
