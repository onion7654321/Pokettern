#import <AppKit/AppKit.h>

namespace pp {
using MacKeyHandler=bool(*)(void*,int,bool,bool,bool);

void* installMacKeys(void* owner,MacKeyHandler handle) {
    id monitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
        handler:^NSEvent*(NSEvent* event) {
            if(!event.window)return event;
            const auto flags=event.modifierFlags;
            const bool option=(flags&NSEventModifierFlagOption)!=0;
            const bool command=(flags&NSEventModifierFlagCommand)!=0;
            const bool control=(flags&NSEventModifierFlagControl)!=0;
            const bool shift=(flags&NSEventModifierFlagShift)!=0;
            const bool keyE=event.keyCode==14 || [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"e"];
            if(keyE && option && !command && !control && !shift)
                return handle(owner,'E',false,false,event.isARepeat)?nil:event;
            if(event.keyCode!=49 || option)return event;
            NSResponder* focus=event.window.firstResponder;
            // JUCE's own view handles its shortcuts; embedded native editors get the host transport here.
            if(![focus isKindOfClass:[NSView class]] || [focus isKindOfClass:[NSTextView class]] ||
               focus==event.window.contentView)return event;
            return handle(owner,' ',command || control,shift,event.isARepeat)?nil:event;
        }];
    return (__bridge void*)monitor;
}

void removeMacKeys(void* token) {
    if(token)[NSEvent removeMonitor:(__bridge id)token];
}
}
