/* Native Unicode resources for the built-in engine settings. */
#include <commctrl.h>
#include "dialogs_ru.h"
static HINSTANCE g_DialogInstance;
static int g_SystemDialogs=1;
static const WCHAR kDialogContext[]=L"OniUta.RussianDialog";
typedef struct {
    DLGPROC procedure;
    LPARAM originalParam;
    UINT resource;
    LONG references;
} RU_DIALOG_CONTEXT;
static RU_DIALOG_CONTEXT* GetRuDialogContext(HWND window) {
    return (RU_DIALOG_CONTEXT*)GetPropW(window,kDialogContext);
}
static const WCHAR* RuDialogTitle(UINT id) {
    size_t i;for(i=0;i<sizeof(g_RuDialogTitles)/sizeof(g_RuDialogTitles[0]);++i)
        if(g_RuDialogTitles[i].id==id)return g_RuDialogTitles[i].title;
    return NULL;
}
static const WCHAR* RuDialogLabel(UINT dialog,UINT id) {
    size_t i;for(i=0;i<sizeof(g_RuDialogLabels)/sizeof(g_RuDialogLabels[0]);++i)
        if(g_RuDialogLabels[i].dialog==dialog && g_RuDialogLabels[i].control==id)return g_RuDialogLabels[i].text;
    return NULL;
}
static void ReleaseRuDialog(RU_DIALOG_CONTEXT* context) {
    if(!InterlockedDecrement(&context->references))HeapFree(GetProcessHeap(),0,context);
}
static void RuNumericCaption(const char* source,WCHAR* output,int capacity,const WCHAR* suffix) {
    WCHAR decoded[256]={0};int i,n=0;
    MultiByteToWideChar(932,0,source?source:"",-1,decoded,256);
    for(i=0;decoded[i] && n<capacity-16;++i) {
        WCHAR c=decoded[i];
        if(c>=0xFF10 && c<=0xFF19)c=L'0'+c-0xFF10;
        if(c==0xFF0E)c=L'.';
        if((c>=L'0' && c<=L'9') || c==L'.' || c==L',')output[n++]=c;
    }
    output[n]=0;
    if(!n)lstrcpynW(output,L"0",capacity);
    lstrcatW(output,suffix);
}
static const WCHAR* RuRuntimeCaption(RU_DIALOG_CONTEXT* context,UINT id,const char* source,WCHAR* buffer,int capacity) {
    if(context->resource==327 && (id==20454 || id==20455 || id==20456)) {
        RuNumericCaption(source,buffer,capacity,L" с");return buffer;
    }
    if(context->resource==334 && id==20411) {
        RuNumericCaption(source,buffer,capacity,L" раза");return buffer;
    }
    if(context->resource==341 && id>=20402 && id<=20409) {
        const WCHAR* base=RuDialogLabel(341,id);
        lstrcpynW(buffer,base,capacity);
        if(source && (strchr(source,'(') || strchr(source,'[') || strstr(source,"\x81\x69")))lstrcatW(buffer,L" (рек.)");
        return buffer;
    }
    if(context->resource==331 && id==20457) {
        WCHAR number[40];RuNumericCaption(source,number,40,L"");
        wsprintfW(buffer,L"Возврат к прежнему режиму через %s с.",number);return buffer;
    }
    if(context->resource==331 && id==20396) {
        WCHAR decoded[256];MultiByteToWideChar(932,0,source?source:"",-1,decoded,256);
        lstrcpynW(buffer,decoded,capacity);return buffer;
    }
    return RuDialogLabel(context->resource,id);
}
static BOOL TranslateSystemWindowText(HWND window,const char* source,BOOL* result) {
    RU_DIALOG_CONTEXT* context=GetRuDialogContext(window);
    WCHAR buffer[512]={0};const WCHAR* label=NULL;
    if(context)label=RuDialogTitle(context->resource);
    else {
        context=GetRuDialogContext(GetParent(window));
        if(context)label=RuRuntimeCaption(context,GetDlgCtrlID(window),source,buffer,512);
    }
    if(!label)return FALSE;
    *result=SetWindowTextW(window,label);return TRUE;
}
static void ApplyRuDialogLabels(HWND window,UINT resource) {
    const WCHAR* title=RuDialogTitle(resource);
    if(title)SetWindowTextW(window,title);
    size_t i;for(i=0;i<sizeof(g_RuDialogLabels)/sizeof(g_RuDialogLabels[0]);++i) {
        const RU_DIALOG_LABEL* label=&g_RuDialogLabels[i];
        if(label->dialog!=resource)continue;
        if((resource==327 && (label->control==20454 || label->control==20455 || label->control==20456)) ||
           (resource==341 && label->control>=20402 && label->control<=20409) ||
           (resource==334 && label->control==20411) ||
           (resource==331 && (label->control==20457 || label->control==20396)))continue;
        HWND control=GetDlgItem(window,label->control);
        if(control)SetWindowTextW(control,label->text);
    }
}
static INT_PTR CALLBACK RuDialogProcedure(HWND window,UINT message,WPARAM wp,LPARAM lp) {
    RU_DIALOG_CONTEXT* context;
    if(message==WM_INITDIALOG) {
        context=(RU_DIALOG_CONTEXT*)lp;
        InterlockedIncrement(&context->references);
        SetPropW(window,kDialogContext,context);
        INT_PTR result=context->procedure(window,message,wp,context->originalParam);
        if(GetRuDialogContext(window)==context)ApplyRuDialogLabels(window,context->resource);
        return result;
    }
    context=GetRuDialogContext(window);
    if(!context)return FALSE;
    INT_PTR result=context->procedure(window,message,wp,lp);
    if(message==WM_NCDESTROY) {
        RemovePropW(window,kDialogContext);ReleaseRuDialog(context);
    }
    return result;
}
static RU_DIALOG_CONTEXT* NewRuDialogContext(LPCSTR name,DLGPROC procedure,LPARAM param,HINSTANCE instance) {
    if(!g_SystemDialogs || !g_DialogInstance || instance!=GetModuleHandleW(NULL) ||
       !IS_INTRESOURCE(name) || !procedure || !RuDialogTitle((UINT)(ULONG_PTR)name))return NULL;
    RU_DIALOG_CONTEXT* context=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(*context));
    if(context){context->resource=(UINT)(ULONG_PTR)name;context->procedure=procedure;context->originalParam=param;context->references=1;}
    return context;
}
static HWND WINAPI HookedCreateDialogParamA(HINSTANCE instance,LPCSTR name,HWND parent,DLGPROC procedure,LPARAM param) {
    RU_DIALOG_CONTEXT* context=NewRuDialogContext(name,procedure,param,instance);
    if(!context)return CreateDialogParamA(instance,name,parent,procedure,param);
    HWND result=CreateDialogParamW(g_DialogInstance,MAKEINTRESOURCEW(context->resource),parent,RuDialogProcedure,(LPARAM)context);
    ReleaseRuDialog(context);return result;
}
static INT_PTR WINAPI HookedDialogBoxParamA(HINSTANCE instance,LPCSTR name,HWND parent,DLGPROC procedure,LPARAM param) {
    RU_DIALOG_CONTEXT* context=NewRuDialogContext(name,procedure,param,instance);
    if(!context)return DialogBoxParamA(instance,name,parent,procedure,param);
    INT_PTR result=DialogBoxParamW(g_DialogInstance,MAKEINTRESOURCEW(context->resource),parent,RuDialogProcedure,(LPARAM)context);
    ReleaseRuDialog(context);return result;
}
static BOOL WINAPI HookedSetDlgItemTextA(HWND window,int id,LPCSTR source) {
    RU_DIALOG_CONTEXT* context=GetRuDialogContext(window);
    if(context) {
        WCHAR buffer[512];const WCHAR* label=RuRuntimeCaption(context,(UINT)id,source,buffer,512);
        if(label)return SetDlgItemTextW(window,id,label);
    }
    return SetDlgItemTextA(window,id,source);
}
static BOOL RuListViewMessage(HWND control,UINT message,WPARAM wp,LPARAM lp,LRESULT* result) {
    RU_DIALOG_CONTEXT* context=GetRuDialogContext(GetParent(control));
    if(!context || context->resource!=329 || GetDlgCtrlID(control)!=20208 || !lp)return FALSE;
    WCHAR text[512]={0};
    if(message==LVM_INSERTCOLUMNA || message==LVM_SETCOLUMNA) {
        LVCOLUMNA* old=(LVCOLUMNA*)lp;LVCOLUMNW column={0};
        column.mask=old->mask;column.fmt=old->fmt;column.cx=old->cx;
        column.pszText=(LPWSTR)old->pszText;column.cchTextMax=old->cchTextMax;column.iSubItem=old->iSubItem;
        if(old->mask&LVCF_IMAGE)column.iImage=old->iImage;
        if(old->mask&LVCF_ORDER)column.iOrder=old->iOrder;
        if(column.mask&LVCF_TEXT)column.pszText=L"Разрешение";
        *result=SendMessageW(control,message==LVM_INSERTCOLUMNA?LVM_INSERTCOLUMNW:LVM_SETCOLUMNW,wp,(LPARAM)&column);return TRUE;
    }
    if(message==LVM_INSERTITEMA || message==LVM_SETITEMA || message==LVM_SETITEMTEXTA) {
        LVITEMA* old=(LVITEMA*)lp;LVITEMW item={0};
        item.mask=old->mask;item.iItem=old->iItem;item.iSubItem=old->iSubItem;
        item.state=old->state;item.stateMask=old->stateMask;
        item.pszText=(LPWSTR)old->pszText;item.cchTextMax=old->cchTextMax;
        if(old->mask&LVIF_IMAGE)item.iImage=old->iImage;
        if(old->mask&LVIF_PARAM)item.lParam=old->lParam;
        if(old->mask&LVIF_INDENT)item.iIndent=old->iIndent;
        if((message==LVM_SETITEMTEXTA || item.mask&LVIF_TEXT) && item.pszText && item.pszText!=LPSTR_TEXTCALLBACKW) {
            MultiByteToWideChar(932,0,(LPCSTR)item.pszText,-1,text,512);item.pszText=text;
        }
        UINT converted=message==LVM_INSERTITEMA?LVM_INSERTITEMW:message==LVM_SETITEMA?LVM_SETITEMW:LVM_SETITEMTEXTW;
        *result=SendMessageW(control,converted,wp,(LPARAM)&item);return TRUE;
    }
    return FALSE;
}
static LRESULT WINAPI HookedSendMessageA(HWND control,UINT message,WPARAM wp,LPARAM lp) {
    LRESULT result;
    if(RuListViewMessage(control,message,wp,lp,&result))return result;
    return SendMessageA(control,message,wp,lp);
}
static LRESULT WINAPI HookedSendDlgItemMessageA(HWND window,int id,UINT message,WPARAM wp,LPARAM lp) {
    LRESULT result;HWND control=GetDlgItem(window,id);
    if(control && RuListViewMessage(control,message,wp,lp,&result))return result;
    return SendDlgItemMessageA(window,id,message,wp,lp);
}
static void InstallSystemDialogHooks(void) {
    if(!g_SystemDialogs)return;
    const struct {ULONG_PTR address;void* function;} hooks[]={
        {0x5E53FC,HookedCreateDialogParamA},{0x5E548C,HookedDialogBoxParamA},
        {0x5E5344,HookedSetDlgItemTextA},{0x5E53A8,HookedSendMessageA},
        {0x5E5484,HookedSendDlgItemMessageA}
    };
    size_t i;for(i=0;i<sizeof(hooks)/sizeof(hooks[0]);++i) {
        void** slot=(void**)hooks[i].address;
        if(*slot==hooks[i].function)continue;
        DWORD previous;
        if(VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&previous)) {
            *slot=hooks[i].function;DWORD ignored;VirtualProtect(slot,sizeof(void*),previous,&ignored);
        }
    }
}
