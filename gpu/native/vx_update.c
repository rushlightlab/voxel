// vx_update.c — Lightweight native Windows updater using WinHTTP + CNG SHA-256 (bcrypt).
// Runs all network I/O and hash verification on a background Win32 thread so the render loop
// never blocks. Downloads are verified against the release's SHA256SUMS.txt before execution.

#include "vx_gpu.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct VxUpdateCtx {
    SRWLOCK lock;
    uint32_t state;        // VX_UPDATE_*
    uint32_t progress_pct; // 0..100 during download
    bool busy;
    bool silent_errors;
    char repo[128];        // e.g. "rushlightlab/voxel"
    char current_ver[32];  // e.g. "0.1.0"
    char latest_ver[32];   // e.g. "0.2.0"
    char installer_url[512];
    char installer_name[128];
    char sums_url[512];
    char error_msg[256];
} VxUpdateCtx;

static VxUpdateCtx g_upd = { .lock = SRWLOCK_INIT };

static void upd_set_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool parse_semver3(const char *s, int *maj, int *min, int *pat) {
    if (!s) return false;
    if (*s == 'v' || *s == 'V') s++;
    char *p = NULL;
    long a = strtol(s, &p, 10);
    if (p == s || *p != '.') return false;
    const char *s2 = p + 1;
    long b = strtol(s2, &p, 10);
    if (p == s2 || *p != '.') return false;
    const char *s3 = p + 1;
    long c = strtol(s3, &p, 10);
    if (p == s3) return false;
    if (a < 0 || b < 0 || c < 0) return false;
    *maj = (int)a; *min = (int)b; *pat = (int)c;
    return true;
}

static bool semver_is_newer(const char *candidate, const char *current) {
    int cmaj, cmin, cpat, amaj, amin, apat;
    if (!parse_semver3(candidate, &cmaj, &cmin, &cpat)) return false;
    if (!parse_semver3(current, &amaj, &amin, &apat)) return false;
    if (cmaj != amaj) return cmaj > amaj;
    if (cmin != amin) return cmin > amin;
    return cpat > apat;
}

static bool utf8_to_wide_buf(const char *src, wchar_t *dst, int cap) {
    if (!src || !dst || cap <= 0) return false;
    int n = MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap);
    return n > 0 && n <= cap;
}

