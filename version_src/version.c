#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "legacy_titles.h"

// -------------------------------------------------------------------------------------------------
// Константы и глобальные переменные
// -------------------------------------------------------------------------------------------------
#define TARGET_IAT_CREATEFONT_A    ((void*)0x005E506C)  // Ячейка в RealLive.exe для CreateFontA
#define TARGET_IAT_SETWINDOWTEXT_A ((void*)0x005E5474)  // Ячейка в RealLive.exe для SetWindowTextA
#define TARGET_IAT_MESSAGEBOX_A    ((void*)0x005E5328)  // Ячейка в RealLive.exe для MessageBoxA

static HMODULE g_hRealVersion = NULL;
static char g_FontName[128] = "YasuSakuutaModern";
static DWORD g_TargetCharSet = 204;   // RUSSIAN_CHARSET
static int g_NativeCyrillic = 0;
static int g_DebugGlyphs = 0;
static char g_NativeLogPath[MAX_PATH] = {0};
static LONG g_NativeTraceCount = 0;
static int g_EnableSubst = 0;         // Подмена символов выключена по умолчанию
static int g_HookCreateFontCount = 0;
static int g_HookGlyphCount = 0;

// Таблица подмены в UTF-16 (wchar_t):
static wchar_t g_SubstSrcW[128] = L"><+%#^@;/";
static wchar_t g_SubstDstW[128] = L"ÓÕ¹²É«»{}";

/* Original engine cache has ASCII slots only. Each glyph has two 32-byte
   style entries. CP1251 needs its own slots, without aliasing Japanese keys. */
__attribute__((used)) static BYTE g_CyrGlyphCache[96 * 64];

__attribute__((used)) static void* g_CyrLookupEntry;
__attribute__((used)) static void* g_CyrLookupAscii;
__attribute__((used)) static void* g_CyrLookupMiss;
__attribute__((used)) static void* g_CyrStoreEntry;
__attribute__((used)) static void* g_CyrStoreAscii;
__attribute__((used)) static void* g_CyrStoreMiss;
__attribute__((naked)) static void CyrCacheLookup(void) {
    __asm__ __volatile__(
        "cmp $0xA0,%eax\n jb 1f\n cmp $0xFF,%eax\n ja 1f\n"
        "sub $0xA0,%eax\n shl $6,%eax\n add $_g_CyrGlyphCache,%eax\n"
        "test %ecx,%ecx\n jg 2f\n xor %ecx,%ecx\n jmp *_g_CyrLookupEntry\n"
        "2: add $32,%eax\n jmp *_g_CyrLookupEntry\n"
        "1: cmp $0x80,%eax\n jae 3f\n jmp *_g_CyrLookupAscii\n"
        "3: jmp *_g_CyrLookupMiss\n");
}
__attribute__((naked)) static void CyrCacheStore(void) {
    __asm__ __volatile__(
        "cmp $0xA0,%esi\n jb 1f\n cmp $0xFF,%esi\n ja 1f\n"
        "sub $0xA0,%esi\n shl $6,%esi\n add $_g_CyrGlyphCache,%esi\n"
        "test %eax,%eax\n jg 2f\n xor %eax,%eax\n jmp *_g_CyrStoreEntry\n"
        "2: add $32,%esi\n jmp *_g_CyrStoreEntry\n"
        "1: cmp $0x80,%esi\n jae 3f\n jmp *_g_CyrStoreAscii\n"
        "3: jmp *_g_CyrStoreMiss\n");
}
static void __attribute__((cdecl,used,noinline)) TraceTextSource(const BYTE* source, UINT code, const DWORD* context);
__attribute__((used)) static void* g_CyrTextOriginal;
__attribute__((used)) static void* g_CyrTextResume;
__attribute__((naked)) static void CyrTraceText(void) {
 __asm__ __volatile__(
  "pushfl\n pushal\n push 100(%esp)\n push 20(%esp)\n push 12(%esp)\n call _TraceTextSource\n add $12,%esp\n popal\n popfl\n"
  "mov %ebx,%eax\n call *_g_CyrTextOriginal\n jmp *_g_CyrTextResume\n");
}
/* Font metrics replace the engine's fixed-width Latin/Cyrillic cells. */
static int g_FontMetrics = 0;
static BYTE* g_EngineBase;
__attribute__((used)) static int g_GlyphAdvance[256];
__attribute__((used)) static void* g_CyrAdvanceResume;
__attribute__((used)) static void* g_CyrWideAdvanceResume;
__attribute__((used)) static void* g_CyrFitResume;
__attribute__((used)) static void* g_CyrFitOriginal;
typedef struct {
    LOGFONTW font;
    int divisor, valid, advance[256];
} FONT_ADVANCES;
static FONT_ADVANCES g_FontAdvances[8];
static unsigned int g_FontAdvanceNext;
static int FontCharacterAdvance(UINT code,int size) {
    LOGFONTW lf;
    HFONT active;
    int logical, mode, divisor, i;
    unsigned int slot;
    if (!g_FontMetrics || !g_EngineBase || size<=0 || code>255 ||
        (code>=0x80 && code<0xA0)) return -1;
    active=*(HFONT*)(g_EngineBase+0x106165C);
    if (!active || !GetObjectW(active,sizeof(lf),&lf)) return -1;
    logical=*(int*)(g_EngineBase+0x19A3370);
    mode=*(int*)(g_EngineBase+0xD3D218);
    if (mode<0 || mode>2 || logical<=0) return -1;
    divisor=1<<mode;
    /* The renderer may have the previous character's font size selected. */
    if(size!=logical)lf.lfHeight=MulDiv(lf.lfHeight,size,logical);
    for(slot=0;slot<8;++slot) {
        FONT_ADVANCES* entry=&g_FontAdvances[slot];
        if(entry->valid && entry->divisor==divisor && !memcmp(&entry->font,&lf,sizeof lf))
            return entry->advance[code];
    }
    HFONT font=CreateFontIndirectW(&lf);
    if(!font)return -1;
    HDC dc=CreateCompatibleDC(NULL);
    if(!dc){DeleteObject(font);return -1;}
    HGDIOBJ old=SelectObject(dc,font);
    FONT_ADVANCES* entry=&g_FontAdvances[g_FontAdvanceNext++%8];
    entry->valid=0;entry->font=lf;entry->divisor=divisor;
    for(i=0;i<256;++i) {
        char raw=(char)i;WCHAR unicode=0;SIZE extent={0};
        entry->advance[i]=-1;
        if(MultiByteToWideChar(1251,0,&raw,1,&unicode,1) &&
           GetTextExtentPoint32W(dc,&unicode,1,&extent)) {
            int width=(extent.cx+divisor/2)/divisor;
            entry->advance[i]=width>0?width:1;
        }
    }
    SelectObject(dc,old);DeleteDC(dc);DeleteObject(font);
    entry->valid=1;
    return entry->advance[code];
}
static int __attribute__((cdecl,used,noinline)) CharacterAdvanceDelta(UINT code,BYTE* position,BYTE* window,int half) {
    int fixed=*(int*)(window+0x3430);
    if(half)fixed>>=1;
    int width=FontCharacterAdvance(code,*(int*)position);
    if(width>=0)return width-fixed;
    return !g_FontMetrics && half && code<256 ? g_GlyphAdvance[code] : 0;
}
static int __attribute__((cdecl,used,noinline)) FontCharacterFits(BYTE* window,BYTE* position,UINT code) {
    int width=FontCharacterAdvance(code,*(int*)position);
    if(width<0)return -1;
    return *(int*)(position+0x30)+width<=*(int*)(window+0x10);
}
__attribute__((naked)) static void CyrCharacterAdvance(void) {
    __asm__ __volatile__(
        "pushfl\n pushal\n lea 36(%esp),%eax\n"
        "push 40(%eax)\n push %edi\n push %esi\n push 36(%eax)\n"
        "call _CharacterAdvanceDelta\n add $16,%esp\n add %eax,0x30(%esi)\n"
        "popal\n popfl\n"
        "cmpl $0,40(%esp)\n jmp *_g_CyrAdvanceResume\n");
}
__attribute__((naked)) static void CyrWideCharacterAdvance(void) {
    __asm__ __volatile__(
        "pushfl\n pushal\n lea 36(%esp),%eax\n"
        "push $0\n push %edi\n push %esi\n push 32(%eax)\n"
        "call _CharacterAdvanceDelta\n add $16,%esp\n add %eax,0x30(%esi)\n"
        "popal\n popfl\n"
        "mov 0x3430(%edi),%edx\n jmp *_g_CyrWideAdvanceResume\n");
}
__attribute__((naked)) static void CyrCharacterFits(void) {
    __asm__ __volatile__(
        "pushfl\n pushal\n push 56(%esp)\n push %edi\n push %esi\n"
        "call _FontCharacterFits\n add $12,%esp\n test %eax,%eax\n js 1f\n"
        "mov %eax,28(%esp)\n popal\n popfl\n jmp *_g_CyrFitResume\n"
        "1: popal\n popfl\n call *_g_CyrFitOriginal\n jmp *_g_CyrFitResume\n");
}
static void LoadGlyphAdvance(const char* iniPath) {
    unsigned int code;
    for (code=0;code<256;++code) {
        char raw=(char)code, key[16]; WCHAR unicode=0;
        if (!MultiByteToWideChar(1251,0,&raw,1,&unicode,1)) continue;
        wsprintfA(key,"U%04X",(unsigned int)unicode);
        int delta=(int)GetPrivateProfileIntA("GlyphAdvance",key,0,iniPath);
        if(delta < -16)delta=-16;if(delta > 16)delta=16;
        g_GlyphAdvance[code]=delta;
    }
}
static void ClearCyrGlyphCache(void) {
    size_t i;
    for (i=0; i<sizeof(g_CyrGlyphCache); i+=32) {
        HGLOBAL h=*(HGLOBAL*)(g_CyrGlyphCache+i);
        if (h) { GlobalUnlock(h); GlobalFree(h); }
    }
    ZeroMemory(g_CyrGlyphCache,sizeof(g_CyrGlyphCache));
}

