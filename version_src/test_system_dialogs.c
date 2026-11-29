#define DllMain UnusedDllMain
#include "version.c"
#include <commctrl.h>
static int initialized,commands;static LPARAM expectedParam=0x12345678;
static INT_PTR CALLBACK Original(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_INITDIALOG) {
        if(lp!=expectedParam){puts("Original lParam lost");ExitProcess(10);}
        ++initialized;
        HookedSetDlgItemTextA(window,20303,"????");
        HookedSetWindowTextA(window,"Oni Uta - Shrift");
        return TRUE;
    }
    if(message==WM_COMMAND){++commands;return TRUE;}
    return FALSE;
}
static INT_PTR CALLBACK Modal(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    if(message==WM_INITDIALOG){if(lp!=expectedParam)ExitProcess(20);PostMessageW(window,WM_COMMAND,20303,0);return TRUE;}
    if(message==WM_COMMAND){EndDialog(window,37);return TRUE;}
    return FALSE;
}
static void RequireText(HWND window,int id,const WCHAR* expected) {
    WCHAR text[512]={0};GetDlgItemTextW(window,id,text,512);
    if(wcscmp(text,expected)){printf("Text mismatch id=%d\n",id);ExitProcess(2);}
}
int main(void) {
    setbuf(stdout,NULL);
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_WIN95_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&common);
    g_DialogInstance=GetModuleHandleW(NULL);g_SystemDialogs=1;g_NativeCyrillic=1;
    size_t i;
    for(i=0;i<sizeof(g_RuDialogTitles)/sizeof(g_RuDialogTitles[0]);++i) {
        UINT id=g_RuDialogTitles[i].id;
        HWND window=HookedCreateDialogParamA(GetModuleHandleW(NULL),MAKEINTRESOURCEA(id),NULL,Original,expectedParam);
        if(!window){printf("Create failed resource=%u error=%lu\n",id,GetLastError());return 1;}
        if(!IsWindowUnicode(window)){puts("Dialog is not Unicode");return 3;}
        WCHAR title[256];GetWindowTextW(window,title,256);
        if(wcscmp(title,g_RuDialogTitles[i].title)){printf("Title mismatch %u\n",id);return 4;}
        if(id==333) {
            int ids[]={20142,20153,20164,20168,20169,20170,20171};
            const WCHAR* names[]={L"Химэка",L"Кохару",L"Аяко",L"Коёми",L"Сэйдзи",L"Кагами",L"Другие"};
            int j;for(j=0;j<7;++j){HookedSetWindowTextA(GetDlgItem(window,ids[j]),"bad");RequireText(window,ids[j],names[j]);}
        }
        if(id==347) {
            HookedSetDlgItemTextA(window,20440,"Japanese sample");RequireText(window,20440,L"Аа Бб Ёё 0123");
            HookedSetWindowTextA(GetDlgItem(window,20258),"Tahoma");RequireText(window,20258,L"Tahoma");
        }
        if(id==327) {HookedSetDlgItemTextA(window,20454,"0.15 seconds");RequireText(window,20454,L"0.15 с");}
        if(id==341) {HookedSetDlgItemTextA(window,20407,"44KHz 16bit (recommended)");RequireText(window,20407,L"44 кГц, 16 бит (рек.)");}
        if(id==329) {
            HWND list=GetDlgItem(window,20208);
            LVCOLUMNA column={0};column.mask=LVCF_TEXT|LVCF_WIDTH;column.cx=130;column.pszText="???";
            HookedSendDlgItemMessageA(window,20208,LVM_INSERTCOLUMNA,0,(LPARAM)&column);
            WCHAR header[64];LVCOLUMNW out={0};out.mask=LVCF_TEXT;out.pszText=header;out.cchTextMax=64;
            SendMessageW(list,LVM_GETCOLUMNW,0,(LPARAM)&out);if(wcscmp(header,L"Разрешение"))return 5;
            LVITEMA item={0};item.mask=LVIF_TEXT;item.pszText="1280 \x81\x7E 720";
            HookedSendMessageA(list,LVM_INSERTITEMA,0,(LPARAM)&item);
            WCHAR value[64];LVITEMW output={0};output.pszText=value;output.cchTextMax=64;
            SendMessageW(list,LVM_GETITEMTEXTW,0,(LPARAM)&output);if(wcscmp(value,L"1280 × 720"))return 6;
        }
        SendMessageW(window,WM_COMMAND,MAKEWPARAM(20303,BN_CLICKED),(LPARAM)GetDlgItem(window,20303));
        DestroyWindow(window);
        printf("PASS: Unicode dialog %u; original callback and controls retained.\n",id);
    }
    if(initialized!=19 || commands!=19)return 7;
    INT_PTR result=HookedDialogBoxParamA(GetModuleHandleW(NULL),MAKEINTRESOURCEA(335),NULL,Modal,expectedParam);
    if(result!=37){puts("Modal return value changed");return 8;}
    puts("PASS: modal result, dynamic captions, seven character names, font sample, resolution list and child captions.");
    return 0;
}