// Performs an HTTPS GET (following redirects) into a malloc'd buffer (up to max_bytes),
// or streams directly to a file handle when out_file != INVALID_HANDLE_VALUE.
static bool winhttp_get(
    const char *url_utf8,
    const char *user_agent_utf8,
    HANDLE out_file,
    uint8_t **out_buf,
    size_t *out_len,
    size_t max_bytes,
    DWORD *out_status,
    bool track_progress,
    char *err, size_t err_cap
) {
    if (out_status) *out_status = 0;
    if (out_buf) *out_buf = NULL;
    if (out_len) *out_len = 0;

    wchar_t wurl[1024];
    wchar_t wua[128];
    if (!utf8_to_wide_buf(url_utf8, wurl, 1024) || !utf8_to_wide_buf(user_agent_utf8, wua, 128)) {
        upd_set_str(err, err_cap, "invalid URL");
        return false;
    }

    URL_COMPONENTSW uc;
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {0};
    wchar_t path[1024] = {0};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) {
        upd_set_str(err, err_cap, "failed to parse update URL");
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        upd_set_str(err, err_cap, "refusing non-HTTPS update URL");
        return false;
    }

    HINTERNET hSession = WinHttpOpen(wua, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        upd_set_str(err, err_cap, "WinHttpOpen failed");
        return false;
    }
    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        upd_set_str(err, err_cap, "could not connect to GitHub");
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, NULL,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        upd_set_str(err, err_cap, "WinHttpOpenRequest failed");
        return false;
    }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    const wchar_t *hdrs = L"Accept: application/vnd.github+json\r\n";
    BOOL ok = WinHttpSendRequest(hRequest, hdrs, (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
           && WinHttpReceiveResponse(hRequest, NULL);
    if (!ok) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        upd_set_str(err, err_cap, "network request failed");
        return false;
    }

    DWORD status = 0, status_sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    if (out_status) *out_status = status;
    if (status != 200) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        snprintf(err, err_cap, "HTTP %lu", (unsigned long)status);
        return false;
    }

    uint64_t content_len = 0;
    wchar_t cl_buf[64] = {0};
    DWORD cl_sz = sizeof(cl_buf);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, cl_buf, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
        content_len = _wcstoui64(cl_buf, NULL, 10);
    }

    uint8_t *buf = NULL;
    size_t cap = 0, total = 0;
    uint8_t chunk[32768];
    bool success = true;

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            upd_set_str(err, err_cap, "read error");
            success = false;
            break;
        }
        if (avail == 0) break;
        while (avail > 0) {
            DWORD want = avail > sizeof(chunk) ? (DWORD)sizeof(chunk) : avail;
            DWORD got = 0;
            if (!WinHttpReadData(hRequest, chunk, want, &got)) {
                upd_set_str(err, err_cap, "download interrupted");
                success = false;
                break;
            }
            if (got == 0) break;
            if (total + got > max_bytes) {
                upd_set_str(err, err_cap, "response exceeds size limit");
                success = false;
                break;
            }
            if (out_file != INVALID_HANDLE_VALUE) {
                DWORD written = 0;
                if (!WriteFile(out_file, chunk, got, &written, NULL) || written != got) {
                    upd_set_str(err, err_cap, "failed writing update file");
                    success = false;
                    break;
                }
            } else {
                if (total + got + 1 > cap) {
                    size_t ncap = cap == 0 ? 16384 : cap * 2;
                    while (ncap < total + got + 1) ncap *= 2;
                    uint8_t *nb = (uint8_t *)realloc(buf, ncap);
                    if (!nb) {
                        upd_set_str(err, err_cap, "out of memory");
                        success = false;
                        break;
                    }
                    buf = nb;
                    cap = ncap;
                }
                memcpy(buf + total, chunk, got);
                buf[total + got] = '\0';
            }
            total += got;
            avail -= got;
            if (track_progress && content_len > 0) {
                uint32_t pct = (uint32_t)((total * 100ull) / content_len);
                if (pct > 100) pct = 100;
                AcquireSRWLockExclusive(&g_upd.lock);
                g_upd.progress_pct = pct;
                ReleaseSRWLockExclusive(&g_upd.lock);
            }
        }
        if (!success) break;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!success) {
        free(buf);
        return false;
    }
    if (out_buf) *out_buf = buf;
    else free(buf);
    if (out_len) *out_len = total;
    return true;
}

// Extracts a JSON string value for `"key": "value"` starting at `from` (minimal unescape for URLs/tags).
static const char *json_find_str(const char *from, const char *key, char *out, size_t cap) {
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(from, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return NULL;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            p++;
            char c = *p;
            if (i + 1 < cap) out[i++] = c;
            p++;
        } else {
            if (i + 1 < cap) out[i++] = *p;
            p++;
        }
    }
    if (cap > 0) out[i] = '\0';
    return (*p == '"') ? (p + 1) : NULL;
}

static bool sha256_file_hex(const wchar_t *path, char out_hex[65]) {
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hf == INVALID_HANDLE_VALUE) return false;

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    bool ok = false;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0 &&
        BCryptCreateHash(hAlg, &hHash, NULL, 0, NULL, 0, 0) == 0) {
        uint8_t buf[32768];
        DWORD got = 0;
        ok = true;
        while (ReadFile(hf, buf, sizeof(buf), &got, NULL) && got > 0) {
            if (BCryptHashData(hHash, buf, got, 0) != 0) { ok = false; break; }
        }
        uint8_t digest[32];
        if (ok && BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
            static const char hx[] = "0123456789abcdef";
            for (int i = 0; i < 32; i++) {
                out_hex[i * 2]     = hx[(digest[i] >> 4) & 0xF];
                out_hex[i * 2 + 1] = hx[digest[i] & 0xF];
            }
            out_hex[64] = '\0';
        } else {
            ok = false;
        }
    }
    if (hHash) BCryptDestroyHash(hHash);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    CloseHandle(hf);
    return ok;
}