// Оригинальные функции CreateFontA
typedef HFONT (WINAPI *pfnCreateFontA)(
    int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight,
    DWORD bItalic, DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet,
    DWORD iOutPrecision, DWORD iClipPrecision, DWORD iQuality,
    DWORD iPitchAndFamily, LPCSTR pszFaceName
);
static pfnCreateFontA g_pfnOrigCreateFontA = NULL;

// Оригинальная GetGlyphOutlineA / W
typedef DWORD (WINAPI *pfnGetGlyphOutlineA)(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm,
    DWORD cjBuffer, LPVOID pvBuffer, const MAT2 *lpmat2
);
typedef DWORD (WINAPI *pfnGetGlyphOutlineW)(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm,
    DWORD cjBuffer, LPVOID pvBuffer, const MAT2 *lpmat2
);
static pfnGetGlyphOutlineA g_pfnOrigGetGlyphOutlineA = NULL;
static pfnGetGlyphOutlineW g_pfnOrigGetGlyphOutlineW = NULL;

// Оригинальные SetWindowTextA и MessageBoxA
typedef BOOL (WINAPI *pfnSetWindowTextA)(HWND hWnd, LPCSTR lpString);
typedef int  (WINAPI *pfnMessageBoxA)(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType);
static pfnSetWindowTextA g_pfnOrigSetWindowTextA = NULL;
static pfnMessageBoxA   g_pfnOrigMessageBoxA   = NULL;

// -------------------------------------------------------------------------------------------------
// Экспорты системной version.dll (все 17 функций)
// -------------------------------------------------------------------------------------------------
typedef BOOL  (WINAPI *pfnGetFileVersionInfoA)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL  (WINAPI *pfnGetFileVersionInfoW)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *pfnGetFileVersionInfoByHandle)(DWORD, HANDLE, LPVOID*, PDWORD);
typedef BOOL  (WINAPI *pfnGetFileVersionInfoExA)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL  (WINAPI *pfnGetFileVersionInfoExW)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *pfnGetFileVersionInfoSizeA)(LPCSTR, LPDWORD);
typedef DWORD (WINAPI *pfnGetFileVersionInfoSizeW)(LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *pfnGetFileVersionInfoSizeExA)(DWORD, LPCSTR, LPDWORD);
typedef DWORD (WINAPI *pfnGetFileVersionInfoSizeExW)(DWORD, LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *pfnVerFindFileA)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
typedef DWORD (WINAPI *pfnVerFindFileW)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
typedef DWORD (WINAPI *pfnVerInstallFileA)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT);
typedef DWORD (WINAPI *pfnVerInstallFileW)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);
typedef DWORD (WINAPI *pfnVerLanguageNameA)(DWORD, LPSTR, DWORD);
typedef DWORD (WINAPI *pfnVerLanguageNameW)(DWORD, LPWSTR, DWORD);
typedef BOOL  (WINAPI *pfnVerQueryValueA)(LPCVOID, LPCSTR, LPVOID*, PUINT);
typedef BOOL  (WINAPI *pfnVerQueryValueW)(LPCVOID, LPCWSTR, LPVOID*, PUINT);

static pfnGetFileVersionInfoA        g_pfnRealGetFileVersionInfoA = NULL;
static pfnGetFileVersionInfoW        g_pfnRealGetFileVersionInfoW = NULL;
static pfnGetFileVersionInfoByHandle g_pfnRealGetFileVersionInfoByHandle = NULL;
static pfnGetFileVersionInfoExA      g_pfnRealGetFileVersionInfoExA = NULL;
static pfnGetFileVersionInfoExW      g_pfnRealGetFileVersionInfoExW = NULL;
static pfnGetFileVersionInfoSizeA    g_pfnRealGetFileVersionInfoSizeA = NULL;
static pfnGetFileVersionInfoSizeW    g_pfnRealGetFileVersionInfoSizeW = NULL;
static pfnGetFileVersionInfoSizeExA  g_pfnRealGetFileVersionInfoSizeExA = NULL;
static pfnGetFileVersionInfoSizeExW  g_pfnRealGetFileVersionInfoSizeExW = NULL;
static pfnVerFindFileA               g_pfnRealVerFindFileA = NULL;
static pfnVerFindFileW               g_pfnRealVerFindFileW = NULL;
static pfnVerInstallFileA            g_pfnRealVerInstallFileA = NULL;
static pfnVerInstallFileW            g_pfnRealVerInstallFileW = NULL;
static pfnVerLanguageNameA           g_pfnRealVerLanguageNameA = NULL;
static pfnVerLanguageNameW           g_pfnRealVerLanguageNameW = NULL;
static pfnVerQueryValueA             g_pfnRealVerQueryValueA = NULL;
static pfnVerQueryValueW             g_pfnRealVerQueryValueW = NULL;

