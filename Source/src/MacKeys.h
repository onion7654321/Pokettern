#pragma once
#if JUCE_MAC
namespace pp {
using MacKeyHandler=bool(*)(void*,int,bool,bool,bool);
void* installMacKeys(void*,MacKeyHandler);
void removeMacKeys(void*);
}
#endif
#if JUCE_WINDOWS
namespace pp {
using WinKeyHandler=bool(*)(void*,bool,bool,bool);
void installWinKeys(void*,WinKeyHandler);
void removeWinKeys(void*);
}
#endif