static bool find_expected_sha256(const char *sums_text, const char *filename, char out_hex[65]) {
    const char *line = sums_text;
    while (line && *line) {
        const char *eol = strchr(line, '\n');
        size_t len = eol ? (size_t)(eol - line) : strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) len--;
        if (len > 65) {
            // Format: "<64 hex>  <filename>" (optional leading '*' on filename)
            const char *name = line + 64;
            while (name < line + len && (*name == ' ' || *name == '\t' || *name == '*')) name++;
            size_t nlen = (size_t)((line + len) - name);
            if (nlen == strlen(filename) && _strnicmp(name, filename, nlen) == 0) {
                for (int i = 0; i < 64; i++) {
                    char c = line[i];
                    if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
                    out_hex[i] = c;
                }
                out_hex[64] = '\0';
                return true;
            }
        }
        line = eol ? (eol + 1) : NULL;
    }
    return false;
}

static DWORD WINAPI update_check_thread(LPVOID param) {
    (void)param;
    char repo[128], cur_ver[32];
    bool silent_err = false;
    AcquireSRWLockShared(&g_upd.lock);
    upd_set_str(repo, sizeof(repo), g_upd.repo);
    upd_set_str(cur_ver, sizeof(cur_ver), g_upd.current_ver);
    silent_err = g_upd.silent_errors;
    ReleaseSRWLockShared(&g_upd.lock);

    char url[256], ua[64], err[256] = {0};
    snprintf(url, sizeof(url), "https://api.github.com/repos/%s/releases/latest", repo);
    snprintf(ua, sizeof(ua), "Voxel/%s", cur_ver);

    uint8_t *json = NULL;
    size_t json_len = 0;
    DWORD status = 0;
    if (!winhttp_get(url, ua, INVALID_HANDLE_VALUE, &json, &json_len, 1024 * 1024, &status, false, err, sizeof(err))) {
        AcquireSRWLockExclusive(&g_upd.lock);
        if (status == 404) {
            // No published release yet.
            g_upd.state = silent_err ? VX_UPDATE_IDLE : VX_UPDATE_UP_TO_DATE;
            g_upd.error_msg[0] = '\0';
        } else if (silent_err) {
            g_upd.state = VX_UPDATE_IDLE;
            g_upd.error_msg[0] = '\0';
        } else {
            g_upd.state = VX_UPDATE_ERROR;
            upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), err);
        }
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    char tag[64] = {0};
    const char *body = (const char *)json;
    if (!json_find_str(body, "tag_name", tag, sizeof(tag))) {
        free(json);
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = silent_err ? VX_UPDATE_IDLE : VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "invalid release metadata");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    const char *ver = (tag[0] == 'v' || tag[0] == 'V') ? (tag + 1) : tag;
    if (!semver_is_newer(ver, cur_ver)) {
        free(json);
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_UP_TO_DATE;
        upd_set_str(g_upd.latest_ver, sizeof(g_upd.latest_ver), ver);
        g_upd.error_msg[0] = '\0';
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    // Scan browser_download_url entries for the Windows setup exe and SHA256SUMS.txt.
    char setup_url[512] = {0}, setup_name[128] = {0}, sums_url[512] = {0};
    const char *scan = body;
    while (scan && *scan) {
        char dl[512] = {0};
        const char *next = json_find_str(scan, "browser_download_url", dl, sizeof(dl));
        if (!next) break;
        const char *slash = strrchr(dl, '/');
        const char *fname = slash ? (slash + 1) : dl;
        if (strstr(fname, "-win64-setup.exe") != NULL) {
            upd_set_str(setup_url, sizeof(setup_url), dl);
            upd_set_str(setup_name, sizeof(setup_name), fname);
        } else if (_stricmp(fname, "SHA256SUMS.txt") == 0) {
            upd_set_str(sums_url, sizeof(sums_url), dl);
        }
        scan = next;
    }
    free(json);

    AcquireSRWLockExclusive(&g_upd.lock);
    if (setup_url[0] == '\0' || sums_url[0] == '\0') {
        g_upd.state = silent_err ? VX_UPDATE_IDLE : VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "release missing Windows installer or checksums");
    } else {
        g_upd.state = VX_UPDATE_AVAILABLE;
        upd_set_str(g_upd.latest_ver, sizeof(g_upd.latest_ver), ver);
        upd_set_str(g_upd.installer_url, sizeof(g_upd.installer_url), setup_url);
        upd_set_str(g_upd.installer_name, sizeof(g_upd.installer_name), setup_name);
        upd_set_str(g_upd.sums_url, sizeof(g_upd.sums_url), sums_url);
        g_upd.error_msg[0] = '\0';
    }
    g_upd.busy = false;
    ReleaseSRWLockExclusive(&g_upd.lock);
    return 0;
}