// -------------------------------------------------------------------------------------------------
// Логирование в OutputDebugString
// -------------------------------------------------------------------------------------------------
static void LogDebug(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    wvsprintfA(buffer, format, args);
    va_end(args);

    OutputDebugStringA("[FontFix] ");
    OutputDebugStringA(buffer);
    OutputDebugStringA("\n");
    if (g_DebugGlyphs && g_NativeLogPath[0]) {
        FILE* fp = fopen(g_NativeLogPath, "a");
        if (fp) { fprintf(fp, "%s\n", buffer); fclose(fp); }
    }
}

static LONG g_TextTraceCount=0;
static void __attribute__((cdecl,used,noinline)) TraceTextSource(const BYTE* source, UINT code, const DWORD* context) {
 if (!g_DebugGlyphs || InterlockedIncrement(&g_TextTraceCount)>512) return;
 BYTE data[20]={0};SIZE_T got=0;
 ReadProcessMemory(GetCurrentProcess(),source,data,sizeof data,&got);
 char hex[61]={0};size_t i;
 for(i=0;i<got;++i)sprintf(hex+i*3,"%02X ",data[i]);
 DWORD fields[13]={0};SIZE_T count=0;
 ReadProcessMemory(GetCurrentProcess(),context,fields,sizeof fields,&count);
 LogDebug("TextSource code=%08X src=%p ctx=%p flags=%08lX raw=%08lX cursor=%08lX temp=%08lX tempCursor=%08lX bytes=%s",code,source,context,fields[4],fields[6],fields[8],fields[10],fields[12],hex);
}

// -------------------------------------------------------------------------------------------------
// Вспомогательная функция: подмена одного символа wchar_t
// -------------------------------------------------------------------------------------------------
static wchar_t SubstituteWideChar(wchar_t wChar) {
    if (!g_EnableSubst) return wChar;

    size_t mapLen = wcslen(g_SubstSrcW);
    for (size_t i = 0; i < mapLen; i++) {
        if (g_SubstSrcW[i] == wChar) {
            return g_SubstDstW[i];
        }
    }
    return wChar;
}

// -------------------------------------------------------------------------------------------------
// Декодер RU_F обратно в русский Unicode (wchar_t)
// -------------------------------------------------------------------------------------------------
static wchar_t DecodeRU_F_Char(char c) {
    switch (c) {
        // Заглавные
        case 'A': return L'А'; case 'B': return L'Б'; case 'C': return L'В';
        case 'D': return L'Г'; case 'E': return L'Д'; case 'F': return L'Е';
        case 'G': return L'Ж'; case 'H': return L'З'; case 'I': return L'И';
        case 'J': return L'Й'; case 'K': return L'К'; case 'L': return L'Л';
        case 'M': return L'М'; case 'N': return L'Н'; case 'O': return L'О';
        case 'P': return L'П'; case 'Q': return L'Р'; case 'R': return L'С';
        case 'S': return L'Т'; case 'T': return L'У'; case 'U': return L'Ф';
        case 'V': return L'Х'; case 'W': return L'Ц'; case 'X': return L'Ч';
        case 'Y': return L'Ш'; case 'Z': return L'Щ';
        // Строчные
        case 'a': return L'а'; case 'b': return L'б'; case 'c': return L'в';
        case 'd': return L'г'; case 'e': return L'д'; case 'f': return L'е';
        case 'g': return L'ж'; case 'h': return L'з'; case 'i': return L'и';
        case 'j': return L'й'; case 'k': return L'к'; case 'l': return L'л';
        case 'm': return L'м'; case 'n': return L'н'; case 'o': return L'о';
        case 'p': return L'п'; case 'q': return L'р'; case 'r': return L'с';
        case 's': return L'т'; case 't': return L'у'; case 'u': return L'ф';
        case 'v': return L'х'; case 'w': return L'ц'; case 'x': return L'ч';
        case 'y': return L'ш'; case 'z': return L'щ';
        // Спецсимволы RU_F
        case '[': return L'Ъ'; case ']': return L'Ь'; case '`': return L'ё';
        case '#': return L'э'; case '|': return L'ы'; case '%': return L'я';
        case (char)0xa1: return L'Ы'; case '&': return L'ь'; case '+': return L'ъ';
        case '-': return L'Ю'; case '$': return L'ю'; case '^': return L'Я';
        case '*': return L'Ё'; case '@': return L'Э'; case '=': return L'—';
        default: return (wchar_t)(unsigned char)c;
    }
}

static void DecodeRU_F_String(const char* src, wchar_t* dst, int maxLen) {
    if (!src || !dst || maxLen <= 0) return;
    if (g_NativeCyrillic) {
        if (!MultiByteToWideChar(1251, 0, src, -1, dst, maxLen)) dst[0] = 0;
        return;
    }
    int outIdx = 0;
    while (*src && outIdx < maxLen - 1) {
        dst[outIdx++] = DecodeRU_F_Char(*src++);
    }
    dst[outIdx] = L'\0';
}

