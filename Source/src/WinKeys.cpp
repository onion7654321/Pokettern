#include <windows.h>
#include <cwchar>

namespace pp {
using WinKeyHandler=bool(*)(void*,bool,bool,bool);
namespace {
struct Listener {
    void* owner=nullptr;
    WinKeyHandler onSpace=nullptr;
    HHOOK hook=nullptr;
};
thread_local Listener listener;
LRESULT CALLBACK inspectKey(int code,WPARAM removed,LPARAM data) {
    if(code==HC_ACTION && removed==PM_REMOVE && listener.onSpace && data){
        auto& message=*reinterpret_cast<MSG*>(data);
        if(message.message==WM_KEYDOWN && message.wParam==VK_SPACE && message.hwnd &&
           GetAncestor(message.hwnd,GA_ROOT)!=message.hwnd){
            wchar_t type[32]{};
            GetClassNameW(message.hwnd,type,32);
            if(_wcsnicmp(type,L"Edit",4)!=0 && _wcsnicmp(type,L"RichEdit",8)!=0 &&
               listener.onSpace(listener.owner,(GetKeyState(VK_CONTROL)&0x8000)!=0,
                                (GetKeyState(VK_SHIFT)&0x8000)!=0,(message.lParam&(1L<<30))!=0))
                message.message=WM_NULL;
        }
    }
    return CallNextHookEx(nullptr,code,removed,data);
}
}
void installWinKeys(void* owner,WinKeyHandler callback) {
    if(listener.hook)return;
    listener={owner,callback,SetWindowsHookExW(WH_GETMESSAGE,inspectKey,nullptr,GetCurrentThreadId())};
}
void removeWinKeys(void* owner) {
    if(listener.owner!=owner)return;
    if(listener.hook)UnhookWindowsHookEx(listener.hook);
    listener={};
}
}