static DWORD WINAPI update_install_thread(LPVOID param) {
    (void)param;
    char setup_url[512], setup_name[128], sums_url[512], cur_ver[32];
    AcquireSRWLockShared(&g_upd.lock);
    upd_set_str(setup_url, sizeof(setup_url), g_upd.installer_url);
    upd_set_str(setup_name, sizeof(setup_name), g_upd.installer_name);
    upd_set_str(sums_url, sizeof(sums_url), g_upd.sums_url);
    upd_set_str(cur_ver, sizeof(cur_ver), g_upd.current_ver);
    ReleaseSRWLockShared(&g_upd.lock);

    char ua[64], err[256] = {0};
    snprintf(ua, sizeof(ua), "Voxel/%s", cur_ver);

    // 1. Download SHA256SUMS.txt
    uint8_t *sums_buf = NULL;
    size_t sums_len = 0;
    if (!winhttp_get(sums_url, ua, INVALID_HANDLE_VALUE, &sums_buf, &sums_len, 256 * 1024, NULL, false, err, sizeof(err))) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), err);
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    char expected_hex[65] = {0};
    bool has_sum = find_expected_sha256((const char *)sums_buf, setup_name, expected_hex);
    free(sums_buf);
    if (!has_sum) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "installer hash missing from SHA256SUMS.txt");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    // 2. Download installer to %TEMP%\VoxelUpdate\<setup_name>
    wchar_t temp_dir[MAX_PATH] = {0};
    DWORD tn = GetTempPathW(MAX_PATH, temp_dir);
    if (tn == 0 || tn >= MAX_PATH - 64) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "could not resolve TEMP directory");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }
    wchar_t upd_dir[MAX_PATH] = {0};
    _snwprintf(upd_dir, MAX_PATH, L"%sVoxelUpdate", temp_dir);
    CreateDirectoryW(upd_dir, NULL);

    wchar_t wname[128] = {0};
    utf8_to_wide_buf(setup_name, wname, 128);
    wchar_t exe_path[MAX_PATH] = {0};
    _snwprintf(exe_path, MAX_PATH, L"%s\\%s", upd_dir, wname);

    HANDLE hf = CreateFileW(exe_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "could not create installer temp file");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    bool dl_ok = winhttp_get(setup_url, ua, hf, NULL, NULL, 256ull * 1024ull * 1024ull, NULL, true, err, sizeof(err));
    CloseHandle(hf);
    if (!dl_ok) {
        DeleteFileW(exe_path);
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), err);
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    // 3. Verify SHA-256 before launching
    char actual_hex[65] = {0};
    if (!sha256_file_hex(exe_path, actual_hex) || strcmp(actual_hex, expected_hex) != 0) {
        DeleteFileW(exe_path);
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "SHA-256 verification failed");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    // 4. Launch silent Inno Setup installer (closes/replaces Voxel and relaunches the new version)
    HINSTANCE hr = ShellExecuteW(NULL, L"open", exe_path,
                                 L"/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS",
                                 NULL, SW_SHOWNORMAL);
    if ((INT_PTR)hr <= 32) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "failed to launch installer");
        g_upd.busy = false;
        ReleaseSRWLockExclusive(&g_upd.lock);
        return 0;
    }

    AcquireSRWLockExclusive(&g_upd.lock);
    g_upd.state = VX_UPDATE_READY;
    g_upd.progress_pct = 100;
    g_upd.error_msg[0] = '\0';
    g_upd.busy = false;
    ReleaseSRWLockExclusive(&g_upd.lock);
    return 0;
}

