#pragma once
#include "blade_mailbox.hpp"
#include <Windows.h>

namespace shinso::blade {
inline constexpr UINT probeMessage=WM_APP+0x52,serviceMessage=WM_APP+0x53;
static_assert(sizeof(WPARAM)==8 && sizeof(LPARAM)==8);
// Thin owned Win32 endpoint, also used by the standalone real-Windows fixture.
// No subclass, hook, visible window, focus action or synthetic controller input.
class WindowEndpoint {
public:
    using Receiver=LRESULT(*)(void*,HWND,UINT,WPARAM,LPARAM)noexcept;
private:
    std::atomic<HWND> window_{nullptr};
    Receiver receiver_;void* context_;const char* className_;
    HINSTANCE module_=nullptr;bool registered_=false,attempted_=false;
    static LRESULT CALLBACK procedure(HWND window,UINT message,WPARAM w,LPARAM l)noexcept {
        auto* endpoint=reinterpret_cast<WindowEndpoint*>(GetWindowLongPtrA(window,GWLP_USERDATA));
        if(message==WM_NCCREATE) {
            endpoint=static_cast<WindowEndpoint*>(reinterpret_cast<CREATESTRUCTA*>(l)->lpCreateParams);
            if(endpoint)SetWindowLongPtrA(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(endpoint));
        }
        auto result=endpoint && endpoint->receiver_?endpoint->receiver_(endpoint->context_,window,message,w,l):DefWindowProcA(window,message,w,l);
        if(message==WM_NCDESTROY && endpoint) {
            auto expected=window;endpoint->window_.compare_exchange_strong(expected,nullptr);
            SetWindowLongPtrA(window,GWLP_USERDATA,0);
        }
        return result;
    }
public:
    WindowEndpoint(Receiver receiver,void* context,const char* className)noexcept:receiver_(receiver),context_(context),className_(className){}
    WindowEndpoint(const WindowEndpoint&)=delete;
    WindowEndpoint& operator=(const WindowEndpoint&)=delete;
    // Explicit owner-thread close is for controlled harness teardown. Production
    // endpoint storage stays valid until process exit; no USER32 in CRT teardown.
    PostResult create(std::uint32_t expectedThread)noexcept {
        if(attempted_ || !expectedThread || GetCurrentThreadId()!=expectedThread)return {false,ERROR_INVALID_THREAD_ID};
        attempted_=true;
        if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCSTR>(&procedure),&module_))return {false,GetLastError()};
        WNDCLASSEXA definition{};definition.cbSize=sizeof(definition);definition.lpfnWndProc=procedure;
        definition.hInstance=module_;definition.lpszClassName=className_;
        if(!RegisterClassExA(&definition))return {false,GetLastError()};
        registered_=true;
        const auto window=CreateWindowExA(0,className_,"",0,0,0,0,0,HWND_MESSAGE,nullptr,module_,this);
        if(!window){const auto error=GetLastError();UnregisterClassA(className_,module_);registered_=false;return {false,error};}
        DWORD process=0;const auto owner=GetWindowThreadProcessId(window,&process);
        if(owner!=expectedThread || process!=GetCurrentProcessId() || GetWindowLongPtrA(window,GWLP_USERDATA)!=reinterpret_cast<LONG_PTR>(this)) {
            DestroyWindow(window);UnregisterClassA(className_,module_);registered_=false;return {false,ERROR_INVALID_THREAD_ID};
        }
        window_.store(window);return {true,0};
    }
    HWND handle()const noexcept{return window_.load();}
    std::uint32_t owner()const noexcept {const auto window=handle();return window?GetWindowThreadProcessId(window,nullptr):0;}
    PostResult post(const Mail& mail)const noexcept {
        const auto window=handle();if(!window)return {false,ERROR_INVALID_WINDOW_HANDLE};
        const auto message=mail.kind==MailKind::probe?probeMessage:serviceMessage;
        if(PostMessageA(window,message,static_cast<WPARAM>(mail.ticket),static_cast<LPARAM>(mail.key.epoch)))return {true,0};
        return {false,GetLastError()};
    }
    PostResult close()noexcept {
        const auto window=handle();
        if(window && owner()!=GetCurrentThreadId())return {false,ERROR_INVALID_THREAD_ID};
        if(window && !DestroyWindow(window))return {false,GetLastError()};
        if(registered_ && !UnregisterClassA(className_,module_))return {false,GetLastError()};
        registered_=false;return {true,0};
    }
};
} // namespace shinso::blade
