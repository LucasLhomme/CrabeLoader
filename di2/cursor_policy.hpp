#pragma once
#include <windows.h>
inline bool di2ReleasePointer(bool overlayOpen,HWND gameWindow,HWND foreground){
    return overlayOpen && gameWindow && gameWindow==foreground;
}