bool vx_update_check(const char *repo_utf8, const char *current_ver_utf8, bool silent_errors) {
    if (!repo_utf8 || !current_ver_utf8) return false;
    AcquireSRWLockExclusive(&g_upd.lock);
    if (g_upd.busy) {
        ReleaseSRWLockExclusive(&g_upd.lock);
        return false;
    }
    g_upd.busy = true;
    g_upd.state = VX_UPDATE_CHECKING;
    g_upd.progress_pct = 0;
    g_upd.silent_errors = silent_errors;
    upd_set_str(g_upd.repo, sizeof(g_upd.repo), repo_utf8);
    upd_set_str(g_upd.current_ver, sizeof(g_upd.current_ver), current_ver_utf8);
    g_upd.error_msg[0] = '\0';
    ReleaseSRWLockExclusive(&g_upd.lock);

    HANDLE th = CreateThread(NULL, 0, update_check_thread, NULL, 0, NULL);
    if (!th) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.busy = false;
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "could not start update thread");
        ReleaseSRWLockExclusive(&g_upd.lock);
        return false;
    }
    CloseHandle(th);
    return true;
}

bool vx_update_install(void) {
    AcquireSRWLockExclusive(&g_upd.lock);
    if (g_upd.busy || g_upd.state != VX_UPDATE_AVAILABLE || g_upd.installer_url[0] == '\0') {
        ReleaseSRWLockExclusive(&g_upd.lock);
        return false;
    }
    g_upd.busy = true;
    g_upd.state = VX_UPDATE_DOWNLOADING;
    g_upd.progress_pct = 0;
    g_upd.error_msg[0] = '\0';
    ReleaseSRWLockExclusive(&g_upd.lock);

    HANDLE th = CreateThread(NULL, 0, update_install_thread, NULL, 0, NULL);
    if (!th) {
        AcquireSRWLockExclusive(&g_upd.lock);
        g_upd.busy = false;
        g_upd.state = VX_UPDATE_ERROR;
        upd_set_str(g_upd.error_msg, sizeof(g_upd.error_msg), "could not start download thread");
        ReleaseSRWLockExclusive(&g_upd.lock);
        return false;
    }
    CloseHandle(th);
    return true;
}

uint32_t vx_update_poll(char *ver_out, size_t ver_cap, char *err_out, size_t err_cap, uint32_t *progress_out) {
    AcquireSRWLockShared(&g_upd.lock);
    uint32_t st = g_upd.state;
    if (ver_out && ver_cap > 0) upd_set_str(ver_out, ver_cap, g_upd.latest_ver);
    if (err_out && err_cap > 0) upd_set_str(err_out, err_cap, g_upd.error_msg);
    if (progress_out) *progress_out = g_upd.progress_pct;
    ReleaseSRWLockShared(&g_upd.lock);
    return st;
}