// -------------------------------------------------------------------------------------------------
// Хуки GetGlyphOutlineW и GetGlyphOutlineA
// -------------------------------------------------------------------------------------------------
DWORD WINAPI HookedGetGlyphOutlineW(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm,
    DWORD cjBuffer, LPVOID pvBuffer, const MAT2 *lpmat2
) {
    g_HookGlyphCount++;
    if (g_DebugGlyphs && InterlockedIncrement(&g_NativeTraceCount) <= 512)
        LogDebug("GlyphW raw=%08X native=%d", uChar, g_NativeCyrillic);
    wchar_t originalW = (wchar_t)uChar;
    wchar_t targetW = SubstituteWideChar(originalW);

    if (targetW != originalW) {
        LogDebug("GetGlyphOutlineW: substituted 0x%04X ('%c') -> 0x%04X ('%c')",
            (unsigned)originalW, (char)originalW, (unsigned)targetW, (char)targetW);
    }

    if (!g_pfnOrigGetGlyphOutlineW) {
        HMODULE hGdi = GetModuleHandleA("GDI32.dll");
        g_pfnOrigGetGlyphOutlineW = (pfnGetGlyphOutlineW)GetProcAddress(hGdi, "GetGlyphOutlineW");
    }

    return g_pfnOrigGetGlyphOutlineW(hdc, (UINT)targetW, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

DWORD WINAPI HookedGetGlyphOutlineA(
    HDC hdc, UINT uChar, UINT fuFormat, LPGLYPHMETRICS lpgm,
    DWORD cjBuffer, LPVOID pvBuffer, const MAT2 *lpmat2
) {
    g_HookGlyphCount++;

    UINT rawChar = uChar;
    if (g_NativeCyrillic && ((uChar >= 0xFFA0 && uChar <= 0xFFFF) || uChar >= 0xFFFFFFA0))
        uChar &= 0xFF;
    char a[3] = { 0 };
    if (uChar < 0x100) {
        a[0] = (char)uChar;
    } else {
        a[0] = (char)(uChar >> 8);
        a[1] = (char)uChar;
    }

    wchar_t wBuf[2] = { 0 };
    UINT codePage = (g_NativeCyrillic && uChar >= 0xA0 && uChar <= 0xFF) ? 1251 : 932;
    MultiByteToWideChar(codePage, 0, a, -1, wBuf, 2);
    if (!wBuf[0]) {
        wBuf[0] = (wchar_t)uChar;
    }

    if (g_DebugGlyphs && InterlockedIncrement(&g_NativeTraceCount) <= 512)
        LogDebug("GlyphA raw=%08X normalized=%08X cp=%u unicode=%04X native=%d", rawChar, uChar, codePage, (UINT)wBuf[0], g_NativeCyrillic);
    wchar_t originalW = wBuf[0];
    wchar_t targetW = SubstituteWideChar(originalW);

    if (targetW != originalW) {
        LogDebug("GetGlyphOutlineA: substituted 0x%02X ('%c') -> 0x%04X",
            uChar, (char)uChar, (unsigned)targetW);
    }

    return HookedGetGlyphOutlineW(hdc, (UINT)targetW, fuFormat, lpgm, cjBuffer, pvBuffer, lpmat2);
}

// -------------------------------------------------------------------------------------------------
// Хук CreateFontA
// -------------------------------------------------------------------------------------------------
HFONT WINAPI HookedCreateFontA(
    int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight,
    DWORD bItalic, DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet,
    DWORD iOutPrecision, DWORD iClipPrecision, DWORD iQuality,
    DWORD iPitchAndFamily, LPCSTR pszFaceName
) {
    g_HookCreateFontCount++;
    if (g_NativeCyrillic) ClearCyrGlyphCache();

    DWORD newCharSet = g_TargetCharSet;
    LPCSTR newFontName = g_FontName[0] ? g_FontName : pszFaceName;

    HFONT hFont = g_pfnOrigCreateFontA(
        cHeight, cWidth, cEscapement, cOrientation, cWeight,
        bItalic, bUnderline, bStrikeOut, newCharSet,
        iOutPrecision, iClipPrecision, iQuality,
        iPitchAndFamily, newFontName
    );

    HDC hdc = CreateCompatibleDC(NULL);
    if (hdc) {
        HGDIOBJ hOld = SelectObject(hdc, hFont);
        char faceName[64] = {0};
        GetTextFaceA(hdc, sizeof(faceName), faceName);
        SelectObject(hdc, hOld);
        DeleteDC(hdc);

        LogDebug("CreateFontA #%d: requested '%s' -> applied '%s' (CharSet=%u) hFont=%p",
            g_HookCreateFontCount, pszFaceName ? pszFaceName : "NULL", faceName, (unsigned)newCharSet, hFont);
    }

    return hFont;
}

// -------------------------------------------------------------------------------------------------
// Хук SetWindowTextA (преобразует заголовок в красивый русский Unicode)
// -------------------------------------------------------------------------------------------------
#include "system_dialogs.h"

BOOL WINAPI HookedSetWindowTextA(HWND hWnd, LPCSTR lpString) {
    BOOL translated;
    if(TranslateSystemWindowText(hWnd,lpString,&translated))return translated;
    if(GetParent(hWnd)) {
        WCHAR text[1024]={0};DecodeRU_F_String(lpString?lpString:"",text,1024);
        return SetWindowTextW(hWnd,text);
    }
    if (!lpString) {
        return SetWindowTextW(hWnd, L"");
    }

    LogDebug("SetWindowTextA: '%s'", lpString);

    const char* p = lpString;
    // Удаляем японский или латинский префикс названия игры
    if (strncmp(p, "Oni Uta", 7) == 0) {
        p += 7;
    } else if (strncmp(p, "\x8b\x53\x82\xa4\x82\xbd\x81\x42", 8) == 0) { // "鬼うた。" (Shift-JIS)
        p += 8;
    } else if (strncmp(p, "\x8b\x53", 2) == 0) { // "鬼" (Shift-JIS)
        p += 2;
    }

    // Пропускаем разделители, пробелы, слэши и полноширинные пробелы в начале
    while (*p) {
        if (*p == ' ' || *p == '\t' || *p == '-' || *p == '=' || *p == '\\') {
            p++;
        } else if ((unsigned char)p[0] == 0x81 && (unsigned char)p[1] == 0x40) { // Shift-JIS fullwidth space
            p += 2;
        } else if ((unsigned char)p[0] == 0xa1 && (unsigned char)p[1] == 0xa1) { // EUC-JP fullwidth space
            p += 2;
        } else {
            break;
        }
    }

    if (g_NativeCyrillic) {
        size_t i;
        for (i=0;i<sizeof(g_LegacyTitles)/sizeof(g_LegacyTitles[0]);++i) {
            if (!strcmp(p,g_LegacyTitles[i].oldTitle)) { p=g_LegacyTitles[i].nativeTitle; break; }
        }
    }
    wchar_t wSub[512] = {0};
    DecodeRU_F_String(p, wSub, 512);

    // Удаляем ведущие пробелы в декодированной подстроке
    wchar_t* pSub = wSub;
    while (*pSub == L' ' || *pSub == L'\t' || *pSub == L'\\' || *pSub == 0x3000) {
        pSub++;
    }

    wchar_t wFinal[1024] = {0};
    if (pSub[0]) {
        wsprintfW(wFinal, L"Песнь Они — %s", pSub);
    } else {
        lstrcpyW(wFinal, L"Песнь Они");
    }

    LogDebug("SetWindowTextA applied: '%S'", wFinal);
    return SetWindowTextW(hWnd, wFinal);
}

// -------------------------------------------------------------------------------------------------
// Хук MessageBoxA (переводит диалог выхода и системные сообщения в русский Unicode)
// -------------------------------------------------------------------------------------------------
int WINAPI HookedMessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    LogDebug("MessageBoxA: text='%s', caption='%s'", lpText ? lpText : "NULL", lpCaption ? lpCaption : "NULL");

    wchar_t wText[1024] = {0};
    wchar_t wCaption[256] = L"Песнь Они";

    if (lpText) {
        if (strstr(lpText, "Vyyti") || strstr(lpText, "\x8f\x49\x97\xb9") || strstr(lpText, "\x83\x51\x81\x5b\x83\x80")) {
            lstrcpyW(wText, L"Вы действительно хотите выйти?");
        } else if (strstr(lpText, "\x83\x5e\x83\x43\x83\x67\x83\x8b") || strstr(lpText, "Title") || strstr(lpText, "title")) {
            lstrcpyW(wText, L"Вернуться в главное меню?");
        } else {
            DecodeRU_F_String(lpText, wText, 1024);
        }
    }

    return MessageBoxW(hWnd, wText, wCaption, uType);
}

// -------------------------------------------------------------------------------------------------
// Поиск и хук функции в IAT модуля
// -------------------------------------------------------------------------------------------------
static int HookIAT(HMODULE hModule, const char* targetDll, const char* funcName, void* newFunc, void** origFunc) {
    if (!hModule) return 0;

    PIMAGE_DOS_HEADER dosHeader = (PIMAGE_DOS_HEADER)hModule;
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) return 0;

    PIMAGE_NT_HEADERS ntHeaders = (PIMAGE_NT_HEADERS)((BYTE*)hModule + dosHeader->e_lfanew);
    if (ntHeaders->Signature != IMAGE_NT_SIGNATURE) return 0;

    IMAGE_DATA_DIRECTORY importDir = ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (importDir.Size == 0) return 0;

    PIMAGE_IMPORT_DESCRIPTOR importDesc = (PIMAGE_IMPORT_DESCRIPTOR)((BYTE*)hModule + importDir.VirtualAddress);

    for (; importDesc->Name != 0; importDesc++) {
        const char* modName = (const char*)((BYTE*)hModule + importDesc->Name);
        if (_stricmp(modName, targetDll) == 0) {
            PIMAGE_THUNK_DATA thunkOriginal = (PIMAGE_THUNK_DATA)((BYTE*)hModule + importDesc->OriginalFirstThunk);
            PIMAGE_THUNK_DATA thunkIAT = (PIMAGE_THUNK_DATA)((BYTE*)hModule + importDesc->FirstThunk);

            if (!importDesc->OriginalFirstThunk) {
                thunkOriginal = thunkIAT;
            }

            for (; thunkIAT->u1.Function != 0; thunkIAT++, thunkOriginal++) {
                if (IMAGE_SNAP_BY_ORDINAL(thunkOriginal->u1.Ordinal)) continue;

                PIMAGE_IMPORT_BY_NAME importByName = (PIMAGE_IMPORT_BY_NAME)((BYTE*)hModule + thunkOriginal->u1.AddressOfData);
                if (strcmp((const char*)importByName->Name, funcName) == 0) {
                    DWORD oldProtect;
                    if (VirtualProtect(&thunkIAT->u1.Function, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                        if (origFunc && !*origFunc) {
                            *origFunc = (void*)thunkIAT->u1.Function;
                        }
                        thunkIAT->u1.Function = (DWORD)newFunc;
                        VirtualProtect(&thunkIAT->u1.Function, sizeof(void*), oldProtect, &oldProtect);
                        LogDebug("HookIAT: HOOKED %s!%s in %p (IAT slot: %p)", targetDll, funcName, hModule, &thunkIAT->u1.Function);
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

#include "cyrillic_patches.h"

static BOOL InstallNativeCyrillic(HMODULE image) {
    BYTE* base = (BYTE*)image;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    size_t i;
    if (nt->OptionalHeader.SizeOfImage != CYR_IMAGE_SIZE ||
        nt->FileHeader.TimeDateStamp != CYR_IMAGE_TIMESTAMP) {
        LogDebug("NativeCyrillic: executable version mismatch; no patches applied");
        return FALSE;
    }
    static const BYTE wideAdvanceExpected[]={0x8B,0x97,0x30,0x34,0,0};
    if(memcmp(base+0x14EDDB,wideAdvanceExpected,sizeof wideAdvanceExpected))return FALSE;
    static const BYTE fitExpected[]={0xE8,0x3A,0,0,0};
    if(memcmp(base+0x14F001,fitExpected,sizeof fitExpected))return FALSE;
    static const BYTE advanceExpected[]={0x83,0x7C,0x24,0x28,0x00};
    if(memcmp(base+0x14EC10,advanceExpected,sizeof advanceExpected))return FALSE;
    static const BYTE textExpected[]={0x8B,0xC3,0xE8,0xC8,0xF9,0xFF,0xFF};
    if(memcmp(base+0xC7F91,textExpected,sizeof textExpected))return FALSE;
    static const BYTE lookupExpected[]={0x3D,0x80,0,0,0};
    static const BYTE storeExpected[]={0x81,0xFE,0x80,0,0,0};
    if (memcmp(base+0xA2A6B,lookupExpected,sizeof lookupExpected) ||
        memcmp(base+0xA2985,storeExpected,sizeof storeExpected)) {
        LogDebug("NativeCyrillic: glyph cache code mismatch");return FALSE;
    }
    for (i = 0; i < sizeof(g_CyrPatches)/sizeof(g_CyrPatches[0]); ++i) {
        if (memcmp(base + g_CyrPatches[i].rva, g_CyrPatches[i].expected, g_CyrPatches[i].size)) {
            LogDebug("NativeCyrillic: code mismatch at RVA %08lX; no patches applied", g_CyrPatches[i].rva);
            return FALSE;
        }
    }
    DWORD oldProtect;
    /* One section protection change avoids a partially installed classifier. */
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    WORD n;
    for (n = 0; n < nt->FileHeader.NumberOfSections; ++n, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        BYTE* start = base + sec->VirtualAddress;
        SIZE_T size = sec->Misc.VirtualSize;
        if (!VirtualProtect(start, size, PAGE_EXECUTE_READWRITE, &oldProtect)) return FALSE;
        for (i = 0; i < sizeof(g_CyrPatches)/sizeof(g_CyrPatches[0]); ++i) {
            DWORD rva = g_CyrPatches[i].rva;
            if (rva >= sec->VirtualAddress && rva < sec->VirtualAddress + size)
                base[rva + g_CyrPatches[i].size - 1] = 0xA0;
        }
        FlushInstructionCache(GetCurrentProcess(), start, size);
        DWORD ignored;
        VirtualProtect(start, size, oldProtect, &ignored);
    }
    g_CyrLookupEntry = base + 0xA2A87;
    g_CyrLookupAscii = base + 0xA2A72;
    g_CyrLookupMiss = base + 0xA2A66;
    g_CyrStoreEntry = base + 0xA29A8;
    g_CyrStoreAscii = base + 0xA2991;
    g_CyrStoreMiss = base + 0xA2A21;
    g_CyrTextOriginal = base + 0xC7960;
    g_CyrTextResume = base + 0xC7F98;
    g_CyrAdvanceResume = base + 0x14EC15;
    g_CyrWideAdvanceResume=base+0x14EDE1;
    g_EngineBase=base;
    g_CyrFitResume=base+0x14F006;
    g_CyrFitOriginal=base+0x14F040;
    /* These sites were validated along with the character classifiers. */
    const struct { DWORD rva; void* hook; SIZE_T size; } cacheHooks[] = {
        {0xA2A6B, (void*)CyrCacheLookup, 5}, {0xA2985, (void*)CyrCacheStore, 6},
        {0xC7F91, (void*)CyrTraceText, 7},
        {0x14EC10, (void*)CyrCharacterAdvance, 5},
        {0x14F001, (void*)CyrCharacterFits, 5},
        {0x14EDDB, (void*)CyrWideCharacterAdvance, 6}
    };
    for (i=0; i<sizeof(cacheHooks)/sizeof(cacheHooks[0]); ++i) {
        BYTE* dst=base+cacheHooks[i].rva;
        DWORD previous;
        if (!VirtualProtect(dst,cacheHooks[i].size,PAGE_EXECUTE_READWRITE,&previous)) return FALSE;
        dst[0]=0xE9;
        *(LONG*)(dst+1)=(LONG)((BYTE*)cacheHooks[i].hook-(dst+5));
        size_t j;for(j=5;j<cacheHooks[i].size;++j)dst[j]=0x90;
        FlushInstructionCache(GetCurrentProcess(),dst,cacheHooks[i].size);
        DWORD ignored; VirtualProtect(dst,cacheHooks[i].size,previous,&ignored);
    }
    LogDebug("NativeCyrillic: installed CP1251 single-byte character classifiers");
    return TRUE;
}

/* oni_sc.dll rewrites the active bytecode in-place as Chinese text.
   Its scanner disagrees with CP1251 and changes future Cyrillic bytes. */
static BOOL RestoreChineseTextRewrite(BYTE* engine, BYTE* chinese, SIZE_T chineseSize) {
    BYTE* site=engine+0xC4FA7;
    static const BYTE original[]={0x8B,0x0B,0x83,0xF9,0xFF};
    if (!memcmp(site,original,sizeof original)) return TRUE;
    if (site[0]!=0xE8) return FALSE;
    BYTE* target=site+5+*(LONG*)(site+1);
    if (target<chinese || target+13>chinese+chineseSize) return FALSE;
    if (target[0]!=0x60 || target[1]!=0xE8 || target[6]!=0x61 ||
        memcmp(target+7,original,sizeof original) || target[12]!=0xC3) return FALSE;
    DWORD previous;
    if (!VirtualProtect(site,sizeof original,PAGE_EXECUTE_READWRITE,&previous)) return FALSE;
    memcpy(site,original,sizeof original);
    FlushInstructionCache(GetCurrentProcess(),site,sizeof original);
    DWORD ignored;VirtualProtect(site,sizeof original,previous,&ignored);
    LogDebug("CP1251: disabled oni_sc.dll in-place Chinese bytecode rewrite");
    return TRUE;
}
static void DisableChineseTextRewrite(void) {
    if (!g_NativeCyrillic) return;
    HMODULE chinese=GetModuleHandleA("oni_sc.dll");
    if (!chinese) return;
    BYTE* module=(BYTE*)chinese;
    IMAGE_DOS_HEADER* dos=(IMAGE_DOS_HEADER*)module;
    IMAGE_NT_HEADERS* nt=(IMAGE_NT_HEADERS*)(module+dos->e_lfanew);
    BYTE* engine=(BYTE*)GetModuleHandleW(NULL);
    if (!RestoreChineseTextRewrite(engine,module,nt->OptionalHeader.SizeOfImage)) return;
    /* The Chinese shim also transcodes string arguments before title(),
       save captions and other commands receive them. Restore the stock parser. */
    const DWORD stringCalls[]={0xFFE73,0xFFF23,0xCA215};
    const DWORD originalFunctions[]={0xFF9A0,0xFF9A0,0xC9F30};
    size_t callIndex;
    for(callIndex=0;callIndex<3;++callIndex) {
        BYTE* at=engine+stringCalls[callIndex];
        if(at[0]!=0xE8)continue;
        BYTE* target=at+5+*(LONG*)(at+1);
        if(target<module||target>=module+nt->OptionalHeader.SizeOfImage)continue;
        DWORD old;
        if(VirtualProtect(at,5,PAGE_EXECUTE_READWRITE,&old)) {
            *(LONG*)(at+1)=(LONG)((engine+originalFunctions[callIndex])-(at+5));
            FlushInstructionCache(GetCurrentProcess(),at,5);
            DWORD ignored;VirtualProtect(at,5,old,&ignored);
            LogDebug("CP1251: restored native string argument parser at RVA %08lX",stringCalls[callIndex]);
        }
    }
    /* The compiler emits the stock engine's name/punctuation markers. */
    const struct { DWORD rva; WORD chinese; WORD original; } markers[]={
        {0xC8AAE,0xA1BE,0x8179},{0xC8B1E,0xA1BF,0x817A},{0xC8E14,0xA1BE,0x8179},
        {0xC7CAE,0xA1B8,0x8175},{0xC7CB6,0xA1BA,0x8177},{0xC7CBE,0xA3A8,0x8169}
    };
    size_t i;
    for(i=0;i<sizeof(markers)/sizeof(markers[0]);++i) {
        WORD* at=(WORD*)(engine+markers[i].rva);
        if(*at!=markers[i].chinese) continue;
        DWORD old;
        if(VirtualProtect(at,2,PAGE_EXECUTE_READWRITE,&old)) {
            *at=markers[i].original;
            FlushInstructionCache(GetCurrentProcess(),at,2);
            DWORD ignored;VirtualProtect(at,2,old,&ignored);
        }
    }
}

// -------------------------------------------------------------------------------------------------
// Поток-наблюдатель (WatchThread)
// -------------------------------------------------------------------------------------------------
static DWORD WINAPI WatchThread(LPVOID lpParam) {
    DWORD oldProtect;
    for (int i = 0; i < 200; i++) {
        Sleep(50); // 10 секунд
        DisableChineseTextRewrite();
        InstallSystemDialogHooks();

        if (*(void**)TARGET_IAT_CREATEFONT_A != (void*)HookedCreateFontA) {
            LogDebug("WatchThread[%d]: restoring CreateFontA hook", i);

            if (VirtualProtect(TARGET_IAT_CREATEFONT_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *(void**)TARGET_IAT_CREATEFONT_A = (void*)HookedCreateFontA;
                VirtualProtect(TARGET_IAT_CREATEFONT_A, sizeof(void*), oldProtect, &oldProtect);
            }
        }

        /* The loader or a later game module may restore this IAT slot. */
        if (*(void**)0x005E5070 != (void*)HookedGetGlyphOutlineA) {
            if (VirtualProtect((void*)0x005E5070, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *(void**)0x005E5070 = (void*)HookedGetGlyphOutlineA;
                VirtualProtect((void*)0x005E5070, sizeof(void*), oldProtect, &oldProtect);
                LogDebug("WatchThread: restored GetGlyphOutlineA hook");
            }
        }
        if (*(void**)TARGET_IAT_SETWINDOWTEXT_A != (void*)HookedSetWindowTextA) {
            if (VirtualProtect(TARGET_IAT_SETWINDOWTEXT_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *(void**)TARGET_IAT_SETWINDOWTEXT_A = (void*)HookedSetWindowTextA;
                VirtualProtect(TARGET_IAT_SETWINDOWTEXT_A, sizeof(void*), oldProtect, &oldProtect);
            }
        }

        if (*(void**)TARGET_IAT_MESSAGEBOX_A != (void*)HookedMessageBoxA) {
            if (VirtualProtect(TARGET_IAT_MESSAGEBOX_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                *(void**)TARGET_IAT_MESSAGEBOX_A = (void*)HookedMessageBoxA;
                VirtualProtect(TARGET_IAT_MESSAGEBOX_A, sizeof(void*), oldProtect, &oldProtect);
            }
        }
    }

    LogDebug("WatchThread: done, CreateFont=%d, Glyphs=%d", g_HookCreateFontCount, g_HookGlyphCount);
    return 0;
}

// -------------------------------------------------------------------------------------------------
// Реализация прокси-функций системной version.dll
// -------------------------------------------------------------------------------------------------
BOOL WINAPI Proxy_GetFileVersionInfoA(LPCSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    if (!g_pfnRealGetFileVersionInfoA) return FALSE;
    return g_pfnRealGetFileVersionInfoA(lptstrFilename, dwHandle, dwLen, lpData);
}

BOOL WINAPI Proxy_GetFileVersionInfoW(LPCWSTR lptstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    if (!g_pfnRealGetFileVersionInfoW) return FALSE;
    return g_pfnRealGetFileVersionInfoW(lptstrFilename, dwHandle, dwLen, lpData);
}

DWORD WINAPI Proxy_GetFileVersionInfoByHandle(DWORD dwFlags, HANDLE hFile, LPVOID *lplpData, PDWORD pdwLen) {
    if (!g_pfnRealGetFileVersionInfoByHandle) return 0;
    return g_pfnRealGetFileVersionInfoByHandle(dwFlags, hFile, lplpData, pdwLen);
}

BOOL WINAPI Proxy_GetFileVersionInfoExA(DWORD dwFlags, LPCSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    if (!g_pfnRealGetFileVersionInfoExA) return FALSE;
    return g_pfnRealGetFileVersionInfoExA(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData);
}

BOOL WINAPI Proxy_GetFileVersionInfoExW(DWORD dwFlags, LPCWSTR lpwstrFilename, DWORD dwHandle, DWORD dwLen, LPVOID lpData) {
    if (!g_pfnRealGetFileVersionInfoExW) return FALSE;
    return g_pfnRealGetFileVersionInfoExW(dwFlags, lpwstrFilename, dwHandle, dwLen, lpData);
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeA(LPCSTR lptstrFilename, LPDWORD lpdwHandle) {
    if (!g_pfnRealGetFileVersionInfoSizeA) return 0;
    return g_pfnRealGetFileVersionInfoSizeA(lptstrFilename, lpdwHandle);
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeW(LPCWSTR lptstrFilename, LPDWORD lpdwHandle) {
    if (!g_pfnRealGetFileVersionInfoSizeW) return 0;
    return g_pfnRealGetFileVersionInfoSizeW(lptstrFilename, lpdwHandle);
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExA(DWORD dwFlags, LPCSTR lpwstrFilename, LPDWORD lpdwHandle) {
    if (!g_pfnRealGetFileVersionInfoSizeExA) return 0;
    return g_pfnRealGetFileVersionInfoSizeExA(dwFlags, lpwstrFilename, lpdwHandle);
}

DWORD WINAPI Proxy_GetFileVersionInfoSizeExW(DWORD dwFlags, LPCWSTR lpwstrFilename, LPDWORD lpdwHandle) {
    if (!g_pfnRealGetFileVersionInfoSizeExW) return 0;
    return g_pfnRealGetFileVersionInfoSizeExW(dwFlags, lpwstrFilename, lpdwHandle);
}

DWORD WINAPI Proxy_VerFindFileA(DWORD uFlags, LPCSTR szFileName, LPCSTR szWinDir, LPCSTR szAppDir, LPSTR szCurDir, PUINT lpuCurDirLen, LPSTR szDestDir, PUINT lpuDestDirLen) {
    if (!g_pfnRealVerFindFileA) return 0;
    return g_pfnRealVerFindFileA(uFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen);
}

DWORD WINAPI Proxy_VerFindFileW(DWORD uFlags, LPCWSTR szFileName, LPCWSTR szWinDir, LPCWSTR szAppDir, LPWSTR szCurDir, PUINT lpuCurDirLen, LPWSTR szDestDir, PUINT lpuDestDirLen) {
    if (!g_pfnRealVerFindFileW) return 0;
    return g_pfnRealVerFindFileW(uFlags, szFileName, szWinDir, szAppDir, szCurDir, lpuCurDirLen, szDestDir, lpuDestDirLen);
}

DWORD WINAPI Proxy_VerInstallFileA(DWORD uFlags, LPCSTR szSrcFileName, LPCSTR szDestFileName, LPCSTR szSrcDir, LPCSTR szDestDir, LPCSTR szCurDir, LPSTR szTmpFile, PUINT lpuTmpFileLen) {
    if (!g_pfnRealVerInstallFileA) return 0;
    return g_pfnRealVerInstallFileA(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen);
}

DWORD WINAPI Proxy_VerInstallFileW(DWORD uFlags, LPCWSTR szSrcFileName, LPCWSTR szDestFileName, LPCWSTR szSrcDir, LPCWSTR szDestDir, LPCWSTR szCurDir, LPWSTR szTmpFile, PUINT lpuTmpFileLen) {
    if (!g_pfnRealVerInstallFileW) return 0;
    return g_pfnRealVerInstallFileW(uFlags, szSrcFileName, szDestFileName, szSrcDir, szDestDir, szCurDir, szTmpFile, lpuTmpFileLen);
}

DWORD WINAPI Proxy_VerLanguageNameA(DWORD wLang, LPSTR szLang, DWORD cchLang) {
    if (!g_pfnRealVerLanguageNameA) return 0;
    return g_pfnRealVerLanguageNameA(wLang, szLang, cchLang);
}

DWORD WINAPI Proxy_VerLanguageNameW(DWORD wLang, LPWSTR szLang, DWORD cchLang) {
    if (!g_pfnRealVerLanguageNameW) return 0;
    return g_pfnRealVerLanguageNameW(wLang, szLang, cchLang);
}

BOOL WINAPI Proxy_VerQueryValueA(LPCVOID pBlock, LPCSTR lpSubBlock, LPVOID *lplpBuffer, PUINT puLen) {
    if (!g_pfnRealVerQueryValueA) return FALSE;
    return g_pfnRealVerQueryValueA(pBlock, lpSubBlock, lplpBuffer, puLen);
}

BOOL WINAPI Proxy_VerQueryValueW(LPCVOID pBlock, LPCWSTR lpSubBlock, LPVOID *lplpBuffer, PUINT puLen) {
    if (!g_pfnRealVerQueryValueW) return FALSE;
    return g_pfnRealVerQueryValueW(pBlock, lpSubBlock, lplpBuffer, puLen);
}

// -------------------------------------------------------------------------------------------------
// Точка входа библиотеки (DllMain)
// -------------------------------------------------------------------------------------------------
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        g_DialogInstance=hinstDLL;
        LogDebug("DllMain: ATTACH (PID=%u)", GetCurrentProcessId());

        // 1. Загрузка системной version.dll
        char sysPath[MAX_PATH];
        GetSystemDirectoryA(sysPath, MAX_PATH);
        lstrcatA(sysPath, "\\version.dll");

        g_hRealVersion = LoadLibraryA(sysPath);
        if (g_hRealVersion) {
            g_pfnRealGetFileVersionInfoA        = (pfnGetFileVersionInfoA)GetProcAddress(g_hRealVersion, "GetFileVersionInfoA");
            g_pfnRealGetFileVersionInfoW        = (pfnGetFileVersionInfoW)GetProcAddress(g_hRealVersion, "GetFileVersionInfoW");
            g_pfnRealGetFileVersionInfoByHandle = (pfnGetFileVersionInfoByHandle)GetProcAddress(g_hRealVersion, "GetFileVersionInfoByHandle");
            g_pfnRealGetFileVersionInfoExA      = (pfnGetFileVersionInfoExA)GetProcAddress(g_hRealVersion, "GetFileVersionInfoExA");
            g_pfnRealGetFileVersionInfoExW      = (pfnGetFileVersionInfoExW)GetProcAddress(g_hRealVersion, "GetFileVersionInfoExW");
            g_pfnRealGetFileVersionInfoSizeA    = (pfnGetFileVersionInfoSizeA)GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeA");
            g_pfnRealGetFileVersionInfoSizeW    = (pfnGetFileVersionInfoSizeW)GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeW");
            g_pfnRealGetFileVersionInfoSizeExA  = (pfnGetFileVersionInfoSizeExA)GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeExA");
            g_pfnRealGetFileVersionInfoSizeExW  = (pfnGetFileVersionInfoSizeExW)GetProcAddress(g_hRealVersion, "GetFileVersionInfoSizeExW");
            g_pfnRealVerFindFileA               = (pfnVerFindFileA)GetProcAddress(g_hRealVersion, "VerFindFileA");
            g_pfnRealVerFindFileW               = (pfnVerFindFileW)GetProcAddress(g_hRealVersion, "VerFindFileW");
            g_pfnRealVerInstallFileA            = (pfnVerInstallFileA)GetProcAddress(g_hRealVersion, "VerInstallFileA");
            g_pfnRealVerInstallFileW            = (pfnVerInstallFileW)GetProcAddress(g_hRealVersion, "VerInstallFileW");
            g_pfnRealVerLanguageNameA           = (pfnVerLanguageNameA)GetProcAddress(g_hRealVersion, "VerLanguageNameA");
            g_pfnRealVerLanguageNameW           = (pfnVerLanguageNameW)GetProcAddress(g_hRealVersion, "VerLanguageNameW");
            g_pfnRealVerQueryValueA             = (pfnVerQueryValueA)GetProcAddress(g_hRealVersion, "VerQueryValueA");
            g_pfnRealVerQueryValueW             = (pfnVerQueryValueW)GetProcAddress(g_hRealVersion, "VerQueryValueW");
        }

        // 2. Чтение настроек из fontfix.ini
        char iniPath[MAX_PATH];
        GetModuleFileNameA(NULL, iniPath, MAX_PATH);
        char* pSlash = strrchr(iniPath, '\\');
        if (pSlash) {
            lstrcpyA(pSlash + 1, "fontfix.ini");
        }

        GetPrivateProfileStringA("FontFix", "FontName", "YasuSakuutaModern", g_FontName, sizeof(g_FontName), iniPath);
        g_SystemDialogs=GetPrivateProfileIntA("FontFix","SystemDialogs",1,iniPath);
        LoadGlyphAdvance(iniPath);
        g_FontMetrics=GetPrivateProfileIntA("FontFix","FontMetrics",0,iniPath);
        g_TargetCharSet = GetPrivateProfileIntA("FontFix", "CharSet", 204, iniPath);
        g_EnableSubst   = GetPrivateProfileIntA("FontFix", "Subst", 0, iniPath);
        g_DebugGlyphs = GetPrivateProfileIntA("FontFix", "DebugGlyphs", 0, iniPath);
        lstrcpynA(g_NativeLogPath, iniPath, MAX_PATH);
        char* logSlash = strrchr(g_NativeLogPath, '\\');
        if (logSlash) lstrcpyA(logSlash + 1, "fontfix-native.log");
        if (g_DebugGlyphs) { FILE* fp = fopen(g_NativeLogPath, "w"); if (fp) fclose(fp); }
        if (GetPrivateProfileIntA("FontFix", "NativeCyrillic", 0, iniPath)) {
            g_NativeCyrillic = InstallNativeCyrillic(GetModuleHandleW(NULL));
        }

        char customSrc[128] = {0};
        char customDst[128] = {0};
        GetPrivateProfileStringA("FontFix", "SourceChars", "", customSrc, sizeof(customSrc), iniPath);
        GetPrivateProfileStringA("FontFix", "TargetChars", "", customDst, sizeof(customDst), iniPath);
        if (customSrc[0] && customDst[0]) {
            MultiByteToWideChar(CP_UTF8, 0, customSrc, -1, g_SubstSrcW, sizeof(g_SubstSrcW)/sizeof(wchar_t));
            MultiByteToWideChar(CP_UTF8, 0, customDst, -1, g_SubstDstW, sizeof(g_SubstDstW)/sizeof(wchar_t));
        }

        LogDebug("Config: FontName='%s', CharSet=%u, Subst=%d", g_FontName, (unsigned)g_TargetCharSet, g_EnableSubst);

        // 3. Автоматическая регистрация TTF-шрифта
        char ttfPath[MAX_PATH];
        GetModuleFileNameA(NULL, ttfPath, MAX_PATH);
        pSlash = strrchr(ttfPath, '\\');
        if (pSlash) {
            wsprintfA(pSlash + 1, "%s.ttf", g_FontName);
            if (GetFileAttributesA(ttfPath) != INVALID_FILE_ATTRIBUTES) {
                int res = AddFontResourceExA(ttfPath, FR_PRIVATE, 0);
                LogDebug("AddFontResourceEx: '%s' loaded (code=%d)", ttfPath, res);
            }
        }

        // 4. Получение оригинальных адресов из GDI32.dll и USER32.dll
        HMODULE hGdi = GetModuleHandleA("GDI32.dll");
        if (hGdi) {
            g_pfnOrigCreateFontA      = (pfnCreateFontA)GetProcAddress(hGdi, "CreateFontA");
            g_pfnOrigGetGlyphOutlineA = (pfnGetGlyphOutlineA)GetProcAddress(hGdi, "GetGlyphOutlineA");
            g_pfnOrigGetGlyphOutlineW = (pfnGetGlyphOutlineW)GetProcAddress(hGdi, "GetGlyphOutlineW");
        }

        HMODULE hUser = GetModuleHandleA("USER32.dll");
        if (hUser) {
            g_pfnOrigSetWindowTextA   = (pfnSetWindowTextA)GetProcAddress(hUser, "SetWindowTextA");
            g_pfnOrigMessageBoxA      = (pfnMessageBoxA)GetProcAddress(hUser, "MessageBoxA");
        }

        // 5. Хуки по фиксированным адресам IAT
        DWORD oldProtect;
        if (VirtualProtect(TARGET_IAT_CREATEFONT_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *(void**)TARGET_IAT_CREATEFONT_A = (void*)HookedCreateFontA;
            VirtualProtect(TARGET_IAT_CREATEFONT_A, sizeof(void*), oldProtect, &oldProtect);
            LogDebug("CreateFontA hooked at %p", TARGET_IAT_CREATEFONT_A);
        }

        if (VirtualProtect(TARGET_IAT_SETWINDOWTEXT_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *(void**)TARGET_IAT_SETWINDOWTEXT_A = (void*)HookedSetWindowTextA;
            VirtualProtect(TARGET_IAT_SETWINDOWTEXT_A, sizeof(void*), oldProtect, &oldProtect);
            LogDebug("SetWindowTextA hooked at %p", TARGET_IAT_SETWINDOWTEXT_A);
        }

        if (VirtualProtect(TARGET_IAT_MESSAGEBOX_A, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            *(void**)TARGET_IAT_MESSAGEBOX_A = (void*)HookedMessageBoxA;
            VirtualProtect(TARGET_IAT_MESSAGEBOX_A, sizeof(void*), oldProtect, &oldProtect);
            LogDebug("MessageBoxA hooked at %p", TARGET_IAT_MESSAGEBOX_A);
        }

        // 6. Хуки через IAT во всех модулях
        HMODULE hMainExe = GetModuleHandleA(NULL);
        HookIAT(hMainExe, "GDI32.dll", "GetGlyphOutlineA", (void*)HookedGetGlyphOutlineA, (void**)&g_pfnOrigGetGlyphOutlineA);
        HookIAT(hMainExe, "GDI32.dll", "GetGlyphOutlineW", (void*)HookedGetGlyphOutlineW, (void**)&g_pfnOrigGetGlyphOutlineW);
        HookIAT(hMainExe, "USER32.dll", "SetWindowTextA", (void*)HookedSetWindowTextA, (void**)&g_pfnOrigSetWindowTextA);
        HookIAT(hMainExe, "USER32.dll", "MessageBoxA", (void*)HookedMessageBoxA, (void**)&g_pfnOrigMessageBoxA);

        HMODULE hRlD3D = GetModuleHandleA("rl_d3d.dll");
        if (hRlD3D) {
            HookIAT(hRlD3D, "GDI32.dll", "GetGlyphOutlineA", (void*)HookedGetGlyphOutlineA, (void**)&g_pfnOrigGetGlyphOutlineA);
            HookIAT(hRlD3D, "GDI32.dll", "GetGlyphOutlineW", (void*)HookedGetGlyphOutlineW, (void**)&g_pfnOrigGetGlyphOutlineW);
            HookIAT(hRlD3D, "USER32.dll", "SetWindowTextA", (void*)HookedSetWindowTextA, (void**)&g_pfnOrigSetWindowTextA);
            HookIAT(hRlD3D, "USER32.dll", "MessageBoxA", (void*)HookedMessageBoxA, (void**)&g_pfnOrigMessageBoxA);
        }

        InstallSystemDialogHooks();

        // 7. Запуск потока-стража
        HANDLE hThread = CreateThread(NULL, 0, WatchThread, NULL, 0, NULL);
        if (hThread) {
            CloseHandle(hThread);
        }

        LogDebug("DllMain: done");
    }
    else if (fdwReason == DLL_PROCESS_DETACH) {
        if (g_hRealVersion) {
            FreeLibrary(g_hRealVersion);
            g_hRealVersion = NULL;
        }
    }

    return TRUE;
}
