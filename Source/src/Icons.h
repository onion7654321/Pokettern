#pragma once
#include "Roll.h"

namespace pp::ui {
inline const MouseCursor& prohibitedCursor() {
    static const auto cursor=[]{
        Image image(Image::ARGB,26,26,true);
        Graphics g(image);
        const Rectangle<float> circle(3,3,20,20);
        g.setColour(Colour(0xff181b20));g.drawEllipse(circle,5.f);
        g.drawLine(6.f,20.f,20.f,6.f,5.f);
        g.setColour(Colour(0xfff37972));g.drawEllipse(circle,2.5f);
        g.drawLine(6.f,20.f,20.f,6.f,2.5f);
        return MouseCursor(image,13,13);
    }();
    return cursor;
}

struct Icon { const char* name; const char* shape; bool filled = false; };

inline bool drawIcon(Graphics& g, const String& name, Rectangle<float> target, Colour colour, bool cursorOutline=false) {
    static constexpr Icon icons[] {
        {"Roll","m 3 5 l 21 5 l 21 19 l 3 19 z m 7 5 l 7 19 m 3 10 l 7 10 m 3 14 l 7 14 m 10 15 l 13 15 m 13 11 l 18 11 m 17 8 l 20 8"},
        {"Staff","m 2 5 l 22 5 m 2 8.5 l 22 8.5 m 2 12 l 22 12 m 2 15.5 l 22 15.5 m 2 19 l 22 19 m 12 14 q 10 12 7 15 q 6 18 9 18 q 12 18 12 14 l 12 3 m 12 3 q 15 5 17 6"},
        {"Step","m 3 6 l 21 6 l 21 18 l 3 18 z m 3 12 l 21 12 m 9 6 l 9 18 m 15 6 l 15 18 m 5 8 l 7 8 l 7 10 l 5 10 z m 17 14 l 19 14 l 19 16 l 17 16 z"},
        {"Refresh samples","m 20 10 q 19 4 12 4 q 4 4 4 12 q 4 20 12 20 q 18 20 20 15 m 20 4 l 20 10 l 14 10"},
        {"Keep take","m 5 12 l 10 17 l 19 7"},
        {"More","m 5 12 l 6 12 m 11.5 12 l 12.5 12 m 18 12 l 19 12"},
        {"Wave editor","m 2 10 l 2 14 m 6 7 l 6 17 m 10 3 l 10 21 m 14 8 l 14 16 m 18 5 l 18 19 m 22 10 l 22 14"},
        {"Reverse audio","m 20 5 l 4 5 m 9 1 l 4 5 l 9 9 m 4 19 l 20 19 m 15 15 l 20 19 l 15 23"},
        {"Audio setup","m 3 6 l 9 6 m 13 6 l 21 6 m 3 17 l 14 17 m 18 17 l 21 17 m 9 3 l 13 3 l 13 9 l 9 9 z m 14 14 l 18 14 l 18 20 l 14 20 z"},
        {"Zoom", "m 14 14 l 20 20 m 15 10 q 15 15 10 15 q 5 15 5 10 q 5 5 10 5 q 15 5 15 10 z m 7 10 l 13 10 m 10 7 l 10 13"},
        {"Zoom out", "m 14 14 l 20 20 m 15 10 q 15 15 10 15 q 5 15 5 10 q 5 5 10 5 q 15 5 15 10 z m 7 10 l 13 10"},
        {"Show options", "m 2 12 q 12 1 22 12 q 12 23 2 12 z m 15 12 q 15 15 12 15 q 9 15 9 12 q 9 9 12 9 q 15 9 15 12 z"},
        {"Paint notes", "m 3 19 l 3 16 l 7 16 l 17 6 l 21 10 l 11 20 l 7 21 z m 13 10 l 17 14 m 3 11 l 7 11 m 4 7 l 10 7"},
        {"Zoom width", "m 4 12 l 20 12 m 8 8 l 4 12 l 8 16 m 16 8 l 20 12 l 16 16"},
        {"Zoom height", "m 12 4 l 12 20 m 8 8 l 12 4 l 16 8 m 8 16 l 12 20 l 16 16"},
        {"Keyboard preview", "m 5 14 l 5 11 q 5 4 12 4 q 19 4 19 11 l 19 14 m 5 12 l 8 12 l 8 20 l 5 20 z m 16 12 l 19 12 l 19 20 l 16 20 z"},
        {"Duplicate track","m 8 8 l 18 8 l 18 18 l 8 18 z m 6 15 l 4 15 l 4 4 l 15 4 l 15 6"},
        {"Fit height","m 4 4 l 20 4 m 4 20 l 20 20 m 12 7 l 12 17 m 10 9 l 12 7 l 14 9 m 10 15 l 12 17 l 14 15"},
        {"Fit width","m 4 4 l 4 20 m 20 4 l 20 20 m 7 12 l 17 12 m 9 10 l 7 12 l 9 14 m 15 10 l 17 12 l 15 14"},
        {"Fit both","m 9 4 l 4 4 l 4 9 m 15 4 l 20 4 l 20 9 m 4 15 l 4 20 l 9 20 m 20 15 l 20 20 l 15 20"},
        {"Edit notes","m 4 6 l 20 6 m 4 12 l 20 12 m 4 18 l 20 18"},
        {"Preview","m 3 9 l 7 9 l 12 5 l 12 19 l 7 15 l 3 15 z m 15 9 q 19 12 15 15 m 18 6 q 24 12 18 18"},
        {"Step pencil","m 4 19 l 4 14 l 10 14 l 10 9 l 16 9 l 16 4 l 21 4"},
        {"Line pencil","m 4 19 l 19 4 m 4 15 l 4 19 l 8 19 m 15 4 l 19 4 l 19 8"},
        {"Curve pencil","m 3 19 q 9 19 11 12 q 14 5 21 5"},
        {"Copy","m 8 8 l 20 8 l 20 20 l 8 20 z m 16 5 l 5 5 l 5 16"},
        {"Erase","m 3 14 l 13 4 q 14 3 15 4 l 21 10 q 22 11 21 12 l 12 21 l 9 21 z m 8 9 l 16 17 m 12 21 l 22 21"},
        {"Open plug-in","m 13 5 l 19 5 l 19 11 m 19 5 l 11 13 m 10 6 l 5 6 l 5 19 l 18 19 l 18 14"},
        {"Pin","m 6 4 l 18 4 m 9 4 l 9 10 l 6 13 l 6 15 l 18 15 l 18 13 l 15 10 l 15 4 m 12 15 l 12 21"},
        {"Power","m 12 3 l 12 11 m 7 6 q 3 9 4 14 q 5 20 12 20 q 19 20 20 14 q 21 9 17 6"},
        {"Plug-in settings","m 4 7 l 20 7 m 4 12 l 20 12 m 4 17 l 20 17 m 8 5 l 8 9 m 15 10 l 15 14 m 10 15 l 10 19"},
        {"Last tweak","m 4 17 l 4 11 m 8 17 l 8 7 m 12 17 l 12 4 m 16 17 l 16 10 m 20 17 l 20 13 m 4 20 l 20 20"},
        {"Arm track","m 18 12 q 18 18 12 18 q 6 18 6 12 q 6 6 12 6 q 18 6 18 12 z"},
        {"Favourite","m 12 3 l 14.8 9 l 21.5 9.8 l 16.6 14.2 l 17.8 21 l 12 17.7 l 6.2 21 l 7.4 14.2 l 2.5 9.8 l 9.2 9 z"},
        {"Favourite filled","m 12 3 l 14.8 9 l 21.5 9.8 l 16.6 14.2 l 17.8 21 l 12 17.7 l 6.2 21 l 7.4 14.2 l 2.5 9.8 l 9.2 9 z",true},
        {"Use sample","m 20 12 l 4 12 m 10 6 l 4 12 l 10 18"},
        {"Minimise", "m 6 13 l 18 13"},
        {"Maximise", "m 7 7 l 17 7 l 17 17 l 7 17 z"},
        {"Restore", "m 9 7 l 18 7 l 18 16 m 6 10 l 15 10 l 15 19 l 6 19 z"},
        {"Close", "m 7 7 l 17 17 m 17 7 l 7 17"},
        {"Record","m 12 5 q 19 5 19 12 q 19 19 12 19 q 5 19 5 12 q 5 5 12 5 z", true},
        {"Follow","m 4 12 l 18 12 m 12 6 l 18 12 l 12 18 m 21 5 l 21 19"},
        {"Computer MIDI","m 3 6 l 21 6 l 21 18 l 3 18 z m 8 6 l 8 13 m 12 6 l 12 18 m 16 6 l 16 13 m 6 13 l 10 13 m 14 13 l 18 13"},
        {"Stay in Key/BPM","m 4 20 l 4 8 l 12 5 l 12 16 m 4 20 q 1 20 3 17 q 5 16 6 18 q 6 20 4 20 m 12 16 q 9 16 11 13 q 13 12 14 14 q 14 16 12 16 m 19 9 l 19 17 m 16 13 l 22 13"},
        {"Repeat", "m 20 11 q 19 4 12 4 q 4 4 4 12 q 4 20 12 20 q 16 20 19 17 m 20 5 l 20 11 l 14 11"},
        {"Loop", "m 6 7 l 7 7 l 17 7 l 20 10 l 20 13 m 17 4 l 20 7 l 17 10 m 18 17 l 7 17 l 4 14 l 4 11 m 7 14 l 4 17 l 7 20"},
        {"Back", "m 6 5 l 6 19 m 18 6 l 9 12 l 18 18 z"},
        {"Play", "m 8 5 l 19 12 l 8 19 z", true},
        {"Pause", "m 7 5 l 10 5 l 10 19 l 7 19 z m 14 5 l 17 5 l 17 19 l 14 19 z", true},
        {"Stop", "m 6 6 l 18 6 l 18 18 l 6 18 z", true},
        {"Undo", "m 9 5 l 4 10 l 9 15 m 4 10 l 15 10 q 20 10 20 15 l 20 19"},
        {"Redo", "m 15 5 l 20 10 l 15 15 m 20 10 l 9 10 q 4 10 4 15 l 4 19"},
        {"Click", "m 7 20 l 10 4 l 14 4 l 17 20 z m 12 16 l 20 5 m 17 5 l 20 7"},
        {"Edit...", "m 4 6 l 20 6 m 4 12 l 20 12 m 4 18 l 20 18 m 8 4 l 8 8 m 16 10 l 16 14 m 10 16 l 10 20"},
        {"Draw", "m 4 20 l 5 16 l 16 5 l 20 9 l 9 20 z m 14 7 l 17 10"},
        {"Slice", "m 3 19 l 7 20 l 20 7 l 17 4 l 4 17 z m 7 15 l 10 18 m 14 3 l 21 10"},
        {"Select", "m 6 4 l 18 13 l 12 14 l 10 20 z"},
        {"Chord", "m 7 19 l 7 7 l 18 4 l 18 15 m 7 10 l 18 7 m 7 19 q 2 20 4 16 q 5 15 7 16 m 18 15 q 13 16 15 12 q 16 11 18 12"},
        {"Mute", "m 4 10 l 8 10 l 12 6 l 12 18 l 8 14 l 4 14 z m 16 10 l 21 15 m 16 15 l 21 10"},
        {"Ghost", "m 5 19 l 5 10 q 5 4 12 4 q 19 4 19 10 l 19 19 l 15 16 l 12 19 l 9 16 z m 9 10 l 9 11 m 15 10 l 15 11"},
        {"Scale highlight", "m 4 6 l 20 6 m 4 12 l 20 12 m 4 18 l 20 18 m 8 6 l 13 6 m 12 12 l 18 12 m 6 18 l 10 18"},
        {"Fold", "m 5 5 l 19 5 m 5 19 l 19 19 m 8 8 l 12 11 l 16 8 m 8 16 l 12 13 l 16 16"},
        {"Pitch bend", "m 3 17 l 7 17 q 11 17 13 11 q 16 5 21 7 m 3 21 l 21 21"},
        {"Fit", "m 10 5 l 5 5 l 5 10 m 14 5 l 19 5 l 19 10 m 5 14 l 5 19 l 10 19 m 19 14 l 19 19 l 14 19"},
        {"Wrench", "m 16 4 l 13 7 l 16 10 l 20 6 q 22 14 14 14 l 7 21 l 3 17 l 11 10 q 9 4 16 4 z"},
        {"Generator","m 4 19 l 15 8 l 18 11 l 7 22 z m 12 11 l 15 14 m 6 3 l 6 9 m 3 6 l 9 6 m 19 2 l 19 7 m 16.5 4.5 l 21.5 4.5 m 20 15 l 20 20 m 17.5 17.5 l 22.5 17.5"},
        {"Rename", "m 4 20 l 5 16 l 16 5 l 20 9 l 9 20 z m 14 7 l 17 10"},
        {"Load VST3", "m 8 4 l 8 9 m 16 4 l 16 9 m 6 9 l 18 9 l 18 12 q 18 16 12 16 q 6 16 6 12 z m 12 16 l 12 21"},
        {"Load sample", "m 4 7 l 4 18 l 20 18 l 20 9 l 12 9 l 10 7 z m 10 14 l 12 11 l 14 15 l 16 12"},
        {"Previous", "m 15 6 l 9 12 l 15 18"},
        {"Next", "m 9 6 l 15 12 l 9 18"},
        {"Remove", "m 5 7 l 19 7 m 9 7 l 9 4 l 15 4 l 15 7 m 7 7 l 8 20 l 16 20 l 17 7 m 11 10 l 11 17 m 14 10 l 14 17"},
        {"Snap","m 5 5 l 5 14 q 5 20 12 20 q 19 20 19 14 l 19 5 m 5 5 l 9 5 l 9 14 q 9 16 12 16 q 15 16 15 14 l 15 5 l 19 5"},
        {"Snap time","m 5 3 l 5 12 q 5 19 12 19 q 19 19 19 12 l 19 3 l 15 3 l 15 12 q 15 15 12 15 q 9 15 9 12 l 9 3 z m 5 8 l 9 8 m 15 8 l 19 8"},
        {"Import MIDI","m 12 3 l 12 14 m 8 10 l 12 14 l 16 10 m 4 15 l 4 20 l 20 20 l 20 15"},
        {"Scale lock","m 6 18 l 6 7 l 18 4 l 18 15 m 6 9 l 18 6 m 6 18 q 2 19 4 15 q 5 14 6 15 m 18 15 q 14 17 15 13 q 16 11 18 12"},
        {"Freeze","m 12 3 l 12 21 m 4 7 l 20 17 m 4 17 l 20 7 m 9 5 l 12 8 l 15 5 m 9 19 l 12 16 l 15 19"},
        {"Add", "m 12 5 l 12 19 m 5 12 l 19 12"},
        {"Routing nodes", "m 3 5 l 10 5 l 10 11 l 3 11 z m 14 13 l 21 13 l 21 19 l 14 19 z m 10 8 l 17 8 l 17 13"},
        {"One-shot / gate", "m 4 18 l 7 18 l 7 6 l 17 6 l 17 18 l 20 18"}
    };
    static const auto paths=[] {
        std::array<Path,std::size(icons)> result;
        for(size_t i=0;i<result.size();++i)result[i].restoreFromString(icons[i].shape);
        return result;
    }();
    for (const auto& icon : icons) {
        if (name != icon.name) continue;
        const auto& path=paths[&icon-icons];
        if (path.isEmpty()) return false;
        const float scale=target.getWidth()/24.f;
        const auto transform=AffineTransform::scale(scale).translated(target.getX(),target.getY());
        if(name=="Erase"){
            if(cursorOutline){
                g.setColour(ui::inkOn(colour));
                g.strokePath(path,PathStrokeType(4.5f*scale,PathStrokeType::curved,PathStrokeType::rounded),transform);
            }
            static const auto tip=[]{
                Path shape;
                shape.startNewSubPath(3,14);shape.lineTo(8,9);shape.lineTo(16,17);
                shape.lineTo(12,21);shape.lineTo(9,21);shape.closeSubPath();
                return shape;
            }();
            g.setColour(colour.withMultipliedAlpha(.4f));g.fillPath(tip,transform);
        }
        g.setColour(colour);
        if (icon.filled) g.fillPath(path,transform);
        else g.strokePath(path,PathStrokeType((name=="Erase"?2.f:1.65f)*scale,PathStrokeType::curved,PathStrokeType::rounded),transform);
        return true;
    }
    return false;
}
}
